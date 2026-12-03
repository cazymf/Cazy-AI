#include "model_inventory.h"
#include "ollama_storage.h"
#include "storage_paths.h"
#include "ollama_request.h"

#include <QHeaderView>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
QString modelSize(qint64 bytes)
{
    return bytes < 0 ? QStringLiteral("—")
        : QStringLiteral("%1 GiB").arg(bytes / (1024.0 * 1024 * 1024), 0, 'f', 2);
}

class ModelInventory final : public QWidget {
public:
    explicit ModelInventory(QWidget* parent) : QWidget(parent), network(this)
    {
        network.setProxy(QNetworkProxy::NoProxy);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* controls = new QHBoxLayout;
        search = new QLineEdit(this);
        search->setPlaceholderText("Search local Ollama models");
        refresh = new QPushButton("Refresh", this);
        controls->addWidget(search, 1);
        controls->addWidget(refresh);
        layout->addLayout(controls);
        models = new QTreeWidget(this);
        models->setHeaderLabels({"Model", "Location", "On disk", "State", "VRAM"});
        models->setRootIsDecorated(false);
        models->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
        models->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        models->setMinimumSize(560, 180);
        layout->addWidget(models);
        status = new QLabel(this);
        layout->addWidget(status);
        connect(search, &QLineEdit::textChanged, this, [this] { applySearch(); });
        connect(refresh, &QPushButton::clicked, this, [this] { reload(); });
        reload();
    }

private:
    void reload()
    {
        models->clear();
        refresh->setEnabled(false);
        status->setText("Checking local Ollama services…");
        online = 0;
        pending = cazyOllamaPorts().size() + 1;
        auto* disk = new QFutureWatcher<QList<CazyDiskModel>>(this);
        connect(disk, &QFutureWatcher<QList<CazyDiskModel>>::finished, this, [this, disk] {
            const auto entries = disk->result();
            diskCount = entries.size();
            for (const auto& model : entries) {
                auto* row = new QTreeWidgetItem(models, {model.name, model.location,
                    modelSize(model.bytes), model.status, QStringLiteral("—")});
                row->setToolTip(0, model.manifest);
            }
            applySearch();
            disk->deleteLater();
            finished();
        });
        disk->setFuture(QtConcurrent::run(cazyDiskModels, cazyStorageConfig()));
        for (const int port : cazyOllamaPorts()) {
            requestModels(port, "tags", [this, port](const QJsonArray& installed, bool available) {
                if (!available) {
                    finished();
                    return;
                }
                ++online;
                requestModels(port, "ps", [this, port, installed](const QJsonArray& loaded, bool reported) {
                    addModels(port, installed, loaded, reported);
                    finished();
                });
            });
        }
    }

    void requestModels(int port, const QString& route, auto onResult)
    {
        auto* reply = network.get(cazyOllamaRequest(port, route, 2500));
        connect(reply, &QNetworkReply::finished, this, [reply, onResult] {
            const auto payload = QJsonDocument::fromJson(reply->readAll()).object().value("models");
            const bool ok = reply->error() == QNetworkReply::NoError
                && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 && payload.isArray();
            reply->deleteLater();
            onResult(payload.toArray(), ok);
        });
    }

    void addModels(int port, const QJsonArray& installed, const QJsonArray& loaded, bool reported)
    {
        QHash<QString, qint64> vramSizes;
        for (const auto& entry : loaded) {
            const auto model = entry.toObject();
            vramSizes.insert(model.value("name").toString(), model.value("size_vram").toInteger(-1));
        }
        for (const auto& entry : installed) {
            const auto model = entry.toObject();
            const auto name = model.value("name").toString();
            if (name.isEmpty())
                continue;
            const bool running = vramSizes.contains(name);
            new QTreeWidgetItem(models, {name, QString::number(port), modelSize(model.value("size").toInteger(-1)),
                running ? "Loaded" : (reported ? "Idle" : "Unknown"), modelSize(vramSizes.value(name, -1))});
        }
        applySearch();
    }

    void applySearch()
    {
        const auto query = search->text().trimmed();
        for (int i = 0; i < models->topLevelItemCount(); ++i) {
            auto* row = models->topLevelItem(i);
            row->setHidden(!row->text(0).contains(query, Qt::CaseInsensitive));
        }
    }

    void finished()
    {
        if (--pending != 0)
            return;
        refresh->setEnabled(true);
        status->setText(QString("%1 disk entries · %2 local Ollama services")
            .arg(diskCount).arg(online));
    }

    QNetworkAccessManager network;
    QLineEdit* search = nullptr;
    QPushButton* refresh = nullptr;
    QTreeWidget* models = nullptr;
    QLabel* status = nullptr;
    qsizetype pending = 0;
    qsizetype diskCount = 0;
    int online = 0;
};
}

QWidget* createCazyModelInventory(QWidget* parent)
{
    return new ModelInventory(parent);
}

#include "model_inventory.h"
#include "ollama_storage.h"
#include "storage_paths.h"
#include "ollama_request.h"

#include <QDir>
#include <QFileInfo>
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
#include <QProcess>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
QString modelSize(qint64 bytes)
{
    return bytes < 0 ? QStringLiteral("—")
        : QStringLiteral("%1 GiB").arg(bytes / (1024.0 * 1024 * 1024), 0, 'f', 2);
}

#ifdef Q_OS_WIN
QString systemDirectory()
{
    wchar_t path[MAX_PATH];
    const auto length = GetSystemDirectoryW(path, MAX_PATH);
    return length > 0 && length < MAX_PATH ? QString::fromWCharArray(path, length) : QString{};
}

void addHardwareUsage(QVBoxLayout* layout, QWidget* parent)
{
    auto* ram = new QLabel(parent);
    auto* vram = new QLabel("NVIDIA VRAM usage unavailable", parent);
    vram->setTextFormat(Qt::PlainText);
    vram->setWordWrap(true);
    layout->addWidget(ram);
    layout->addWidget(vram);
    const auto directory = systemDirectory();
    const auto executable = QDir(directory).filePath("nvidia-smi.exe");
    auto* process = new QProcess(parent);
    process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
    auto* watchdog = new QTimer(process);
    watchdog->setSingleShot(true);
    QObject::connect(watchdog, &QTimer::timeout, process, &QProcess::kill);
    QObject::connect(process, &QProcess::errorOccurred, vram, [vram, watchdog] {
        watchdog->stop();
        vram->setText("NVIDIA VRAM usage unavailable");
    });
    QObject::connect(process, &QProcess::finished, vram, [process, vram, watchdog](int code, QProcess::ExitStatus exit) {
        watchdog->stop();
        const auto output = process->readAllStandardOutput();
        QStringList devices;
        if (code == 0 && exit == QProcess::NormalExit) {
            for (const auto& line : output.split('\n')) {
                auto fields = QString::fromLocal8Bit(line).split(',');
                if (fields.size() < 3)
                    continue;
                bool usedOK = false;
                bool totalOK = false;
                const auto used = fields.takeLast().trimmed().toInt(&usedOK);
                const auto total = fields.takeLast().trimmed().toInt(&totalOK);
                if (usedOK && totalOK && total > 0 && used >= 0)
                    devices.append(QString("%1 VRAM · %2 / %3 GiB").arg(fields.join(',').trimmed())
                        .arg(used / 1024.0, 0, 'f', 1).arg(total / 1024.0, 0, 'f', 1));
            }
        }
        vram->setText(devices.isEmpty() ? "NVIDIA VRAM usage unavailable" : devices.join('\n'));
    });
    const auto refresh = [ram, process, watchdog, directory, executable] {
        MEMORYSTATUSEX memory{};
        memory.dwLength = sizeof(memory);
        ram->setText(GlobalMemoryStatusEx(&memory)
            ? QString("System RAM · %1 / %2")
                .arg(modelSize(memory.ullTotalPhys - memory.ullAvailPhys), modelSize(memory.ullTotalPhys))
            : "System RAM usage unavailable");
        if (!directory.isEmpty() && QFileInfo(executable).isFile() && process->state() == QProcess::NotRunning) {
            watchdog->start(3500);
            process->start(executable, {"--query-gpu=name,memory.total,memory.used", "--format=csv,noheader,nounits"});
        }
    };
    auto* timer = new QTimer(parent);
    QObject::connect(timer, &QTimer::timeout, parent, refresh);
    timer->start(5000);
    refresh();
}
#endif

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
        auto* transfers = new QHBoxLayout;
        copy = new QPushButton("Copy selected model", this);
        copy->setEnabled(false);
        cancel = new QPushButton("Cancel copy", this);
        cancel->setEnabled(false);
        auto* transferText = new QLabel(this);
        transferText->setTextFormat(Qt::PlainText);
        transferText->setWordWrap(true);
        transferStatus = transferText;
        transfers->addWidget(copy);
        transfers->addWidget(cancel);
        transfers->addStretch();
        layout->addLayout(transfers);
        layout->addWidget(transferStatus);
#ifdef Q_OS_WIN
        addHardwareUsage(layout, this);
#endif
        connect(copy, &QPushButton::clicked, this, [this] { copyModel(); });
        connect(cancel, &QPushButton::clicked, this, [this] {
            if (copying)
                copying->cancel();
        });
        connect(models, &QTreeWidget::currentItemChanged, this, [this] { updateCopyButton(); });
        connect(search, &QLineEdit::textChanged, this, [this] { applySearch(); });
        connect(refresh, &QPushButton::clicked, this, [this] { reload(); });
        reload();
    }

    ~ModelInventory() override
    {
        if (copying)
            copying->cancel();
    }

private:
    int selectedDiskIndex() const
    {
        const auto* row = models->currentItem();
        if (!row || row->isHidden())
            return -1;
        const auto index = row->data(0, Qt::UserRole);
        return index.isValid() ? index.toInt() : -1;
    }

    void updateCopyButton()
    {
        const auto index = selectedDiskIndex();
        const bool valid = index >= 0 && index < diskModels.size();
        copy->setEnabled(valid && pending == 0 && !copying && diskModels[index].status == "Files present");
        copy->setText(valid ? (diskModels[index].archived ? "Copy to primary disk" : "Copy to archive")
            : "Copy selected model");
    }

    void copyModel()
    {
        const auto index = selectedDiskIndex();
        if (pending != 0 || copying || index < 0 || index >= diskModels.size())
            return;
        transferStatus->setText("Verifying model files…");
        const auto model = diskModels[index];
        const auto config = cazyStorageConfig();
        auto* watcher = new QFutureWatcher<CazyModelCopy>(this);
        copying = watcher;
        updateCopyButton();
        refresh->setEnabled(false);
        cancel->setEnabled(true);
        connect(watcher, &QFutureWatcher<CazyModelCopy>::progressValueChanged, this, [this](int percent) {
            transferStatus->setText(QString("Verifying and copying · %1%").arg(percent));
        });
        connect(watcher, &QFutureWatcher<CazyModelCopy>::finished, this, [this, watcher] {
            const auto result = watcher->isCanceled() ? CazyModelCopy{false, "Model copy cancelled."} : watcher->result();
            transferStatus->setText(result.message);
            copying = nullptr;
            cancel->setEnabled(false);
            watcher->deleteLater();
            if (result.copied)
                reload();
            else {
                refresh->setEnabled(true);
                updateCopyButton();
            }
        });
        watcher->setFuture(QtConcurrent::run([model, config](QPromise<CazyModelCopy>& job) {
            job.addResult(copyCazyDiskModel(model, config, job));
        }));
    }

    void reload()
    {
        models->clear();
        diskModels.clear();
        refresh->setEnabled(false);
        status->setText("Checking local Ollama services…");
        online = 0;
        pending = cazyOllamaPorts().size() + 1;
        auto* disk = new QFutureWatcher<QList<CazyDiskModel>>(this);
        connect(disk, &QFutureWatcher<QList<CazyDiskModel>>::finished, this, [this, disk] {
            diskModels = disk->result();
            for (int index = 0; index < diskModels.size(); ++index) {
                const auto& model = diskModels[index];
                auto* row = new QTreeWidgetItem(models, {model.name, model.location,
                    modelSize(model.bytes), model.status, QStringLiteral("—")});
                row->setToolTip(0, model.manifest);
                row->setData(0, Qt::UserRole, index);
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
        updateCopyButton();
    }

    void finished()
    {
        if (--pending != 0)
            return;
        refresh->setEnabled(!copying);
        updateCopyButton();
        status->setText(QString("%1 disk entries · %2 local Ollama services")
            .arg(diskModels.size()).arg(online));
    }

    QNetworkAccessManager network;
    QLineEdit* search = nullptr;
    QPushButton* refresh = nullptr;
    QTreeWidget* models = nullptr;
    QLabel* status = nullptr;
    QLabel* transferStatus = nullptr;
    QPushButton* copy = nullptr;
    QPushButton* cancel = nullptr;
    QList<CazyDiskModel> diskModels;
    QFutureWatcher<CazyModelCopy>* copying = nullptr;
    qsizetype pending = 0;
    int online = 0;
};
}

QWidget* createCazyModelInventory(QWidget* parent)
{
    return new ModelInventory(parent);
}

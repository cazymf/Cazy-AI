#include "import_browser.h"
#include "preview_monitor.h"
#include "storage_paths.h"

#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QSplitter>
#include <QStyle>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#ifdef Q_OS_WIN
#include <shobjidl.h>
#endif

namespace {
class ImportName final : public QLabel {
public:
    explicit ImportName(QWidget* parent) : QLabel(parent)
    {
        setObjectName("importFileName");
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }

    void setCaption(const QString& text)
    {
        fullText = text;
        setAccessibleName(fullText);
        setToolTip(fullText);
        updateText();
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QLabel::resizeEvent(event);
        updateText();
    }

private:
    QString fullText;
    void updateText()
    {
        setText(fontMetrics().elidedText(fullText, Qt::ElideMiddle, contentsRect().width()));
    }
};

QImage thumbnail(QString path)
{
    QImageReader image(path);
    if (image.canRead()) {
        image.setAutoTransform(true);
        image.setScaledSize(image.size().scaled(240, 144, Qt::KeepAspectRatio));
        return image.read();
    }
#ifdef Q_OS_WIN
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellItemImageFactory* factory = nullptr;
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    QImage result;
    if (SUCCEEDED(SHCreateItemFromParsingName(native.c_str(), nullptr, IID_PPV_ARGS(&factory)))) {
        HBITMAP bitmap = nullptr;
        if (SUCCEEDED(factory->GetImage({240, 144}, SIIGBF_THUMBNAILONLY, &bitmap))) {
            result = QImage::fromHBITMAP(bitmap);
            DeleteObject(bitmap);
        }
        factory->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
#else
    return {};
#endif
}
}

int browseImports(QWidget* parent, const QStringList& paths, int selected)
{
    if (paths.isEmpty()) return -1;
    QDialog dialog(parent);
    dialog.setWindowTitle("Project Media - Large view");
    auto* layout = new QVBoxLayout(&dialog);
    auto* splitter = new QSplitter(&dialog);
    layout->addWidget(splitter, 1);
    auto* list = new QListWidget(splitter);
    list->setIconSize({212, 120});
    list->setViewMode(QListView::IconMode);
    list->setMovement(QListView::Static);
    list->setResizeMode(QListView::Adjust);
    list->setGridSize({232, 154});
    list->setTextElideMode(Qt::ElideMiddle);
    auto* monitor = new PreviewMonitor(splitter);
    splitter->setSizes({260, 900});
    splitter->setStretchFactor(1, 1);
    auto* name = new ImportName(&dialog);
    layout->addWidget(name);
    auto* controls = new QHBoxLayout;
    layout->addLayout(controls);
    auto* play = new QPushButton("Play", &dialog);
    auto* seek = new QSlider(Qt::Horizontal, &dialog);
    seek->setRange(0, 10000);
    auto* close = new QPushButton("Close", &dialog);
    controls->addWidget(play);
    controls->addWidget(seek, 1);
    controls->addWidget(close);
    auto* player = monitor->transport();
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(play, &QPushButton::clicked, &dialog, [player] {
        if (player->playbackState() == QMediaPlayer::PlayingState) player->pause();
        else player->play();
    });
    QObject::connect(player, &QMediaPlayer::playbackStateChanged, play, [play](auto state) {
        play->setText(state == QMediaPlayer::PlayingState ? "Pause" : "Play");
    });
    QObject::connect(player, &QMediaPlayer::positionChanged, seek, [seek, player](qint64 ms) {
        if (!seek->isSliderDown() && player->duration()>0) seek->setValue(int(ms*10000/player->duration()));
    });
    QObject::connect(seek, &QSlider::actionTriggered, player, [seek, player] {
        if (player->isSeekable()) player->setPosition(player->duration()*seek->sliderPosition()/10000);
    });
    const auto storage = cazyStorageConfig();
    QStringList resolved;
    const auto icon = list->style()->standardIcon(QStyle::SP_FileIcon);
    for (const auto& path : paths) {
        resolved.append(resolveCazyAsset(path, storage));
        auto* item = new QListWidgetItem(icon, QFileInfo(path).fileName(), list);
        item->setToolTip(path);
    }
    QObject::connect(list, &QListWidget::currentRowChanged, &dialog, [&](int row) {
        if (row < 0) return;
        const auto& path = resolved.at(row);
        monitor->clear();
        name->setCaption(QFileInfo(paths.at(row)).fileName());
        QImageReader reader(path);
        const bool still = reader.canRead();
        const bool available = QFileInfo(path).isFile();
        play->setEnabled(available && !still);
        seek->setEnabled(available && !still);
        seek->setValue(0);
        if (!available) { name->setCaption("File unavailable: " + path); return; }
        if (still) {
            reader.setAutoTransform(true);
            const auto size = reader.size();
            if (qMax(size.width(), size.height()) > 3840)
                reader.setScaledSize(size.scaled(3840,3840,Qt::KeepAspectRatio));
            auto frame = reader.read();
            if (frame.isNull()) name->setCaption(reader.errorString());
            else monitor->showStill(std::move(frame));
        } else monitor->load(path, 0, 1, 1, ClipLook::Normal, false);
    });
    list->setCurrentRow(qBound(0, selected, int(paths.size())-1));
    // Decode one thumbnail at a time. An in-flight task owns its path if the window closes.
    QFutureWatcher<QImage> watcher;
    int next = 0;
    QObject::connect(&watcher, &QFutureWatcher<QImage>::finished, &dialog, [&] {
        const auto frame = watcher.result();
        if (!frame.isNull()) list->item(next)->setIcon(QPixmap::fromImage(frame));
        if (++next < resolved.size())
            watcher.setFuture(QtConcurrent::run(thumbnail, resolved.at(next)));
    });
    watcher.setFuture(QtConcurrent::run(thumbnail, resolved.front()));
    dialog.setWindowState(Qt::WindowMaximized);
    dialog.exec();
    return list->currentRow();
}

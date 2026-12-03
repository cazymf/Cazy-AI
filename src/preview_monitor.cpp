#include "preview_monitor.h"

#include <QLabel>
#include <QPainter>
#include <QStackedLayout>
#include <QVideoFrame>
#include <QVideoSink>
#include <QVideoWidget>

namespace {
class ImagePreview final : public QWidget {
public:
    void setFrame(QImage next) { frame = std::move(next); update(); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#090c12"));
        if (frame.isNull())
            return;
        const auto fitted = frame.size().scaled(size(), Qt::KeepAspectRatio);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(QRect(QPoint((width() - fitted.width()) / 2, (height() - fitted.height()) / 2), fitted), frame);
    }

private:
    QImage frame;
};
}

PreviewMonitor::PreviewMonitor(QWidget* parent)
    : QWidget(parent), video(new QVideoWidget), image(new ImagePreview),
      empty(new QLabel("Import a video or audio file to start")), views(new QStackedLayout(this))
{
    setMinimumSize(280, 170);
    empty->setAlignment(Qt::AlignCenter);
    empty->setStyleSheet("background:#090c12;color:#a3adc2;");
    views->addWidget(empty);
    views->addWidget(video);
    views->addWidget(image);
    video->setAspectRatioMode(Qt::KeepAspectRatio);
    connect(video->videoSink(), &QVideoSink::videoFrameChanged, this, &PreviewMonitor::showFrame);
    player.setAudioOutput(&audio);
    player.setVideoOutput(video);
    connect(&player, &QMediaPlayer::mediaStatusChanged, this, [this] {
        const auto s = player.mediaStatus();
        if (s == QMediaPlayer::LoadedMedia || s == QMediaPlayer::BufferedMedia)
            cue();
        if (s == QMediaPlayer::InvalidMedia && player.mediaStatus() == QMediaPlayer::InvalidMedia) {
            seekPending = false;
            empty->setText("Preview unavailable");
            views->setCurrentWidget(empty);
            emit cueReady();
        }
    }, Qt::QueuedConnection);
    connect(&player, &QMediaPlayer::hasVideoChanged, this, [this] { setLook(look); });
}

void PreviewMonitor::load(const QString& path, qint64 position, double speed, double volume, ClipLook effect, bool play)
{
    const auto source = QUrl::fromLocalFile(path);
    const bool changeSource = player.source() != source || player.mediaStatus() == QMediaPlayer::InvalidMedia;
    seekPending = true;
    pendingPosition = position;
    playPending = play;
    player.pause();
    player.setPlaybackRate(speed);
    audio.setVolume(float(volume));
    if (changeSource) {
        player.stop();
        video->videoSink()->setVideoFrame({});
        static_cast<ImagePreview*>(image)->setFrame({});
        empty->setText("Loading preview…");
        views->setCurrentWidget(empty);
        if (player.source() == source)
            player.setSource({});
        player.setSource(source);
    }
    setLook(effect);
    cue();
}

void PreviewMonitor::clear()
{
    seekPending = false;
    player.stop();
    player.setSource({});
    static_cast<ImagePreview*>(image)->setFrame({});
    empty->setText("Import a video or audio file to start");
    views->setCurrentWidget(empty);
}

void PreviewMonitor::showStill(QImage frame)
{
    clear();
    static_cast<ImagePreview*>(image)->setFrame(std::move(frame));
    views->setCurrentWidget(image);
}

void PreviewMonitor::cue()
{
    const auto status = player.mediaStatus();
    if (!seekPending || (status != QMediaPlayer::LoadedMedia && status != QMediaPlayer::BufferedMedia
        && status != QMediaPlayer::EndOfMedia))
        return;
    const auto position = qBound<qint64>(0, pendingPosition, player.duration());
    const bool play = playPending;
    seekPending = false;
    player.pause();
    player.setPosition(position);
    setLook(look);
    if (play)
        player.play();
    emit cueReady();
}

void PreviewMonitor::setLook(ClipLook effect)
{
    look = effect;
    if (!player.hasVideo()) {
        if (!seekPending && player.mediaStatus() != QMediaPlayer::InvalidMedia && !player.source().isEmpty())
            empty->setText("Audio preview");
        views->setCurrentWidget(empty);
        return;
    }
    views->setCurrentWidget(look == ClipLook::Normal ? static_cast<QWidget*>(video) : image);
    if (look != ClipLook::Normal && !seekPending)
        showFrame(video->videoSink()->videoFrame());
}

void PreviewMonitor::showFrame(const QVideoFrame& frame)
{
    if (look == ClipLook::Normal || !frame.isValid())
        return;
    const bool portrait = frame.rotation() == QtVideo::Rotation::Clockwise90
        || frame.rotation() == QtVideo::Rotation::Clockwise270;
    const QSize frameSize = portrait ? frame.size().transposed() : frame.size();
    const auto size = frameSize.scaled(frameSize.boundedTo(QSize(960, 540)), Qt::KeepAspectRatio);
    QImage filtered(size, QImage::Format_RGB32);
    filtered.fill(Qt::black);
    {
        QPainter painter(&filtered);
        QVideoFrame copy(frame);
        copy.paint(&painter, QRectF(QPointF(), QSizeF(size)), {});
    }
    for (int y = 0; y < filtered.height(); ++y) {
        auto* pixels = reinterpret_cast<QRgb*>(filtered.scanLine(y));
        for (int x = 0; x < filtered.width(); ++x) {
            const auto pixel = pixels[x];
            if (look == ClipLook::Monochrome) {
                const int gray = qGray(pixel);
                pixels[x] = qRgb(gray, gray, gray);
            } else {
                pixels[x] = qRgb(qMin(255, qRound(qRed(pixel) * 1.08)), qGreen(pixel), qRound(qBlue(pixel) * 0.92));
            }
        }
    }
    static_cast<ImagePreview*>(image)->setFrame(std::move(filtered));
}

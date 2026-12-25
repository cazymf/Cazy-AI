#include "preview_monitor.h"
#include "sequence_preview.h"

#include <QLabel>
#include <QFontMetricsF>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QMouseEvent>
#include <QPainter>
#include <QStackedLayout>
#include <QVideoFrame>
#include <QVideoSink>
#include <QVideoWidget>
#include <QWheelEvent>
#include <cmath>
#include <functional>

namespace {
class ImagePreview final : public QWidget {
public:
    void setFrame(QImage next) { frame = std::move(next); update(); }
    const QImage& picture() const { return frame; }
    void setFraming(const QSize& size, const QSizeF& unscaled, const ClipTransform& next)
    {
        if (gesture == Gesture::None) {
            canvas = size;
            content = unscaled;
            transform = next;
            update();
        }
    }
    void clearFraming()
    {
        canvas = {};
        gesture = Gesture::None;
        unsetCursor();
        update();
    }
    std::function<void(const ClipTransform&)> finished;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#090c12"));
        const auto display = stage();
        if (display.isEmpty())
            return;
        if (!frame.isNull()) {
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(display, frame);
        }
        if (canvas.isEmpty())
            return;
        const auto outline = target(display);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#d2bdff"), 2));
        painter.drawPolygon(outline);
        painter.setBrush(QColor("#d2bdff"));
        painter.drawEllipse(center(display), 4, 4);
        painter.drawRoundedRect(handle(outline), 2, 2);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        const auto display = stage();
        if (event->button() != Qt::LeftButton || canvas.isEmpty() || display.isEmpty())
            return;
        const auto outline = target(display);
        const auto position = event->position();
        if (handle(outline).adjusted(-4, -4, 4, 4).contains(position)) {
            gesture = Gesture::Scale;
            setCursor(Qt::SizeFDiagCursor);
        } else if (outline.containsPoint(position, Qt::OddEvenFill) || QLineF(position, center(display)).length() <= 10) {
            gesture = Gesture::Move;
            setCursor(Qt::SizeAllCursor);
        } else {
            return;
        }
        anchor = position;
        origin = transform;
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (gesture == Gesture::None)
            return;
        const auto display = stage();
        if (display.isEmpty())
            return;
        if (gesture == Gesture::Move) {
            const auto delta = event->position() - anchor;
            transform.x = qBound(-2.0, origin.x + delta.x() / display.width(), 2.0);
            transform.y = qBound(-2.0, origin.y + delta.y() / display.height(), 2.0);
        } else {
            const auto pivot = center(display);
            const auto ratio = QLineF(pivot, event->position()).length() / qMax(8.0, QLineF(pivot, anchor).length());
            transform.scale = qBound(.05, origin.scale * ratio, 4.0);
        }
        update();
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton || gesture == Gesture::None)
            return;
        gesture = Gesture::None;
        unsetCursor();
        if (finished && origin != transform)
            finished(transform);
        event->accept();
    }

    void wheelEvent(QWheelEvent* event) override
    {
        if (gesture != Gesture::None || canvas.isEmpty() || !event->angleDelta().y()) {
            event->ignore();
            return;
        }
        auto resized = transform;
        resized.scale = qBound(.05, transform.scale * std::pow(1.1, event->angleDelta().y() / 120.0), 4.0);
        if (resized != transform && finished)
            finished(resized);
        event->accept();
    }

private:
    enum class Gesture { None, Move, Scale };

    QRectF stage() const
    {
        const auto aspect = canvas.isEmpty() ? frame.size() : canvas;
        if (aspect.isEmpty())
            return {};
        const auto fit = aspect.scaled(size(), Qt::KeepAspectRatio);
        return QRectF(QPointF((width() - fit.width()) / 2.0, (height() - fit.height()) / 2.0), QSizeF(fit));
    }

    QPointF center(const QRectF& display) const
    {
        return display.center() + QPointF(display.width() * transform.x, display.height() * transform.y);
    }

    QPolygonF target(const QRectF& display) const
    {
        const auto pivot = center(display);
        const auto scale = transform.scale * display.height() / canvas.height();
        const auto w = qMax(24.0, content.width() * scale) / 2;
        const auto h = qMax(18.0, content.height() * scale) / 2;
        QTransform rotation;
        rotation.translate(pivot.x(), pivot.y());
        rotation.rotate(transform.rotation);
        return rotation.map(QPolygonF{{-w, -h}, {w, -h}, {w, h}, {-w, h}});
    }

    QRectF handle(const QPolygonF& outline) const
    {
        const auto corner = outline.at(2);
        const auto x = qBound(7.0, corner.x(), qMax(7.0, width() - 7.0));
        const auto y = qBound(7.0, corner.y(), qMax(7.0, height() - 7.0));
        return {x - 5, y - 5, 10, 10};
    }

    QImage frame;
    QSize canvas;
    QSizeF content;
    ClipTransform transform;
    ClipTransform origin;
    QPointF anchor;
    Gesture gesture = Gesture::None;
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
    image->setObjectName("canvas-framing-surface");
    static_cast<ImagePreview*>(image)->finished = [this](const ClipTransform& transform) { emit framingEdited(transform); };
    video->setAspectRatioMode(Qt::KeepAspectRatio);
    connect(video->videoSink(), &QVideoSink::videoFrameChanged, this, &PreviewMonitor::showFrame);
    connect(video->videoSink(), &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame& frame) {
        if (!external && !seekPending) emit pictureChanged();
        if (!external && !seekPending && player.isPlaying() && frame.isValid()) {
            playedFrame = true;
            emit sampleReady(frame.startTime(), frame.endTime() - frame.startTime());
        }
    });
    player.setAudioOutput(&audio);
    player.setVideoOutput(video);
    connect(&player, &QMediaPlayer::mediaStatusChanged, this, [this] {
        if (external) return;
        const auto s = player.mediaStatus();
        if (s == QMediaPlayer::LoadedMedia || s == QMediaPlayer::BufferedMedia
            || s == QMediaPlayer::BufferingMedia || s == QMediaPlayer::StalledMedia)
            cue();
        if (s == QMediaPlayer::InvalidMedia) {
            // A previous frame is useful only while the replacement loads.
            seekPending = playPending = holdingFrame = false;
            lastFrame = {};
            static_cast<ImagePreview*>(image)->setFrame({});
            empty->setText("Preview unavailable");
            views->setCurrentWidget(empty);
            emit cueReady();
        }
    }, Qt::QueuedConnection);
    connect(&player, &QMediaPlayer::hasVideoChanged, this, [this] { setLook(look); });
}

void PreviewMonitor::load(const QString& path, qint64 position, double speed, double volume, ClipLook effect, bool play, int fps)
{
    external = false;
    timelineFrame = false;
    playedFrame = false;
    const auto source = QUrl::fromLocalFile(path);
    const bool changeSource = player.source() != source || player.mediaStatus() == QMediaPlayer::InvalidMedia;
    seekPending = true;
    pendingPosition = position;
    pendingFps = fps;
    playPending = play;
    if (player.isPlaying()) player.pause();
    player.setPlaybackRate(speed);
    audio.setVolume(float(volume));
    if (changeSource) {
        images.clear();
        holdLastFrame();
        views->setCurrentWidget(holdingFrame ? image : empty);
        player.stop();
        empty->setText("Loading preview…");
        if (player.source() == source)
            player.setSource({});
        player.setSource(source);
    }
    setLook(effect);
    cue();
}

void PreviewMonitor::pause()
{
    playPending = false;
    // Pausing a stopped player at EndOfMedia reopens its first frame.
    if (player.isPlaying()) player.pause();
}

qint64 PreviewMonitor::heldPosition() const
{
    // A rapid seek followed immediately by Play/Pause can still have
    // the previous cue's frame in the sink. Don't follow it backwards.
    if (!playedFrame || external || holdingFrame || seekPending) return -1;
    const auto frame = video->videoSink()->videoFrame();
    return frame.isValid() && frame.startTime() >= 0 ? qRound64(frame.startTime() / 1000.) : -1;
}

void PreviewMonitor::showLive(QWidget* surface)
{
    timelineFrame = false;
    external = true;
    seekPending = playPending = holdingFrame = false;
    lastFrame = {};
    pause();
    views->setCurrentWidget(surface);
    emit pictureChanged();
}

void PreviewMonitor::clear()
{
    timelineFrame = false;
    external = false;
    seekPending = false;
    playPending = false;
    holdingFrame = false;
    playedFrame = false;
    lastFrame = {};
    images.clear();
    player.stop();
    player.setSource({});
    static_cast<ImagePreview*>(image)->setFrame({});
    empty->setText("Import a video or audio file to start");
    views->setCurrentWidget(empty);
    emit pictureChanged();
}

void PreviewMonitor::showStill(QImage frame)
{
    clear();
    static_cast<ImagePreview*>(image)->setFrame(std::move(frame));
    views->setCurrentWidget(image);
    emit pictureChanged();
}

void PreviewMonitor::showTimelineFrame(const QImage& frame)
{
    // Keep delayed movie callbacks away from the interactive image. The
    // player remains available for Play without changing its URL per seek.
    external = timelineFrame = true;
    seekPending = playPending = playedFrame = false;
    holdingFrame = true;
    lastFrame = {};
    pause();
    static_cast<ImagePreview*>(image)->setFrame(frame);
    views->setCurrentWidget(image);
    emit pictureChanged();
}

QSize PreviewMonitor::timelineFrameSize() const
{
    return views->currentWidget() == image
        ? static_cast<ImagePreview*>(image)->picture().size() : QSize{};
}

void PreviewMonitor::setPlaybackLimit(int longEdge)
{
    if (playbackLimit == longEdge) return;
    playbackLimit = longEdge;
    images.clear();
    // Repaint the held sink sample in the new size without seeking the
    // decoder, restarting audio, or waiting for another media status.
    if (!external && !seekPending && player.isPlaying() && player.hasVideo())
        setLook(look);
}

QImage PreviewMonitor::scopeSample() const
{
    // Read the displayed picture, excluding the monitor's chrome, bars
    // and edit handles. Only requested by the visible scopes panel.
    const QSize bounds(384, 216);
    const auto* current = views->currentWidget();
    if (current == empty || seekPending || framing) return {};
    if (current == image) {
        const auto& still = static_cast<ImagePreview*>(image)->picture();
        return still.isNull() ? QImage{} : still.scaled(still.size().boundedTo(bounds), Qt::KeepAspectRatio);
    }
    if (external) {
        const auto* live = qobject_cast<const QGraphicsView*>(current);
        if (!live || !live->scene() || live->sceneRect().isEmpty() || live->scene()->items().isEmpty()) return {};
        QImage result(live->sceneRect().size().toSize().scaled(bounds, Qt::KeepAspectRatio), QImage::Format_RGB32);
        result.fill(Qt::black);
        QPainter painter(&result);
        live->scene()->render(&painter, QRectF(result.rect()), live->sceneRect());
        painter.end();
        return result;
    }
    auto frame = video->videoSink()->videoFrame();
    if (!frame.isValid()) return {};
    const bool portrait = frame.rotation() == QtVideo::Rotation::Clockwise90
        || frame.rotation() == QtVideo::Rotation::Clockwise270;
    const auto size = portrait ? frame.size().transposed() : frame.size();
    QImage result(size.scaled(size.boundedTo(bounds), Qt::KeepAspectRatio), QImage::Format_RGB32);
    result.fill(Qt::black);
    QPainter painter(&result);
    frame.paint(&painter, QRectF(result.rect()), {});
    painter.end();
    return result;
}

void PreviewMonitor::setFraming(const EditClip& clip, const ClipTransform& transform, const ProjectCanvas& canvas,
    const QSize& sourceSize)
{
    const QSize canvasSize(canvas.width, canvas.height);
    QSizeF content = canvasSize;
    if (clip.isTitle()) {
        auto font = image->font();
        font.setWeight(clip.titleStyle.bold ? QFont::DemiBold : QFont::Normal);
        font.setItalic(clip.titleStyle.italic);
        if (!clip.titleStyle.family.isEmpty()) font.setFamily(clip.titleStyle.family);
        font.setLetterSpacing(QFont::AbsoluteSpacing, clip.titleStyle.letterSpacing * canvas.height / 1080.0);
        font.setPixelSize(qMax(1, qRound(clip.titleSize * canvas.height / 1080.0)));
        const qreal margin = qRound(canvas.width * .045);
        content = QFontMetricsF(font).boundingRect(QRectF(margin, 0, canvas.width - 2 * margin, canvas.height),
            Qt::AlignCenter | Qt::TextWordWrap, clip.title).size();
    } else if (sourceSize.isValid() && canvas.mode != CanvasMode::Fill) {
        const QSize cropped(qMax(1, qRound(sourceSize.width() * (1 - clip.cropLeft - clip.cropRight))),
            qMax(1, qRound(sourceSize.height() * (1 - clip.cropTop - clip.cropBottom))));
        content = cropped.scaled(canvasSize, Qt::KeepAspectRatio);
    }
    static_cast<ImagePreview*>(image)->setFraming(canvasSize, content, transform);
    if (!framing) {
        framing = true;
        setLook(look);
    }
}

void PreviewMonitor::clearFraming()
{
    if (!framing)
        return;
    framing = false;
    static_cast<ImagePreview*>(image)->clearFraming();
    if (player.hasVideo())
        setLook(look);
}

void PreviewMonitor::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    emit monitorResized();
}

void PreviewMonitor::cue()
{
    const auto status = player.mediaStatus();
    if (!seekPending || (status != QMediaPlayer::LoadedMedia && status != QMediaPlayer::BufferedMedia
        && status != QMediaPlayer::EndOfMedia && status != QMediaPlayer::BufferingMedia
        && status != QMediaPlayer::StalledMedia))
        return;
    const auto position = qBound<qint64>(0, pendingPosition, player.duration());
    const bool play = playPending;
    seekPending = false;
    player.pause();
    const auto frame = video->videoSink()->videoFrame();
    const bool resume = play && !holdingFrame && player.hasVideo() && frame.isValid()
        && frame.startTime() >= 0 && qRound64(frame.startTime() / 1000.) == position
        && qAbs(player.position() - position) < 180;
    if (!resume) {
        auto target = position;
        if (player.hasVideo()) {
            if (!play && pendingFps > 0)
                target = pausedVideoSample(position, pendingFps);
            else if (position > 0)
                ++target;
            target = qMin(target, qMax<qint64>(0, player.duration() - 1));
        }
        player.setPosition(target);
    }
    if (!player.hasVideo())
        holdingFrame = false;
    setLook(look);
    if (play)
        player.play();
    emit cueReady();
}

void PreviewMonitor::setLook(ClipLook effect)
{
    look = effect;
    if (external) return;
    if (holdingFrame) {
        views->setCurrentWidget(image);
        return;
    }
    if (!player.hasVideo()) {
        if (!seekPending && player.mediaStatus() != QMediaPlayer::InvalidMedia && !player.source().isEmpty())
            empty->setText("Audio preview");
        views->setCurrentWidget(empty);
        return;
    }
    views->setCurrentWidget(look == ClipLook::Normal && !framing && playbackLimit <= 0 ? static_cast<QWidget*>(video) : image);
    if ((look != ClipLook::Normal || framing || playbackLimit > 0) && !seekPending)
        showFrame(video->videoSink()->videoFrame());
}

void PreviewMonitor::holdLastFrame()
{
    if (!lastFrame.isValid() || holdingFrame) return;
    auto* surface = static_cast<ImagePreview*>(image);
    if (views->currentWidget() != image || surface->picture().isNull()) {
        auto still = lastFrame.toImage();
        if (still.isNull()) return;
        surface->setFrame(std::move(still));
    }
    lastFrame = {};
    holdingFrame = true;
    views->setCurrentWidget(image);
}

void PreviewMonitor::showFrame(const QVideoFrame& frame)
{
    if (external || seekPending)
        return;
    if (!frame.isValid()) {
        holdLastFrame();
        return;
    }
    // Keep a shared frame reference. Read back only when Qt clears the
    // sink at EOF or hands off to the next proxy window.
    lastFrame = frame;
    if (holdingFrame) {
        holdingFrame = false;
        views->setCurrentWidget(look == ClipLook::Normal && !framing && playbackLimit <= 0 ? static_cast<QWidget*>(video) : image);
    }
    if (look == ClipLook::Normal && !framing && playbackLimit <= 0)
        return;
    const bool portrait = frame.rotation() == QtVideo::Rotation::Clockwise90
        || frame.rotation() == QtVideo::Rotation::Clockwise270;
    const QSize frameSize = portrait ? frame.size().transposed() : frame.size();
    const QSize limit = playbackLimit > 0 ? QSize(playbackLimit, playbackLimit) : QSize(960, 540);
    const auto size = frameSize.scaled(frameSize.boundedTo(limit), Qt::KeepAspectRatio);
    // Cache only transformed CPU surfaces. Normal video stays on Qt's native sink.
    const QString key = QString("%1:%2:%3:%4").arg(frame.startTime()).arg(int(look)).arg(size.width()).arg(size.height());
    const bool cache = frame.startTime() >= 0 && (framing || look != ClipLook::Normal);
    if (cache) {
        if (auto* saved = images.object(key)) {
            ++hits;
            static_cast<ImagePreview*>(image)->setFrame(*saved);
            return;
        }
    }
    QImage filtered(size, QImage::Format_RGB32);
    filtered.fill(Qt::black);
    {
        QPainter painter(&filtered);
        QVideoFrame copy(frame);
        copy.paint(&painter, QRectF(QPointF(), QSizeF(size)), {});
    }
    for (int y = 0; look != ClipLook::Normal && y < filtered.height(); ++y) {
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
    if (cache && !filtered.isNull())
        images.insert(key, new QImage(filtered), filtered.sizeInBytes());
    static_cast<ImagePreview*>(image)->setFrame(std::move(filtered));
}

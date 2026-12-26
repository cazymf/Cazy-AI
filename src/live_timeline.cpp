#include <algorithm>
#include "live_timeline.h"
#include "sequence_preview.h"
#include "static_zoom.h"
#include "studio_fx.h"
#include "audio_peak.h"
#include "edit_commands.h"
#include <QAudioBufferOutput>
#include <QAudioBuffer>
#include "storage_paths.h"
#include <QAudioOutput>
#include <QGraphicsScene>
#include <QGraphicsVideoItem>
#include <QGuiApplication>
#include <QMediaPlayer>
#include <QOpenGLWidget>
#include <QPainter>
#include <QVideoSink>
#include <QVideoFrame>
#include <QFileInfo>

namespace {
// QGraphicsVideoItem with a fixed-size ItemCoordinateCache can paint only
// the top-left fraction of a downscaled canvas on the Windows GL viewport.
// Limit the sampled pixels, keeping item geometry and transforms in scene
// coordinates. Reuse the result when scopes and the viewport share a frame.
class LimitedVideoItem final : public QGraphicsVideoItem {
public:
    void setLimit(const QSize& resolution, const EditClip& clip)
    {
        if (limit == resolution) return;
        limit = resolution;
        zoomed = limit.isEmpty() ? QSize{} : staticZoomSize(clip, limit, CanvasMode::Fit);
        window = visibleZoomRect(clip, zoomed, limit);
        image = {};
        last = {};
        update();
    }

    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override
    {
        if (limit.isEmpty()) {
            QGraphicsVideoItem::paint(painter, option, widget);
            return;
        }
        auto frame = videoSink()->videoFrame();
        const auto area = boundingRect();
        if (!frame.isValid() || area.isEmpty()) return;
        const auto target = area.size().toSize().scaled(limit, Qt::KeepAspectRatio);
        if (target.isEmpty()) return;
        // Paint only the visible portion of a static pan and zoom. The
        // intermediate remains at the selected viewer size even at 400%.
        // Leave other aspect ratios, display matrices and apertures to Qt.
        QRectF display = area;
        QRectF sampleArea{QPointF(), QSizeF(target)};
        QVideoFrame::PaintOptions options;
        if (window.isValid() && target == limit && scale() > 1. && frame.width() > target.width()
            && qint64(frame.width()) * target.height() == qint64(frame.height()) * target.width()
            && frame.rotation() == QtVideo::Rotation::None && !frame.mirrored()
            && frame.surfaceFormat().rotation() == QtVideo::Rotation::None && !frame.surfaceFormat().isMirrored()
            && frame.surfaceFormat().viewport() == QRect(QPoint(), frame.size())) {
            sampleArea = QRectF(-window.topLeft(), zoomed);
            options.aspectRatioMode = Qt::IgnoreAspectRatio;
            display.setSize(area.size() / scale());
            // The pan is baked into the sampled window. Compensate for
            // the item's scene translation to avoid applying it twice.
            display.moveCenter(area.center() - pos() / scale());
        }
        if (last != frame || image.size() != target || lastArea != sampleArea) {
            if (image.size() != target) image = QImage(target, QImage::Format_ARGB32_Premultiplied);
            if (image.isNull()) return;
            image.fill(Qt::transparent);
            QPainter sample(&image);
            sample.setRenderHint(QPainter::SmoothPixmapTransform);
            frame.paint(&sample, sampleArea, options);
            lastArea = sampleArea;
            last = frame;
        }
        painter->save();
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawImage(display, image);
        painter->restore();
    }
private:
    QSize limit, zoomed;
    QRect window;
    QRectF lastArea;
    QVideoFrame last;
    QImage image;
};
}

struct LiveTimeline::Decoder {
    QAudioOutput audio;
    QMediaPlayer player;
    PreviewFileStamp source;
    std::optional<PreviewFileStamp> original;
    std::unique_ptr<LimitedVideoItem> video;
    qint64 target = 0;
    qint64 correctedAt = -1;
    QElapsedTimer firstPictureWait;
    std::unique_ptr<QAudioBufferOutput> probe;
    bool ready = false, started = false;
    bool playedFrame = false;
    // Destroy first. Queued signals from a released decoder must expire
    // before its clip index or storage can be reused by the next seek.
    QObject callbacks;

    bool pictureReady() const
    {
        if (!video || !player.hasVideo()) return true;
        const auto frame = video->videoSink()->videoFrame();
        // A valid sample must cover the requested point, not the previous
        // seek. Bound the wait for devices that only deliver after play().
        if (frame.isValid() && (frame.startTime() < 0 ||
            (frame.startTime() <= (target + 2) * 1000 &&
             qMax(frame.endTime(), frame.startTime() + 50000) >= (target - 2) * 1000))) return true;
        return firstPictureWait.isValid() && firstPictureWait.elapsed() >= 900;
    }
};

LiveTimeline::LiveTimeline(QWidget* parent) : QGraphicsView(parent)
{
    setScene(new QGraphicsScene(this));
    // Headless Qt plugins have no widget GL paint engine. Keep their
    // raster viewport for automated preview and export checks.
    const auto platform = QGuiApplication::platformName();
    if (platform != "offscreen" && platform != "minimal")
        setViewport(new QOpenGLWidget);
    setViewportUpdateMode(FullViewportUpdate);
    setBackgroundBrush(Qt::black);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    timer.setTimerType(Qt::PreciseTimer);
    timer.setInterval(8);
    connect(&timer, &QTimer::timeout, this, &LiveTimeline::tick);
}

LiveTimeline::~LiveTimeline() { release(); }

bool LiveTimeline::supports(const EditProject& project)
{
    if (project.clips.isEmpty() || !project.studioFx.isEmpty() || activeStudioMotion(project.studioMotion)
        || project.canvas.mode != CanvasMode::Fit)
        return false;
    for (const auto& c : project.clips) {
        EditClip supported;
        supported.path = c.path;
        supported.startMs = c.startMs;
        supported.endMs = c.endMs;
        supported.sourceDurationMs = c.sourceDurationMs;
        supported.timelineStartMs = c.timelineStartMs;
        supported.track = c.track;
        supported.transform = c.transform;
        supported.volume = c.volume;
        supported.audioLink = c.audioLink;
        supported.audioUnlinked = c.audioUnlinked;
        supported.keyframes = c.keyframes;
        supported.music = c.music;
        supported.gameplayMarkers = c.gameplayMarkers;
        for (const auto& fx : c.creativeEffects) {
            if (fx.enabled && ((fx.id != "style.mirror" && fx.id != "style.flip") || !fx.keys.isEmpty()))
                return false;
            supported.creativeEffects.append(fx);
        }
        const auto ext = QFileInfo(c.path).suffix().toLower();
        if (c != supported || !QStringList{"mp4","mkv","mov","avi","webm","m4v","wav","mp3","flac","m4a","ogg","aac"}.contains(ext)
            || project.trackAudioEffects.value(c.track) != TrackAudioEffect::None
            || c.volume * project.trackVolumes.value(c.track, 1.) * project.masterVolume > 1.)
            return false;
    }
    return true;
}

void LiveTimeline::pause()
{
    timer.stop();
    requested = advancing = false;
    for (auto& [i, d] : decoders) {
        d->player.pause();
        d->started = false;
    }
}

void LiveTimeline::release()
{
    pause();
    handoff.clear();
    decoders.clear();
    sequence = {};
}

void LiveTimeline::setPlaybackLimit(int longEdge)
{
    if (sampleLimit == longEdge) return;
    sampleLimit = longEdge;
    const auto size = longEdge > 0 ? previewDimensions(sequence.canvas, longEdge) : QSize{};
    for (auto& [index, decoder] : decoders)
        if (decoder->video) decoder->video->setLimit(size, sequence.clips.at(index));
}

qint64 LiveTimeline::heldPosition(qint64 fallback) const
{
    // A single video has an unambiguous sample. Keep the common
    // scene clock when more than one video is visible.
    qint64 held = -1;
    for (const auto& [index, decoder] : decoders) {
        if (!decoder->video || !decoder->video->isVisible()) continue;
        if (held >= 0) return fallback;
        if (!decoder->playedFrame) return -1;
        const auto frame = decoder->video->videoSink()->videoFrame();
        if (!frame.isValid() || frame.startTime() < 0) return fallback;
        const auto& clip = sequence.clips.at(index);
        held = clip.timelineStartMs + qRound64(frame.startTime() / 1000.) - clip.startMs;
        if (held < clip.timelineStartMs || held >= clip.timelineEndMs()) return fallback;
    }
    return held >= 0 ? held : fallback;
}

void LiveTimeline::holdScene()
{
    // Shared video samples preserve the last composition while the old
    // players close. No CPU readback or second set of decoders is needed.
    if (!handoff.empty()) return;
    for (const auto& [index, decoder] : decoders) {
        const auto& item = decoder->video;
        if (!item || !item->isVisible() || item->opacity() <= 0) continue;
        const auto frame = item->videoSink()->videoFrame();
        if (!frame.isValid()) continue;
        auto still = std::make_unique<QGraphicsVideoItem>();
        still->setSize(item->size());
        still->setTransform(item->sceneTransform());
        still->setOpacity(item->effectiveOpacity());
        still->setZValue(item->zValue());
        scene()->addItem(still.get());
        still->videoSink()->setVideoFrame(frame);
        handoff.push_back(std::move(still));
    }
}

void LiveTimeline::cue(const EditProject& project, qint64 position, qint64 end, bool play)
{
    pause();
    if (sequence.clips != project.clips || sequence.canvas != project.canvas
        || sequence.masterVolume != project.masterVolume || sequence.trackVolumes != project.trackVolumes) {
        if (sequence.canvas == project.canvas) holdScene();
        else handoff.clear();
        decoders.clear();
    } else {
        // A seek on a failed player never reopens its URL. A healthy player
        // may also hold buffered frames after an in-place media replacement.
        // Check only active decoders on cue, never on the playback timer.
        std::erase_if(decoders, [](const auto& entry) {
            const auto& decoder = *entry.second;
            return decoder.player.mediaStatus() == QMediaPlayer::InvalidMedia
                || decoder.player.error() != QMediaPlayer::NoError || !decoder.source.intact()
                || (decoder.original && !decoder.original->unchanged());
        });
    }
    sequence = project;
    origin = position;
    limit = end;
    requested = play;
    setSceneRect(0, 0, project.canvas.width, project.canvas.height);
    fitInView(sceneRect(), Qt::KeepAspectRatio);
    for (auto& [i, d] : decoders) {
        const auto& c = sequence.clips[i];
        d->playedFrame = false;
        d->target = cuePosition(c, position);
        d->firstPictureWait.start();
        if (d->ready)
            d->player.setPosition(d->target);
    }
    timer.start();
    tick();
}

qint64 LiveTimeline::cuePosition(const EditClip& clip, qint64 position) const
{
    const auto local = qMax<qint64>(0, position - clip.timelineStartMs);
    auto target = clip.startMs + local;
    if (clip.track >= 0) {
        if (!requested)
            target = clip.startMs + pausedVideoSample(position, sequence.canvas.fps, clip.timelineStartMs);
        else if (target > 0)
            ++target; // Qt includes the previous frame at an exact boundary.
    }
    return qMin(clip.endMs - 1, target);
}

LiveTimeline::Decoder& LiveTimeline::prepare(int i, qint64 position)
{
    auto& slot = decoders[i];
    if (slot)
        return *slot;
    slot = std::make_unique<Decoder>();
    auto* d = slot.get();
    const auto& c = sequence.clips[i];
    d->target = cuePosition(c, position);
    d->audio.setVolume(c.builtInAudioEnabled() ? c.volume * sequence.masterVolume * sequence.trackVolumes.value(c.track, 1.) : 0.);
    d->player.setAudioOutput(&d->audio);
    if (c.track < 0 || c.builtInAudioEnabled()) {
        d->probe = std::make_unique<QAudioBufferOutput>();
        d->player.setAudioBufferOutput(d->probe.get());
        connect(d->probe.get(), &QAudioBufferOutput::audioBufferReceived, &d->callbacks, [this,d,i](const QAudioBuffer& buffer) {
            if (advancing && d->started && buffer.isValid()) {
                const auto& clip = sequence.clips[i];
                if (meterAudio)
                    emit audioPeakReady(clip.track, audioPeak(buffer) * d->audio.volume());
                if (clip.track >= 0) return;
                const auto pts = clip.timelineStartMs + buffer.startTime()/1000 - clip.startMs;
                const auto now = origin + clock.elapsed();
                if (measure) emit delivered(false, pts, now);
                if (i == audioMaster && qAbs(pts - now) < 250)
                    origin += std::clamp<qint64>(pts - now, -2, 2);
            }
        });
    }
    if (c.track >= 0) {
        d->video = std::make_unique<LimitedVideoItem>();
        if (sampleLimit > 0)
            d->video->setLimit(previewDimensions(sequence.canvas, sampleLimit), c);
        scene()->addItem(d->video.get());
        d->video->setVisible(false);
        d->video->setSize(sceneRect().size());
        d->video->setTransformOriginPoint(sceneRect().center());
        d->video->setZValue(c.track + i / double(sequence.clips.size() + 1));
        d->player.setVideoOutput(d->video.get());
        connect(d->video->videoSink(), &QVideoSink::videoFrameChanged, &d->callbacks, [this,d,i](const QVideoFrame& frame) {
                if (!handoff.empty() && frame.isValid() && d->video->isVisible() && d->video->opacity() > 0)
                    handoff.clear();
                if (advancing && frame.isValid()) {
                    if (d->started) d->playedFrame = true;
                    emit sampleReady(i, frame.startTime(), frame.endTime() - frame.startTime());
                }
                if (!measure) return;
                if (!requested && frame.isValid())
                    emit seekFrame(sequence.clips[i].timelineStartMs + frame.startTime()/1000 - sequence.clips[i].startMs);
                if (advancing && d->started && frame.isValid()) {
                    const auto& clip = sequence.clips[i];
                    emit delivered(true, clip.timelineStartMs + frame.startTime()/1000 - clip.startMs, origin + clock.elapsed());
                }
            });
    }
    connect(&d->player, &QMediaPlayer::mediaStatusChanged, &d->callbacks, [d](QMediaPlayer::MediaStatus status) {
        if ((status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia) && !d->ready) {
            d->ready = true;
            d->firstPictureWait.start();
            d->player.pause();
            d->player.setPosition(d->target);
        }
    });
    connect(&d->player, &QMediaPlayer::errorOccurred, &d->callbacks, [this,d](QMediaPlayer::Error, const QString& message) {
        QTimer::singleShot(0, &d->callbacks, [this,message] {
            pause();
            handoff.clear();
            emit failed(message);
        });
    });
    const auto path = resolveCazyAsset(c.path, cazyStorageConfig());
    d->source = PreviewFileStamp::read(QFileInfo(path));
    if (path != c.path)
        d->original = PreviewFileStamp::read(QFileInfo(c.path));
    d->player.setSource(QUrl::fromLocalFile(path));
    return *d;
}

void LiveTimeline::tick()
{
    const auto position = origin + (advancing ? clock.elapsed() : 0);
    if (position >= limit) {
        pause();
        handoff.clear();
        emit positionChanged(limit);
        emit ended();
        return;
    }
    bool ready = true;
    for (int i = 0; i < sequence.clips.size(); ++i) {
        const auto& c = sequence.clips[i];
        if (c.timelineEndMs() <= position || c.timelineStartMs > position + 700) {
            decoders.erase(i);
            continue;
        }
        auto& d = prepare(i, position);
        // LoadedMedia only promises metadata. Starting audio at this point
        // can put a long-GOP video hundreds of milliseconds behind, causing
        // another hard seek just as the first frames arrive.
        if (position >= c.timelineStartMs && (!d.ready || (requested && !advancing && !d.pictureReady())))
            ready = false;
    }
    audioMaster = -1;
    for (const auto& [i, decoder] : decoders) {
        const auto& clip = sequence.clips[i];
        if (clip.track < 0 && clip.timelineStartMs <= position && decoder->ready) {
            audioMaster = i;
            break;
        }
    }
    if (requested && ready && !advancing) {
        advancing = true;
        clock.start();
    }
    bool waitingForPicture = false;
    for (auto& [i, decoder] : decoders) {
        auto& d = *decoder;
        const auto& c = sequence.clips[i];
        const auto local = position - c.timelineStartMs;
        if (d.video) {
            d.video->setVisible(local >= 0);
            const auto t = transformAt(c, qMax<qint64>(0, local));
            if (!handoff.empty() && local >= 0 && t.opacity > 0 && (!d.ready || d.player.hasVideo())
                && !d.video->videoSink()->videoFrame().isValid())
                waitingForPicture = true;
            d.video->setPos(t.x * sceneRect().width(), t.y * sceneRect().height());
            d.video->setRotation(t.rotation);
            d.video->setOpacity(t.opacity);
            d.video->setScale(t.scale);
            bool mirror = false, flip = false;
            for (const auto& fx : c.creativeEffects) {
                if (!fx.enabled) continue;
                if (fx.id == "style.mirror") mirror = !mirror;
                if (fx.id == "style.flip") flip = !flip;
            }
            QTransform reflect;
            reflect.translate(mirror ? sceneRect().width() : 0, flip ? sceneRect().height() : 0);
            reflect.scale(mirror ? -1 : 1, flip ? -1 : 1);
            d.video->setTransform(reflect);
        }
        if (advancing && d.ready && local >= 0 && !d.started) {
            if (qAbs(d.player.position() - (c.startMs + local)) > 40)
                d.player.setPosition(c.startMs + local);
            d.started = true;
            d.correctedAt = position;
            d.player.setPlaybackRate(1.);
            d.player.play();
        } else if (advancing && d.started && position - d.correctedAt > 400) {
            d.correctedAt = position;
            const auto error = c.startMs + local - d.player.position();
            if (i == audioMaster) {
                d.player.setPlaybackRate(1.);
            } else if (qAbs(error) > 180)
                d.player.setPosition(c.startMs + local);
            else
                d.player.setPlaybackRate(error > 65 ? 1.015 : error < -65 ? 0.985 : 1.);
        }
    }
    // Gaps and audio-only spans must remain empty, even while paused.
    if (!waitingForPicture) handoff.clear();
    if (advancing)
        emit positionChanged(position);
    else if (!requested && ready)
        timer.stop();
}

void LiveTimeline::resizeEvent(QResizeEvent* event)
{
    QGraphicsView::resizeEvent(event);
    if (!sceneRect().isEmpty())
        fitInView(sceneRect(), Qt::KeepAspectRatio);
}

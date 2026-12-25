#include "paused_timeline.h"
#include "edit_commands.h"
#include "frame_reader.h"
#include "media_types.h"
#include "storage_paths.h"
#include "studio_fx.h"

#include <QDeadlineTimer>
#include <QImageReader>
#include <QElapsedTimer>
#include <QPainter>
#include <QPainterPath>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace {
using Abort = FrameReader::Abort;
struct Sample {
    QImage image;
    bool displayReady = false;
};

double phaseMs(const EditClip& clip, int fps)
{
    if (!clip.sampleOffsetMs) return 0.;
    const auto toFrame = [fps](qint64 ms) { return qRound64(ms * (fps / 1000.)); };
    return (toFrame(clip.timelineStartMs) - toFrame(clip.timelineStartMs - clip.sampleOffsetMs))
        * 1000. / fps - clip.sampleOffsetMs;
}

QImage still(const QString& path, const QSize& size)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const auto original = reader.size();
    if (original.isValid()) reader.setScaledSize(original.scaled(original.boundedTo(size), Qt::KeepAspectRatio));
    return reader.read();
}

void drawLayer(QPainter& painter, const EditClip& clip, QImage image, const QSize& size, double local,
               CanvasMode mode, bool& refine)
{
    auto transform = transformAt(clip, qRound64(local));
    const auto in = clip.videoInFade.withDefault(clip.fadeInMs);
    const auto out = clip.videoOutFade.withDefault(clip.fadeOutMs);
    if (in.active()) transform.opacity *= qBound(0., (local + in.offsetMs) / in.spanMs, 1.);
    if (out.active()) transform.opacity *= qBound(0., (clip.durationMs() - local + out.offsetMs) / out.spanMs, 1.);
    bool mirror = false, flip = false;
    for (const auto& fx : clip.creativeEffects) {
        if (!fx.enabled) continue;
        if (fx.id == "style.mirror") mirror = !mirror;
        else if (fx.id == "style.flip") flip = !flip;
        else refine = true;
    }
    if (clip.look == ClipLook::Monochrome && !clip.isTitle() && !image.hasAlphaChannel())
        image = image.convertToFormat(QImage::Format_Grayscale8);
    else if (clip.look == ClipLook::Monochrome && !clip.isTitle()) {
        image = image.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < image.height(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                const auto luma = qGray(line[x]);
                line[x] = qRgba(luma, luma, luma, qAlpha(line[x]));
            }
        }
    }
    QRectF from(image.rect());
    from.adjust(clip.cropLeft * image.width(), clip.cropTop * image.height(),
                -clip.cropRight * image.width(), -clip.cropBottom * image.height());
    if (from.isEmpty()) { refine = true; return; }
    if (mode == CanvasMode::Fill && !clip.isTitle()) {
        const auto center = from.center();
        from.setSize(QSizeF(size).scaled(from.size(), Qt::KeepAspectRatio));
        from.moveCenter(center);
    }
    const auto fit = from.size().scaled(size, Qt::KeepAspectRatio);
    QRectF target(QPointF(), fit);
    target.moveCenter(QPointF());
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.translate(size.width() * (.5 + transform.x), size.height() * (.5 + transform.y));
    painter.rotate(transform.rotation);
    painter.scale(mirror ? -transform.scale : transform.scale, flip ? -transform.scale : transform.scale);
    painter.setOpacity(transform.opacity);
    switch (clip.blend) {
    case BlendMode::Normal: break;
    case BlendMode::Add: painter.setCompositionMode(QPainter::CompositionMode_Plus); break;
    case BlendMode::Screen: painter.setCompositionMode(QPainter::CompositionMode_Screen); break;
    case BlendMode::Multiply: painter.setCompositionMode(QPainter::CompositionMode_Multiply); break;
    case BlendMode::Difference: painter.setCompositionMode(QPainter::CompositionMode_Difference); break;
    }
    if (clip.mask != MaskShape::None) {
        QRectF region(0., 0., target.width() * clip.maskWidth, target.height() * clip.maskHeight);
        region.moveCenter(QPointF());
        QPainterPath mask;
        if (clip.mask == MaskShape::Ellipse) mask.addEllipse(region);
        else mask.addRect(region);
        painter.setClipPath(mask, Qt::IntersectClip);
    }
    painter.drawImage(target, image, from);
    painter.restore();
    refine |= clip.motionInterpolation || clip.velocityShutter || clip.motionBlurFrames > 1
        || clip.effect != ClipEffect::None || clip.brightness != 0 || clip.contrast != 1
        || clip.saturation != 1 || clip.look != ClipLook::Normal || clip.mask != MaskShape::None
        || clip.blend != BlendMode::Normal || !clip.transitionStyle.isEmpty()
        || clip.isTitle() || !clip.velocity.isEmpty() || clip.speed != 1
        // A full-frame draft is downsampled before composition. Cropping
        // after that downsample can throw away detail visible in the export.
        || clip.cropLeft > 0 || clip.cropRight > 0 || clip.cropTop > 0 || clip.cropBottom > 0
        || mode != CanvasMode::Fit || clip.sampleOffsetMs != 0;
}
}

struct PausedTimeline::Request {
    EditProject timeline;
    qint64 position = 0;
    qint64 frame = 0;
    int fps = 0;
    QSize size;
    bool maximum = false;
    PreviewSources sources;
    std::atomic_bool cancelled{false};
    CazyStorageConfig storage;
    SeekCache::Ready indexed;
};

// Confined to one worker at a time. Retain source pixels separately from
// the composed picture so a Scale drag never has to decode the video again.
struct PausedTimeline::RawFrames {
    struct Entry {
        PreviewFileStamp stamp;
        qint64 edge;
        QSize bounds;
        Sample sample;
    };
    FrameReader reader;
    // Keep the temporary folder until the stream is closed. Opening an
    // indexed frame must not evict the decoder used for original frame steps.
    std::shared_ptr<QTemporaryDir> activeFolder;
    FrameReader accelerator;
    QList<Entry> saved;
    qsizetype bytes = 0;
    Sample load(const QString& source, qint64 edge, const QSize& bounds, const Abort& abort,
                const SeekCache::Ready& indexed, Result& result)
    {
        const auto file = PreviewFileStamp::read(QFileInfo(source));
        if (file.bytes <= 0 || abort()) return {};
        const bool photo = isStillImage(source);
        if (photo) edge = 0;
        for (int i = 0; i < saved.size(); ++i) {
            const auto& item = saved.at(i);
            if (item.stamp == file && item.edge == edge && item.bounds == bounds) {
                saved.move(i, 0);
                return saved.first().sample;
            }
        }
        Sample sample;
        if (photo)
            sample = {still(source, bounds), true};
        else {
            const auto fast = indexed.constFind(file.path);
            if (fast != indexed.cend() && !reader.canStepTo(file.path, edge)
                && fast->source == file && fast->preview.intact()) {
                // Interrupting a demuxer mid-packet closes it. At high pointer
                // rates a loop of reopen / abort can starve the viewer. Let a
                // short indexed read finish, then discard superseded pixels.
                QDeadlineTimer grace(40, Qt::PreciseTimer);
                const auto draft = accelerator.before(fast->preview.path, edge, bounds,
                    [&] { return abort() && grace.hasExpired(); });
                activeFolder = fast->folder;
                if (abort()) return {};
                if (!draft.image.isNull() && fast->preview.unchanged() && file.unchanged()) {
                    result.proxy = true;
                    return {draft.image, false};
                }
            }
            QElapsedTimer cost;
            cost.start();
            const auto frame = reader.before(source, edge, bounds, abort);
            sample = {frame.image, frame.sdr};
            if (frame.sdr && cost.elapsed() >= 35) result.slow.append(file);
        }
        if (sample.image.isNull() || !file.unchanged()) return {};
        bytes += sample.image.sizeInBytes();
        saved.prepend({file, edge, bounds, sample});
        while (saved.size() > 32 || bytes > 96 * 1024 * 1024)
            bytes -= saved.takeLast().sample.image.sizeInBytes();
        return sample;
    }

    Result draw(const std::shared_ptr<Request>& request)
    {
        const auto& item = *request;
        Result result;
        const Abort abort = [&item] { return item.cancelled.load(std::memory_order_relaxed); };
        const auto& edit = item.timeline;
        const auto index = [fps = item.fps](qint64 t) { return qRound64(t * (fps / 1000.)); };
        QList<const EditClip*> layers;
        for (const auto& clip : edit.clips) {
            const auto start = index(clip.timelineStartMs);
            if (clip.track >= 0 && start <= item.frame && item.frame < qMax(start+1, index(clip.timelineEndMs())))
                layers.append(&clip);
        }
        std::stable_sort(layers.begin(), layers.end(), [](auto* a, auto* b) { return a->track < b->track; });
        // An empty timeline span or audio track is black, not the prior
        // decoder's hold frame. The full renderer still handles global FX.
        bool refine = activeStudioFx(edit.studioFx) || activeStudioMotion(edit.studioMotion)
            || (item.maximum && !layers.isEmpty());
        QImage image(item.size, QImage::Format_RGB32);
        if (image.isNull()) return {};
        image.fill(Qt::black);
        QPainter painter(&image);
        for (const auto* layer : layers) {
            if (abort()) return {};
            const auto& clip = *layer;
            const auto local = (item.frame - index(clip.timelineStartMs)) * 1000. / item.fps + phaseMs(clip, item.fps);
            QImage part;
            if (clip.isTitle()) {
                part = titleRasterPreview(clip, item.size.width(), item.size.height(), local);
            } else {
                // The export fps filter rounds PTS. Use the source clock up
                // to (but excluding) the next half-frame, including ramps.
                const auto bound = qMin(double(clip.endMs), clip.sourceForLocalTime(local + 500. / item.fps));
                const auto path = resolveCazyAsset(clip.path, item.storage);
                const auto frame = load(path, qMax(1LL, qRound64(bound * 1000.)), item.size, abort, item.indexed, result);
                part = frame.image;
                refine |= !frame.displayReady;
            }
            if (part.isNull() || abort()) return {};
            drawLayer(painter, clip, part, item.size, local, edit.canvas.mode, refine);
        }
        painter.end();
        result.image = std::move(image);
        result.refine = refine;
        return result;
    }
};

PausedTimeline::PausedTimeline(QObject* parent) : QObject(parent)
{
    finalDelay.setSingleShot(true);
    originalDelay.setSingleShot(true);
    connect(&originalDelay, &QTimer::timeout, this, &PausedTimeline::dispatch);
    closeReaders.setSingleShot(true);
    connect(&closeReaders, &QTimer::timeout, this, [this] {
        if (!decoding) raw.reset();
    });
    connect(&finalDelay, &QTimer::timeout, this, &PausedTimeline::startFinal);
    connect(&worker, &QFutureWatcher<Result>::finished, this, [this] {
        auto done = std::exchange(decoding, {});
        const auto result = worker.future().takeResult();
        if (done && done == wanted) {
            if (!done->sources.unchanged()) {
                failed(tr("Media changed during the seek. Try again."));
            } else {
                for (const auto& file : result.slow) seeks.consider(file);
                if (result.image.isNull()) {
                    scheduleFinal(0);
                } else if (result.proxy) {
                    // Never put the draft in the settled picture cache. A
                    // parked playhead always goes back to the actual source.
                    ++accelerated;
                    done->indexed.clear();
                    originalDelay.start(65);
                    emit picture(result.image, done->position, true);
                } else if (result.refine) {
                    scheduleFinal(75);
                    emit picture(result.image, done->position, true);
                } else complete(result.image);
            }
        }
        if (!decoding && wanted && wanted != done) dispatch();
        if (!decoding) closeReaders.start(12000);
    });
    connect(&renderer, &VideoExport::finished, this, [this](bool ok, const QString& message) {
        const auto done = std::exchange(rendering, {});
        if (done && done == wanted) {
            if (!ok || renderer.pausedFrame().isNull()) failed(message);
            else if (!done->sources.unchanged()) failed(tr("Media changed during the seek. Try again."));
            else complete(renderer.pausedFrame());
        }
        if (finalRequested && !finalDelay.isActive())
            QTimer::singleShot(0, this, &PausedTimeline::startFinal);
    });
}

PausedTimeline::~PausedTimeline()
{
    cancel();
}

void PausedTimeline::cancel()
{
    originalDelay.stop();
    finalDelay.stop();
    finalRequested = false;
    if (wanted) wanted->cancelled = true;
    wanted.reset();
    if (renderer.isRunning()) renderer.cancel();
}

void PausedTimeline::clear()
{
    cancel();
    seeks.clear();
    recent.clear();
    cachedClips.clear();
    cachedFx = {};
    cachedMotion = {};
    raw.reset();
}

void PausedTimeline::setSeekCacheEnabled(bool enabled)
{
    if (seeks.isEnabled() == enabled) return;
    if (!enabled) clear();
    seeks.setEnabled(enabled);
}

void PausedTimeline::request(const EditProject& timeline, qint64 position, const PreviewSettings& options)
{
    cancel();
    const auto fps = options.maxFps > 0 ? qMin(timeline.canvas.fps, options.maxFps) : timeline.canvas.fps;
    if (position < 0 || fps <= 0 || timeline.clips.isEmpty()) return;
    const auto index = [fps](qint64 ms) { return qRound64(ms * (fps / 1000.)); };
    qint64 end = 0;
    for (const auto& clip : timeline.clips)
        end = qMax(end, qMax(index(clip.timelineEndMs()), index(clip.timelineStartMs) + 1));
    const auto frame = qMin(end - 1, index(position));
    if (cachedCanvas != timeline.canvas || cachedSettings != options || cachedClips != timeline.clips
        || cachedFx != timeline.studioFx || cachedMotion != timeline.studioMotion) {
        recent.clear();
        cachedCanvas = timeline.canvas;
        cachedSettings = options;
        cachedClips = timeline.clips;
        cachedFx = timeline.studioFx;
        cachedMotion = timeline.studioMotion;
    }
    if (const auto* entry = recent.object(frame); entry && entry->sources.unchanged()) {
        ++hits;
        const auto image = entry->image;
        emit picture(image, position, false);
        return;
    }
    wanted = std::make_shared<Request>();
    wanted->timeline = timeline;
    wanted->position = position;
    wanted->frame = frame;
    wanted->fps = fps;
    wanted->size = previewDimensions(timeline.canvas, options.longEdge);
    wanted->maximum = options.maximum;
    wanted->indexed = seeks.snapshot();
    wanted->storage = cazyStorageConfig();
    wanted->sources = PreviewSources::capture(timeline.clips, timeline.studioFx, position, position + 1, fps);
    dispatch();
}

void PausedTimeline::dispatch()
{
    if (!wanted || decoding) return;
    closeReaders.stop();
    if (!raw) raw = std::make_shared<RawFrames>();
    decoding = wanted;
    worker.setFuture(QtConcurrent::run([state = raw, request = decoding] { return state->draw(request); }));
}

void PausedTimeline::scheduleFinal(int delay)
{
    finalRequested = true;
    finalDelay.start(delay);
}

void PausedTimeline::startFinal()
{
    if (!wanted || !finalRequested || renderer.isRunning()) return;
    rendering = wanted;
    finalRequested = false;
    ExportSettings settings;
    settings.canvas = wanted->timeline.canvas;
    settings.studioFx = wanted->timeline.studioFx;
    settings.studioMotion = wanted->timeline.studioMotion;
    settings.rangeStartMs = wanted->position;
    settings.width = wanted->size.width();
    settings.height = wanted->size.height();
    settings.fps = wanted->fps;
    settings.preview = !wanted->maximum;
    renderer.startPausedFrame(wanted->timeline.clips, settings);
}

void PausedTimeline::complete(const QImage& image)
{
    const auto done = std::exchange(wanted, {});
    const QImage result = image;
    recent.insert(done->frame, new Cached{result, done->sources}, result.sizeInBytes());
    emit picture(result, done->position, false);
}

void PausedTimeline::failed(const QString& error)
{
    wanted.reset();
    emit unavailable(error.isEmpty() ? tr("Could not decode this timeline frame.") : error);
}

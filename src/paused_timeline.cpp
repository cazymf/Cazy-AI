#include "paused_timeline.h"
#include "edit_commands.h"
#include "frame_reader.h"
#include "static_zoom.h"
#include "paused_spatial.h"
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
#include <utility>

namespace {
using Abort = FrameReader::Abort;
struct Sample {
    QImage image;
    bool displayReady = false;
    bool spatialSource = false;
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

// A contiguous cut can be rejoined for sampling by the full compositor.
// The fragment clock, especially in projects predating sampleOffsetMs,
// need not match that reconstructed clock. Defer both sides of such cuts.
bool canShareClock(const QList<EditClip>& clips, const EditClip& clip)
{
    const auto i = &clip - clips.constData();
    const auto adjacent = [](const EditClip& a, const EditClip& b) {
        return a.path == b.path && a.track == b.track && a.endMs == b.startMs
            && a.timelineEndMs() == b.timelineStartMs && a.effect == b.effect && a.look == b.look
            && a.brightness == b.brightness && a.saturation == b.saturation && a.contrast == b.contrast
            && a.keyframes.isEmpty() == b.keyframes.isEmpty();
    };
    return (i > 0 && adjacent(clips.at(i - 1), clip))
        || (i + 1 < clips.size() && adjacent(clip, clips.at(i + 1)));
}

bool needsFinal(const EditClip& clip, CanvasMode mode)
{
    return clip.motionInterpolation || clip.velocityShutter || clip.motionBlurFrames > 1
        || clip.effect != ClipEffect::None || clip.brightness != 0 || clip.contrast != 1
        || clip.saturation != 1 || clip.look != ClipLook::Normal || clip.mask != MaskShape::None
        || clip.blend != BlendMode::Normal || !clip.transitionStyle.isEmpty()
        || clip.isTitle() || !clip.velocity.isEmpty() || clip.speed != 1
        // A full-frame draft is downsampled before composition. Cropping
        // after that downsample can throw away detail visible in the export.
        || clip.cropLeft > 0 || clip.cropRight > 0 || clip.cropTop > 0 || clip.cropBottom > 0
        || mode != CanvasMode::Fit || clip.sampleOffsetMs != 0
        || std::any_of(clip.creativeEffects.cbegin(), clip.creativeEffects.cend(), [](const auto& fx) {
            return fx.enabled && fx.id != "style.mirror" && fx.id != "style.flip";
        });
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
}
}

struct PausedTimeline::Request {
    EditProject timeline;
    quint64 edit = 0;
    qint64 position = 0;
    qint64 frame = 0;
    int fps = 0;
    QSize size;
    bool maximum = false;
    bool rapid = false;
    bool collectingHistory = false;
    bool indexShown = false;
    qsizetype spatialClip = -1;
    PreviewSources sources;
    std::atomic_bool cancelled{false};
    CazyStorageConfig storage;
    SeekCache::Ready indexed;
    PausedFrames originals;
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
    // A decoded picture can be hot while the DLLs and their first graph
    // are cold. Never block first paint on that one-time setup cost.
    bool spatialWarm = false;
    // Keep the temporary folder until the stream is closed. Opening an
    // indexed frame must not evict the decoder used for original frame steps.
    std::shared_ptr<QTemporaryDir> activeFolder;
    FrameReader accelerator;
    QList<Entry> saved;
    qsizetype bytes = 0;
    // Keep just the last bounded set for inspector edits at a parked
    // playhead. It leaves memory with the reader on idle or a cache clear.
    PausedFrames parked;
    std::shared_ptr<const PausedSourceFrame> original(const QString& path, qint64 edge) const
    {
        for (const auto& sample : parked)
            if (sample->edgeUs == edge && sample->source.path == path && sample->source.intact()) return sample;
        return reader.original(path, edge);
    }
    void remember(PausedFrames batch)
    {
        // The same source sample can have several display sizes. Retain
        // eligibility, not a copy of its planes, if the viewer outlives
        // the decoder's current picture and both parked originals.
        if (batch.size() == 1 && batch.first()->spatialColor()) {
            const auto& latest = *batch.first();
            for (auto& entry : saved)
                if (entry.edge == latest.edgeUs && entry.stamp == latest.source)
                    entry.sample.spatialSource = true;
        }
        // Returning to the preceding playhead can hit a cached display
        // image with no corresponding decoder sample. Keep that original
        // too when it fits the same 24 MiB budget as a shutter batch.
        if (batch.size() == 1 && batch.first()->squareLimited709) {
            const auto& latest = *batch.first();
            for (const auto& previous : std::as_const(parked)) {
                if (latest.source == previous->source && latest.edgeUs != previous->edgeUs
                    && latest.planes.size() + previous->planes.size() <= PausedSourceFrame::maxBytes) {
                    batch.append(previous);
                    break;
                }
            }
        }
        parked = std::move(batch);
    }
    static bool appendOriginal(PausedFrames& batch, std::shared_ptr<const PausedSourceFrame> sample)
    {
        if (!sample || batch.size() >= PausedSourceFrame::maxSamples
            || sample->planes.size() * (batch.size() + 1) > PausedSourceFrame::maxBytes
            || (!batch.isEmpty() && !batch.first()->compatible(*sample))) return false;
        batch.append(std::move(sample));
        return true;
    }
    Sample load(const QString& source, qint64 edge, const QSize& bounds, const Abort& abort,
                const Request& request, const QList<qint64>& history, Result& result)
    {
        const auto file = PreviewFileStamp::read(QFileInfo(source));
        if (file.bytes <= 0 || abort()) return {};
        const bool photo = isStillImage(source);
        if (photo) edge = 0;
        for (int i = 0; i < saved.size(); ++i) {
            const auto& item = saved.at(i);
            if (item.stamp == file && item.edge == edge && item.bounds == bounds) {
                saved.move(i, 0);
                for (const auto before : history) {
                    if (abort()) return {};
                    auto sample = original(source, before);
                    if (!sample && request.collectingHistory) sample = reader.readOriginal(source, before, abort);
                    if (!appendOriginal(result.originals, std::move(sample))) break;
                }
                return saved.first().sample;
            }
        }
        Sample sample;
        if (photo)
            sample = {still(source, bounds), true};
        else {
            const auto fast = request.indexed.constFind(file.path);
            if (fast != request.indexed.cend() && !reader.canStepTo(file.path, edge)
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
            // A four-sample shutter fits in 24 MiB through 1440p. Step
            // forward inside the same GOP. Never rewind a hot decoder
            // just to speculate on a later FX render during a frame jog.
            if (!history.isEmpty() && !reader.canStepTo(file.path, edge)) {
                for (const auto before : history) {
                    if (abort()) return {};
                    if (!appendOriginal(result.originals, reader.readOriginal(source, before, abort, edge))) break;
                }
            }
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
        if (item.spatialClip >= 0) {
            const auto& clip = edit.clips.at(item.spatialClip);
            const auto localFrame = item.frame - EditFrameGrid{item.fps}.index(clip.timelineStartMs);
            result.image = renderPausedSpatial(clip, *item.originals.first(), item.size, item.fps, abort, localFrame);
            spatialWarm = !result.image.isNull();
            result.refine = false;
            return result;
        }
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
        const bool studio = activeStudioFx(edit.studioFx) || activeStudioMotion(edit.studioMotion);
        bool refine = studio || (item.maximum && !layers.isEmpty())
            || std::any_of(layers.cbegin(), layers.cend(), [&](const EditClip* clip) {
                return needsFinal(*clip, edit.canvas.mode);
            });
        QImage image(item.size, QImage::Format_RGB32);
        if (image.isNull()) return {};
        image.fill(Qt::black);
        QPainter painter(&image);
        const bool capture = !studio
            && std::none_of(layers.cbegin(), layers.cend(), [](const EditClip* clip) {
                return !clip->transitionStyle.isEmpty();
            });
        bool trySpatial = !item.maximum && !studio && layers.size() == 1;
        for (const auto* layer : layers) {
            if (abort()) return {};
            const auto& clip = *layer;
            const auto local = (item.frame - index(clip.timelineStartMs)) * 1000. / item.fps + phaseMs(clip, item.fps);
            QImage part;
            std::shared_ptr<const PausedSourceFrame> pixels;
            bool missingHistory = false;
            const auto previousCount = result.originals.size();
            if (clip.isTitle()) {
                part = titleRasterPreview(clip, item.size.width(), item.size.height(), local, item.fps);
            } else {
                // The export fps filter rounds PTS. Use the source clock up
                // to (but excluding) the next half-frame, including ramps.
                const auto bound = qMin(double(clip.endMs), clip.sourceForLocalTime(local + 500. / item.fps));
                // Match the absolute, separator-normalized path used by
                // both PreviewFileStamp and the final render plan.
                const auto path = QFileInfo(resolveCazyAsset(clip.path, item.storage)).absoluteFilePath();
                const auto boundary = qMax(1LL, qRound64(bound * 1000.));
                const auto zoomed = staticZoomSize(clip, item.size, edit.canvas.mode);
                const bool reusable = (refine || zoomed.isValid()) && capture && !result.proxy
                    && clip.speed == 1. && clip.velocity.isEmpty()
                    && !clip.sampleOffsetMs && !clip.motionInterpolation && !clip.velocityShutter
                    && previousCount + clip.motionBlurFrames <= PausedSourceFrame::maxSamples;
                trySpatial = trySpatial && reusable && pausedSpatialCandidate(clip, edit.canvas.mode)
                    && !canShareClock(edit.clips, clip);
                if (trySpatial && spatialWarm && clip.keyframes.isEmpty()) {
                    // At a parked playhead the source may already be here.
                    // Avoid a second resize and flashing an ungraded draft
                    // during an inspector drag. Keep direct 1:1 crops cheap.
                    pixels = original(path, boundary);
                    if (pixels && !pixels->source.intact()) pixels.reset();
                    if (pixels && pixels->squareLimited709) {
                        const auto target = sourceZoomTarget(clip, pixels->size, item.size, edit.canvas.mode);
                        if (hasGrade(clip) || !staticZoomCrop(clip, pixels->size, target, item.size).isValid()) {
                            trySpatial = false;
                            auto exact = renderPausedSpatial(clip, *pixels, item.size, item.fps, abort);
                            if (abort()) return {};
                            if (!exact.isNull()) {
                                remember({pixels});
                                result.image = std::move(exact);
                                result.refine = false;
                                result.usedSpatial = true;
                                return result;
                            }
                        }
                    }
                }
                QList<qint64> history;
                if (reusable && clip.motionBlurFrames > 1) {
                    const auto at = item.frame - index(clip.timelineStartMs);
                    for (auto previous = qMax(0LL, at - clip.motionBlurFrames + 1); previous < at; ++previous) {
                        const auto time = (previous + .5) * 1000. / item.fps;
                        history << qRound64(1000. * qMin(double(clip.endMs), clip.sourceForLocalTime(time)));
                    }
                }
                // Preserve detail in the live draft too. Bound temporary
                // display images on very large canvases while the exact
                // graph handles the final source geometry.
                const bool capped = qint64(zoomed.width()) * zoomed.height() > 4096LL * 2160;
                const auto bounds = zoomed.isValid() && !capped ? zoomed : item.size;
                const auto frame = load(path, boundary, bounds, abort, item, history, result);
                // The native reader never upscales. When a source is no
                // larger than the viewer, preserve instant zoom and cache
                // hits without scheduling an unnecessary filter pass.
                const bool detail = zoomed.isValid() && (capped
                    || frame.image.width() > item.size.width() || frame.image.height() > item.size.height());
                if ((refine || detail) && frame.displayReady && reusable) {
                    missingHistory = result.originals.size() != previousCount + history.size();
                    if (missingHistory) result.originals.resize(previousCount);
                    if (!pixels) pixels = original(path, boundary);
                    if (!pixels && trySpatial && frame.spatialSource) {
                        // Show the cached draft immediately. Reacquire the
                        // exact source once via the cancellable history pass.
                        if (item.collectingHistory) pixels = reader.readOriginal(path, boundary, abort);
                        else result.needsHistory = true;
                    }
                    // At a literal one-to-one crop the native picture is
                    // already final for a lone, opaque SDR video layer.
                    if (!refine && layers.size() == 1 && pixels && pixels->squareLimited709
                        && frame.image.size() == pixels->size && opaqueZoom(clip)) {
                        const auto crop = staticZoomCrop(clip, pixels->size,
                            sourceZoomTarget(clip, pixels->size, item.size, edit.canvas.mode), item.size);
                        if (crop.isValid()) {
                            painter.drawImage(QPoint(), frame.image, crop);
                            continue;
                        }
                    }
                }
                refine |= !frame.displayReady || detail;
                part = frame.image;
            }
            if (part.isNull() || abort()) return {};
            drawLayer(painter, clip, part, item.size, local, edit.canvas.mode, refine);
            if (abort() || !appendOriginal(result.originals, std::move(pixels))) {
                result.originals.resize(previousCount);
            } else if (missingHistory && !item.collectingHistory
                       && result.originals.last()->planes.size() * (previousCount + clip.motionBlurFrames)
                           <= PausedSourceFrame::maxBytes) {
                result.needsHistory = true;
            }
        }
        painter.end();
        if (!refine || result.proxy) result.originals.clear();
        if (!result.proxy) remember(result.originals);
        if (trySpatial && result.originals.size() == 1 && result.originals.first()->spatialColor())
            result.spatialClip = layers.first() - edit.clips.constData();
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
                    // Includes any unavailable or failed local filter path.
                    // Keep the verified original for the ordinary renderer.
                    scheduleFinal(0);
                } else if (result.usedSpatial || done->spatialClip >= 0) {
                    ++spatial;
                    complete(result.image);
                } else if (result.proxy) {
                    // Never put the draft in the settled picture cache. A
                    // parked playhead always goes back to the actual source.
                    ++accelerated;
                    done->indexed.clear();
                    done->indexShown = true;
                    // Coalesce only when another indexed seek is already
                    // in flight. A single click need not pay a drag delay.
                    const bool dragging = lastIndexedDraft.isValid() && lastIndexedDraft.elapsed() < 120;
                    lastIndexedDraft.start();
                    originalDelay.start(dragging ? 65 : 12);
                    emit picture(result.image, done->position, true);
                } else if (result.needsHistory) {
                    // A shutter crossing a keyframe or added at a parked
                    // position gets one cancellable history pass. Its
                    // current picture is already safe to display.
                    done->collectingHistory = true;
                    done->indexed.clear();
                    emit picture(result.image, done->position, true);
                    if (done == wanted) dispatch();
                } else if (result.spatialClip >= 0) {
                    done->originals = result.originals;
                    done->spatialClip = result.spatialClip;
                    // The indexed picture already shows the requested
                    // point. Avoid a second ungraded draft before colour.
                    if (!done->indexShown && !done->collectingHistory) emit picture(result.image, done->position, true);
                    if (done == wanted) dispatch();
                } else if (result.refine) {
                    done->originals = result.originals;
                    // Give a queued drag sample one event turn to
                    // supersede this draft before starting an FX worker.
                    scheduleFinal(!done->originals.isEmpty() && !done->rapid ? 8 : 75);
                    if (!done->collectingHistory) emit picture(result.image, done->position, true);
                } else complete(result.image);
            }
        }
        if (!decoding && wanted && wanted != done) dispatch();
        if (!decoding) closeReaders.start(12000);
    });
    connect(&renderer, &VideoExport::finished, this, [this](bool ok, const QString& message) {
        const auto done = std::exchange(rendering, {});
        if (done && done == wanted) {
            if (!done->sources.unchanged()) failed(tr("Media changed during the seek. Try again."));
            else if ((!ok || renderer.pausedFrame().isNull()) && renderer.usedPausedOriginal()) {
                // An unsupported stdin path gets exactly one file retry.
                done->originals.clear();
                scheduleFinal(0);
            } else if (!ok || renderer.pausedFrame().isNull()) failed(message);
            else {
                if (renderer.usedPausedOriginal()) ++reused;
                complete(renderer.pausedFrame());
            }
        }
        if (finalRequested && !finalDelay.isActive())
            QTimer::singleShot(0, this, &PausedTimeline::startFinal);
    });
}

PausedTimeline::~PausedTimeline()
{
    cancel();
}

bool PausedTimeline::refining() const
{
    return originalDelay.isActive() || finalDelay.isActive() || finalRequested || (wanted && wanted->spatialClip >= 0);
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
    lastRequest.invalidate();
    lastIndexedDraft.invalidate();
    seeks.clear();
    recent.clear();
    currentEdit = {};
    previousEdit = {};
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
    const bool rapid = lastRequest.isValid() && lastRequest.elapsed() < 100;
    lastRequest.start();
    const auto fps = options.maxFps > 0 ? qMin(timeline.canvas.fps, options.maxFps) : timeline.canvas.fps;
    if (position < 0 || fps <= 0 || timeline.clips.isEmpty()) return;
    const auto index = [fps](qint64 ms) { return qRound64(ms * (fps / 1000.)); };
    qint64 end = 0;
    for (const auto& clip : timeline.clips)
        end = qMax(end, qMax(index(clip.timelineEndMs()), index(clip.timelineStartMs) + 1));
    const auto frame = qMin(end - 1, index(position));
    const auto size = previewDimensions(timeline.canvas, options.longEdge);
    if (!currentEdit.matches(timeline)) {
        if (previousEdit.matches(timeline)) {
            std::swap(currentEdit, previousEdit);
        } else if (currentEdit.id && currentEdit.canvas == timeline.canvas
                   && currentEdit.fx == timeline.studioFx && currentEdit.motion == timeline.studioMotion
                   // Comparing coalesced split spans can copy both lists.
                   // Avoid trading a worker task for a long UI pause.
                   && qMax(currentEdit.clips.size(), timeline.clips.size()) <= 1024
                   && recent.contains({currentEdit.id, frame, size, fps, options.maximum})
                   && VideoExport::samePreviewPictures(currentEdit.clips, timeline.clips)) {
            // The playhead is on a settled picture. Faders and audio-only
            // edits need a new mix, not a fresh still. Check joined split
            // clocks before stripping audio and validate source stamps below.
            currentEdit.clips = timeline.clips;
        } else {
            if (previousEdit.id) {
                for (const auto& key : recent.keys())
                    if (key.edit == previousEdit.id) recent.remove(key);
            }
            previousEdit = std::move(currentEdit);
            currentEdit = {++nextEdit, timeline.canvas, timeline.clips, timeline.studioFx, timeline.studioMotion};
        }
    }
    // Display choices that yield the same picture may share it, but the
    // same frame number at another FPS can refer to another source sample.
    const FrameKey key{currentEdit.id, frame, size, fps, options.maximum};
    if (const auto* entry = recent.object(key); entry && entry->sources.unchanged()) {
        ++hits;
        const auto image = entry->image;
        emit picture(image, position, false);
        return;
    }
    wanted = std::make_shared<Request>();
    wanted->timeline = timeline;
    wanted->edit = currentEdit.id;
    wanted->position = position;
    wanted->frame = frame;
    wanted->fps = fps;
    wanted->size = size;
    wanted->maximum = options.maximum;
    wanted->rapid = rapid;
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
    renderer.startPausedFrame(wanted->timeline.clips, settings, wanted->originals);
}

void PausedTimeline::complete(const QImage& image)
{
    lastIndexedDraft.invalidate();
    const auto done = std::exchange(wanted, {});
    const QImage result = image;
    const FrameKey key{done->edit, done->frame, done->size, done->fps, done->maximum};
    recent.insert(key, new Cached{result, done->sources}, result.sizeInBytes());
    emit picture(result, done->position, false);
}

void PausedTimeline::failed(const QString& error)
{
    lastIndexedDraft.invalidate();
    wanted.reset();
    emit unavailable(error.isEmpty() ? tr("Could not decode this timeline frame.") : error);
}

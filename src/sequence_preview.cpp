#include "sequence_preview.h"
#include "storage_paths.h"
#include "studio_fx.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace {
constexpr qint64 firstPlaybackMs = 1600;
constexpr qint64 minimumPrefetchMs = 4000;
constexpr qint64 maximumPrefetchMs = 12'000;
constexpr qint64 scrubPlaybackMs = 250;
constexpr qsizetype recentLimit = 12;
constexpr qint64 recentByteLimit = 256LL * 1024 * 1024;

int renderedFps(const ProjectCanvas& canvas, const PreviewSettings& settings)
{
    return settings.maxFps > 0 ? qMin(canvas.fps, settings.maxFps) : canvas.fps;
}
}

PreviewFileStamp PreviewFileStamp::read(const QFileInfo& file)
{
    return {file.absoluteFilePath(), file.isFile() && file.isReadable() ? file.size() : -1,
        file.lastModified(), file.birthTime()};
}

bool PreviewFileStamp::unchanged() const
{
    return *this == read(QFileInfo(path));
}

qint64 pausedVideoSample(qint64 position, int fps, qint64 clipStart)
{
    if (fps <= 0) return qMax<qint64>(0, position - clipStart);
    // The FFmpeg fps filter assigns the latest source sample before the
    // output frame's half-open upper edge. Qt seeks to a frame whose end
    // is inclusive. Seek inside that bucket, not at a rounded boundary.
    const auto frame = qRound64(position * (fps / 1000.)) - qRound64(clipStart * (fps / 1000.));
    return (qMax<qint64>(0, frame) * 1000 + 500) / fps;
}

PreviewSources PreviewSources::capture(const QList<EditClip>& clips, const QJsonArray& studioFx,
                                       qint64 start, qint64 end, int fps, const ProxyOrigins& proxyOrigins)
{
    PreviewSources result;
    QSet<QString> seen;
    const auto remember = [&](const QString& path) {
        if (path.isEmpty() || seen.contains(path)) return;
        seen.insert(path);
        result.files.append(PreviewFileStamp::read(QFileInfo(path)));
    };
    const auto storage = cazyStorageConfig();
    // Include rounded boundary frames and collapse repeated cuts to one
    // metadata check per file. A managed offline copy may be the only input.
    const auto margin = (1000 + qMax(1, fps) - 1) / qMax(1, fps);
    for (const auto& clip : clips) {
        if (clip.path.isEmpty() || seen.contains(clip.path) || clip.timelineStartMs - margin >= end
            || clip.timelineEndMs() <= start - margin) continue;
        remember(clip.path);
        remember(resolveCazyAsset(clip.path, storage));
        // A proxy can remain byte-for-byte intact while the original is
        // replaced during a long effects render. Keep its original stamp.
        const auto origin = proxyOrigins.constFind(clip.path);
        if (origin != proxyOrigins.cend() && !seen.contains(origin->path)) {
            seen.insert(origin->path);
            result.files.append(*origin);
        }
    }
    for (const auto& effect : studioFx) {
        const auto entry = effect.toObject();
        if (entry.value("name") == "3D LUT Import (.cube)" && entry.value("enabled").toBool(true)
            && entry.value("amount").toDouble(50) > 0)
            remember(entry.value("lut").toString());
    }
    return result;
}

bool PreviewSources::unchanged() const
{
    // A missing original can remain missing when a verified copy is online.
    return std::all_of(files.cbegin(), files.cend(), [](const auto& file) { return file.unchanged(); });
}

ProjectCanvas matchCanvasToSource(ProjectCanvas canvas, const QSize& dimensions, double fps)
{
    if (dimensions.isEmpty())
        return canvas;
    constexpr std::array formats{QSize(1280, 720), QSize(1920, 1080), QSize(2560, 1440), QSize(3840, 2160),
        QSize(1080, 1920), QSize(1440, 2560), QSize(2160, 3840)};
    const bool portrait = dimensions.height() > dimensions.width();
    const auto area = double(dimensions.width()) * dimensions.height();
    double nearest = std::numeric_limits<double>::infinity();
    // The supported formats all use the same ratio within either orientation.
    for (const auto& format : formats) {
        if ((format.height() > format.width()) != portrait)
            continue;
        const auto distance = std::abs(std::log(double(format.width()) * format.height() / area));
        if (distance < nearest) {
            nearest = distance;
            canvas.width = format.width();
            canvas.height = format.height();
        }
    }
    if (!std::isfinite(fps) || fps <= 0)
        fps = 60;
    canvas.fps = 24;
    for (const int rate : {30, 60, 120, 240})
        if (std::abs(rate - fps) < std::abs(canvas.fps - fps))
            canvas.fps = rate;
    return canvas;
}

int automaticPreviewLongEdge(const ProjectCanvas& canvas, const QSize& monitorPixels)
{
    const QSize native(canvas.width, canvas.height);
    if (native.isEmpty() || monitorPixels.isEmpty())
        return 854;
    const auto inside = native.scaled(QSize(qMax(160, monitorPixels.width()), qMax(90, monitorPixels.height())),
        Qt::KeepAspectRatio);
    return qMin(qMax(native.width(), native.height()), qMax(inside.width(), inside.height()));
}

QSize previewDimensions(const ProjectCanvas& canvas, int limit)
{
    const int edge = qMax(canvas.width, canvas.height);
    if (limit <= 0 || limit >= edge) return {canvas.width, canvas.height};
    const double half = limit / (2.0 * edge);
    return {qMax(16, 2 * qRound(canvas.width * half)), qMax(16, 2 * qRound(canvas.height * half))};
}

SequencePreview::SequencePreview(const QString& directory, QObject* parent)
    : QObject(parent), cacheDirectory(QDir(directory).filePath("cazy-preview-XXXXXX"))
{
    idleDelay.setSingleShot(true);
    connect(&idleDelay, &QTimer::timeout, this, [this] {
        if (!warmOnPause || !idle || job || waiting || playback || idle->revision != latestRevision
            || recentIndex(*idle) >= 0) return;
        const Range range{idle->position, qMin(firstPlaybackMs, idle->duration - idle->position), true, idle->revision};
        start(*idle, range, true);
    });
    prefetchDelay.setSingleShot(true);
    prefetchDelay.setInterval(140);
    connect(&prefetchDelay, &QTimer::timeout, this, &SequencePreview::startPrefetch);
    connect(&renderer, &VideoExport::finished, this, &SequencePreview::renderFinished);
    connect(&renderer, &VideoExport::progressChanged, this, [this](int percent) {
        if (job && !job->cancelled && job->announced && waiting && job->range.contains(*waiting))
            emit renderProgress(percent);
    });
}

bool SequencePreview::Request::sameInputs(const Request& other) const
{
    // Qt's containers share their backing data on ordinary seeks. Compare
    // complete edits (including key offsets and presets) without serializing.
    return revision == other.revision && duration == other.duration && volume == other.volume
        && canvas == other.canvas && previewSettings == other.previewSettings
        && studioFx == other.studioFx && studioMotion == other.studioMotion
        && trackVolumes == other.trackVolumes && trackAudioEffects == other.trackAudioEffects
        && proxyOrigins == other.proxyOrigins && clips == other.clips;
}

bool SequencePreview::Range::contains(const Request& request) const
{
    if (request.revision != revision || request.position < start || request.position >= end()
        || (request.play && !playable))
        return false;
    if (!playable && request.previewSettings.singleFrame) {
        // VideoExport rounds the source position to the nearest output frame.
        // A one-frame cache starting at 0 ms cannot also show 15 ms at 60 FPS.
        const auto framesPerMs = renderedFps(request.canvas, request.previewSettings) / 1000.0;
        return qRound64(start * framesPerMs) == qRound64(request.position * framesPerMs);
    }
    return true;
}

bool SequencePreview::Cache::intact() const
{
    return output.intact() && sources.unchanged();
}

void SequencePreview::request(const QList<EditClip>& clips, qint64 duration, double volume,
    qint64 position, bool play, quint64 revision, const QHash<int, double>& trackVolumes, const ProjectCanvas& canvas,
    const QHash<int, TrackAudioEffect>& trackAudioEffects, const PreviewSettings& previewSettings,
    const QJsonArray& studioFx, const QJsonObject& studioMotion, const PreviewSources::ProxyOrigins& proxyOrigins,
    bool warmOnly)
{
    if ((latestRevision && revision < *latestRevision) || position < 0 || position >= duration)
        return;
    Request next{clips, trackVolumes, canvas, trackAudioEffects, previewSettings, studioFx, studioMotion,
        volume, position, duration, play, revision, proxyOrigins};
    if (!latestInputs || !latestInputs->sameInputs(next)) {
        cancel();
        discardPrefetched();
        if (current) {
            retiredFiles.append(current->path);
            current.reset();
        }
        for (const auto& cache : recent)
            retiredFiles.append(cache.path);
        recent.clear();
        cleanRetired();
        failedPrefetchAt.reset();
        latestRevision = revision;
        latestInputs = next;
        adaptiveLongEdge = 1280;
    }
    // VideoExport resolves both executables on a cache miss. A hit can
    // play immediately without scanning PATH or launching a tool.
    if (!cacheDirectory.isValid()) {
        cancel();
        emit unavailable(tr("The preview cache could not be opened."));
        return;
    }

    prefetchDelay.stop();
    idleDelay.stop();
    idle.reset();
    if (warmOnly) {
        if (warmOnPause && play && !waiting && !playback && !next.previewSettings.continuous
            && !next.previewSettings.maximum && !(current && current->range.contains(next) && current->intact())) {
            idle = std::move(next);
            idleDelay.start(1200);
        }
        return;
    }
    waiting = std::move(next);
    drive();
}

void SequencePreview::stopWarming()
{
    warmOnPause = false;
    idleDelay.stop();
    if (idle && job && job->prefetch && !waiting && !playback) cancelJob();
    idle.reset();
}

void SequencePreview::cancel()
{
    idleDelay.stop();
    idle.reset();
    waiting.reset();
    playback.reset();
    prefetchDelay.stop();
    cancelJob();
    cleanRetired();
}

void SequencePreview::cancelJob()
{
    if (!job || job->cancelled)
        return;
    job->cancelled = true;
    renderer.cancel();
}

void SequencePreview::drive()
{
    if (!waiting) {
        schedulePrefetch();
        return;
    }
    if (current && current->range.contains(*waiting) && current->intact()) {
        if (job && (!waiting->play || !job->prefetch || job->range.start != current->range.end()
                    || job->range.revision != waiting->revision))
            cancelJob();
        ++reuseCount;
        present(*current);
        return;
    }
    if (prefetched && prefetched->range.contains(*waiting) && prefetched->intact()) {
        cancelJob();
        ++reuseCount;
        present(std::exchange(prefetched, std::nullopt).value());
        return;
    }
    const auto index = recentIndex(*waiting);
    if (index >= 0) {
        cancelJob();
        ++reuseCount;
        present(recent.takeAt(index));
        return;
    }
    if (job) {
        if (job->cancelled || !job->range.contains(*waiting) || !job->sources.unchanged()) {
            cancelJob();
        } else if (!job->announced) {
            job->announced = true;
            emit rendering();
        }
        return;
    }

    const bool following = current && current->range.playable && current->range.revision == waiting->revision
        && current->range.end() == waiting->position;
    qint64 requestedLength = !waiting->play ? (waiting->previewSettings.singleFrame
        ? qMax(1, 1000 / qMax(1, waiting->canvas.fps)) : scrubPlaybackMs)
        : following ? followUpLength() : firstPlaybackMs;
    // Temporal processing can be much slower than real time. Start with
    // a short playable segment instead of rendering an entire long sequence
    // before the first frame. Full-quality Shift+B remains available.
    const bool expensiveMotion = std::any_of(waiting->clips.cbegin(), waiting->clips.cend(), [](const EditClip& clip) {
        return clip.motionInterpolation || clip.velocityShutter > 0 || !clip.velocity.isEmpty();
    }) || activeStudioMotion(waiting->studioMotion);
    if (waiting->play && waiting->previewSettings.continuous && !expensiveMotion)
        requestedLength = waiting->duration - waiting->position;
    const Range range{waiting->position, qMin(requestedLength, waiting->duration - waiting->position),
                      waiting->play, waiting->revision};
    start(*waiting, range, false);
}

void SequencePreview::start(const Request& request, const Range& range, bool prefetch)
{
    ExportSettings settings;
    const auto configured = request.previewSettings.longEdge;
    const auto limit = request.previewSettings.adaptive && request.play
        ? (configured > 0 ? qMin(configured, adaptiveLongEdge) : adaptiveLongEdge) : configured;
    const auto size = previewDimensions(request.canvas, limit);
    settings.width = size.width();
    settings.height = size.height();
    settings.fps = renderedFps(request.canvas, request.previewSettings);
    settings.canvas = request.canvas;
    settings.trackAudioEffects = request.trackAudioEffects;
    settings.studioFx = request.studioFx;
    settings.studioMotion = request.studioMotion;
    settings.preview = !request.previewSettings.maximum;
    settings.quality = request.previewSettings.maximum ? 16 : 25;
    settings.rangeStartMs = range.start;
    settings.rangeDurationMs = range.duration;
    settings.masterVolume = request.volume;
    settings.trackVolumes = request.trackVolumes;
    const auto clips = request.clips;
    const auto destination = cacheDirectory.filePath(QString("preview-%1.mp4").arg(++renderId));

    auto sources = PreviewSources::capture(clips, request.studioFx, range.start, range.end(),
        settings.fps, request.proxyOrigins);
    job = Job{range, std::move(sources), {}, prefetch, false, !prefetch, request.play && request.previewSettings.adaptive};
    job->elapsed.start();
    if (!prefetch)
        emit rendering();
    if (job->cancelled) {
        job.reset();
        QTimer::singleShot(0, this, &SequencePreview::drive);
        return;
    }
    renderer.start(clips, destination, settings);
}

void SequencePreview::renderFinished(bool success, const QString& result)
{
    if (!job)
        return;
    const auto completed = std::exchange(job, std::nullopt).value();
    const bool currentRevision = latestRevision == completed.range.revision && !completed.cancelled;
    const bool foreground = currentRevision && waiting && completed.range.contains(*waiting);
    const bool upcoming = currentRevision && completed.prefetch && playback && current
        && playback->revision == completed.range.revision && current->range.end() == completed.range.start;
    const bool warmed = currentRevision && completed.prefetch && idle && !waiting
        && completed.range.contains(*idle) && warmOnPause;
    const bool wanted = foreground || upcoming || warmed;
    const auto output = success && wanted ? PreviewFileStamp::read(QFileInfo(result)) : PreviewFileStamp{};
    if (success && wanted && (output.bytes <= 0 || !completed.sources.unchanged())) {
        retiredFiles.append(result);
        if (foreground) {
            waiting.reset();
            playback.reset();
            emit unavailable(tr("The media or LUT changed during preview. Try again."));
        } else if (upcoming) {
            failedPrefetchAt = completed.range.start;
        }
    } else if (success && wanted) {
        Cache cache{result, completed.range, completed.elapsed.elapsed(), output, completed.sources};
        if (completed.adaptive && cache.range.duration >= 1000) {
            if (cache.renderMs > cache.range.duration * .78)
                adaptiveLongEdge = adaptiveLongEdge > 1280 ? 1280 : adaptiveLongEdge > 854 ? 854
                    : adaptiveLongEdge > 640 ? 640 : 480;
            else if (cache.renderMs < cache.range.duration * .35)
                adaptiveLongEdge = adaptiveLongEdge < 640 ? 640 : adaptiveLongEdge < 854 ? 854
                    : adaptiveLongEdge < 1280 ? 1280 : 1920;
        }
        if (warmed) {
            ++warmedCount;
            remember(std::move(cache));
            idle.reset();
        } else if (foreground) {
            present(std::move(cache));
        } else {
            discardPrefetched();
            prefetched = std::move(cache);
        }
    } else if (success) {
        retiredFiles.append(result);
    } else if (foreground) {
        waiting.reset();
        playback.reset();
        emit unavailable(result);
    } else if (upcoming) {
        failedPrefetchAt = completed.range.start;
    }
    cleanRetired();
    QTimer::singleShot(0, this, &SequencePreview::drive);
}

qint64 SequencePreview::followUpLength() const
{
    // Grow the batch when the last segment rendered comfortably within its playback time.
    const auto renderTime = qMax<qint64>(1, current->renderMs);
    const double speed = current->range.duration / double(renderTime);
    const auto budget = qMin<double>(maximumPrefetchMs, current->range.duration * speed * .72);
    return qMax(minimumPrefetchMs, qint64(budget / 1000.0) * 1000);
}

bool SequencePreview::wantsPrefetch() const
{
    if (waiting || job || !playback || !current || !current->range.playable
        || playback->revision != current->range.revision || current->range.end() >= playback->duration)
        return false;
    const auto start = current->range.end();
    auto next = *playback;
    next.position = start;
    return recentIndex(next) < 0 && failedPrefetchAt != start && (!prefetched || prefetched->range.start != start
        || prefetched->range.revision != playback->revision || !prefetched->intact());
}

void SequencePreview::schedulePrefetch()
{
    if (wantsPrefetch() && !prefetchDelay.isActive())
        prefetchDelay.start();
}

void SequencePreview::startPrefetch()
{
    if (!wantsPrefetch())
        return;
    const auto from = current->range.end();
    const Range range{from, qMin(followUpLength(), playback->duration - from), true, playback->revision};
    start(*playback, range, true);
}

void SequencePreview::present(Cache cache)
{
    const auto request = std::exchange(waiting, std::nullopt).value();
    if (current && current->path != cache.path) {
        if (current->range.revision == cache.range.revision)
            remember(*current);
        else
            retiredFiles.append(current->path);
    }
    if (prefetched && (prefetched->range.revision != cache.range.revision
                       || prefetched->range.start != cache.range.end()))
        discardPrefetched();
    current = cache;
    if (request.play)
        playback = request;
    else
        playback.reset();
    if (warmOnPause && !request.play && !cache.range.playable && !request.previewSettings.continuous
        && !request.previewSettings.singleFrame && !request.previewSettings.maximum) {
        idle = request;
        idle->play = true;
        idleDelay.start(1200);
    }
    emit ready(cache.path, cache.range.start, cache.range.duration, request.position, request.play);
    cleanRetired();
    schedulePrefetch();
}

void SequencePreview::discardPrefetched()
{
    if (!prefetched)
        return;
    retiredFiles.append(prefetched->path);
    prefetched.reset();
    cleanRetired();
}

qsizetype SequencePreview::recentIndex(const Request& request) const
{
    for (auto i = recent.size(); i > 0; --i) {
        const auto& cache = recent.at(i - 1);
        if (cache.range.contains(request) && cache.intact())
            return i - 1;
    }
    return -1;
}

void SequencePreview::remember(Cache cache)
{
    if (!cache.intact()) {
        retiredFiles.append(cache.path);
        return;
    }
    recent.append(std::move(cache));
    qint64 bytes = 0;
    for (const auto& entry : recent)
        bytes += entry.output.bytes;
    while (recent.size() > recentLimit || bytes > recentByteLimit) {
        const auto oldest = recent.takeFirst();
        bytes -= oldest.output.bytes;
        retiredFiles.append(oldest.path);
    }
}

void SequencePreview::cleanRetired()
{
    retiredFiles.removeIf([](const QString& path) {
        return !QFile::exists(path) || QFile::remove(path);
    });
}

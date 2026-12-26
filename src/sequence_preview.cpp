#include "sequence_preview.h"
#include "storage_paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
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
    PreviewFileStamp stamp{file.absoluteFilePath(), file.isFile() && file.isReadable() ? file.size() : -1,
        file.lastModified(), file.birthTime()};
#ifdef Q_OS_WIN
    // QFileInfo on Windows can leave the native NTFS change stamp empty.
    // Read attributes only and never prevent editing, renaming or deleting.
    if (stamp.bytes >= 0 && !stamp.path.startsWith("//")) {
        const auto native = QDir::toNativeSeparators(stamp.path);
        const auto handle = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            FILE_BASIC_INFO details{};
            if (GetFileInformationByHandleEx(handle, FileBasicInfo, &details, sizeof(details)))
                stamp.changed = details.ChangeTime.QuadPart;
            CloseHandle(handle);
        }
    }
#endif
    return stamp;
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
        const auto remaining = idle->duration - idle->position;
        const Range range{idle->position, idle->uninterrupted() ? remaining : qMin(firstPlaybackMs, remaining),
            true, idle->revision};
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

bool SequencePreview::Request::samePictures(const Request& other) const
{
    return duration == other.duration && canvas == other.canvas
        && studioFx == other.studioFx && studioMotion == other.studioMotion
        && proxyOrigins == other.proxyOrigins
        && VideoExport::samePreviewPictures(clips, other.clips, previewSettings.smooth);
}

bool SequencePreview::Request::uninterrupted() const
{
    // Never break an explicit render-ahead request at an effects boundary.
    // A short draft also fits in one movie, avoiding player changes at cuts.
    return play && previewSettings.singleMovie(duration);
}

bool SequencePreview::Request::canWarm() const
{
    if (!play || previewSettings.singleFrame) return false;
    if (!uninterrupted()) return !previewSettings.maximum;
    // Warming must never start an unbounded full-timeline export. Also
    // bound UHD / high-rate work using the selected output sample count.
    const auto remaining = duration - position;
    if (remaining <= 0 || remaining > PreviewSettings::shortEditMs) return false;
    const auto size = previewDimensions(canvas, previewSettings.longEdge);
    const auto fps = renderedFps(canvas, previewSettings);
    return double(size.width()) * size.height() * fps * remaining
        <= 1920. * 1080 * 30 * PreviewSettings::shortEditMs;
}

bool SequencePreview::Range::contains(const Request& request) const
{
    if (request.revision != revision || request.position < start || request.position >= end()
        || (request.play && !playable) || (request.uninterrupted() && end() < request.duration))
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
    if (!latestInputs || !latestInputs->sameInputs(next))
        changeInputs(next);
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
        if (warmOnPause && !waiting && !playback && next.canWarm()
            && !(current && current->range.contains(next) && current->intact()) && recentIndex(next) < 0) {
            // A short edit can be replayed or scrubbed back to the start
            // without discarding the work done while parked near its cut.
            if (next.uninterrupted() && duration <= PreviewSettings::shortEditMs) {
                auto whole = next;
                whole.position = 0;
                if (whole.canWarm()) next.position = 0;
            }
            idle = std::move(next);
            idleDelay.start(idle->previewSettings.smooth ? 400 : 1200);
        }
        return;
    }
    waiting = std::move(next);
    drive();
}

void SequencePreview::clear()
{
    cancel();
    discardPrefetched();
    if (current) retiredFiles.append(current->path);
    current.reset();
    for (const auto& cache : std::as_const(recent)) retiredFiles.append(cache.path);
    for (const auto& item : std::as_const(alternatives)) retiredFiles.append(item.cache.path);
    recent.clear();
    alternatives.clear();
    latestInputs.reset();
    failedPrefetchAt.reset();
    cleanRetired();
}

void SequencePreview::changeInputs(const Request& next)
{
    cancel();
    discardPrefetched();
    if (current) recent.append(std::exchange(current, std::nullopt).value());
    // A stale soundtrack must never enter the playable cache. Retain a
    // bounded number of verified picture sources separately. This also
    // lets Full FX survive a round trip through the draft setting.
    const bool compatible = next.play && latestInputs && latestInputs->samePictures(next);
    for (const auto& cache : std::as_const(recent)) {
        if (compatible && cache.range.playable && cache.output.bytes <= recentByteLimit)
            alternatives.append({*latestInputs, cache});
        else
            retiredFiles.append(cache.path);
    }
    recent.clear();
    auto prior = std::exchange(alternatives, {});
    for (auto& item : prior) {
        if (!next.play || !item.inputs.samePictures(next) || !item.cache.intact()) {
            retiredFiles.append(item.cache.path);
            continue;
        }
        // A revision can also reflect a change of preview quality. Only
        // restore a playable movie when all picture AND mix inputs match.
        item.inputs.revision = item.cache.range.revision = next.revision;
        if (item.inputs.sameInputs(next))
            recent.append(std::move(item.cache));
        else
            alternatives.append(std::move(item));
    }
    enforceBudget();
    cleanRetired();
    failedPrefetchAt.reset();
    latestRevision = next.revision;
    latestInputs = next;
    adaptiveLongEdge = 1280;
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
    if (waiting->uninterrupted())
        requestedLength = waiting->duration - waiting->position;
    const Range range{waiting->position, qMin(requestedLength, waiting->duration - waiting->position),
                      waiting->play, waiting->revision};
    start(*waiting, range, false);
}

void SequencePreview::start(const Request& request, Range range, bool prefetch, bool allowRemix)
{
    std::optional<Cache> remix;
    if (allowRemix && range.playable) {
        for (auto it = alternatives.crbegin(); it != alternatives.crend(); ++it) {
            const auto& old = it->cache;
            if (it->inputs.previewSettings != request.previewSettings || old.range.start > range.start
                || old.range.end() != range.end() || !old.intact()) continue;
            // A resume after a mix change can start in the middle of the
            // cached movie. Rebuild the soundtrack from its true origin.
            range = old.range;
            remix = old;
            break;
        }
    }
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
    settings.timelinePlayback = range.playable;
    settings.quality = request.previewSettings.maximum ? 16 : 25;
    settings.rangeStartMs = range.start;
    settings.rangeDurationMs = range.duration;
    // Round endpoints on the timeline grid. Rounding 3,143 ms alone at
    // 24 fps loses a picture in the range [5,600, 8,743). Preserve the
    // one-sample fallback when a seek falls inside the last frame.
    if (range.playable && EditFrameGrid{settings.fps}.containsFrame(range.start, range.end()))
        settings.setTimelineRange(range.start, range.end());
    settings.masterVolume = request.volume;
    settings.trackVolumes = request.trackVolumes;
    auto clips = request.clips;
    if (range.playable && request.previewSettings.smooth && settings.preview) {
        // Work on an implicitly shared copy. The original ramp, audio,
        // compositing, clip grades, transforms, titles and cuts stay intact.
        settings.blendPreviewMotion = true;
        settings.studioFx = {};
        settings.studioMotion = {};
        for (auto& clip : clips) {
            clip.rifeInterpolation = false;
            clip.velocityShutter = 0;
        }
    }
    const auto destination = cacheDirectory.filePath(QString("preview-%1.mp4").arg(++renderId));

    auto sources = PreviewSources::capture(clips, request.studioFx, range.start, range.end(),
        settings.fps, request.proxyOrigins);
    job = Job{range, std::move(sources), {}, prefetch, false, !prefetch, request.play && request.previewSettings.adaptive};
    job->remix = std::move(remix);
    job->elapsed.start();
    if (!prefetch)
        emit rendering();
    if (job->cancelled) {
        job.reset();
        QTimer::singleShot(0, this, &SequencePreview::drive);
        return;
    }
    if (job->remix)
        renderer.startPreviewRemix(clips, destination, settings, job->remix->path);
    else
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
    if (completed.remix && wanted && (!success || !completed.remix->intact())) {
        if (success) retiredFiles.append(result);
        // Failed probes, replaced files and unsupported layouts get one
        // ordinary render. Cancellation and superseded requests stay dead.
        ++remixFallbacks;
        const auto& next = foreground ? *waiting : warmed ? *idle : *playback;
        start(next, completed.range, !foreground, false);
        return;
    }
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
        if (completed.remix) ++remixedCount;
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
    enforceBudget();
}

void SequencePreview::enforceBudget()
{
    qint64 bytes = 0;
    for (const auto& entry : std::as_const(recent)) bytes += entry.output.bytes;
    for (const auto& item : std::as_const(alternatives)) bytes += item.cache.output.bytes;
    while (alternatives.size() + recent.size() > recentLimit || bytes > recentByteLimit) {
        const auto oldest = alternatives.isEmpty() ? recent.takeFirst() : alternatives.takeFirst().cache;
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

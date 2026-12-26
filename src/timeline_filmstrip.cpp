#include "timeline_filmstrip.h"
#include "frame_reader.h"
#include "video_export.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QProcess>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

// Use the clip's actual source in-point, including split or trimmed events.
// This runs on a worker and never seeks the editor's playback decoder.
QImage timelinePoster(const QString& path, qint64 inMs, bool still, const std::function<bool()>& cancelled)
{
    if (still) {
        // A split still has a nonzero timeline in-point but only one source
        // frame. Use Qt's scaled image decoder, then FFmpeg at zero if needed.
        QImageReader reader(path);
        reader.setAutoTransform(true);
        if (const auto size = reader.size(); size.isValid()) {
            reader.setScaledSize(size.scaled(128, 72, Qt::KeepAspectRatio));
            const auto image = reader.read();
            if (!image.isNull())
                return image;
        }
        inMs = 0;
    }
    const auto ffmpeg = VideoExport::ffmpegExecutable();
    if (ffmpeg.isEmpty() || !QFileInfo(path).isFile())
        return {};
    QProcess process;
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(ffmpeg, {"-nostdin", "-v", "error", "-protocol_whitelist", "file",
        "-ss", QString::number(inMs / 1000., 'f', 3), "-threads", "1", "-i", path,
        "-map", "0:V:0", "-an", "-sn", "-dn", "-frames:v", "1", "-filter_threads", "1",
        "-vf", "scale=128:72:force_original_aspect_ratio=decrease,pad=128:72:(ow-iw)/2:(oh-ih)/2:color=0x101216",
        "-threads", "1", "-pix_fmt", "rgba", "-f", "rawvideo", "pipe:1"});
    QElapsedTimer clock;
    clock.start();
    while (process.state() != QProcess::NotRunning && !process.waitForFinished(65)) {
        if (clock.elapsed() < 3000 && (!cancelled || !cancelled())) continue;
        process.kill();
        process.waitForFinished(1000);
        return {};
    }
    const auto bytes = process.readAllStandardOutput();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() || bytes.size() != 128 * 72 * 4)
        return {};
    return QImage(reinterpret_cast<const uchar*>(bytes.constData()), 128, 72, QImage::Format_RGBA8888).copy();
}

TimelineFilmstrip::TimelineFilmstrip(QObject* parent, std::function<void()> redraw)
    : QObject(parent), refresh(std::move(redraw))
{
    delay.setSingleShot(true);
    connect(&delay, &QTimer::timeout, this, &TimelineFilmstrip::start);
    connect(&watcher, &QFutureWatcher<Batch>::finished, this, &TimelineFilmstrip::finished);
}

TimelineFilmstrip::~TimelineFilmstrip()
{
    cancel(true);
}

void TimelineFilmstrip::cancel(bool clearCache)
{
    if (stop) stop->store(true);
    delay.stop();
    pending.clear();
    continuing = false;
    begin();
    if (clearCache) cache.clear();
}

void TimelineFilmstrip::forget(const QString& path)
{
    if (stop && !active.isEmpty() && active.front().path == path) stop->store(true);
    for (const auto& key : cache.keys())
        if (key.path == path) cache.remove(key);
    pending.removeIf([&](const auto& key) { return key.path == path; });
}

void TimelineFilmstrip::begin()
{
    visible.clear();
    requests.clear();
}

QImage TimelineFilmstrip::picture(const QString& source, qint64 sourceUs, qint64 lookbackUs)
{
    if (source.isEmpty() || sourceUs < 0) return {};
    const Key key{source, sourceUs, lookbackUs};
    const bool seen = visible.contains(key);
    if (!seen && visible.size() >= visibleLimit) return {};
    if (!seen) visible.insert(key);
    if (const auto* hit = cache.object(key)) return *hit;
    if (!seen) requests.append(key);
    return {};
}

void TimelineFilmstrip::end()
{
    const bool changed = pending != requests;
    pending = std::move(requests);
    if (stop) {
        // An unrelated repaint (selection, markers, waveforms) must not
        // starve an in-flight batch. Invalidate work that has scrolled away.
        if (std::none_of(active.cbegin(), active.cend(), [this](const auto& key) { return visible.contains(key); }))
            stop->store(true);
        return;
    }
    if (pending.isEmpty()) {
        delay.stop();
    } else if (changed || !delay.isActive()) {
        cold = !continuing;
        delay.start(continuing ? 1 : 85);
    }
    continuing = false;
}

void TimelineFilmstrip::start()
{
    if (stop || pending.isEmpty()) return;
    const auto& source = pending.front().path;
    active.clear();
    for (const auto& key : std::as_const(pending)) {
        if (key.path == source) active.append(key);
        if (active.size() == (cold ? 1 : batchLimit)) break;
    }
    std::sort(active.begin(), active.end(), [](const Key& a, const Key& b) { return a.at < b.at; });
    stop = std::make_shared<std::atomic_bool>(false);
    watcher.setFuture(QtConcurrent::run([keys = active, token = stop] {
        const auto cancelled = [token] { return token->load(); };
        Batch result;
        FrameReader reader(FrameReader::Usage::Background);
        for (const auto& key : keys) {
            if (cancelled()) return Batch{};
            // At an exact boundary include the new sample, never seek the
            // playback decoder. Preserve the native aspect and rotation.
            auto image = reader.filmstrip(key.path, key.at, key.lookback, cancelled).image;
            if (image.isNull() && !cancelled())
                image = timelinePoster(key.path, key.at / 1000, false, cancelled);
            result.append({key, std::move(image)});
        }
        return result;
    }));
}

void TimelineFilmstrip::finished()
{
    const bool accepted = stop && !stop->load();
    if (accepted) {
        const auto batch = watcher.result();
        for (const auto& entry : batch) {
            // Failed reads also have a cache entry. Retry on source change
            // instead of launching a decoder on every paint for broken media.
            if (visible.contains(entry.first)) cache.insert(entry.first, new QImage(entry.second));
        }
    }
    active.clear();
    stop.reset();
    if (!pending.isEmpty()) {
        continuing = accepted;
        refresh();
    }
}

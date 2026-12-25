#include "seek_cache.h"
#include "render_ram_guard.h"
#include "storage_paths.h"
#include "video_export.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStorageInfo>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace {
using Stop = std::shared_ptr<std::atomic_bool>;
constexpr qint64 MiB = 1024 * 1024;
constexpr qint64 sessionLimit = 1536 * MiB;
constexpr int frameLimit = 27000;

// Bound probes, cancel promptly on project changes, and do not block the GUI
// on the GPU, the disk, or a media tool that is slow to exit.
bool run(const QString& program, const QStringList& args, const Stop& stop, int timeout, QByteArray* out = nullptr)
{
    if (program.isEmpty() || stop->load()) return false;
    QProcess task;
    QDeadlineTimer deadline(timeout);
#ifdef Q_OS_WIN
    task.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* create) {
        create->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
    });
#endif
    task.setStandardErrorFile(QProcess::nullDevice());
    task.start(program, args, QIODevice::ReadOnly);
    if (!task.waitForStarted(3000)) return false;
    CazyRam::WorkerJob guard;
    guard.attach(task.processId());
    while (task.state() != QProcess::NotRunning) {
        task.waitForFinished(100);
        if (stop->load() || deadline.hasExpired() || task.bytesAvailable() > 2 * MiB
            || !CazyRam::pressure().isEmpty()) {
            task.kill();
            task.waitForFinished(2000);
            return false;
        }
    }
    if (out) *out = task.readAllStandardOutput();
    return !stop->load() && task.exitStatus() == QProcess::NormalExit && task.exitCode() == 0;
}

QJsonObject probe(const QString& path, const Stop& stop)
{
    QByteArray out;
    if (!run(VideoExport::ffprobeExecutable(), {"-v", "error", "-protocol_whitelist", "file",
        "-f", "mov", "-select_streams", "v:0", "-show_entries",
        "stream=codec_name,width,height,pix_fmt,sample_aspect_ratio,time_base,start_pts,duration,nb_frames,color_space,color_transfer,color_primaries,field_order:stream_side_data=rotation:stream_disposition=attached_pic",
        "-of", "json", path}, stop, 8000, &out)) return {};
    const auto streams = QJsonDocument::fromJson(out).object().value("streams").toArray();
    return streams.isEmpty() ? QJsonObject{} : streams.first().toObject();
}

struct Clock {
    QList<qint64> pts;
    int longest = 0;
};

Clock clockFor(const QString& path, int count, const Stop& stop)
{
    QByteArray out;
    if (!run(VideoExport::ffprobeExecutable(), {"-v", "error", "-protocol_whitelist", "file",
        "-f", "mov", "-select_streams", "v:0", "-show_entries", "packet=pts,flags", "-of", "csv=p=0", path},
        stop, 18000, &out)) return {};
    Clock clock;
    int gop = 0;
    for (const auto& row : out.split('\n')) {
        if (row.trimmed().isEmpty()) continue;
        const auto fields = row.split(',');
        if (fields.size() < 2 || clock.pts.size() >= count) return {};
        bool ok = false;
        const auto pts = fields[0].toLongLong(&ok);
        if (!ok || pts < 0) return {};
        clock.pts.append(pts);
        if (fields[1].contains('K')) gop = 0;
        clock.longest = qMax(clock.longest, ++gop);
    }
    if (clock.pts.size() != count) return {};
    std::sort(clock.pts.begin(), clock.pts.end());
    if (clock.pts.first() != 0 || std::adjacent_find(clock.pts.begin(), clock.pts.end()) != clock.pts.end()) return {};
    return clock;
}

SeekCache::Entry build(const PreviewFileStamp& file, qint64 remaining, const QString& root,
                       qint64 reserve, const Stop& stop)
{
    if (stop->load() || remaining < 64 * MiB || !file.intact() || root.isEmpty()) return {};
    const QStorageInfo disk(root);
    const auto budget = std::min({remaining, 896 * MiB, disk.bytesAvailable() - reserve - 128 * MiB});
    if (!disk.isReady() || disk.isReadOnly() || budget < 64 * MiB) return {};
    const auto info = probe(file.path, stop);
    const int frames = info.value("nb_frames").toString().toInt();
    const double seconds = info.value("duration").toString().toDouble();
    const QString base = info.value("time_base").toString();
    const int ticks = base.startsWith("1/") ? base.mid(2).toInt() : 0;
    const QSize source(info.value("width").toInt(), info.value("height").toInt());
    const auto edge = qMax(source.width(), source.height());
    const auto transfer = info.value("color_transfer").toString();
    const auto primaries = info.value("color_primaries").toString();
    const auto matrix = info.value("color_space").toString();
    // Leave HDR, rotations, non-square pixels and streams with edit offsets
    // to the ordinary reader and the production compositor.
    if (frames < 60 || frames > frameLimit || seconds < 2 || seconds > 360 || ticks <= 0
        || source.isEmpty() || edge < 1280 || edge > 4096 || (edge < 1920 && frames / seconds <= 60.)
        || info.value("start_pts").toDouble(-1) != 0 || info.value("pix_fmt") != "yuv420p"
        || info.value("sample_aspect_ratio").toString("1:1") != "1:1"
        || info.value("field_order").toString("progressive") != "progressive"
        || info.value("disposition").toObject().value("attached_pic").toInt()
        || !info.value("side_data_list").toArray().isEmpty()
        || primaries == "bt2020" || primaries == "smpte431" || primaries == "smpte432"
        || matrix.startsWith("bt2020") || matrix == "ictcp" || transfer.startsWith("bt2020")
        || transfer == "smpte428" || transfer == "smpte2084" || transfer == "arib-std-b67"
        || (info.value("codec_name") != "h264" && info.value("codec_name") != "hevc")) return {};
    const auto original = clockFor(file.path, frames, stop);
    if (original.longest < 48 || stop->load()) return {};
    const int w = qMax(2, 2 * qRound(640. * source.width() / edge));
    const int h = qMax(2, 2 * qRound(640. * source.height() / edge));
    auto folder = std::make_shared<QTemporaryDir>(QDir(root).filePath("seek-XXXXXX"));
    if (!folder->isValid()) return {};
    const auto path = folder->filePath("preview.mp4");
    // A short closed GOP makes the first picture cheap even near the end of
    // a long recording. A single NVDEC thread also limits decode surfaces.
    if (!run(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-n",
        "-threads", "1", "-hwaccel", "cuda", "-hwaccel_output_format", "cuda",
        "-protocol_whitelist", "file", "-f", "mov", "-i", file.path,
        "-map", "0:v:0", "-an", "-sn", "-dn", "-map_metadata", "-1", "-map_chapters", "-1",
        "-vf", QString("scale_cuda=%1:%2:format=nv12,setsar=1").arg(w).arg(h),
        "-c:v", "h264_nvenc", "-preset", "p1", "-tune", "ll", "-rc", "constqp", "-qp", "24",
        "-g", "8", "-bf", "0", "-fps_mode", "passthrough", "-enc_time_base", "demux",
        "-video_track_timescale", QString::number(ticks), "-fs", QString::number(budget), path}, stop, 150000))
        return {};
    const auto output = PreviewFileStamp::read(QFileInfo(path));
    if (output.bytes <= 0 || output.bytes > budget) return {};
    const auto check = probe(path, stop);
    if (check.value("start_pts").toDouble(-1) != 0 || check.value("time_base") != base
        || check.value("nb_frames").toString().toInt() != frames || check.value("width").toInt() != w
        || check.value("height").toInt() != h) return {};
    // The number of frames alone cannot identify dropped or duplicated PTS.
    const auto converted = clockFor(path, frames, stop);
    if (converted.pts != original.pts || converted.longest > 8 || stop->load() || !file.intact()
        || !output.intact()) return {};
    return {folder, file, output};
}
}

SeekCache::SeekCache(QObject* parent) : QObject(parent)
{
    idle.setSingleShot(true);
    connect(&idle, &QTimer::timeout, this, &SeekCache::launch);
    connect(&worker, &QFutureWatcher<Entry>::finished, this, [this] {
        // Move ownership out of the finished future. Otherwise the most
        // recent file survives clearing the cache until another job runs.
        const auto result = worker.future().takeResult();
        if (stop && !stop->load() && result.folder && result.source.intact() && result.preview.intact())
            ready.insert(result.source.path, result);
        stop.reset();
        if (!queue.isEmpty()) idle.start(800);
    });
}

SeekCache::~SeekCache()
{
    clear();
    worker.waitForFinished();
}

void SeekCache::setEnabled(bool value)
{
    allowed = value;
    if (!allowed) clear();
}

void SeekCache::clear()
{
    idle.stop();
    if (stop) *stop = true;
    checked.clear();
    queue.clear();
    ready.clear();
}

void SeekCache::consider(const PreviewFileStamp& file)
{
#ifdef Q_OS_WIN
    // Avoid walking a large file's packet table on systems without CUDA.
    static const bool driver = QFileInfo::exists(QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/nvcuda.dll"));
    if (!driver) return;
#endif
    if (!allowed || file.bytes < 8 * MiB || file.bytes > 12LL * 1024 * MiB ||
        file.path.startsWith("//") || checked.value(file.path) == file) return;
    const auto extension = QFileInfo(file.path).suffix().toLower();
    if (extension != "mp4" && extension != "mov" && extension != "m4v") return;
    ready.remove(file.path);
    if (queue.size() >= 6) checked.remove(queue.takeFirst().path);
    checked.insert(file.path, file);
    queue.append(file);
    if (!stop && !idle.isActive()) idle.start(800);
}

void SeekCache::launch()
{
    if (!allowed || queue.isEmpty() || stop) return;
    qint64 remaining = sessionLimit;
    for (const auto& item : std::as_const(ready)) remaining -= item.preview.bytes;
    const auto file = queue.takeLast();
    stop = std::make_shared<std::atomic_bool>(false);
    worker.setFuture(QtConcurrent::run(build, file, remaining, cazyCacheDirectory(),
                                       cazyStorageConfig().reserveBytes, stop));
}

QString SeekCache::summary() const
{
    if (stop && !stop->load()) return tr("Building seek cache");
    return ready.isEmpty() ? QString{} : tr("Fast seek · %1").arg(ready.size());
}

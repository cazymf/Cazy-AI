#include "video_export.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTemporaryDir>

namespace {
constexpr int width = 320, height = 180, fps = 60, stride = width * height * 4;

bool tool(const QStringList& args, QByteArray* output = nullptr)
{
    QProcess process;
    process.start(VideoExport::ffmpegExecutable(), QStringList{"-v", "error", "-nostdin", "-y"} + args);
    if (!process.waitForFinished(12000) || process.exitCode() || process.exitStatus() != QProcess::NormalExit) {
        qWarning() << "Paused frame fixture" << process.readAllStandardError();
        return false;
    }
    if (output) *output = process.readAllStandardOutput();
    return true;
}

bool run(VideoExport& job, const QList<EditClip>& clips, const ExportSettings& settings,
         const QString& movie = {}, bool cancel = false)
{
    QEventLoop events;
    QTimer timeout;
    timeout.setSingleShot(true);
    bool success = false;
    int completions = 0;
    QString result;
    QObject::connect(&job, &VideoExport::finished, &events, [&](bool ok, const QString& value) {
        ++completions;
        result = value;
        success = ok;
        events.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &job, &VideoExport::cancel);
    timeout.start(12000);
    if (movie.isEmpty())
        job.startPausedFrame(clips, settings);
    else
        job.start(clips, movie, settings);
    if (cancel) job.cancel();
    if (job.isRunning()) events.exec();
    if (!timeout.isActive() || completions != 1 || success == cancel
        || (cancel && !result.contains("cancel", Qt::CaseInsensitive))
        || (success && result != movie)) {
        qWarning() << "Paused frame operation" << result << "completions" << completions;
        return false;
    }
    return job.pausedFrame().isNull() == (cancel || !movie.isEmpty());
}

// The source marker moves four pixels per frame above the title.
double marker(const QImage& frame)
{
    int total = 0, count = 0;
    for (int x = 0; x < frame.width(); ++x)
        if (qGray(frame.pixel(x, 18)) > 175) {
            total += x;
            ++count;
        }
    return count ? double(total) / count : -1;
}

double difference(const QImage& actual, const QImage& expected)
{
    qint64 sum = 0;
    for (int y = 0; y < height; ++y) {
        const auto* a = actual.constScanLine(y);
        const auto* b = expected.constScanLine(y);
        for (int x = 0; x < width * 4; ++x)
            sum += qAbs(a[x] - b[x]);
    }
    return double(sum) / (width * height * 3);
}

bool verifyHalfFrameSeeks(VideoExport& job, QTemporaryDir& dir)
{
    // At 120 -> 30 fps the last source picture strictly before a half
    // frame is 4*n+1. Light just that picture and move the marker once per
    // group. Seeking to 1.166 seconds in a 1/15360 stream used to advance
    // the paused frame to 142, although a continuous export showed 141.
    EditClip clip;
    clip.path = dir.filePath("half-frame.mp4");
    if (!tool({"-f", "lavfi", "-i", "nullsrc=size=320x180:rate=120:duration=1.5,"
               "geq=lum='if(eq(mod(N,4),1)*between(Y,4,36)*lte(abs(X-28-5*floor(N/4)),9),227,50)':cb=128:cr=128",
               "-c:v", "mpeg4", "-q:v", "1", "-bf", "0", "-g", "60", "-video_track_timescale", "15360", clip.path}))
        return false;
    clip.sourceDurationMs = clip.endMs = 1500;
    clip.timelineStartMs = 148; // snapped start at frame 4, off the project grid
    ExportSettings settings{width, height, 30, 13, false};
    settings.canvas = {width, height, 30};
    const auto movie = dir.filePath("half-frame-master.mp4");
    QByteArray frames;
    if (!run(job, {clip}, settings, movie)
        || !tool({"-i", movie, "-map", "0:v:0", "-pix_fmt", "rgba", "-f", "rawvideo", "-"}, &frames)
        || frames.size() != 49 * stride) return false;
    for (int n : {35, 0, 1, 2, 15, 16, 29, 44, 35}) {
        const int frame = 4 + n;
        settings.rangeStartMs = qRound64(frame * 1000. / 30);
        if (!run(job, {clip}, settings)) return false;
        const QImage reference(reinterpret_cast<const uchar*>(frames.constData() + frame * stride),
                               width, height, QImage::Format_RGBA8888);
        const auto paused = job.pausedFrame();
        const double target = 28 + 5 * n;
        if (paused.size() != reference.size() || qAbs(marker(paused) - target) > 1
            || qAbs(marker(reference) - target) > 1) {
            qWarning() << "120 to 30 fps, local frame" << n << "expected x" << target
                       << "paused" << marker(paused) << "movie" << marker(reference);
            return false;
        }
    }
    return true;
}
}

int verifyPausedFrame()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    // Stereo comes first. Later replace this exact path with a video at stream 0.
    EditClip clip;
    clip.path = dir.filePath("clock.mkv");
    if (!tool({"-f", "lavfi", "-i", "anullsrc=cl=stereo:r=48000:d=1", "-f", "lavfi", "-i",
               "nullsrc=size=320x180:rate=60:duration=1,"
               "geq=lum='if(between(Y,4,36)*lte(abs(X-32-4*N),11),227,50)':cb=128:cr=128",
               "-map", "0:a", "-map", "1:v", "-c:v", "ffv1", "-g", "1", "-c:a", "pcm_s16le", clip.path}))
        return 2;
    clip.sourceDurationMs = 1000;
    clip.startMs = 100;
    clip.endMs = 900;
    clip.timelineStartMs = 125; // first visible sample is timeline frame 8
    EditClip title;
    title.title = "Focus";
    title.titleSize = 160;
    title.titleStyle.revealMs = 200;
    title.track = 1;
    title.timelineStartMs = 300;
    title.endMs = 500;
    title.keyframes = {{0, {-.23, 0}}, {500, {.23, 0}}};

    VideoExport job;
    ExportSettings settings{width, height, fps, 13, false};
    settings.canvas = {width, height, fps};
    const QList<EditClip> clips{clip, title};
    const auto movie = dir.filePath("master.mp4");
    QByteArray frames;
    if (!run(job, clips, settings, movie)
        || !tool({"-i", movie, "-map", "0:v:0", "-pix_fmt", "rgba", "-f", "rawvideo", "-"}, &frames)
        || frames.size() != 56 * stride) return 3;

    settings.rangeDurationMs = 250; // startPausedFrame must only render the selected sample
    settings.preview = true;
    settings.preferHardware = true;
    QElapsedTimer timer;
    timer.start();
    for (int i : {8, 32, 21, 0, 54, 55, 37, 32}) {
        settings.rangeStartMs = qRound64(i * 1000. / fps);
        if (!run(job, clips, settings)) return 4;
        const auto still = job.pausedFrame().convertToFormat(QImage::Format_RGBA8888);
        if (still.size() != QSize(width, height)) return 5;
        const QImage expected(reinterpret_cast<const uchar*>(frames.constData() + i * stride),
                              width, height, QImage::Format_RGBA8888);
        const auto target = i == 0 ? -1. : 32. + 4 * (i - 8 + 6);
        const auto mae = difference(still, expected);
        if (qAbs(marker(still) - target) > 1 || qAbs(marker(expected) - target) > 1 || mae > 3) {
            qWarning() << "Paused sample" << i << "expected x" << target
                       << "still" << marker(still) << "movie" << marker(expected) << "MAE" << mae;
            return 6;
        }
    }
    qInfo() << "Eight independently checked paused samples in ms" << timer.elapsed();

    // A silent visual seek never needs the optional pitch stretcher, an
    // audio-only track, or access to other, non-visible timeline sources.
    auto ramp = clip;
    ramp.timelineStartMs = ramp.startMs = 0;
    ramp.velocity = {{0, .2}, {200, .2}, {400, 1}, {900, 1}};
    auto offline = clip;
    offline.path = dir.filePath("offline.mkv");
    offline.track = -1;
    settings.rangeStartMs = 500;
    if (!run(job, {ramp, offline}, settings) || qAbs(marker(job.pausedFrame()) - 56.) > 1) return 7;
    offline.track = 1;
    offline.timelineStartMs = 1200;
    if (!run(job, {ramp, offline}, settings, {}, true)) return 8;
    if (!run(job, {ramp, offline}, settings) || qAbs(marker(job.pausedFrame()) - 56.) > 1) return 9;

    if (!tool({"-f", "lavfi", "-i", "color=c=blue:s=320x180:r=60:d=1", "-c:v", "ffv1", clip.path})
        || !run(job, {clip}, settings) || job.pausedFrame().pixelColor(140, 100).blue() < 210) return 10;
    // The same object must still produce ordinary video, never a stale still.
    settings.rangeStartMs = 0;
    settings.preferHardware = false;
    if (!run(job, {clip}, settings, dir.filePath("next.mp4"))) return 11;
    if (!verifyHalfFrameSeeks(job, dir)) return 12;
    return 0;
}

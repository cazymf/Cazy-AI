#include "paused_timeline.h"

#include <QDebug>
#include <QEventLoop>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

namespace {
constexpr int width = 320, height = 180, fps = 60;

bool ffmpeg(const QStringList& args, QByteArray* output = nullptr)
{
    QProcess process;
    process.start(VideoExport::ffmpegExecutable(), QStringList{"-v", "error", "-nostdin", "-n"} + args);
    if (!process.waitForFinished(20000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        qWarning() << "Interactive preview fixture" << process.readAllStandardError();
        return false;
    }
    if (output) *output = process.readAllStandardOutput();
    return true;
}

// Exercise the real asynchronous path, including any delayed replacement
// of a low-resolution picture. A good draft cannot mask a bad final frame.
QImage settled(PausedTimeline& timeline, const EditClip& clip, int frame, CanvasMode mode = CanvasMode::Fit,
               QString* failure = nullptr)
{
    EditProject project;
    project.canvas = {width, height, fps, mode};
    project.clips = {clip};
    PreviewSettings options;
    options.maxFps = options.longEdge = 0;
    const auto target = qRound64(frame * 1000. / fps);
    QImage result;
    QEventLoop wait;
    bool finished = false;
    QObject::connect(&timeline, &PausedTimeline::picture, &wait, [&](const QImage& image, qint64 at, bool draft) {
        if (draft) return;
        if (at == target && image.size() == QSize(width, height)) result = image;
        finished = true;
        wait.quit();
    });
    QObject::connect(&timeline, &PausedTimeline::unavailable, &wait, [&](const QString& error) {
        if (failure) *failure = error;
        else qWarning() << "Interactive preview unavailable" << error;
        finished = true;
        wait.quit();
    });
    QTimer::singleShot(10000, &wait, &QEventLoop::quit);
    timeline.request(project, target, options);
    if (!finished) wait.exec();
    if (!finished) timeline.cancel();
    return result;
}

bool verifyCrop(const QTemporaryDir& dir)
{
    // A 4:1 downsample before a 4x crop destroys every stripe.
    QImage stripes(1280, 720, QImage::Format_RGB32);
    for (int y = 0; y < stripes.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(stripes.scanLine(y));
        for (int x = 0; x < stripes.width(); ++x) row[x] = (x & 2) ? qRgb(255, 255, 255) : qRgb(0, 0, 0);
    }
    const auto png = dir.filePath("stripes.png");
    const auto video = dir.filePath("stripes.mp4");
    const auto wide = dir.filePath("wide.png");
    if (!stripes.save(png) || !stripes.copy(0, 0, 1280, height).save(wide)
        || !ffmpeg({"-loop", "1", "-i", png, "-t", "1", "-c:v", "libopenh264", "-pix_fmt", "yuv420p",
                    "-b:v", "6M", video})) return false;
    PausedTimeline timeline;
    for (const auto& path : {png, video, wide}) {
        EditClip clip;
        clip.path = path;
        clip.sourceDurationMs = clip.endMs = 1000;
        if (path != wide) clip.cropLeft = clip.cropRight = clip.cropTop = clip.cropBottom = .375;
        const auto image = settled(timeline, clip, 24, path == wide ? CanvasMode::Fill : CanvasMode::Fit);
        if (image.isNull()) return false;
        for (int x = 8; x < width - 8; ++x) {
            const int luma = qGray(image.pixel(x, 90));
            if ((x & 2) ? luma < 190 : luma > 65) {
                qWarning() << "Crop lost stripe" << path << x << luma;
                return false;
            }
        }
    }
    return true;
}

bool verifyDisplayMetadata(const QTemporaryDir& dir)
{
    const auto source = dir.filePath("original.mp4");
    if (!ffmpeg({"-f", "lavfi", "-i", "testsrc2=size=320x180:rate=30:duration=1", "-c:v", "libopenh264",
                 "-b:v", "1500k", source})) return false;
    PausedTimeline timeline;
    for (const auto& flag : QStringList{"-display_hflip", "-display_vflip", "-display_rotation"}) {
        EditClip clip;
        clip.path = dir.filePath(flag.mid(1) + ".mp4");
        clip.sourceDurationMs = clip.endMs = 1000;
        QStringList transform{flag};
        if (flag == "-display_rotation") transform << "30";
        QByteArray expected;
        if (!ffmpeg(transform + QStringList{"-i", source, "-c", "copy", clip.path})
            || !ffmpeg({"-i", clip.path, "-frames:v", "1", "-pix_fmt", "rgba", "-f", "rawvideo", "-"}, &expected)
            || expected.size() != width * height * 4) return false;
        const auto image = settled(timeline, clip, 0).convertToFormat(QImage::Format_RGBA8888);
        if (image.isNull()) return false;
        qint64 total = 0;
        for (int i = 0; i < expected.size(); ++i)
            total += qAbs(int(image.constBits()[i]) - int(uchar(expected.at(i))));
        const auto error = total / double(width * height * 3);
        if (error > 8.) {
            qWarning() << "Incorrect display matrix" << flag << "mean absolute error" << error;
            return false;
        }
    }
    // Eight-bit H.264 is not necessarily SDR BT.709. Tag the bitstream
    // itself as Display P3 so both decoders see the same primaries.
    EditClip p3;
    p3.path = dir.filePath("display-p3.mp4");
    p3.sourceDurationMs = p3.endMs = 1000;
    if (!ffmpeg({"-i", source, "-c", "copy", "-bsf:v",
                 "h264_metadata=colour_primaries=12:transfer_characteristics=1:matrix_coefficients=1",
                 p3.path})) return false;
    QString failure;
    if (!settled(timeline, p3, 0, CanvasMode::Fit, &failure).isNull() || !failure.contains("wide-gamut")) {
        qWarning() << "Expected the unsupported wide-gamut warning for Display P3, got" << failure;
        return false;
    }
    return true;
}

bool verifyReorderedFrames(const QTemporaryDir& dir)
{
    // Ten bars encode the source frame number. Hold five source ticks in
    // the slow region, then switch back to 60 fps right before a keyframe.
    // The software MPEG-4 encoder supports B frames even without NVENC.
    EditClip clip;
    clip.path = dir.filePath("reordered.mp4");
    clip.sourceDurationMs = 4000;
    clip.startMs = 111;
    clip.endMs = 3873;
    clip.timelineStartMs = 171;
    if (!ffmpeg({"-f", "lavfi", "-i", "nullsrc=size=320x180:rate=60:duration=4,"
                 "geq=lum='if(bitand(floor(N/pow(2,floor(X/32))),1),230,25)':cb=128:cr=128",
                 "-vf", "select='if(between(n,70,160),not(mod(n,5)),1)'", "-fps_mode", "vfr",
                 "-c:v", "mpeg4", "-q:v", "2", "-bf", "2", "-g", "30", "-sc_threshold", "1000000000",
                 clip.path})) return false;
    PausedTimeline timeline;
    const auto check = [&](int at) {
        const auto image = settled(timeline, clip, at);
        if (image.isNull()) return false;
        int id = 0;
        for (int bit = 0; bit < 10; ++bit)
            if (qGray(image.pixel(bit * 32 + 12, 86)) > 155) id |= 1 << bit;
        // Clip begins on timeline sample 10, source sample 7.
        const int source = at - 10 + 7;
        const int expected = source >= 70 && source <= 160 ? source - source % 5 : source;
        if (id != expected) {
            qWarning() << "Wrong VFR frame" << at << "expected" << expected << "got" << id
                       << "with effects" << (clip.look != ClipLook::Normal);
            return false;
        }
        return true;
    };
    for (int at : {161, 32, 162, 62, 163, 194, 164, 224, 165, 161})
        if (!check(at)) return false;
    if (!timeline.cacheHits()) return false;
    // A parked FX frame goes through the production compositor even on
    // machines with the fast decoder. That independent seek must agree.
    clip.look = ClipLook::Monochrome;
    return check(161) && check(32) && check(164);
}

bool verifyCacheRelease(const QTemporaryDir& dir)
{
    if (!ffmpeg({"-f", "lavfi", "-i", "color=s=320x180", "-frames:v", "1", "-vf",
                 "hwupload_cuda,scale_cuda=160:90:format=nv12", "-c:v", "h264_nvenc", "-f", "null", "-"})) {
        qInfo() << "Skipping GPU cache lifecycle check, CUDA/NVENC unavailable";
        return true;
    }
    const auto file = dir.filePath("long-gop.mp4");
    if (!ffmpeg({"-f", "lavfi", "-i", "testsrc2=size=1920x1080:rate=60:duration=4", "-c:v", "h264_nvenc",
                 "-preset", "p1", "-rc", "constqp", "-qp", "14", "-g", "120", file})) return false;
    SeekCache cache;
    cache.setEnabled(true);
    cache.consider(PreviewFileStamp::read(QFileInfo(file)));
    QEventLoop wait;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
        if (!cache.snapshot().isEmpty()) wait.quit();
    });
    poll.start(25);
    QTimer::singleShot(20000, &wait, &QEventLoop::quit);
    wait.exec();
    // Keep only the path. Holding a snapshot here would pin the folder.
    const auto path = cache.snapshot().value(file).preview.path;
    if (!QFileInfo::exists(path)) return false;
    cache.setEnabled(false);
    const bool removed = cache.snapshot().isEmpty() && !QFileInfo::exists(path);
    qInfo() << "GPU seek cache released on disable" << removed;
    return removed;
}
}

int verifyInteractiveFrames()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    // CazyCreativeTest uses an isolated, temporary settings store.
    QSettings().setValue("storage/primary", dir.path());
    QSettings().setValue("storage/reserveBytes", 0);
    int failures = 0;
    if (!verifyCrop(dir)) failures |= 2;
    if (!verifyDisplayMetadata(dir)) failures |= 4;
    if (!verifyReorderedFrames(dir)) failures |= 8;
    if (!verifyCacheRelease(dir)) failures |= 16;
    return failures;
}

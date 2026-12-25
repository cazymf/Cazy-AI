#include "storage_paths.h"
#include "studio_fx.h"
#include "video_export.h"

#include <QDebug>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>

namespace {
constexpr int width = 192, height = 108, stride = width * height;

bool ffmpeg(const QStringList& args, QByteArray* decoded = nullptr)
{
    QProcess ff;
    ff.start(VideoExport::ffmpegExecutable(), QStringList{"-nostdin", "-v", "error", "-y"} + args);
    if (!ff.waitForFinished(12000) || ff.exitCode() || ff.exitStatus() != QProcess::NormalExit) {
        qWarning() << "Vector fixture" << ff.readAllStandardError();
        return false;
    }
    if (decoded) *decoded = ff.readAllStandardOutput();
    return true;
}

QByteArray frames(EditClip clip, const QString& output, int fps, bool projectMotion, int first = 0, int count = 0)
{
    ExportSettings options{width, height, fps, 15, false};
    options.canvas = {width, height, fps};
    options.preview = count > 1;
    options.rangeStartMs = qRound64(first * 1000. / fps);
    options.rangeDurationMs = qRound64(count * 1000. / fps);
    if (projectMotion) {
        options.studioMotion = studioMotionPresets().value("Smooth").toObject();
        options.studioMotion.insert("enabled", true);
        options.studioMotion.insert("shutter", 330);
    } else {
        clip.velocityShutter = 330;
    }
    VideoExport job;
    QEventLoop loop;
    bool done = false, vector = false;
    QObject::connect(&job, &VideoExport::stageChanged, &loop, [&](const QString& stage) {
        vector |= stage.contains("Vector motion blur", Qt::CaseInsensitive);
    });
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool ok, const QString& message) {
        if (!ok) qWarning() << "Vector render" << message;
        done = ok;
        loop.quit();
    });
    QTimer::singleShot(18000, &job, &VideoExport::cancel);
    job.start({clip}, output, options);
    if (job.isRunning()) loop.exec();
    QByteArray pixels;
    if (!done || !vector || !ffmpeg({"-xerror", "-i", output, "-an", "-fps_mode", "passthrough",
            "-pix_fmt", "gray", "-f", "rawvideo", "-"}, &pixels)
        || pixels.size() % stride || (count && pixels.size() != count * stride))
        return {};
    return pixels;
}

double center(const QByteArray& pixels, int index)
{
    if ((index + 1) * stride > pixels.size()) return -1;
    const auto* data = reinterpret_cast<const uchar*>(pixels.constData()) + index * stride;
    int total = 0, count = 0;
    for (int y = 30; y < 78; ++y)
        for (int x = 0; x < width; ++x)
            if (data[y * width + x] > 155) { total += x; ++count; }
    return count >= 300 ? double(total) / count : -1;
}

bool compare(const QString& name, const EditClip& clip, const QTemporaryDir& dir,
             int first, int count, bool projectMotion = false, int fps = 60)
{
    const auto whole = frames(clip, dir.filePath("whole.mp4"), fps, projectMotion);
    const auto part = frames(clip, dir.filePath("range.mp4"), fps, projectMotion, first, count);
    if (whole.isEmpty() || part.isEmpty()) return false;
    double peak = 0;
    for (int i = 0; i < count; ++i) {
        const double expected = center(whole, first + i), actual = center(part, i);
        if (actual < 0 || expected < 0 || std::abs(actual - expected) > 1.) {
            qWarning() << name << "shifted at" << first + i << "expected" << expected << "got" << actual;
            return false;
        }
        peak = qMax(peak, std::abs(actual - expected));
    }
    qInfo() << "Vector cadence" << name << count << "frames, peak error" << peak << "px";
    return count < 15 || center(part, count - 1) - center(part, 0) > 3;
}

bool cancellationKeepsPreviousRender(EditClip clip, const QTemporaryDir& dir)
{
    QFile previous(dir.filePath("whole.mp4"));
    if (!previous.open(QIODevice::ReadOnly)) return false;
    const auto original = previous.readAll();
    previous.close();
    clip.velocityShutter = 330;
    VideoExport job;
    QEventLoop loop;
    bool requested = false, stopped = false;
    QObject::connect(&job, &VideoExport::progressChanged, &loop, [&](int value) {
        if (!requested && value > 0 && value < 70) {
            requested = true;
            job.cancel();
        }
    });
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool ok, const QString& message) {
        stopped = !ok && message.contains("cancel", Qt::CaseInsensitive);
        loop.quit();
    });
    QTimer::singleShot(18000, &job, &VideoExport::cancel);
    ExportSettings options{width, height, 60, 15, false};
    options.canvas = {width, height, 60};
    job.start({clip}, previous.fileName(), options);
    if (job.isRunning()) loop.exec();
    return requested && stopped && !job.isRunning() && !original.isEmpty()
        && previous.open(QIODevice::ReadOnly) && previous.readAll() == original;
}
}

int verifyVectorClock()
{
    const auto primary = qEnvironmentVariable("CAZY_TEST_PRIMARY");
    QString error;
    if (!primary.isEmpty() && !saveCazyStorageConfig({primary, {}, 0}, error)) {
        qWarning() << error;
        return 1;
    }
    QProcess probe;
    probe.start(studioMotionPython(), {"-B", "-c", "import cv2, numpy"});
    if (!probe.waitForFinished(10000) || probe.exitCode() || probe.exitStatus() != QProcess::NormalExit) {
        qWarning() << "Vector Motion requires Python with OpenCV and NumPy";
        return 77;
    }
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    EditClip clip;
    clip.path = dir.filePath("target.mkv");
    clip.sourceDurationMs = 1200;
    clip.endMs = 800;
    const auto source = [&](int fps) {
        return ffmpeg({"-f", "lavfi", "-i", QString("nullsrc=s=192x108:r=%1:d=1.2,"
            "geq=lum='if(between(Y,22,85)*lte(abs(X-(32+5*N)),19),226,46)':cb=105:cr=150").arg(fps),
            "-an", "-c:v", "ffv1", "-pix_fmt", "yuv420p", clip.path});
    };
    // A 25 Hz source sampled at 60 Hz was one source frame ahead at +1
    // and +13 after the 333 ms seek in both motion entry points.
    if (!source(25)) return 2;
    if (!compare("clip shutter", clip, dir, 20, 15)) return 3;
    if (!compare("Studio shutter", clip, dir, 20, 15, true)) return 4;
    clip.velocity = {{0, .2}, {200, .2}, {300, 1.}, {800, 1.}};
    if (!compare("ramp", clip, dir, 20, 15)) return 5;
    clip.velocity.clear();
    clip.speed = .2;
    clip.endMs = 300;
    if (!compare("slow single frame", clip, dir, 33, 1)) return 6;
    clip.speed = .4;
    clip.motionInterpolation = true;
    clip.endMs = 800;
    if (!compare("optical + vector", clip, dir, 20, 15)) return 10;
    if (!cancellationKeepsPreviousRender(clip, dir)) return 11;
    clip = EditClip{};
    clip.path = dir.filePath("film.nut");
    clip.sourceDurationMs = 1200;
    clip.startMs = clip.sampleOffsetMs = 100;
    clip.timelineStartMs = 700;
    clip.endMs = 950;
    if (!source(24)) return 7;
    if (!compare("front trim", clip, dir, 21, 12, true, 24)) return 8;
    if (!compare("24 to 60 fps", clip, dir, 53, 21)) return 9;
    clip.startMs = 0;
    clip.timelineStartMs = 800;
    clip.sampleOffsetMs = -200;
    if (!compare("extend to source start", clip, dir, 23, 12, true, 24)) return 12;
    return 0;
}

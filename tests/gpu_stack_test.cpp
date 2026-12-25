#include "gl_transition_renderer.h"
#include "video_export.h"

#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>
#include <cmath>

namespace {
constexpr int width = 320, height = 180, frameBytes = width * height * 3;

bool ffmpeg(const QStringList& args, QByteArray* output = nullptr)
{
    QProcess tool;
    tool.start(VideoExport::ffmpegExecutable(), QStringList{"-v", "error", "-nostdin", "-xerror"} + args);
    if (!tool.waitForFinished(12000) || tool.exitStatus() != QProcess::NormalExit || tool.exitCode()) {
        qWarning() << "GPU stack media check failed" << tool.readAllStandardError();
        return false;
    }
    if (output) *output = tool.readAllStandardOutput();
    return true;
}

bool fixture(const QString& path, const QString& color, int tone)
{
    return ffmpeg({"-f", "lavfi", "-i", QString("color=c=%1:s=320x180:r=60:d=1").arg(color),
        "-f", "lavfi", "-i", QString("sine=frequency=%1:sample_rate=48000:duration=1").arg(tone),
        "-c:v", "ffv1", "-c:a", "pcm_s16le", path});
}

bool render(const QString& path, const QList<EditClip>& clips, const ExportSettings& settings, bool interrupt = false)
{
    VideoExport job;
    QEventLoop loop;
    bool success = false, interrupted = false;
    int shaderStage = 0;
    QObject::connect(&job, &VideoExport::stageChanged, &loop, [&](const QString& stage) {
        if (interrupt && stage.contains("CrossWarp") && ++shaderStage == 3) {
            // The first shader completed. Cancel while capturing the second.
            interrupted = true;
            job.cancel();
        }
    });
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool ok, const QString& message) {
        if (!ok && !interrupted) qWarning() << "GPU stack render failed" << message;
        success = interrupted ? !ok : ok;
        loop.quit();
    });
    QTimer::singleShot(18000, &job, &VideoExport::cancel);
    job.start(clips, path, settings);
    if (job.isRunning()) loop.exec();
    return success && interrupted == interrupt;
}

bool video(const QString& path, int frames, QByteArray& output)
{
    return ffmpeg({"-i", path, "-map", "0:v:0", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"}, &output)
        && output.size() == frames * frameBytes;
}

bool audioMatches(const QString& control, const QString& layered)
{
    auto read = [](const QString& path, QByteArray& samples) {
        return ffmpeg({"-i", path, "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "s16le", "-"}, &samples);
    };
    QByteArray a, b;
    if (!read(control, a) || !read(layered, b) || a.size() != b.size() || a.size() < 2 * 76800) return false;
    // Check all three windows independently so loss of sound under the
    // overlap cannot be hidden by the parts that do not use shaders.
    for (int start : {0, 28800, 48000}) {
        const int end = start == 0 ? 28800 : start == 28800 ? 48000 : 76800;
        qint64 level = 0, error = 0;
        for (int i = start; i < end; ++i) {
            const int source = qFromLittleEndian<qint16>(a.constData() + i * 2);
            const int sample = qFromLittleEndian<qint16>(b.constData() + i * 2);
            level += std::abs(source);
            error += std::abs(source - sample);
        }
        if (level < (end - start) * 250 || error > level / 25) return false;
    }
    return true;
}

bool inspect(const QByteArray& full, const QByteArray& crop)
{
    auto data = reinterpret_cast<const uchar*>(full.constData());
    auto shortData = reinterpret_cast<const uchar*>(crop.constData());
    auto pixel = [data](int frame, int x) { return data + frame * frameBytes + (90 * width + x) * 3; };
    for (int frame = 0; frame < 96; ++frame) {
        const auto* p = data + frame * frameBytes;
        int white = 0;
        for (int i = 0; i < frameBytes; i += 3)
            if (p[i] > 185 && p[i + 1] > 185 && p[i + 2] > 185) ++white;
        if (white < 200) return false;
    }
    // Red to blue in the background and blue to red inside the overlay.
    // CrossWarp reaches the right side first, with no pop at either edge.
    for (int frame : {0, 35, 36, 60, 61, 95}) {
        const int channel = frame < 60 ? 0 : 2;
        if (pixel(frame, 12)[channel] < 235 || pixel(frame, 160)[2 - channel] < 235) return false;
    }
    if (pixel(48, 12)[0] < 215 || pixel(48, 308)[2] < 215
        || pixel(48, 100)[2] < 130 || pixel(48, 220)[0] < 130) return false;
    for (int frame = 0; frame < 9; ++frame) {
        const auto* p = data + (48 + frame) * frameBytes;
        const auto* q = shortData + frame * frameBytes;
        int error = 0;
        for (int i = 0; i < frameBytes; ++i) error += std::abs(int(p[i]) - int(q[i]));
        if (error > 5 * frameBytes) return false;
    }
    return true;
}
} // namespace

int verifyGpuStack()
{
    QString error;
    GlTransitionRenderer device;
    if (!VideoExport::isAvailable() || !device.initialize(error)) {
        qWarning() << "Skipping GPU stack" << error;
        return 77;
    }
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    EditClip a;
    a.path = dir.filePath("red.mkv");
    a.endMs = a.sourceDurationMs = 1000;
    a.volume = .25;
    EditClip b = a;
    b.path = dir.filePath("blue.mkv");
    b.timelineStartMs = 600;
    b.transitionStyle = "gpu.CrossWarp";
    b.transitionMs = 400;
    if (!fixture(a.path, "red", 440) || !fixture(b.path, "blue", 660)) return 2;
    auto c = a, d = b;
    c.path = b.path;
    d.path = a.path;
    c.volume = d.volume = .75;
    c.transform.scale = d.transform.scale = .5;
    c.track = d.track = 1;
    EditClip title;
    title.title = "CAI";
    title.titleSize = 220;
    title.endMs = 1600;
    title.transform.y = -.32;
    title.track = 2;
    const QList<EditClip> stack{a, b, c, d, title};
    ExportSettings settings;
    settings.width = width;
    settings.height = height;
    settings.fps = 60;
    settings.canvas = {width, height, 60};
    settings.quality = 16;
    const auto control = dir.filePath("control.mp4");
    const auto layered = dir.filePath("layered.mp4");
    // Keep the same four mono tracks but remove all shader boundaries. A
    // segmented export must not seek the MKV audio anew for each window.
    auto uninterrupted = b;
    uninterrupted.transitionMs = 0;
    uninterrupted.transitionStyle.clear();
    c.track = d.track = -1;
    d.transitionMs = 0;
    d.transitionStyle.clear();
    if (!render(control, {a, uninterrupted, c, d}, settings) || !render(layered, stack, settings)) return 3;
    if (!audioMatches(control, layered)) return 4;
    QByteArray full, crop;
    if (!video(layered, 96, full)) return 5;
    settings.rangeStartMs = 800;
    settings.rangeDurationMs = 150;
    const auto excerpt = dir.filePath("excerpt.mp4");
    if (!render(excerpt, stack, settings) || !video(excerpt, 9, crop) || !inspect(full, crop)) return 6;
    settings.fps = settings.canvas.fps = 240;
    const auto fast = dir.filePath("fast.mp4");
    if (!render(fast, {a, b, title}, settings) || !video(fast, 36, crop)) return 7;

    QFile previous(dir.filePath("existing.mp4"));
    const QByteArray marker("keep original");
    if (!previous.open(QIODevice::WriteOnly) || previous.write(marker) != marker.size()) return 8;
    previous.close();
    if (!render(previous.fileName(), stack, settings, true)
        || !previous.open(QIODevice::ReadOnly) || previous.readAll() != marker) return 9;
    return 0;
}

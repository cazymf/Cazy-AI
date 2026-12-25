#include "edit_commands.h"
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

bool audio(const QString& path, QByteArray& samples)
{
    return ffmpeg({"-i", path, "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "s16le", "-"}, &samples);
}

// Flat colours conceal a second application of a geometric wipe. Choose
// checks that don't line up with the distance travelled in a single frame.
bool splitParity(const QTemporaryDir& dir, const QString& style, bool moving = false)
{
    const auto pattern = [&](bool second) {
        if (moving && second) {
            const auto path = dir.filePath(style + "-moving.mkv");
            return ffmpeg({"-f", "lavfi", "-i", "nullsrc=s=320x180:r=24:d=1.2,"
                "geq=lum='if(mod(floor((X+9*N)/17)+floor(Y/29),2),190,35)':cb='128':cr='128'",
                "-f", "lavfi", "-i", "sine=frequency=733:sample_rate=48000:duration=1.2",
                "-c:v", "ffv1", "-c:a", "pcm_s16le", path}) ? path : QString{};
        }
        QImage image(width, height, QImage::Format_RGB32);
        const QRgb color = second ? qRgb(26, 134, 235) : qRgb(235, 87, 24);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const bool bright = (x / 17 + y / 29) % 2 == int(second);
                image.setPixel(x, y, bright ? color : qRgb(24, 24, 36));
            }
        }
        const auto path = dir.filePath(second ? "pattern-b.png" : "pattern-a.png");
        return image.save(path) ? path : QString{};
    };
    EditClip a;
    a.path = pattern(false);
    a.endMs = a.sourceDurationMs = 1000;
    EditClip b = a;
    b.path = pattern(true);
    b.startMs = 200;
    b.endMs = b.sourceDurationMs = 1200;
    b.timelineStartMs = 600;
    b.transitionStyle = style;
    b.transitionMs = 400;
    if (a.path.isEmpty() || b.path.isEmpty()) return false;

    ExportSettings settings;
    settings.width = width;
    settings.height = height;
    settings.fps = 24;
    settings.canvas = {width, height, 24};
    settings.preferHardware = false;
    // Keep intermediate frames lossless and encode equal-length runs. A
    // short excerpt and a full export have different H.264 rate control.
    settings.studioEncodeProfile = "High";
    settings.quality = 14;
    const QList<EditClip> original{a, b};
    EditProject edited;
    edited.clips = original;
    // At 24 fps, 700 ms and 100 ms round to 17 and 2 frames separately,
    // but the original transition starts at frame 14, not 15. The first
    // two fragments also end before the 400 ms transition has completed.
    if (!splitClip(edited, 1, 700) || !splitClip(edited, 2, 850)) return false;
    // Keep the original fragmented transition test independent of any
    // lossless coalescing. The static image has no audio to affect.
    if (!moving) edited.clips[2].volume = .75;
    const auto compare = [&](const QString& name, int startMs, int durationMs, int count) {
        settings.rangeStartMs = startMs;
        settings.rangeDurationMs = durationMs;
        const auto base = dir.filePath(style + (moving ? "-moving-" : "-") + name);
        const auto control = base + "-original.mp4";
        const auto changed = base + "-edited.mp4";
        QByteArray expected, actual;
        if (!render(control, original, settings) || !video(control, count, expected)
            || !render(changed, edited.clips, settings) || !video(changed, count, actual)) return false;
        const auto* baseline = reinterpret_cast<const uchar*>(expected.constData());
        const auto* result = reinterpret_cast<const uchar*>(actual.constData());
        double peak = 0;
        for (int f = 0; f < count; ++f) {
            int error = 0;
            for (int i = 0; i < frameBytes; ++i)
                error += std::abs(int(*baseline++) - int(*result++));
            peak = qMax(peak, double(error) / frameBytes);
        }
        qInfo() << style << (moving ? "moving" : "static") << name << "peak frame RGB MAE" << peak;
        if (moving) {
            QByteArray a, b;
            if (!audio(control, a) || !audio(changed, b) || a.isEmpty() || a == QByteArray(a.size(), 0) || a != b)
                return false;
        }
        return peak < 2;
    };
    const bool whole = compare("split", 0, 0, 38);
    const bool excerpt = compare("split-excerpt", moving ? 750 : 625, 250, 6);
    if (moving) {
        // An actual edit on just one fragment must remain local.
        edited.clips[3].volume = 0;
        settings.rangeStartMs = 1125;
        const auto muted = dir.filePath(style + "-muted-tail.mp4");
        QByteArray samples;
        return whole && excerpt && render(muted, edited.clips, settings) && audio(muted, samples)
            && !samples.isEmpty() && samples == QByteArray(samples.size(), 0);
    }
    // Extend B to the left. Its original transition still starts at
    // 600 ms, so this earlier range should show only the first image.
    edited.clips = original;
    trimClip(edited.clips[1], 0, 1200, 400);
    const bool extension = compare("extended-in", 400, 150, 4);
    return whole && excerpt && extension;
}

bool audioMatches(const QString& control, const QString& layered)
{
    QByteArray a, b;
    if (!audio(control, a) || !audio(layered, b) || a.size() != b.size() || a.size() < 2 * 76800) return false;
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
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    if (!splitParity(dir, "slideleft")) return 10;
    if (!splitParity(dir, "slideleft", true)) return 12;
    QString error;
    GlTransitionRenderer device;
    if (!device.initialize(error)) {
        qWarning() << "Skipping GPU stack after CPU split check" << error;
        return 77;
    }
    if (!splitParity(dir, "gpu.CrossWarp")) return 11;
    if (!splitParity(dir, "gpu.CrossWarp", true)) return 13;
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

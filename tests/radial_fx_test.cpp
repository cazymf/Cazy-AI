#include "creative_tools.h"
#include "edit_commands.h"
#include "radial_fx.h"
#include "retime.h"
#include "video_export.h"

#include <QEventLoop>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <bit>
#include <cstring>
#include <limits>

namespace {
constexpr int w = 320, h = 180, fps = 24, bytes = w * h * 3;

bool makePlate(const QString& path, int hidden, int scale = 1)
{
    QImage image(w * scale, h * scale, QImage::Format_ARGB32);
    // An odd silhouette cuts through 4:2:0 blocks. Saturated hidden RGB
    // must not bleed into the visible edge during final downsampling.
    image.fill(qRgba(hidden, 0, hidden, 0));
    for (int y = 24 * scale; y < 148 * scale; ++y) {
        for (int x = 37 * scale; x < 277 * scale; ++x) {
            const bool light = x >= 101 * scale && x < 134 * scale && y >= 52 * scale && y < 88 * scale;
            const int v = light ? 255 : 38;
            image.setPixel(x, y, qRgba(v, v, v, x < 70 * scale ? 128 : 255));
        }
    }
    return image.save(path);
}

bool actionPlate(const QString& path, int hidden)
{
    QImage image(w, h, QImage::Format_ARGB32);
    image.fill(qRgba(hidden, 0, hidden, 0));
    for (int y = 9; y < h - 8; ++y) {
        for (int x = 13; x < w - 12; ++x) {
            if (x > 134 && x < 164 && y < 63) continue;
            const bool band = (x / 25 + y / 22) % 2;
            image.setPixel(x, y, qRgba(band ? 184 : 48, band ? 130 : 69, band ? 108 : 165, x < 69 ? 128 : 255));
        }
    }
    return image.save(path);
}

// Check the real graph before the predictive video encoder. Opaque and
// translucent pixels must retain every alpha byte. Held frames and both
// ends of the wave must be bit-identical, even on a high-contrast plate.
bool exactActionFrames(const QList<CreativeEffect>& action, const QString& source, const QString& directory)
{
    QString error;
    QStringList mask{"alphaextract"};
    const auto passes = radialGraph(action, mask, "raw", fps, 0, fps, directory, error).join(',');
    if (!error.isEmpty() || passes.count("program_opencl") != 3 || passes.count("hwupload") != 4
        || passes.count("hwdownload") != 1) return false;
    const auto filters = "[0:v]format=rgba,split=2[color][mask];[mask]" + mask.join(',')
        + "[alpha];[color]" + passes + "[filtered];[filtered][alpha]alphamerge,format=rgba";
    auto arguments = radialDeviceOptions(error);
    arguments += {"-v", "error", "-nostdin", "-xerror", "-loop", "1", "-framerate", QString::number(fps),
                  "-i", source, "-filter_complex", filters, "-frames:v", QString::number(fps),
                  "-f", "rawvideo", "-pix_fmt", "rgba", "pipe:1"};
    QProcess process;
    process.setWorkingDirectory(directory);
    process.start(VideoExport::ffmpegExecutable(), arguments);
    if (!process.waitForFinished(15000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        qWarning() << process.readAllStandardError();
        return false;
    }
    const auto raw = process.readAllStandardOutput();
    const QImage input = QImage(source).convertToFormat(QImage::Format_RGBA8888);
    const int stride = w * h * 4;
    if (input.size() != QSize(w, h) || raw.size() != stride * fps) return false;
    for (int i = 0; i < fps; ++i) {
        const auto* frame = reinterpret_cast<const uchar*>(raw.constData()) + i * stride;
        const bool held = (i > 4 && i < 9) || (i > 15 && i < 20);
        if (held && std::memcmp(frame, frame - stride, stride)) return false;
        if ((i < 4 || i >= 20) && std::memcmp(frame, input.constBits(), stride)) return false;
        for (int j = 3; j < stride; j += 4)
            if (frame[j] != input.constBits()[j]) return false;
        if (i == 4 || i == 15) {
            // Both effects leave the region around the off-center subject intact.
            for (int y = 88; y < 103; ++y) {
                const int start = (y * w + 111) * 4;
                if (std::memcmp(frame + start, input.constBits() + start, 16 * 4)) return false;
            }
        }
    }
    return true;
}

QByteArray render(const EditClip& clip, const QString& destination, bool excerpt = false, int readFrom = 0)
{
    ExportSettings options;
    options.width = w;
    options.height = h;
    options.fps = fps;
    options.canvas = {w, h, fps};
    options.preferHardware = false;
    options.quality = 0;
    if (readFrom) options.studioEncodeProfile = "High";
    if (excerpt) {
        options.rangeStartMs = 125;
        options.rangeDurationMs = 750;
    }
    VideoExport job;
    QEventLoop loop;
    bool ok = false;
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool success, const QString& message) {
        if (!success) qWarning() << "Radial export failed" << message;
        ok = success;
        loop.quit();
    });
    QTimer::singleShot(20000, &job, &VideoExport::cancel);
    job.start({clip}, destination, options);
    if (job.isRunning()) loop.exec();
    if (!ok) return {};

    QProcess ff;
    ff.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-xerror", "-i", destination,
        "-an", "-vf", QString("trim=start_frame=%1,setpts=PTS-STARTPTS").arg(readFrom),
        "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"});
    if (!ff.waitForFinished(10000) || ff.exitStatus() != QProcess::NormalExit || ff.exitCode()) return {};
    return ff.readAllStandardOutput();
}

double difference(const QByteArray& a, int ia, const QByteArray& b, int ib)
{
    const auto* pa = reinterpret_cast<const uchar*>(a.constData()) + ia * bytes;
    const auto* pb = reinterpret_cast<const uchar*>(b.constData()) + ib * bytes;
    qint64 sum = 0;
    for (int p = 0; p < bytes; ++p) sum += qAbs(pa[p] - pb[p]);
    return double(sum) / bytes;
}
} // namespace

// Shared with the impact suite. Exercise CPU styles even on a host which
// cannot upload a frame to an OpenCL GPU.
int radialTestDevice()
{
    QString error;
    auto options = radialDeviceOptions(error);
    if (!error.isEmpty()) return 10;
    options += {"-v", "error", "-nostdin", "-f", "lavfi", "-i", "color=s=32x32,format=rgba",
                "-vf", "hwupload,hwdownload,format=rgba", "-frames:v", "1", "-f", "null", "-"};
    QProcess probe;
    probe.start(VideoExport::ffmpegExecutable(), options);
    if (!probe.waitForFinished(10000) || probe.exitStatus() != QProcess::NormalExit) return 11;
    if (!probe.exitCode()) return 0;
    const auto reason = radialDeviceError(options, probe.readAllStandardError());
    if (reason.isEmpty()) return 12;
    qWarning() << reason;
    return 77;
}

int verifyRadialFx()
{
    const auto adapterIssue = radialDeviceError(
        {"opencl=cazyRadial:999.999,device_type=gpu", "cazyRadial"}, "No matching devices found.");
    const auto noGpu = radialDeviceError(
        {"opencl=cazyRadial:,device_type=gpu", "cazyRadial"}, "No matching devices found.");
    if (!adapterIssue.contains("CAZY_OPENCL_DEVICE") || !adapterIssue.contains("automatic selection")
        || noGpu.contains("CAZY_OPENCL_DEVICE") || !noGpu.contains("OpenCL GPU")
        || !radialDeviceError({"cpu"}, "No matching devices found.").isEmpty()) return 30;
    QTemporaryDir work;
    if (!work.isValid()) return 1;
    QString error;
    QStringList matte{"alphaextract"};
    const auto graph = [&](const QList<CreativeEffect>& group, qint64 start, qint64 count) {
        return radialGraph(group, matte, "test", fps, start, count, work.path(), error);
    };

    // At 24 fps these three independent pulses occupy frames 4..8, 9..14
    // and 15..19. Both the offset and the rounded millisecond clock matter.
    const CreativeEffect zoom{"blur.zoom", 35, {{0, 0}, {267, 35, "hold"}, {475, 0, "hold"}}, 100, .24, .57};
    const CreativeEffect spin{"blur.spin", -29, {{0, 0}, {475, -29, "hold"}, {725, 0, "hold"}}, 100, .18, .30};
    const CreativeEffect rays{"light.rays", 1, {{0, 0}, {725, 1, "hold"}, {933, 0, "hold"}}, 100, .18, .57};
    const QList<CreativeEffect> passes{zoom, spin, rays};
    if (graph(passes, 0, 4) != QStringList{"null"} || graph(passes, 20, 1000000) != QStringList{"null"}
        || matte != QStringList{"alphaextract"}) return 2;
    const CreativeEffect lines{"style.focus_lines", 75, {{0, 0}, {267, 75, "hold"}, {475, 0, "hold"}}, 100, .37, .53};
    const CreativeEffect wave{"distort.shockwave", 40, {{0, 0}, {475, 22, "hold"}, {683, 68}, {725, 100}}, 100, .37, .53};
    const CreativeEffect prism{"distort.prism", 85, {{0, 0}, {725, 85, "hold"}, {933, 0, "hold"}}, 100, .37, .53};
    const QList<CreativeEffect> action{lines, wave, prism};
    EditClip stock;
    stock.path = "source.mp4";
    stock.endMs = stock.sourceDurationMs = 1000;
    for (const auto& effect : action) {
        auto outOfRange = effect;
        outOfRange.value = 101;
        if (!creativeCanAnimate(effect.id) || !isRadialEffect(effect)
            || !validCreativeEffect(effect) || validCreativeEffect(outOfRange)
            || !executeCreativeAction(stock, {{"tool", effect.id}}, error)) return 20;
    }
    if (stock.creativeEffects != QList<CreativeEffect>{{"style.focus_lines", 58},
        {"distort.shockwave", 40}, {"distort.prism", 36}}) return 25;
    stock.creativeEffects = action;
    EditProject cut;
    cut.clips = {stock};
    if (!splitClip(cut, 0, 250)) return 26;
    auto& tail = cut.clips.last();
    trimClip(tail, 375, 900, 375);
    if (!retimeClip(cut, 1, .5, {}, 375, FollowMode::KeepPositions, error)) return 27;
    for (qsizetype i = 0; i < action.size(); ++i) {
        const auto& edited = cut.clips.last().creativeEffects.at(i);
        if (edited.centerX != action.at(i).centerX || edited.centerY != action.at(i).centerY) return 28;
        for (qint64 ms = 0; ms < 525; ++ms) {
            if (qAbs(creativeValueAt(edited, ms * 2) - creativeValueAt(action.at(i), 375 + ms)) > 1e-8)
                return 29;
        }
    }
    // A finished wave remains stopped even when a trimmed clip starts
    // past the end of the curve. It must not require a device or matte.
    if (graph(action, 0, 4) != QStringList{"null"} || graph(action, 20, 1000000) != QStringList{"null"}
        || graph({{"distort.shockwave", 100}}, 0, fps) != QStringList{"null"}
        || matte != QStringList{"alphaextract"}) return 21;
    auto invalid = zoom;
    invalid.centerX = std::numeric_limits<double>::quiet_NaN();
    if (!graph({invalid}, 0, fps).isEmpty() || error.isEmpty()
        || !graph({{"blur.zoom", 20, {{0, 0}, {500000, 20}}}}, 0, 12000).isEmpty()
        || error.isEmpty()) return 3;

    // A long constant lead consumes no per-frame storage. Check the float
    // bytes after PNG serialization, including words with zero alpha bytes.
    auto delayed = zoom;
    delayed.keyOffsetMs -= 1000000;
    const auto chain = graph({delayed, spin, rays}, 0, 1200000).join(',');
    if (chain.count("program_opencl") != 3 || chain.count("hwdownload") != 1 || matte.size() != 2)
        return 4;
    const auto image = QImage(work.filePath("radial_test_0.png")).convertToFormat(QImage::Format_RGBA8888);
    if (image.isNull() || image.width() > 32 || image.height() != 1) return 5;
    const auto word = [&](int index) { return qFromLittleEndian<quint32>(image.constBits() + 4 * index); };
    const auto phase = word(2);
    if (std::bit_cast<float>(word(0)) != float(zoom.centerX)
        || std::bit_cast<float>(word(1)) != float(zoom.centerY) || phase < 23990 || phase > 24004)
        return 6;
    for (int i = 3; i < image.width(); ++i) {
        const auto expected = creativeValueAt(delayed, qRound64((phase + i - 3) * 1000. / fps));
        if (std::bit_cast<float>(word(i)) != float(expected)) return 7;
    }

    if (!VideoExport::isAvailable()) return 77;
    const auto black = work.filePath("black.png"), magenta = work.filePath("magenta.png");
    if (!makePlate(black, 0) || !makePlate(magenta, 255)) return 8;
    EditClip clip;
    clip.path = black;
    clip.endMs = clip.sourceDurationMs = 1000;
    auto disabled = zoom;
    disabled.enabled = false;
    clip.creativeEffects = {{"style.flip"}, disabled};
    // Force an invalid adapter. A disabled or fully gated pass must not
    // request a GPU. This also covers vflip's negative matte stride.
    const auto saved = qgetenv("CAZY_OPENCL_DEVICE");
    qputenv("CAZY_OPENCL_DEVICE", "invalid");
    const auto baseline = render(clip, work.filePath("disabled.mp4"));
    if (saved.isNull()) qunsetenv("CAZY_OPENCL_DEVICE");
    else qputenv("CAZY_OPENCL_DEVICE", saved);
    if (baseline.size() != fps * bytes || uchar(baseline.at((109 * w + 110) * 3)) < 235
        || uchar(baseline.at((63 * w + 110) * 3)) > 53 || uchar(baseline.at((109 * w + 55) * 3)) > 28)
        return 9;

    if (const int device = radialTestDevice()) return device;

    clip.creativeEffects = {{"style.flip"}, zoom, spin, rays};
    const auto a = render(clip, work.filePath("dark.mp4"));
    clip.path = magenta;
    const auto b = render(clip, work.filePath("bright.mp4"));
    const auto crop = render(clip, work.filePath("crop.mp4"), true);
    if (a.size() != fps * bytes || b.size() != fps * bytes || crop.size() != 18 * bytes) return 13;
    // The CPU and GPU paths differ by a color conversion. Check baseline
    // fidelity separately from the exact timing within the same path.
    if (difference(a, 0, baseline, 0) > 1.2) return 14;
    for (int i = 0; i < fps; ++i) {
        const double changed = difference(a, i, a, 0);
        const double hidden = difference(a, i, b, i);
        const double excerpt = i >= 3 && i < 21 ? difference(b, i, crop, i - 3) : 0;
        const bool active = i >= 4 && i < 20;
        if ((active ? changed < 1.5 : changed > .2) || hidden > .1 || excerpt > .8) {
            qWarning() << "Radial frame, active, change, masked RGB, excerpt" << i << active << changed << hidden << excerpt;
            return 14;
        }
    }
    // A missing pass or a frozen output cannot satisfy the pulse test.
    if (difference(a, 4, a, 9) < 2 || difference(a, 9, a, 15) < 2) return 15;

    // Force two export jobs. The first has zero strength throughout. The
    // second uses the GPU, but starts with the identical zero-strength pose.
    // An incorrect 4:2:0 conversion produces a magenta pulse at frame 600.
    clip.endMs = clip.sourceDurationMs = 26000;
    clip.creativeEffects = {{"blur.zoom", 20, {{0, 0}, {25250, 0}, {25500, 35}, {26000, 0}}, 0, .24, .57}};
    const auto boundary = render(clip, work.filePath("boundary.mp4"), false, 598);
    if (boundary.size() != 26 * bytes || difference(boundary, 1, boundary, 2) > .15
        || difference(boundary, 2, boundary, 14) < 1.5) return 16;

    // Protect the matte during the initial resize too. A subsequent
    // animated camera changes dimensions, so weighting must happen first.
    clip.endMs = clip.sourceDurationMs = 1000;
    clip.creativeEffects = {{"camera.zoom", 0, {{0, 0}, {375, 15}, {1000, 0}}}, spin};
    const auto largeDark = work.filePath("large-dark.png"), largePink = work.filePath("large-pink.png");
    if (!makePlate(largeDark, 0, 2) || !makePlate(largePink, 255, 2)) return 17;
    clip.path = largeDark;
    const auto dark = render(clip, work.filePath("down-dark.mp4"));
    clip.path = largePink;
    const auto pink = render(clip, work.filePath("down-pink.mp4"));
    if (dark.size() != bytes * fps || pink.size() != bytes * fps) return 18;
    for (int i = 0; i < fps; ++i)
        if (difference(dark, i, pink, i) > .1) return 19;

    // Excite one pass at a time. The wave alone changes on frames 9..14
    // while both adjacent runs are intentionally held still.
    if (!actionPlate(black, 0) || !actionPlate(magenta, 255) || !exactActionFrames(action, black, work.path())) return 22;
    clip.creativeEffects = action;
    clip.path = black;
    const auto impacts = render(clip, work.filePath("impacts.mp4"));
    clip.path = magenta;
    const auto colored = render(clip, work.filePath("colored.mp4"));
    const auto trimmed = render(clip, work.filePath("trimmed.mp4"), true);
    if (impacts.size() != bytes * fps || colored.size() != bytes * fps || trimmed.size() != bytes * 18) return 23;
    for (int i = 0; i < fps; ++i) {
        const double change = difference(impacts, i, impacts, 0);
        const double hidden = difference(impacts, i, colored, i);
        const double excerpt = i >= 3 && i < 21 ? difference(colored, i, trimmed, i - 3) : 0;
        const double delta = i ? difference(impacts, i, impacts, i - 1) : 0;
        const bool active = i >= 4 && i < 20;
        const bool held = (i > 4 && i < 9) || (i > 15 && i < 20);
        if ((active ? change < 1.5 : change > 1.2) || hidden > .1 || excerpt > .8
            || (held ? delta > .2 : active && delta < 1.5)) {
            qWarning() << "Action GPU frame, change, masked RGB, excerpt, step" << i << change << hidden << excerpt << delta;
            return 24;
        }
    }
    return 0;
}

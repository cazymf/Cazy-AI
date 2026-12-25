#include "creative_tools.h"
#include "radial_fx.h"
#include "video_export.h"

#include <QEventLoop>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <bit>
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

int verifyRadialFx()
{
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

    auto options = radialDeviceOptions(error);
    if (!error.isEmpty()) return 10;
    options += {"-v", "error", "-nostdin", "-f", "lavfi", "-i", "color=s=32x32,format=rgba",
                "-vf", "hwupload,hwdownload,format=rgba", "-frames:v", "1", "-f", "null", "-"};
    QProcess probe;
    probe.start(VideoExport::ffmpegExecutable(), options);
    if (!probe.waitForFinished(10000) || probe.exitStatus() != QProcess::NormalExit) return 11;
    if (probe.exitCode()) {
        const auto reason = radialDeviceError(options, probe.readAllStandardError());
        if (reason.isEmpty()) return 12;
        qWarning() << reason;
        return 77;
    }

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
    return 0;
}

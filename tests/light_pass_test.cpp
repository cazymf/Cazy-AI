#include "creative_tools.h"
#include "impact_fx.h"
#include "video_export.h"

#include <QEventLoop>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

namespace {
constexpr int w = 320, h = 180, fps = 24, stride = w * h * 3;

// The two inputs look identical. Only RGB under fully transparent pixels differs.
bool makePlate(const QString& path, int hidden)
{
    QImage image(w, h, QImage::Format_ARGB32);
    image.fill(qRgba(hidden, hidden, hidden, 0));
    for (int y = 30; y < 126; ++y) {
        for (int x = 32; x < 152; ++x) {
            const int v = x >= 88 && x < 116 && y >= 64 && y < 92 ? 255 : 37;
            image.setPixel(x, y, qRgba(v, v, v, x < 48 ? 128 : 255));
        }
    }
    return image.save(path);
}

QByteArray render(const EditClip& clip, const QString& path, bool excerpt)
{
    ExportSettings settings;
    settings.width = w;
    settings.height = h;
    settings.fps = fps;
    settings.canvas = {w, h, fps};
    settings.preferHardware = false;
    settings.quality = 0;
    if (excerpt) {
        settings.rangeStartMs = 125;
        settings.rangeDurationMs = 625;
    }
    VideoExport job;
    QEventLoop loop;
    bool success = false;
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool ok, const QString& message) {
        if (!ok) qWarning() << "Light pass export failed" << message;
        success = ok;
        loop.quit();
    });
    QTimer::singleShot(15000, &job, &VideoExport::cancel);
    job.start({clip}, path, settings);
    if (job.isRunning()) loop.exec();
    if (!success) return {};

    QProcess ffmpeg;
    ffmpeg.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-xerror", "-i", path,
        "-an", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"});
    if (!ffmpeg.waitForFinished(12000) || ffmpeg.exitStatus() != QProcess::NormalExit || ffmpeg.exitCode()) {
        qWarning() << "Light pass decode failed" << ffmpeg.readAllStandardError();
        return {};
    }
    return ffmpeg.readAllStandardOutput();
}

int level(const QByteArray& frames, int n, int x, int y)
{
    const auto* frame = reinterpret_cast<const uchar*>(frames.constData()) + n * stride;
    int sum = 0;
    for (int row = y; row < y + 8; ++row)
        for (int col = x; col < x + 3; ++col)
            sum += frame[(row * w + col) * 3];
    return sum / 24;
}
} // namespace

int verifyLightPass()
{
    // At 24 fps, the rounded source clock reaches 167 ms exactly on frame 4.
    const CreativeEffect pulse{"light.bloom", 1, {{0, 0}, {267, 1, "hold"}, {475, 0, "hold"},
        {600, 1, "hold"}, {725, 0, "hold"}}, 100};
    QStringList mask{"alphaextract"};
    const auto bypass = [&](const CreativeEffect& effect, int first, int count) {
        return glowGraph(effect, mask, "test", h, fps, first, count) == QStringList{"null"}
            && mask == QStringList{"alphaextract"};
    };
    if (!bypass({"light.streak", 0}, 0, fps) || !bypass(pulse, 0, 4)
        || !bypass(pulse, 9, 3) || !bypass(pulse, 15, 9)) return 1;
    if (!glowGraph({"light.bloom", -1}, mask, "test", h, fps, 0, 1).isEmpty()) return 2;
    if (!VideoExport::isAvailable()) return 77;

    QTemporaryDir dir;
    const auto black = dir.filePath("black.png"), white = dir.filePath("white.png");
    if (!dir.isValid() || !makePlate(black, 0) || !makePlate(white, 255)) return 3;
    EditClip clip;
    clip.path = black;
    clip.endMs = clip.sourceDurationMs = 1000;
    auto streak = pulse;
    streak.id = "light.streak";
    clip.creativeEffects = {{"style.mirror"}, pulse, {"style.flip"}, streak};
    const auto a = render(clip, dir.filePath("black.mp4"), false);
    clip.path = white;
    const auto b = render(clip, dir.filePath("white.mp4"), false);
    const auto excerpt = render(clip, dir.filePath("excerpt.mp4"), true);
    if (a.size() != fps * stride || b.size() != fps * stride || excerpt.size() != 15 * stride) return 4;
    for (int i = 0; i < fps; ++i) {
        const bool active = creativeValueAt(pulse, qRound64(i * 1000. / fps)) > 0;
        const int edge = level(a, i, 168, 60);
        const int other = level(b, i, 168, 60);
        const int glow = level(b, i, 201, 98);
        const int half = level(b, i, 279, 64);
        const int clear = level(b, i, 110, 70);
        const int crop = i >= 3 && i < 18 ? level(excerpt, i - 3, 201, 98) : glow;
        if (qAbs(edge - 37) > 6 || qAbs(edge - other) > 4 || qAbs(half - 18) > 5 || clear > 4
            || (active ? glow < 70 : qAbs(glow - 37) > 8) || qAbs(crop - glow) > 8) {
            qWarning() << "Light pass frame, active, edges, half, clear, glow, excerpt"
                       << i << active << edge << other << half << clear << glow << crop;
            return 5;
        }
    }
    return 0;
}

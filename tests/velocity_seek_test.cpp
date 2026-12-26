#include "video_export.h"
#include <QDebug>
#include <QEventLoop>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>

namespace {
constexpr int width = 192, height = 108, frameBytes = width * height;
bool ffmpeg(QStringList args, QByteArray* bytes = nullptr)
{
    QProcess tool;
    tool.start(VideoExport::ffmpegExecutable(), QStringList{"-nostdin", "-v", "error", "-y"} + args);
    if (!tool.waitForFinished(15000) || tool.exitCode() || tool.exitStatus() != QProcess::NormalExit) {
        qWarning() << "Seek fixture failed" << tool.readAllStandardError();
        return false;
    }
    if (bytes) *bytes = tool.readAllStandardOutput();
    return true;
}

bool samples(const EditClip& clip, const QString& target, int at, int count, QByteArray& pixels, bool preview)
{
    VideoExport job;
    QEventLoop loop;
    bool ok = false;
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool success, const QString& msg) {
        if (!success) qWarning() << "Preview seek failed" << msg;
        ok = success;
        loop.quit();
    });
    QTimer::singleShot(12000, &job, &VideoExport::cancel);
    ExportSettings settings{width, height, 60, 14, false};
    settings.preview = preview;
    settings.canvas = {width, height, 60};
    settings.rangeStartMs = qRound(at * 1000. / 60);
    settings.rangeDurationMs = qRound(count * 1000. / 60);
    job.start({clip}, target, settings);
    if (job.isRunning()) loop.exec();
    return ok && ffmpeg({"-i", target, "-map", "0:v:0", "-pix_fmt", "gray", "-f", "rawvideo", "-"}, &pixels)
        && !pixels.isEmpty() && pixels.size() % frameBytes == 0 && (!count || pixels.size() == count * frameBytes);
}

double marker(const QByteArray& pixels, int frame)
{
    if ((frame + 1) * frameBytes > pixels.size()) return -1;
    const auto* data = reinterpret_cast<const uchar*>(pixels.constData()) + frame * frameBytes;
    int total = 0, count = 0;
    for (int y = 26; y < 82; ++y)
        for (int x = 0; x < width; ++x)
            if (data[y * width + x] > 155) { total += x; ++count; }
    return count >= 300 ? double(total) / count : -1;
}
}

int verifyVelocitySeek()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    EditClip clip;
    clip.path = dir.filePath("source.mkv");
    clip.sourceDurationMs = 1200;
    clip.endMs = 800;
    if (!ffmpeg({"-f", "lavfi", "-i", "nullsrc=size=192x108:rate=25:duration=1.2,"
        "geq=lum='if(between(Y,20,87)*lte(abs(X-22-5*N),12),229,45)':cb=128:cr=128",
        "-c:v", "ffv1", "-g", "1", clip.path})) return 2;
    const auto compare = [&](const QString& label, QList<QPair<int,int>> ranges) {
        QByteArray reference;
        if (!samples(clip, dir.filePath("reference.mp4"), 0, 0, reference, false)) return false;
        for (const auto [at, count] : ranges) {
            QByteArray portion;
            if (!samples(clip, dir.filePath("range.mp4"), at, count, portion, count != 1)) return false;
            for (int i = 0; i < count; ++i) {
                const auto expected = marker(reference, at + i);
                const auto actual = marker(portion, i);
                if (expected < 0 || actual < 0 || std::abs(expected - actual) > 1.0) {
                    qWarning() << label << "seek mismatch at frame" << at + i << "of" << count
                        << "expected" << expected << "got" << actual;
                    return false;
                }
            }
        }
        return true;
    };
    clip.velocity = {{0, .2}, {200, .2}, {300, 1}, {800, 1}};
    if (!compare("20 percent burst", {{20, 1}, {20, 15}, {13, 4}, {57, 20}, {83, 9}})) return 3;
    clip.startMs = 80;
    if (!compare("trimmed burst", {{8, 1}, {20, 15}, {43, 8}})) return 4;
    clip.velocity = {{0, .1}, {400, .1}, {800, 1.5}};
    if (!compare("ten percent", {{5, 1}, {23, 1}, {48, 12}, {191, 14}})) return 5;
    clip.velocity.clear();
    clip.speed = .2;
    if (!compare("constant", {{7, 1}, {20, 15}, {32, 1}})) return 6;
    // Evaluating a clipped curve at its origin can return a source
    // timestamp one floating-point step above 211 ms. Neither trimming
    // nor starting a new render there should fail to parse a duration.
    clip.speed = 1.;
    clip.startMs = 211;
    clip.velocity = {{0, 1.25}, {333, .2}, {654, .2}, {968, 1.37}};
    for (bool flow : {false, true}) {
        clip.motionInterpolation = flow;
        QByteArray first;
        if (!samples(clip, dir.filePath("origin.mp4"), 0, 1, first, true)
            || std::abs(marker(first, 0) - 52.) > 1.0) return 7;
    }
    return 0;
}

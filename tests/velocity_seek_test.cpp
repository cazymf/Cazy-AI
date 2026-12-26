#include "video_export.h"
#include "retime.h"
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QSet>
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

bool verifySectionOutput(EditClip clip, const QTemporaryDir& dir)
{
    // One 25 fps source frame every 40 ms. The encoded white bar moves five
    // pixels each frame. A 400 ms hold at 20% must last 120 delivery frames.
    clip.startMs = 80;
    clip.endMs = 1080;
    const SpeedSection section{280, 680, 120, .2};
    QString error;
    if (!insertSpeedSection(clip, section, clip.velocity, error)) return false;
    EditProject original;
    original.canvas = {width, height, 60};
    original.media = {clip.path};
    original.clips = {clip};
    EditProject reopened;
    const auto projectFile = dir.filePath("ramp.cazyai");
    if (!original.save(projectFile, error) || !EditProject::load(projectFile, reopened, error)
        || reopened != original) return false;
    clip = reopened.clips.first();
    QByteArray native, optical;
    const auto nativeFile = dir.filePath("section-native.mp4");
    const auto flowFile = dir.filePath("section-flow.mp4");
    if (!samples(clip, nativeFile, 0, 0, native, false)) return false;
    clip.motionInterpolation = true;
    if (!samples(clip, flowFile, 0, 0, optical, false) || optical.size() != native.size()) return false;

    // Calculate every source marker's arrival independently of the editor
    // and setpts expression. Integrate 1/speed with a midpoint rule.
    const auto rate = [](int source) {
        if (source <= 160 || source >= 800) return 1.;
        if (source >= 280 && source <= 680) return .2;
        const double t = (source < 280 ? source - 160 : 800 - source) / 120.;
        return 1. - .8 * t * t * (3. - 2. * t);
    };
    QList<double> arrival{0.};
    for (int ms = 80; ms < 1080; ms += 40) {
        double duration = 0.;
        const double a = rate(ms), b = rate(ms + 40);
        for (int k = 0; k < 400; ++k) duration += .1 / (a + (b - a) * (k + .5) / 400.);
        arrival.append(arrival.last() + duration * .06);
    }
    const int count = int(native.size() / frameBytes);
    if (qAbs(count - arrival.last()) > 1. || qAbs(arrival.at(15) - arrival.at(5) - 120.) > .01)
        return false;
    QSet<int> nativeMarks, flowMarks;
    int source = 0, wrong = 0, absent = 0;
    double maxFlowError = 0.;
    for (int i = 0; i < count; ++i) {
        while (source + 1 < arrival.size() - 1 && qRound(arrival.at(source + 1)) <= i) ++source;
        const double actual = marker(native, i), smooth = marker(optical, i);
        if (actual < 0 || smooth < 0) ++absent;
        const double expected = 32. + 5. * source;
        if (qAbs(actual - expected) > 1.) {
            if (wrong < 4) qWarning() << "Unexpected source marker at" << i << expected << actual;
            ++wrong;
        }
        if (i >= qRound(arrival.at(5)) && i < qRound(arrival.at(15))) {
            nativeMarks.insert(qRound(actual));
            flowMarks.insert(qRound(smooth));
            const double target = 57. + (i - arrival.at(5)) * 5. / 12.;
            maxFlowError = qMax(maxFlowError, qAbs(smooth - target));
        }
        if (smooth < 30 || smooth > 154) ++wrong;
    }
    qInfo() << "Section output" << count << "frames," << wrong << "wrong markers," << absent << "absent,"
            << nativeMarks.size() << "native and" << flowMarks.size() << "flow positions. Maximum plateau error"
            << maxFlowError << "pixels.";
    if (const auto destination = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !destination.isEmpty()) {
        QDir folder(destination);
        const auto preserve = [&](const QString& sourceFile, const QString& name) {
            if (!QFile::copy(sourceFile, folder.filePath(name)))
                qWarning() << "Cannot save fixture" << name << "Use a new writable screenshots directory.";
        };
        preserve(nativeFile, "section-native.mp4");
        preserve(flowFile, "section-flow.mp4");
        preserve(clip.path, "section-source.mkv");
    }
    if (wrong || absent || nativeMarks.size() != 10 || flowMarks.size() < 22 || maxFlowError >= 5.)
        return false;
    // Confirm that independently requested ranges through the interpolated
    // section show the same motion as the delivered frames.
    const QList<QPair<int, int>> ranges{{14, 12}, {42, 1}, {81, 12}, {134, 12}};
    for (const auto [at, length] : ranges) {
        QByteArray portion;
        if (!samples(clip, dir.filePath("flow-range.mp4"), at, length, portion, length > 1)) return false;
        for (int j = 0; j < length; ++j) {
            const auto actual = marker(portion, j), expected = marker(optical, at + j);
            if (actual < 0 || qAbs(actual - expected) > 1.) {
                qWarning() << "Optical flow seek at" << at + j << "expected" << expected << "got" << actual;
                return false;
            }
        }
    }
    return true;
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
    if (!verifySectionOutput(clip, dir)) return 7;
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

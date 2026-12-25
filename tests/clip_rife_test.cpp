#include "storage_paths.h"
#include "video_export.h"

#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <cmath>

namespace {
constexpr int width = 320, height = 180, fps = 60;
constexpr auto frameBytes = width * height;

bool runTool(const QString& program, const QStringList& args, QByteArray* output = nullptr)
{
    QProcess process;
    process.start(program, args);
    if (!process.waitForFinished(20000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        qWarning().noquote() << program << process.errorString() << process.readAllStandardError();
        return false;
    }
    if (output)
        *output = process.readAllStandardOutput();
    return true;
}

bool makeSource(const QString& file)
{
    // Stream 0 is stereo with two timing markers. Stream 1 is a moving square
    // on a 25 Hz clock. The second shot changes background and reverses direction.
    return runTool(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
        "nullsrc=size=320x180:rate=25:duration=1.6,"
        "geq=lum='if(between(Y,44,130)*lte(abs(X-if(lt(N,20),38+12*N,276-12*(N-20))),29),"
        "227,if(lt(N,20),37,120))':cb='128':cr='128'",
        "-f", "lavfi", "-i", "aevalsrc='0.3*sin(2*PI*517*t)*(between(t,0.30,0.36)+between(t,0.87,0.97))':s=48000:d=1.6",
        "-map", "1:a", "-map", "0:v", "-c:v", "ffv1", "-pix_fmt", "yuv420p", "-c:a", "pcm_s16le", "-ac", "2", file});
}

bool render(const EditClip& clip, const ExportSettings& settings, const QString& path, bool abort = false)
{
    VideoExport exporter;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &exporter, &VideoExport::cancel);
    bool success = false, workerStarted = false, vectorAfterRife = false, requestedCancel = false;
    QString detail;
    int progress = -1;
    QObject::connect(&exporter, &VideoExport::stageChanged, &loop, [&](const QString& stage) {
        if (stage.contains("RIFE frame generation", Qt::CaseInsensitive))
            workerStarted = true;
        if (workerStarted && stage.contains("Vector motion blur", Qt::CaseInsensitive))
            vectorAfterRife = true;
    });
    QObject::connect(&exporter, &VideoExport::progressChanged, &loop, [&](int percent) {
        progress = percent;
        if (abort && workerStarted && percent > 0 && percent < 70 && !requestedCancel) {
            requestedCancel = true;
            exporter.cancel();
        }
    });
    QObject::connect(&exporter, &VideoExport::finished, &loop, [&](bool ok, const QString& message) {
        success = ok;
        detail = message;
        loop.quit();
    });
    timeout.start(90000);
    exporter.start({clip}, path, settings);
    if (exporter.isRunning())
        loop.exec();
    if (!timeout.isActive() || !workerStarted || success == abort || exporter.isRunning()
        || (!abort && vectorAfterRife != (clip.velocityShutter > 0))
        || (abort ? !requestedCancel || !detail.contains("cancel", Qt::CaseInsensitive) : progress != 100)) {
        qWarning().noquote() << "Clip RIFE export" << path << detail << "worker" << workerStarted
                             << "vector pass" << vectorAfterRife << "progress" << progress << "cancel requested" << requestedCancel;
        return false;
    }
    return true;
}

// Independent analytic oracle for the edited rate curve. Source rate grows
// linearly with source time, so source position grows exponentially with local time.
const double reach600 = 1000 + std::log(5.) * 250;
double sourceMs(double t, bool ramp)
{
    if (!ramp || t <= 1000)
        return 200 + .2 * t;
    if (t < reach600)
        return 400 + 50 * std::expm1((t - 1000) / 250);
    if (t < reach600 + 400)
        return 600 + t - reach600;
    return 1000 + 500 * std::expm1((t - reach600 - 400) / 500);
}

bool checkAudio(const QString& file, int frames, int offsetMs, bool ramp)
{
    QByteArray audio;
    if (!runTool(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-xerror", "-i", file,
            "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "s16le", "-"}, &audio))
        return false;
    const auto samples = audio.size() / 2;
    if (std::abs(samples - frames * 800) > 1024) {
        qWarning() << "Incorrect audio length in samples" << samples << frames * 800;
        return false;
    }
    for (double marker : {650., reach600 + 320}) {
        if ((!ramp && marker > 1000) || marker < offsetMs || marker >= offsetMs + frames * 1000. / fps)
            continue;
        double energy = 0, weighted = 0;
        for (qsizetype i = 0; i < samples; ++i) {
            const double time = offsetMs + i / 48.;
            if (std::abs(time - marker) > 370)
                continue;
            const double value = qFromLittleEndian<qint16>(audio.constData() + i * 2);
            energy += value * value;
            weighted += time * value * value;
        }
        // Time stretching and AAC distribute the impulse over adjacent samples.
        const double error = energy > 0 ? weighted / energy - marker : 0;
        if (energy < 1e8 || std::abs(error) > 1000. / fps) {
            qWarning() << "Missing or displaced audio marker" << file << marker << "ms, energy" << energy
                       << "offset" << error << "ms";
            return false;
        }
        qInfo() << "Audio marker" << marker << "ms, offset" << error << "ms";
    }
    return true;
}

bool checkVideo(const QString& file, int frames, int offsetMs, bool ramp)
{
    QByteArray meta, pixels;
    if (!runTool(VideoExport::ffprobeExecutable(), {"-v", "error", "-select_streams", "v:0",
            "-show_entries", "stream=width,height,avg_frame_rate", "-of", "json", file}, &meta)
        || !runTool(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-xerror", "-i", file,
            "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt", "gray", "-f", "rawvideo", "-"}, &pixels))
        return false;
    const auto streams = QJsonDocument::fromJson(meta).object().value("streams").toArray();
    if (streams.isEmpty() || streams.first().toObject().value("width").toInt() != width
        || streams.first().toObject().value("height").toInt() != height
        || streams.first().toObject().value("avg_frame_rate").toString() != "60/1"
        || pixels.size() != frames * frameBytes) {
        qWarning() << "RIFE video metadata or frame count mismatch" << meta << pixels.size() / frameBytes << frames;
        return false;
    }

    double worst = 0;
    for (int frame = 0; frame < frames; ++frame) {
        const double time = sourceMs(offsetMs + frame * 1000. / fps, ramp);
        const bool second = time >= 800;
        // Hold the previous exposure at cuts and the last frame at the trim.
        const double native = qMin(time / 40, ramp ? (second ? 34. : 19.) : 14.);
        const double expected = second ? 276 - 12 * (native - 20) : 38 + 12 * native;
        const auto* data = reinterpret_cast<const uchar*>(pixels.constData() + frame * frameBytes);
        int count = 0, sum = 0;
        for (int p = 0; p < frameBytes; ++p) {
            if (data[p] > 186) {
                sum += p % width;
                ++count;
            }
        }
        const double center = count ? sum / double(count) : -1;
        const int background = data[10 * width + 10];
        worst = qMax(worst, std::abs(center - expected));
        if (count < 4000 || count > 6200 || std::abs(background - (second ? 121 : 24)) > 10 || worst > 2.25) {
            qWarning() << "RIFE position, cut or exposure mismatch" << file << "frame" << frame << "source ms" << time
                       << "center" << center << "expected" << expected << "background" << background << "area" << count;
            return false;
        }
    }
    qInfo() << "Clip RIFE" << frames << "frames, local start" << offsetMs << "ms, peak error" << worst << "px";
    return checkAudio(file, frames, offsetMs, ramp);
}
}

int verifyClipRife(bool withRadial)
{
    const auto primary = qEnvironmentVariable("CAZY_TEST_PRIMARY");
    if (primary.isEmpty())
        return 77;
    QString error;
    if (!saveCazyStorageConfig({primary, {}, 0}, error)) {
        qWarning().noquote() << error;
        return 1;
    }
    QTemporaryDir dir(QDir(qEnvironmentVariable("CAZY_TEST_EXPORT_ROOT", QDir::tempPath()))
        .filePath("CazyClipRife-XXXXXX"));
    if (!dir.isValid())
        return 1;
    EditClip clip;
    clip.path = dir.filePath("moving target.nut");
    if (!makeSource(clip.path))
        return 1;
    clip.sourceDurationMs = 1600;
    clip.startMs = 200;
    clip.endMs = 600;
    clip.speed = .2;
    clip.motionInterpolation = true;
    clip.rifeInterpolation = true;
    ExportSettings settings{width, height, fps, 15, false};
    settings.canvas = {width, height, fps};
    if (withRadial) {
        extern int radialTestDevice();
        if (const auto rc = radialTestDevice()) return rc;
        // RIFE and Vector Motion produce lossless Matroska intermediates.
        // Exercise two separate OpenCL frame synchronizers, with enough
        // strength to keep both active without moving the measured center.
        clip.creativeEffects = {{"blur.zoom", .6}, {"distort.prism", 1.}};
        clip.speed = 1.;
        clip.endMs = 1400;
        clip.velocity = {{0, .2}, {400, .2}, {600, 1.}, {1000, 1.}, {1400, 1.8}};
        const auto full = dir.filePath("radial-ramp.mp4");
        if (!render(clip, settings, full) || !checkVideo(full, 126, 0, true)) return 1;
        clip.timelineStartMs = 300;
        clip.velocityShutter = 180;
        settings.rangeStartMs = 1500;
        settings.rangeDurationMs = 700;
        const auto range = dir.filePath("radial-vector-range.mp4");
        if (!render(clip, settings, range) || !checkVideo(range, 42, 1200, true)) return 1;
        return 0;
    }
    const auto slow = dir.filePath("slow.mp4");
    if (!render(clip, settings, slow) || !checkVideo(slow, 120, 0, false))
        return 1;

    clip.endMs = 1400;
    clip.speed = 1.;
    clip.velocity = {{0, .2}, {400, .2}, {600, 1.}, {1000, 1.}, {1400, 1.8}};
    const auto ramp = dir.filePath("ramp.mp4");
    if (!render(clip, settings, ramp) || !checkVideo(ramp, 126, 0, true))
        return 1;

    clip.timelineStartMs = 300;
    settings.preview = true;
    settings.rangeStartMs = 1500;
    settings.rangeDurationMs = 700;
    const auto range = dir.filePath("range.mp4");
    if (!render(clip, settings, range) || !checkVideo(range, 42, 1200, true))
        return 1;

    // A second processing pass must treat the pre-retimed file as 1x timeline footage.
    settings.preview = false;
    clip.velocityShutter = 180;
    const auto vector = dir.filePath("vector.mp4");
    if (!render(clip, settings, vector) || !checkVideo(vector, 42, 1200, true))
        return 1;

    // Cancel mid-worker while replacing an existing render. Publication must be atomic.
    QFile previous(slow);
    if (!previous.open(QIODevice::ReadOnly))
        return 1;
    const auto bytes = previous.readAll();
    previous.close();
    clip.timelineStartMs = 0;
    clip.velocityShutter = 0;
    settings.rangeStartMs = settings.rangeDurationMs = 0;
    if (!render(clip, settings, slow, true) || !previous.open(QIODevice::ReadOnly) || previous.readAll() != bytes)
        return 1;
    return 0;
}

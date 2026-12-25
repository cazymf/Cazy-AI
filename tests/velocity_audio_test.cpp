#include "storage_paths.h"
#include "video_export.h"

#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtEndian>
#include <cmath>

namespace {
bool ffmpeg(const QStringList& args, QByteArray* output = nullptr)
{
    QProcess process;
    process.start(VideoExport::ffmpegExecutable(), QStringList{"-nostdin", "-v", "error", "-xerror"} + args);
    if (!process.waitForFinished(20000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        qWarning() << "Speed audio fixture" << process.readAllStandardError();
        return false;
    }
    if (output) *output = process.readAllStandardOutput();
    return true;
}

enum class Mode { Managed, Missing, Unsupported, FailDuringStretch, RampWithoutTool };

bool verifyRange(const QString& path, EditClip clip, Mode mode)
{
    // Five percent of a trimmed twenty-second source, positioned off zero.
    ExportSettings settings{160, 90, 60, 20, false};
    settings.preview = true;
    settings.rangeStartMs = clip.timelineStartMs + qRound64(8000 / clip.speed);
    settings.rangeDurationMs = qRound64(1000 / clip.speed);
    if (mode == Mode::RampWithoutTool)
        clip.velocity = {{clip.startMs, .2}, {clip.endMs, .25}};

    VideoExport exporter;
    QEventLoop loop;
    bool success = false, fallback = false, prepared = false, injected = false;
    qint64 peakBytes = 0;
    QString detail;
    QObject::connect(&exporter, &VideoExport::stageChanged, &loop, [&](const QString& stage) {
        if (stage.contains("FFmpeg atempo"))
            fallback = true;
        if (!stage.contains("Aligning pitch-preserved audio"))
            return;
        prepared = true;
        // This test uses a private storage root. Check the actual decoded
        // PCM length before the stretch pass removes it.
        const QDir root(cazyTempDirectory());
        for (const auto& name : root.entryList({".CazyAI-export-*"}, QDir::Dirs | QDir::Hidden)) {
            const QDir active(root.filePath(name));
            peakBytes = qMax(peakBytes, QFileInfo(active.filePath("pcm-source-0.wav")).size());
            if (mode == Mode::FailDuringStretch)
                injected = active.mkdir("velocity-audio-0.wav");
        }
    });
    QObject::connect(&exporter, &VideoExport::finished, &loop, [&](bool ok, const QString& message) {
        success = ok;
        detail = message;
        loop.quit();
    });
    QTimer::singleShot(25000, &exporter, &VideoExport::cancel);
    exporter.start({clip}, path, settings);
    if (exporter.isRunning()) loop.exec();
    if (mode == Mode::RampWithoutTool)
        return !success && !fallback && detail.contains("Rubber Band") && !QFile::exists(path);
    if (!success || fallback != (mode != Mode::Managed) || injected != (mode == Mode::FailDuringStretch)
        || prepared != (mode == Mode::Managed || mode == Mode::FailDuringStretch)
        || (prepared && (peakBytes < 48000 * 8 || peakBytes > 2 * 48000 * 8))) {
        qWarning() << "Velocity audio prepass" << detail << prepared << fallback << injected << peakBytes;
        return false;
    }

    QByteArray audio;
    if (!ffmpeg({"-i", path, "-map", "0:a:0", "-ac", "2", "-ar", "48000", "-f", "s16le", "-"}, &audio))
        return false;
    const auto count = audio.size() / 4;
    if (std::abs(count - settings.rangeDurationMs * 48) > 1024) return false;
    // The right channel's pilot should retain its pitch while the left
    // channel carries independent calibration pulses.
    int crossings = 0;
    for (int i = 24000; i < 72000; ++i)
        if (qFromLittleEndian<qint16>(audio.constData() + 4 * i - 2) <= 0
            && qFromLittleEndian<qint16>(audio.constData() + 4 * i + 2) > 0)
            ++crossings;
    double worst = 0;
    for (const int ms : {250, 750}) {
        const auto expected = ms / clip.speed;
        double energy = 0, weighted = 0;
        for (qsizetype i = 0; i < count; ++i) {
            const auto delta = i / 48. - expected;
            if (std::abs(delta) > 500) continue;
            const double value = qFromLittleEndian<qint16>(audio.constData() + 4 * i);
            energy += value * value;
            weighted += delta * value * value;
        }
        if (energy < 1e8) return false;
        worst = qMax(worst, std::abs(weighted / energy));
    }
    qInfo() << "5% crop" << clip.speed << "fallback" << fallback << "PCM bytes" << peakBytes
            << "pilot Hz" << crossings << "peak marker error ms" << worst;
    return fallback ? worst < 200 : (std::abs(crossings - 997) <= 4 && worst < (clip.speed < .2 ? 35 : 1000. / 60));
}
}

int verifyVelocityAudio()
{
    const auto primary = qEnvironmentVariable("CAZY_TEST_PRIMARY");
    if (primary.isEmpty()) return 77;
    const auto install = QDir(primary).filePath("Dependencies/RubberBand");
    if (!QFileInfo(QDir(install).filePath("rubberband.exe")).isFile()) return 77;

    QTemporaryDir dir(QDir(qEnvironmentVariable("CAZY_TEST_EXPORT_ROOT", QDir::tempPath()))
        .filePath("CazyVelocityAudio-XXXXXX"));
    QString error;
    if (!dir.isValid() || !saveCazyStorageConfig({dir.path(), {}, 0}, error)) {
        qWarning() << error;
        return 1;
    }
    EditClip clip;
    clip.path = dir.filePath("audio clock.wav");
    clip.track = -1;
    clip.sourceDurationMs = 20400;
    clip.startMs = 200;
    clip.endMs = 20200;
    clip.timelineStartMs = 300;
    if (!ffmpeg({"-f", "lavfi", "-i",
        "aevalsrc='0.25*sin(2*PI*517*t)*(between(t,8.42,8.48)+between(t,8.92,8.98))|"
        "0.08*sin(2*PI*997*t)':s=48000:d=20.4", "-c:a", "pcm_s16le", clip.path}))
        return 1;

    // Expose the real installation via PATH only inside this test process.
    // Neither the installed utility nor the user's settings are changed.
    const auto saved = qgetenv("PATH");
    const auto restore = qScopeGuard([&] { qputenv("PATH", saved); });
    auto paths = qEnvironmentVariable("PATH").split(QDir::listSeparator());
    paths.removeIf([](const QString& path) {
        return QFileInfo(QDir(path).filePath("rubberband.exe")).isFile();
    });
    const auto base = paths.join(QDir::listSeparator()).toLocal8Bit();
    qputenv("PATH", (install + QDir::listSeparator()).toLocal8Bit() + base);
    clip.speed = .2;
    if (!verifyRange(dir.filePath("slow.mp4"), clip, Mode::Managed)) return 2;
    clip.speed = .15;
    if (!verifyRange(dir.filePath("very-slow.mp4"), clip, Mode::Managed)) return 3;
    clip.speed = .2;
    if (!verifyRange(dir.filePath("stretch-failed.mp4"), clip, Mode::FailDuringStretch)) return 4;

    qputenv("PATH", base);
    if (!verifyRange(dir.filePath("missing.mp4"), clip, Mode::Missing)) return 5;
    if (!verifyRange(dir.filePath("ramp.mp4"), clip, Mode::RampWithoutTool)) return 6;
    // A different CLI at the managed path cannot report a supported
    // Rubber Band version. It must never be asked to stretch the source.
    const auto folder = dir.filePath("Dependencies/RubberBand");
    if (!QDir().mkpath(folder)
        || !QFile::copy(VideoExport::ffprobeExecutable(), QDir(folder).filePath("rubberband.exe"))
        || !verifyRange(dir.filePath("unsupported.mp4"), clip, Mode::Unsupported)) return 7;
    return 0;
}

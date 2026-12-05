#include "music_analysis.h"
#include "audio_decode.h"
#include "storage_paths.h"
#include "video_export.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
bool run(QProcess& process, const QString& binary, const QStringList& args, int timeout,
    QPromise<MusicAnalysisResult>& job)
{
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    process.start(binary, args);
    if (!process.waitForStarted(5000))
        return false;
    QElapsedTimer elapsed;
    elapsed.start();
    while (process.state() != QProcess::NotRunning && !process.waitForFinished(150)) {
        if (job.isCanceled() || elapsed.elapsed() >= timeout) {
            process.kill();
            process.waitForFinished(5000);
            return false;
        }
    }
    return !job.isCanceled() && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}
}

MusicAnalysisResult analyzeMusic(const EditClip& clip, QPromise<MusicAnalysisResult>& job)
{
    const auto config = cazyStorageConfig();
    const auto python = QDir(config.primary).filePath("Dependencies/CopilotAudio/Scripts/python.exe");
    if (config.primary.isEmpty() || !QFileInfo(python).isFile())
        return {{}, "Install the local Copilot Audio provider in the primary workspace."};
    if (clip.path.isEmpty() || clip.endMs - clip.startMs < 1000 || clip.endMs - clip.startMs > 1'200'000)
        return {{}, "Choose a source-backed selection between one second and 20 minutes."};
    auto temp = cazyTempDirectory();
    if (temp.isEmpty())
        temp = QDir::tempPath();
    QTemporaryDir scratch(QDir(temp).filePath("cazy-music-XXXXXX"));
    if (!scratch.isValid())
        return {{}, "Could not create a music analysis workspace."};
    const auto pcm = scratch.filePath("audio.wav");
    const auto script = scratch.filePath("analyze_music.py");
    if (!QFile::copy(":/copilot/analyze_music.py", script))
        return {{}, "Could not prepare the music analysis script."};

    job.setProgressRange(0, 3);
    QProcess decoder;
    const auto duration = clip.endMs - clip.startMs;
    if (!run(decoder, VideoExport::ffmpegExecutable(),
        QStringList{"-nostdin", "-v", "error", "-ss", QString::number(clip.startMs / 1000.0, 'f', 3),
         "-i", resolveCazyAsset(clip.path, config), "-t", QString::number(duration / 1000.0, 'f', 3),
         "-map", "0:a:0", "-vn"} + stereoDecodeArguments(resolveCazyAsset(clip.path, config))
            + QStringList{"-ac", "1", "-ar", "22050", "-c:a", "pcm_f32le", pcm}, 90'000, job))
        return {{}, "Could not decode audio from the selected clip. " + decoder.errorString()
            + " " + QString::fromUtf8(decoder.readAllStandardError()).simplified().right(450)};

    job.setProgressValue(1);
    QProcess tracker;
    auto env = QProcessEnvironment::systemEnvironment();
    const auto cache = QDir(cazyCacheDirectory()).filePath("MusicAnalysis");
    if (QDir().mkpath(cache))
        env.insert("NUMBA_CACHE_DIR", QDir::toNativeSeparators(cache));
    tracker.setProcessEnvironment(env);
    if (!run(tracker, python, {"-I", script, pcm}, 180'000, job))
        return {{}, "Local beat analysis did not finish. " + QString::fromUtf8(tracker.readAllStandardError()).simplified().right(480)};
    job.setProgressValue(2);
    const auto json = QJsonDocument::fromJson(tracker.readAllStandardOutput()).object();
    ClipMusic music;
    music.bpm = json.value("bpm").toDouble(-1);
    const auto read = [&json, &clip, duration](const QString& kind, QList<qint64>& times) {
        const auto entries = json.value(kind);
        if (!entries.isArray() || entries.toArray().size() > ClipMusic::maxMarkers)
            return false;
        qint64 previous = -1;
        for (const auto& entry : entries.toArray()) {
            const auto stamp = entry.toInteger(-1);
            if (stamp <= previous)
                return false;
            if (stamp < duration)
                times.append(clip.startMs + stamp);
            previous = stamp;
        }
        return true;
    };
    if (!(music.bpm >= 0 && music.bpm <= 400)
        || !read("beats", music.beats) || !read("transients", music.transients) || !read("bassHits", music.bassHits))
        return {{}, "The analysis provider returned invalid marker data."};
    if (music.beats.isEmpty() && music.transients.isEmpty() && music.bassHits.isEmpty())
        return {{}, "No rhythmic events were detected in this clip."};
    job.setProgressValue(3);
    return {music, {}};
}

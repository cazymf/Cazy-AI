#include "lyrics_analysis.h"
#include "audio_decode.h"
#include "storage_paths.h"
#include "video_export.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
QString runStage(const QString& program, const QStringList& args, const QString& scratch,
    int timeout, QPromise<LyricsAnalysisResult>& job)
{
    if (job.isCanceled())
        return "Cancelled.";
    QProcess process;
    process.setWorkingDirectory(scratch);
    auto environment = QProcessEnvironment::systemEnvironment();
    const auto ffmpegPath = QFileInfo(VideoExport::ffmpegExecutable()).absolutePath();
    environment.insert("PATH", ffmpegPath + QDir::listSeparator() + environment.value("PATH"));
    environment.insert("PYTHONUTF8", "1");
    process.setProcessEnvironment(environment);
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* details) {
        details->flags |= CREATE_NO_WINDOW;
    });
#endif
    process.setStandardOutputFile(QProcess::nullDevice());
    process.start(program, args);
    if (!process.waitForStarted(5000))
        return process.errorString();
    QElapsedTimer elapsed;
    elapsed.start();
    QByteArray diagnostics;
    while (process.state() != QProcess::NotRunning) {
        process.waitForFinished(100);
        diagnostics = (diagnostics + process.readAllStandardError()).right(1000);
        if (job.isCanceled() || elapsed.elapsed() >= timeout) {
            process.kill();
            process.waitForFinished(5000);
            return job.isCanceled() ? "Cancelled." : "The local worker timed out.";
        }
    }
    if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0)
        return {};
    const auto detail = QString::fromUtf8(diagnostics).simplified();
    return detail.isEmpty() ? QString("The local worker exited with code %1.").arg(process.exitCode()) : detail;
}

QString modelDirectory(const CazyStorageConfig& config, const QString& name, const QString& file)
{
    for (const auto& root : {config.secondary, config.primary}) {
        if (root.isEmpty())
            continue;
        const auto dir = QDir(root).filePath("ModelLibrary/" + name);
        if (QFileInfo(QDir(dir).filePath(file)).isFile())
            return dir;
    }
    return {};
}

QString seconds(qint64 ms) { return QString::number(ms / 1000.0, 'f', 3); }
}

LyricsAnalysisResult analyzeLyrics(const EditClip& clip, qint64 sourceIn, qint64 sourceOut, bool isolateVocals,
    QPromise<LyricsAnalysisResult>& job)
{
    if (clip.path.isEmpty() || sourceIn < clip.startMs || sourceOut > clip.endMs
        || sourceOut - sourceIn < 1000 || sourceOut - sourceIn > 180'000)
        return {{}, "Select an audio range between one second and three minutes."};
    const auto config = cazyStorageConfig();
    const QDir primary(config.primary);
    const auto whisper = config.primary.isEmpty() ? QStandardPaths::findExecutable("whisper-cli")
        : QStandardPaths::findExecutable("whisper-cli", {primary.filePath("Dependencies/Whisper/Release"),
            primary.filePath("Dependencies/Whisper")});
    const QString modelName = "ggml-large-v3-turbo-q5_0.bin";
    const auto modelRoot = modelDirectory(config, "Whisper", modelName);
    if (whisper.isEmpty() || modelRoot.isEmpty())
        return {{}, "The local Whisper runtime or model is missing from managed storage."};
    const auto demucs = primary.filePath("Dependencies/Demucs/Scripts/python.exe");
    const auto demucsRoot = modelDirectory(config, "Demucs", "955717e8-8726e21a.th");
    if (isolateVocals && (config.primary.isEmpty() || !QFileInfo(demucs).isFile()
        || demucsRoot.isEmpty() || !QFileInfo(QDir(demucsRoot).filePath("htdemucs.yaml")).isFile()))
        return {{}, "Install the local Demucs vocal model, or ask to transcribe the selected audio without vocal separation."};
    const auto temp = cazyTempDirectory();
    QTemporaryDir scratch(QDir(temp.isEmpty() ? QDir::tempPath() : temp).filePath("cazy-lyrics-XXXXXX"));
    if (!scratch.isValid())
        return {{}, "Could not open local lyrics scratch storage."};
    const auto ffmpeg = VideoExport::ffmpegExecutable();
    const auto duration = sourceOut - sourceIn;
    job.setProgressRange(0, 4);
    auto error = runStage(ffmpeg, QStringList{"-nostdin", "-v", "error", "-ss", seconds(sourceIn), "-protocol_whitelist", "file",
        "-i", resolveCazyAsset(clip.path, config), "-t", seconds(duration), "-map", "0:a:0", "-vn"}
            + stereoDecodeArguments(resolveCazyAsset(clip.path, config))
            + QStringList{"-ac", isolateVocals ? "2" : "1",
        "-ar", isolateVocals ? "44100" : "16000", "-c:a", "pcm_s16le", isolateVocals ? "mix.wav" : "speech.wav"},
        scratch.path(), 90'000, job);
    if (!error.isEmpty())
        return {{}, "Could not decode the selected audio. " + error};
    job.setProgressValue(1);
    if (isolateVocals) {
        error = runStage(demucs, {"-I", "-m", "demucs", "--repo", demucsRoot, "-n", "htdemucs", "-d", "cuda",
            "--two-stems", "vocals", "--shifts", "0", "--float32", "--out", "stems", "mix.wav"},
            scratch.path(), 600'000, job);
        if (!error.isEmpty())
            return {{}, "Local vocal separation failed. " + error};
        error = runStage(ffmpeg, {"-nostdin", "-v", "error", "-i", "stems/htdemucs/mix/vocals.wav",
            "-ac", "1", "-ar", "16000", "-c:a", "pcm_s16le", "speech.wav"}, scratch.path(), 90'000, job);
        if (!error.isEmpty())
            return {{}, "Could not prepare the isolated vocal stem. " + error};
    }
    job.setProgressValue(2);
    error = runStage(whisper, {"-np", "-m", QDir(modelRoot).filePath(modelName), "-f", "speech.wav", "-l", "auto",
        "-ml", "1", "-sow", "-oj", "-of", "words"}, scratch.path(), 600'000, job);
    if (!error.isEmpty())
        return {{}, "Local word transcription failed. " + error};
    job.setProgressValue(3);
    QFile transcript(scratch.filePath("words.json"));
    if (!transcript.open(QIODevice::ReadOnly) || transcript.size() > 4 * 1024 * 1024)
        return {{}, "Whisper did not return a readable word timing file."};
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(transcript.readAll(), &parse);
    const auto segments = document.object().value("transcription");
    if (parse.error != QJsonParseError::NoError || !segments.isArray())
        return {{}, "Whisper returned invalid word timings."};
    static const QRegularExpression letters(QStringLiteral("\\p{L}"));
    QJsonArray words;
    qint64 lastEnd = clip.timelineStartMs;
    for (const auto& value : segments.toArray()) {
        const auto segment = value.toObject();
        const auto text = segment.value("text").toString().simplified();
        const auto offsets = segment.value("offsets").toObject();
        const auto from = offsets.value("from").toInteger(-1);
        const auto to = qMin(duration, offsets.value("to").toInteger(-1));
        if (text.isEmpty() || text.startsWith('[') || text.startsWith('(') || !letters.match(text).hasMatch()
            || from < 0 || to <= from)
            continue;
        const auto start = qMax(lastEnd, clip.timelineStartMs + qRound64(clip.localTimeForSource(sourceIn + from)));
        const auto end = clip.timelineStartMs + qRound64(clip.localTimeForSource(sourceIn + to));
        if (end - start < 24)
            continue;
        if (words.size() >= maxLyricWords)
            return {{}, "Too many timed words for one proposal. Select a shorter range."};
        words.append(QJsonObject{{"text", text.left(80)}, {"startMs", start}, {"endMs", end}});
        lastEnd = end;
    }
    if (words.isEmpty())
        return {{}, "No usable words were detected in this audio range."};
    job.setProgressValue(4);
    return {std::move(words), {}};
}


QList<int> matchLyricCues(const QList<LyricCue>& cues, const QJsonArray& transcript)
{
    QList<int> matches(cues.size(), -1);
    if (cues.isEmpty() || cues.size() > maxLyricWords || transcript.size() > maxLyricWords)
        return matches;
    const auto normalize = [](const QString& text) {
        static const QRegularExpression punctuation("[^\\p{L}\\p{N}]");
        auto normalized = text.normalized(QString::NormalizationForm_KC).toCaseFolded();
        return normalized.remove(punctuation);
    };
    QStringList cueText, spokenText;
    for (const auto& cue : cues) cueText.append(normalize(cue.text));
    for (const auto& entry : transcript) spokenText.append(normalize(entry.toObject().value("text").toString()));

    const auto columns = transcript.size() + 1;
    const auto cell = [columns](qsizetype row, qsizetype column) { return row * columns + column; };
    QList<int> scores((cues.size() + 1) * columns, 0);
    QList<char> direction(scores.size(), 0);
    for (qsizetype i = 1; i <= cues.size(); ++i) {
        for (qsizetype j = 1; j < columns; ++j) {
            const auto here = cell(i, j);
            const auto up = scores[cell(i - 1, j)];
            const auto left = scores[cell(i, j - 1)];
            scores[here] = qMax(up, left);
            direction[here] = up >= left ? 'u' : 'l';
            const auto word = transcript.at(j - 1).toObject();
            const auto start = word.value("startMs").toInteger(-1);
            const auto end = word.value("endMs").toInteger(-1);
            const auto drift = qAbs(start - cues.at(i - 1).startMs);
            if (start < 0 || end <= start || drift > 2500 || cueText.at(i - 1).isEmpty()
                || cueText.at(i - 1) != spokenText.at(j - 1))
                continue;
            // Prioritize matching words, then choose the closest timing when a word repeats.
            const auto match = scores[cell(i - 1, j - 1)] + 1'000'000 - int(drift);
            if (match > scores[here]) {
                scores[here] = match;
                direction[here] = 'm';
            }
        }
    }
    auto i = cues.size();
    auto j = transcript.size();
    while (i > 0 && j > 0) {
        switch (direction[cell(i, j)]) {
        case 'm': matches[--i] = int(--j); break;
        case 'u': --i; break;
        default: --j; break;
        }
    }
    return matches;
}

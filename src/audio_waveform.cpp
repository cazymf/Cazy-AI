#include "audio_waveform.h"
#include "audio_decode.h"
#include "video_export.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QtEndian>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

QList<float> readAudioWaveform(const QString& path, qint64 inMs, qint64 outMs)
{
    const auto ffmpeg = VideoExport::ffmpegExecutable();
    const auto sampleCount = (outMs - inMs) * 2;
    const int buckets = int(qMin<qint64>(180, sampleCount));
    if (path.isEmpty() || ffmpeg.isEmpty() || inMs < 0 || buckets < 1)
        return {};
    QProcess process;
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    process.start(ffmpeg, QStringList{"-hide_banner", "-v", "error", "-nostdin", "-ss", QString::number(inMs / 1000.0, 'f', 3),
        "-protocol_whitelist", "file", "-i", path, "-t", QString::number((outMs - inMs) / 1000.0, 'f', 3),
        "-map", "0:a:0", "-vn"} + stereoDecodeArguments(path) + QStringList{"-ac", "1", "-ar", "2000", "-c:a", "pcm_s16le", "-f", "s16le", "-"});
    if (!process.waitForStarted(3000))
        return {};
    QElapsedTimer elapsed;
    elapsed.start();
    QList<float> peaks(buckets, 0.0f);
    qint64 sample = 0;
    QByteArray pcm;
    do {
        process.waitForReadyRead(100);
        pcm += process.readAllStandardOutput();
        qsizetype offset = 0;
        for (; offset + 1 < pcm.size() && sample < sampleCount; offset += 2, ++sample) {
            const auto level = qAbs(int(qFromLittleEndian<qint16>(pcm.constData() + offset))) / 32768.0f;
            const auto bucket = ((sample + 1) * buckets - 1) / sampleCount;
            peaks[bucket] = qMax(peaks.at(bucket), level);
        }
        if (sample >= sampleCount)
            pcm.clear();
        else
            pcm.remove(0, offset);
    } while (process.state() != QProcess::NotRunning && elapsed.elapsed() < 20'000);
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(1000);
        return {};
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 && sample > 0 ? peaks : QList<float>{};
}

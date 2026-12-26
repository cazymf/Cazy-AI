#include "audio_waveform.h"
#include "edit_project.h"
#include "video_export.h"

#include <QElapsedTimer>
#include <QProcess>
#include <cmath>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

QList<float> readAudioWaveform(const QString& path, qint64 inMs, qint64 outMs, int columns,
                               const std::function<bool()>& cancelled)
{
    const auto ffmpeg = VideoExport::ffmpegExecutable();
    if (path.isEmpty() || ffmpeg.isEmpty() || inMs < 0 || outMs <= inMs
        || outMs > EditProject::maxMediaMs || columns < 1 || (cancelled && cancelled()))
        return {};
    const auto sampleCount = (outMs - inMs) * 48;
    const int buckets = int(qMin<qint64>(qMin(columns, 2048), (outMs - inMs) * 2));
    // A mono fold-down hides opposite-phase audio. Measuring peaks *before*
    // reducing the data also retains transients above the old 1 kHz cut-off.
    // Four subwindows per column limit quantization at its edges. Cap each
    // at one second so long sources never produce enormous PCM packets.
    const auto window = qBound(1LL, sampleCount / (4 * buckets), 48000LL);
    const auto filter = QString("aresample=48000:async=1000:first_pts=0,atrim=end_sample=%1,"
                                "asetnsamples=n=%2:p=0,"
                                "astats=metadata=1:reset=1:measure_overall=Peak_level:measure_perchannel=none,"
                                "ametadata=print:key=lavfi.astats.Overall.Peak_level:file=-").arg(sampleCount).arg(window);
    QProcess process;
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    process.start(ffmpeg, {"-hide_banner", "-v", "error", "-nostdin", "-filter_threads", "1", "-threads", "2",
        "-ss", QString::number(inMs / 1000.0, 'f', 3), "-protocol_whitelist", "file", "-i", path,
        "-map", "0:a:0", "-vn", "-sn", "-dn", "-af", filter, "-f", "null", "-"});
    if (!process.waitForStarted(3000))
        return {};
    QElapsedTimer elapsed;
    elapsed.start();
    QList<float> peaks(buckets, 0.0f);
    qint64 sample = 0;
    const QByteArray prefix = "lavfi.astats.Overall.Peak_level=";
    do {
        process.waitForReadyRead(100);
        process.readAllStandardError();
        while (process.canReadLine()) {
            const auto line = process.readLine();
            if (!line.startsWith(prefix) || sample >= sampleCount) continue;
            bool valid = false;
            const auto db = line.mid(prefix.size()).trimmed().toDouble(&valid);
            if (valid && std::isfinite(db)) {
                const auto level = float(std::pow(10., qMin(db, 0.) / 20.));
                const auto midpoint = sample + qMin(window, sampleCount - sample) / 2;
                const auto bucket = midpoint * buckets / sampleCount;
                peaks[bucket] = qMax(peaks.at(bucket), level);
            }
            sample += window;
        }
    } while (process.state() != QProcess::NotRunning && elapsed.elapsed() < 20'000
             && (!cancelled || !cancelled()));
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(1000);
        return {};
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 && sample > 0
        && (!cancelled || !cancelled()) ? peaks : QList<float>{};
}

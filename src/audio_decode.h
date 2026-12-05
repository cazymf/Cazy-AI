#pragma once

#include "video_export.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

// Use only for simple audio decoding passes, before any time-based mixing.
// Mono and multichannel sources retain their normal FFmpeg downmix behavior.
inline QStringList stereoDecodeArguments(const QString& source)
{
    QProcess probe;
#ifdef Q_OS_WIN
    probe.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    probe.start(VideoExport::ffprobeExecutable(), {"-v", "error", "-protocol_whitelist", "file",
        "-select_streams", "a:0", "-show_entries", "stream=channels", "-of", "json", source});
    if (!probe.waitForFinished(5000)) {
        probe.kill();
        probe.waitForFinished(1000);
        return {};
    }
    if (probe.exitCode() != 0) return {};
    const auto streams = QJsonDocument::fromJson(probe.readAllStandardOutput()).object().value("streams").toArray();
    if (streams.isEmpty() || streams.first().toObject().value("channels").toInt() != 2) return {};
    return {"-af", "channelmap=map=0-FL|1-FR:channel_layout=stereo"};
}

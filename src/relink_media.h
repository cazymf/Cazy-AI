#pragma once

#include "edit_project.h"

#include <cmath>

// The same file can feed multiple trims and separate audio/video tracks.
// Validate their furthest source out points, never the retimed timeline length.
struct RelinkUse {
    qint64 videoEnd = 0, audioEnd = 0;
    void include(const EditClip& clip)
    {
        auto& end = clip.track < 0 ? audioEnd : videoEnd;
        end = qMax(end, clip.endMs);
    }
};

struct RelinkReview {
    QString error, warning;
    bool still = false;
    qint64 videoMs = 0, audioMs = 0;

    void apply(EditClip& clip, const QString& path) const
    {
        clip.path = path;
        const auto duration = clip.track < 0 ? audioMs : videoMs;
        // A still is unbounded. Unknown duration keeps the existing trim limit.
        // If the user explicitly kept a longer cut, never truncate that edit.
        if (still) clip.sourceDurationMs = 0;
        else if (duration > 0) clip.sourceDurationMs = qMax(clip.endMs, duration);
    }
};

inline RelinkReview reviewRelink(const RelinkUse& use, bool originalStill, bool replacementStill,
                                 const QJsonObject& probe)
{
    RelinkReview result;
    const auto format = probe.value("format").toObject();
    const auto name = format.value("format_name").toString();
    result.still = name.endsWith("_pipe") || name == "image2";
    // Match the stream selection in VideoExport. An album cover is not video.
    QJsonObject video, audio;
    for (const auto& entry : probe.value("streams").toArray()) {
        const auto stream = entry.toObject();
        const auto type = stream.value("codec_type").toString();
        if (video.isEmpty() && type == "video"
            && !stream.value("disposition").toObject().value("attached_pic").toInt()) video = stream;
        if (audio.isEmpty() && type == "audio") audio = stream;
    }
    if (video.isEmpty() && audio.isEmpty())
        result.error = "No readable video or audio stream was found. Choose a different media file.";
    else if (originalStill != result.still || replacementStill != result.still)
        result.error = originalStill ? "This source needs a still image." : "Choose a video or audio file instead of a still image.";
    else if (use.videoEnd && video.isEmpty())
        result.error = "A video track needs a video stream. Cover art cannot replace it.";
    else if (use.audioEnd && audio.isEmpty())
        result.error = "An audio track uses this source. Choose a file with audio.";
    if (!result.error.isEmpty() || result.still) return result;

    const auto milliseconds = [](double seconds) -> qint64 {
        if (!std::isfinite(seconds) || seconds <= 0) return 0;
        return qRound64(qMin(seconds * 1000., double(EditProject::maxMediaMs)));
    };
    const auto container = milliseconds(format.value("duration").toString().toDouble());
    QStringList issues;
    const auto check = [&](const QJsonObject& stream, qint64 end, const QString& type) -> qint64 {
        if (!end) return 0;
        // Frame counts and nominal FPS do not measure variable-rate video.
        auto measured = milliseconds(stream.value("duration").toString().toDouble());
        if (!measured) {
            // Matroska usually provides a per-track elapsed time as a tag.
            const auto parts = stream.value("tags").toObject().value("DURATION").toString().split(':');
            if (parts.size() == 3) {
                bool h, m, s;
                const int hours = parts[0].toInt(&h), minutes = parts[1].toInt(&m);
                const double seconds = parts[2].toDouble(&s);
                if (h && m && s && hours >= 0 && minutes >= 0 && minutes < 60 && seconds >= 0 && seconds < 60)
                    measured = milliseconds(3600. * hours + 60. * minutes + seconds);
            }
        }
        const auto length = measured ? measured : container;
        if (length && length < end)
            issues.append(QString("%1 ends at %2 s. The edits use it through %3 s.")
                .arg(type).arg(length / 1000., 0, 'f', 3).arg(end / 1000., 0, 'f', 3));
        else if (!measured && (!container || (!video.isEmpty() && !audio.isEmpty())))
            issues.append(QString("The %1 duration could not be verified.").arg(type.toLower()));
        return length;
    };
    result.videoMs = check(video, use.videoEnd, "Video");
    result.audioMs = check(audio, use.audioEnd, "Audio");
    if (!issues.isEmpty())
        result.warning = issues.join('\n') + "\nKeeping the cuts may freeze the last frame or leave silence.";
    return result;
}

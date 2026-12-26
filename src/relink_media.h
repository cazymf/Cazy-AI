#pragma once

#include "edit_project.h"

#include <cmath>

// The same file can feed multiple trims and separate audio/video tracks.
// Validate their furthest source out points, never the retimed timeline length.
struct RelinkUse {
    qint64 videoEnd = 0, audioEnd = 0;
    qint64 embeddedEnd = 0;
    bool embeddedEdits = false;
    void include(const EditClip& clip)
    {
        auto& end = clip.track < 0 ? audioEnd : videoEnd;
        end = qMax(end, clip.endMs);
        // Legacy projects do not record whether the missing video had a
        // soundtrack. An enabled picture can carry audio without a separate
        // audio event. Respect deliberate clip mutes and detached links.
        if (clip.track >= 0 && clip.builtInAudioEnabled() && clip.volume > 0.) {
            embeddedEnd = qMax(embeddedEnd, clip.endMs);
            embeddedEdits |= !clip.audioGainKeys.isEmpty() || clip.volume != 1. || clip.pan != 0.
                || clip.audioFadeInMs || clip.audioFadeOutMs || clip.music != ClipMusic{};
        }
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
    if (!audio.isEmpty()) result.audioMs = check(audio, qMax(use.audioEnd, use.embeddedEnd), "Audio");
    if (!issues.isEmpty())
        result.warning = issues.join('\n') + "\nKeeping the cuts may freeze the last frame or leave silence.";
    if (use.embeddedEnd && audio.isEmpty()) {
        if (!result.warning.isEmpty()) result.warning += '\n';
        result.warning += use.embeddedEdits
            ? "The replacement has no audio. The embedded audio edits will be preserved but silent."
            : "The replacement has no audio. If the missing video had sound, keeping these cuts will silence it.";
    }
    return result;
}

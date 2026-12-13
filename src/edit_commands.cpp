#include "edit_commands.h"
#include "creative_tools.h"

#include <QRegularExpression>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
void trimFade(qint64 oldDuration, const ClipFade& oldAnchor, qint64& editedDuration,
              ClipFade& editedAnchor, qint64 advance, qint64 newDuration)
{
    if (oldDuration != editedDuration) {
        editedAnchor = {};
        return;
    }
    auto fade = oldAnchor.withDefault(oldDuration);
    if (fade.spanMs == 0)
        return;
    fade.offsetMs = qBound(-EditProject::maxTimelineMs, fade.offsetMs + advance, EditProject::maxTimelineMs);
    editedDuration = qBound<qint64>(0, fade.spanMs - fade.offsetMs, newDuration);
    editedAnchor = fade.offsetMs == 0 && editedDuration == fade.spanMs ? ClipFade{} : fade;
}
}

ClipTransform transformAt(const EditClip& clip, qint64 timeMs)
{
    if (clip.keyframes.isEmpty())
        return clip.transform;
    const auto next = std::upper_bound(clip.keyframes.cbegin(), clip.keyframes.cend(), timeMs,
        [](qint64 time, const TransformKeyframe& key) { return time < key.timeMs; });
    if (next == clip.keyframes.cbegin())
        return next->transform;
    const auto& previous = *(next - 1);
    if (next == clip.keyframes.cend())
        return previous.transform;
    const auto& from = previous.transform;
    const auto& to = next->transform;
    const double weight = previous.ease.value(double(timeMs - previous.timeMs) / double(next->timeMs - previous.timeMs));
    return {std::lerp(from.x, to.x, weight), std::lerp(from.y, to.y, weight),
        std::lerp(from.scale, to.scale, weight), std::lerp(from.rotation, to.rotation, weight),
        std::lerp(from.opacity, to.opacity, weight)};
}

void preserveClipFades(const EditClip& previous, EditClip& edited)
{
    const auto inAdvance = qRound64(previous.localTimeForSource(edited.startMs));
    const auto outAdvance = qRound64(previous.localTimeForSource(previous.endMs) - previous.localTimeForSource(edited.endMs));
    const auto duration = edited.durationMs();
    trimFade(previous.fadeInMs, previous.videoInFade, edited.fadeInMs, edited.videoInFade, inAdvance, duration);
    trimFade(previous.fadeOutMs, previous.videoOutFade, edited.fadeOutMs, edited.videoOutFade, outAdvance, duration);
    trimFade(previous.audioFadeInMs, previous.audioInFade, edited.audioFadeInMs, edited.audioInFade, inAdvance, duration);
    trimFade(previous.audioFadeOutMs, previous.audioOutFade, edited.audioFadeOutMs, edited.audioOutFade, outAdvance, duration);
}

void trimClip(EditClip& clip, qint64 sourceInMs, qint64 sourceOutMs, qint64 startMs)
{
    const auto offset = qRound64(clip.localTimeForSource(sourceInMs));
    const auto duration = qRound64(clip.localTimeForSource(sourceOutMs) - clip.localTimeForSource(sourceInMs));
    if (!clip.keyframes.isEmpty()) {
        QList<TransformKeyframe> keys{{0, transformAt(clip, offset)}};
        for (const auto& key : clip.keyframes) {
            const auto shifted = key.timeMs - offset;
            if (shifted > 0 && shifted < duration)
                keys.append({shifted, key.transform, key.ease});
        }
        keys.append({duration, transformAt(clip, offset + duration)});
        for (int i = 0; i + 1 < keys.size(); ++i) {
            const auto a = keys[i].timeMs + offset, b = keys[i+1].timeMs + offset;
            const auto upper = std::upper_bound(clip.keyframes.cbegin(), clip.keyframes.cend(), a,
                [](qint64 time, const TransformKeyframe& key) { return time < key.timeMs; });
            if (upper == clip.keyframes.cbegin() || upper == clip.keyframes.cend()) continue;
            const auto& lower = *(upper - 1);
            const auto span = double(upper->timeMs - lower.timeMs);
            keys[i].ease = lower.ease.portion(qBound(0., (a-lower.timeMs)/span, 1.),
                qBound(0., (b-lower.timeMs)/span, 1.));
        }
        clip.keyframes = std::move(keys);
    }
    for (auto& effect : clip.creativeEffects)
        if (!effect.keys.isEmpty())
            effect.keyOffsetMs = qBound(-EditProject::maxTimelineMs, effect.keyOffsetMs + offset, EditProject::maxTimelineMs);
    auto previous = clip;
    if (!clip.transitionStyle.isEmpty())
        clip.transitionOffsetMs = qBound(-EditProject::maxTimelineMs, clip.transitionOffsetMs + offset,
            EditProject::maxTimelineMs);
    clip.startMs = sourceInMs;
    clip.endMs = sourceOutMs;
    preserveClipFades(previous, clip);
    if (clip.isTitle()) {
        // Titles have a generated duration and no source media offset.
        clip.startMs = 0;
        clip.endMs = sourceOutMs - sourceInMs;
        clip.sourceDurationMs = 0;
    }
    clip.timelineStartMs = startMs;
}

bool splitClip(EditProject& project, int index, qint64 positionMs)
{
    if (index < 0 || index >= project.clips.size())
        return false;
    auto left = project.clips[index];
    const auto local = positionMs - left.timelineStartMs;
    if (local <= 0 || local >= left.durationMs())
        return false;
    const auto source = qRound64(left.sourceForLocalTime(local));
    if (source - left.startMs < 40 || left.endMs - source < 40)
        return false;
    auto right = left;
    trimClip(left, left.startMs, source, left.timelineStartMs);
    trimClip(right, source, right.endMs, left.timelineEndMs());
    project.clips[index] = std::move(left);
    project.clips.insert(index + 1, std::move(right));
    return true;
}

bool duplicateClip(EditProject& project, int index)
{
    if (index < 0 || index >= project.clips.size())
        return false;
    auto copy = project.clips[index];
    const auto duration = copy.durationMs();
    const auto insertion = copy.timelineEndMs();
    const int track = copy.track;
    if (duration <= 0 || insertion > EditProject::maxTimelineMs - duration)
        return false;
    for (const auto& clip : std::as_const(project.clips))
        if (clip.track == track && clip.timelineStartMs >= insertion
            && clip.timelineEndMs() > EditProject::maxTimelineMs - duration)
            return false;
    for (auto& clip : project.clips)
        if (clip.track == track && clip.timelineStartMs >= insertion)
            clip.timelineStartMs += duration;
    copy.timelineStartMs = insertion;
    if (!copy.audioLink.isEmpty()) {
        copy.audioLink = QUuid::createUuid().toString(QUuid::Id128);
        copy.audioUnlinked = true;
    }
    project.clips.insert(index + 1, std::move(copy));
    return true;
}

bool validAudioLink(const QString& link)
{
    static const QRegularExpression identifier("^[a-zA-Z0-9_-]{1,64}$");
    return link.isEmpty() || identifier.match(link).hasMatch();
}

int detachGameplayAudio(EditProject& project, int index)
{
    if (index < 0 || index >= project.clips.size())
        return -1;
    const auto& video = project.clips.at(index);
    if (video.track < 0 || video.path.isEmpty() || !video.audioLink.isEmpty())
        return -1;
    int track = 0;
    for (int candidate = -project.audioTracks; candidate < 0; ++candidate) {
        const bool occupied = std::any_of(project.clips.cbegin(), project.clips.cend(), [candidate, &video](const EditClip& clip) {
            return clip.track == candidate && clip.timelineStartMs < video.timelineEndMs()
                && clip.timelineEndMs() > video.timelineStartMs;
        });
        if (!occupied) {
            track = candidate;
            break;
        }
    }
    if (track == 0) {
        if (project.audioTracks >= EditProject::maxTracks)
            return -1;
        track = -(++project.audioTracks);
    }
    EditClip audio;
    audio.path = video.path;
    audio.startMs = video.startMs;
    audio.endMs = video.endMs;
    audio.sourceDurationMs = video.sourceDurationMs;
    audio.timelineStartMs = video.timelineStartMs;
    audio.speed = video.speed;
    audio.velocity = video.velocity;
    audio.volume = video.volume;
    audio.audioGainKeys = video.audioGainKeys;
    audio.pan = video.pan;
    audio.audioFadeInMs = video.audioFadeInMs;
    audio.audioFadeOutMs = video.audioFadeOutMs;
    audio.audioInFade = video.audioInFade;
    audio.audioOutFade = video.audioOutFade;
    audio.music = video.music;
    audio.track = track;
    audio.audioLink = QUuid::createUuid().toString(QUuid::Id128);
    project.clips[index].audioLink = audio.audioLink;
    project.clips[index].music = {};
    project.clips.append(std::move(audio));
    return int(project.clips.size() - 1);
}

int relinkGameplayAudio(EditProject& project, int index)
{
    if (index < 0 || index >= project.clips.size())
        return -1;
    const auto link = project.clips.at(index).audioLink;
    if (link.isEmpty())
        return -1;
    const auto belongs = [&link](const EditClip& clip) { return clip.audioLink == link; };
    if (std::none_of(project.clips.cbegin(), project.clips.cend(), [&](const EditClip& clip) {
            return belongs(clip) && clip.track >= 0;
        }))
        return -1;
    const auto savedClips = project.clips;
    ClipMusic music;
    for (const auto& clip : std::as_const(project.clips))
        if (belongs(clip) && clip.track < 0 && clip.music != ClipMusic{}) {
            music = clip.music;
            break;
        }
    int first = -1;
    for (qsizetype i = 0; i < project.clips.size();) {
        auto& clip = project.clips[i];
        if (belongs(clip)) {
            if (clip.track < 0) {
                project.clips.removeAt(i);
                continue;
            }
            if (first < 0)
                first = int(i);
            for (const auto& audio : savedClips)
                if (audio.track < 0 && belongs(audio) && audio.path == clip.path
                    && audio.startMs == clip.startMs && audio.endMs == clip.endMs
                    && audio.timelineStartMs == clip.timelineStartMs) {
                    clip.audioGainKeys = audio.audioGainKeys;
                    break;
                }
            clip.audioLink.clear();
            clip.audioUnlinked = false;
            if (clip.music == ClipMusic{})
                clip.music = music;
        }
        ++i;
    }
    return first;
}

void removeClip(EditProject& project, int index, bool ripple)
{
    if (index < 0 || index >= project.clips.size())
        return;
    const auto removed = project.clips.takeAt(index);
    if (!ripple)
        return;
    // Another clip may cover part of the deleted range. Only close the empty portion.
    auto occupiedThrough = removed.timelineStartMs;
    for (const auto& clip : project.clips) {
        if (clip.track == removed.track && clip.timelineStartMs < removed.timelineEndMs())
            occupiedThrough = qMax(occupiedThrough, clip.timelineEndMs());
    }
    const auto gap = qMax<qint64>(0, removed.timelineEndMs() - occupiedThrough);
    for (auto& clip : project.clips) {
        if (clip.track == removed.track && clip.timelineStartMs >= removed.timelineEndMs())
            clip.timelineStartMs -= gap;
    }
}

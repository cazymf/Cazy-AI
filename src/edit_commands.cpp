#include "edit_commands.h"
#include "creative_tools.h"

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
    const double weight = double(timeMs - previous.timeMs) / double(next->timeMs - previous.timeMs);
    return {std::lerp(from.x, to.x, weight), std::lerp(from.y, to.y, weight),
        std::lerp(from.scale, to.scale, weight), std::lerp(from.rotation, to.rotation, weight),
        std::lerp(from.opacity, to.opacity, weight)};
}

void preserveClipFades(const EditClip& previous, EditClip& edited)
{
    const auto inAdvance = qRound64((edited.startMs - previous.startMs) / previous.speed);
    const auto outAdvance = qRound64((previous.endMs - edited.endMs) / previous.speed);
    const auto duration = edited.durationMs();
    trimFade(previous.fadeInMs, previous.videoInFade, edited.fadeInMs, edited.videoInFade, inAdvance, duration);
    trimFade(previous.fadeOutMs, previous.videoOutFade, edited.fadeOutMs, edited.videoOutFade, outAdvance, duration);
    trimFade(previous.audioFadeInMs, previous.audioInFade, edited.audioFadeInMs, edited.audioInFade, inAdvance, duration);
    trimFade(previous.audioFadeOutMs, previous.audioOutFade, edited.audioFadeOutMs, edited.audioOutFade, outAdvance, duration);
}

void trimClip(EditClip& clip, qint64 sourceInMs, qint64 sourceOutMs, qint64 startMs)
{
    const auto offset = qRound64((sourceInMs - clip.startMs) / clip.speed);
    const auto duration = qRound64((sourceOutMs - sourceInMs) / clip.speed);
    if (!clip.keyframes.isEmpty()) {
        QList<TransformKeyframe> keys{{0, transformAt(clip, offset)}};
        for (const auto& key : clip.keyframes) {
            const auto shifted = key.timeMs - offset;
            if (shifted > 0 && shifted < duration)
                keys.append({shifted, key.transform});
        }
        keys.append({duration, transformAt(clip, offset + duration)});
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
    const auto source = left.startMs + qRound64(local * left.speed);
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
    project.clips.insert(index + 1, std::move(copy));
    return true;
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

#include "edit_commands.h"
#include "creative_tools.h"
#include "retime.h"
#include "timeline_index.h"

#include <QMap>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <utility>
#include <tuple>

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
    editedAnchor = fade.offsetMs == 0 && editedDuration == fade.spanMs && !fade.fromTransition ? ClipFade{} : fade;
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
    const auto outAdvance = qRound64(previous.sourceSpan(edited.endMs, previous.endMs));
    const auto duration = edited.durationMs();
    trimFade(previous.fadeInMs, previous.videoInFade, edited.fadeInMs, edited.videoInFade, inAdvance, duration);
    trimFade(previous.fadeOutMs, previous.videoOutFade, edited.fadeOutMs, edited.videoOutFade, outAdvance, duration);
    trimFade(previous.audioFadeInMs, previous.audioInFade, edited.audioFadeInMs, edited.audioInFade, inAdvance, duration);
    trimFade(previous.audioFadeOutMs, previous.audioOutFade, edited.audioFadeOutMs, edited.audioOutFade, outAdvance, duration);
}

void trimClip(EditClip& clip, qint64 sourceInMs, qint64 sourceOutMs, qint64 startMs)
{
    const auto offset = qRound64(clip.localTimeForSource(sourceInMs));
    if (!clip.keyframes.isEmpty()) {
        // Match durationMs() exactly. Subtracting positions relative to an
        // old in point can leave the last key a millisecond past the clip.
        const auto duration = qRound64(clip.sourceSpan(sourceInMs, sourceOutMs));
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
        if (!effect.keys.isEmpty() || effect.id == "camera.shake")
            effect.keyOffsetMs = qBound(-EditProject::maxTimelineMs, effect.keyOffsetMs + offset, EditProject::maxTimelineMs);
    auto previous = clip;
    // Trimming the head while keeping the rest in place retains its original
    // sample grid. A source-only in-point edit starts a new local clock.
    if (sourceInMs != clip.startMs && !clip.isTitle())
        clip.sampleOffsetMs = startMs - clip.timelineStartMs == offset
            ? qBound(-EditProject::maxTimelineMs, clip.sampleOffsetMs + offset, EditProject::maxTimelineMs) : 0;
    if (!clip.transitionStyle.isEmpty())
        clip.transitionOffsetMs = qBound(-EditProject::maxTimelineMs, clip.transitionOffsetMs + offset,
            EditProject::maxTimelineMs);
    clip.startMs = sourceInMs;
    clip.endMs = sourceOutMs;
    preserveClipFades(previous, clip);
    if (clip.isTitle()) {
        // Keep the phase of the uncut type-on animation on both fragments.
        // A later edit to the reveal control can start a new animation.
        if (previous.titleStyle.revealMs && (offset != 0 || sourceOutMs != previous.endMs)) {
            clip.revealBaseMs = previous.revealBaseMs ? previous.revealBaseMs : previous.durationMs();
            clip.revealAdvanceMs = qBound<qint64>(0,
                previous.revealAdvanceMs + offset, EditProject::maxTimelineMs);
        }
        // Titles have a generated duration and no source media offset.
        clip.startMs = 0;
        clip.endMs = sourceOutMs - sourceInMs;
        clip.sourceDurationMs = 0;
    }
    clip.timelineStartMs = startMs;
}

bool splitParts(const EditClip& original, qint64 positionMs, EditClip& left, EditClip& right)
{
    left = original;
    const auto local = positionMs - left.timelineStartMs;
    if (local <= 0 || local >= left.durationMs())
        return false;
    const auto source = qRound64(left.sourceForLocalTime(local));
    if (source <= left.startMs || source >= left.endMs) return false;
    right = left;
    trimClip(left, left.startMs, source, left.timelineStartMs);
    trimClip(right, source, right.endMs, left.timelineEndMs());
    return left.durationMs() > 0 && right.durationMs() > 0 && right.timelineEndMs() <= EditProject::maxTimelineMs;
}

bool splitClip(EditProject& project, int index, qint64 positionMs)
{
    if (index < 0 || index >= project.clips.size()) return false;
    EditClip left, right;
    const EditFrameGrid grid{project.canvas.fps};
    if (!splitParts(project.clips.at(index), positionMs, left, right)
        || !grid.containsFrame(left.timelineStartMs, left.timelineEndMs())
        || !grid.containsFrame(right.timelineStartMs, right.timelineEndMs())) return false;
    project.clips[index] = std::move(left);
    project.clips.insert(index + 1, std::move(right));
    return true;
}

int splitTimelineSelection(EditProject& project, const QList<int>& selection, qint64 position,
                           int focus, int track, QSet<int>& newSelection)
{
    // Work only on events under the cursor. Detaching an entire implicitly
    // shared project per event makes Select All quadratic on linked footage.
    TimelineIndex links(project);
    QHash<int,QPair<EditClip,EditClip>> pieces;
    QSet<int> considered;
    const auto tryGroup = [&](int index) {
        if (index < 0 || index >= project.clips.size() || considered.contains(index)) return false;
        const auto& event = project.clips.at(index);
        if (position <= event.timelineStartMs || position >= event.timelineEndMs()) return false;
        const auto group = links.group(index);
        // A duplicate matching section in an older file is ambiguous. Do
        // not cut only some members and strand their other halves.
        if (group.size() > 2 || (group.size() == 2 && links.peers(group.last()).size() != 1))
            return false;
        const auto newLink = !event.audioLink.isEmpty() && !event.audioUnlinked
            ? QUuid::createUuid().toString(QUuid::Id128) : QString();
        EditProject pair;
        pair.canvas = project.canvas;
        QList<QPair<EditClip,EditClip>> split;
        for (const int item : group) {
            considered.insert(item);
            const auto& c = project.clips.at(item);
            if (event.speed != c.speed || event.velocity != c.velocity) return false;
            pair.clips = {c};
            if (!splitClip(pair, 0, position)) return false;
            if (!newLink.isEmpty()) pair.clips[1].audioLink = newLink;
            split.append(qMakePair(std::move(pair.clips[0]), std::move(pair.clips[1])));
        }
        for (int i = 0; i < group.size(); ++i) pieces.insert(group.at(i), std::move(split[i]));
        return true;
    };
    if (selection.isEmpty()) {
        for (int i = int(project.clips.size()) - 1; i >= 0; --i)
            if (project.clips.at(i).track == track && tryGroup(i)) { focus = i; break; }
    } else {
        for (const auto index : selection) tryGroup(index);
    }
    if (pieces.isEmpty()) return -1;
    QList<EditClip> output;
    output.reserve(project.clips.size() + pieces.size());
    int nextFocus = -1;
    newSelection.clear();
    for (int i = 0; i < project.clips.size(); ++i) {
        auto split = pieces.find(i);
        if (split == pieces.end()) {
            output.append(project.clips.at(i));
            continue;
        }
        output.append(std::move(split->first));
        const auto right = int(output.size());
        if (i == focus || nextFocus < 0) nextFocus = right;
        newSelection.insert(right);
        output.append(std::move(split->second));
    }
    project.clips = std::move(output);
    if (newSelection.size() == 1) newSelection.clear();
    return nextFocus;
}

bool duplicateClip(EditProject& project, int index)
{
    QSet<int> copies;
    QString error;
    return duplicateTimelineGroup(project, {index}, copies, error);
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
    audio.sampleOffsetMs = video.sampleOffsetMs;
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

namespace {
using AudioSection = std::tuple<qint64, qint64, qint64>;
struct MergePlan {
    AudioMergeReview review;
    QHash<int,int> matches;
    QSet<int> remove;
    QSet<int> restore;
    ClipMusic music;
};

MergePlan mergePlan(const EditProject& project, int index)
{
    MergePlan plan;
    if (index < 0 || index >= project.clips.size()) return plan;
    const auto& anchor = project.clips.at(index);
    if (anchor.audioLink.isEmpty() || anchor.path.isEmpty()) return plan;
    QMap<AudioSection, QPair<QList<int>, QList<int>>> byTime;
    for (int i = 0; i < project.clips.size(); ++i) {
        const auto& clip = project.clips.at(i);
        // IDs can survive split, copy and older files. Never consume
        // material from another file, even on explicit restoration.
        if (clip.audioLink != anchor.audioLink || clip.path != anchor.path) continue;
        auto& sides = byTime[{clip.timelineStartMs, clip.startMs, clip.endMs}];
        if (clip.track >= 0) {
            plan.restore.insert(i);
            sides.first.append(i);
        } else {
            plan.remove.insert(i);
            sides.second.append(i);
            if (plan.music == ClipMusic{}) plan.music = clip.music;
        }
    }
    auto& review = plan.review;
    review.videoCount = int(plan.restore.size());
    review.audioCount = int(plan.remove.size());
    for (const auto& sides : std::as_const(byTime)) {
        if (sides.first.size() != 1 || sides.second.size() != 1) continue;
        const auto v = sides.first.first(), a = sides.second.first();
        const auto& video = project.clips.at(v);
        const auto& audio = project.clips.at(a);
        if (video.speed != audio.speed || video.velocity != audio.velocity
            || video.sampleOffsetMs != audio.sampleOffsetMs) continue;
        plan.matches.insert(v, a);
        if (project.trackVolumes.value(video.track, 1.) != project.trackVolumes.value(audio.track, 1.)
            || project.trackAudioEffects.value(video.track) != project.trackAudioEffects.value(audio.track))
            review.trackMix = true;
    }
    review.unmatched = int(review.videoCount + review.audioCount - 2 * plan.matches.size());
    return plan;
}
}

AudioMergeReview inspectGameplayAudio(const EditProject& project, int index)
{
    return mergePlan(project, index).review;
}

int relinkGameplayAudio(EditProject& project, int index, AudioMergeMode mode)
{
    const auto plan = mergePlan(project, index);
    if (plan.restore.isEmpty() || (plan.review.needsReview() && mode == AudioMergeMode::KeepEdits)) return -1;
    QList<EditClip> kept;
    kept.reserve(project.clips.size() - plan.remove.size());
    int first = -1;
    for (int i = 0; i < project.clips.size(); ++i) {
        if (plan.remove.contains(i)) continue;
        auto clip = project.clips.at(i);
        if (plan.restore.contains(i)) {
            if (first < 0) first = int(kept.size());
            if (const auto a = plan.matches.value(i, -1); a >= 0) {
                const auto& audio = project.clips.at(a);
                clip.audioGainKeys = audio.audioGainKeys;
                clip.volume = audio.volume;
                clip.pan = audio.pan;
                clip.audioFadeInMs = audio.audioFadeInMs;
                clip.audioFadeOutMs = audio.audioFadeOutMs;
                clip.audioInFade = audio.audioInFade;
                clip.audioOutFade = audio.audioOutFade;
                if (audio.music != ClipMusic{}) clip.music = audio.music;
            }
            clip.audioLink.clear();
            clip.audioUnlinked = false;
            if (clip.music == ClipMusic{}) clip.music = plan.music;
        }
        kept.append(std::move(clip));
    }
    project.clips = std::move(kept);
    return first;
}

void removeClip(EditProject& project, int index, bool ripple)
{
    removeTimelineClips(project, {index}, ripple);
}

void removeTimelineClips(EditProject& project, const QList<int>& indices, bool ripple)
{
    const QSet<int> removed(indices.cbegin(), indices.cend());
    if (removed.isEmpty() || std::any_of(removed.cbegin(), removed.cend(), [&](int i) {
            return i < 0 || i >= project.clips.size();
        })) return;
    const auto& original = std::as_const(project.clips);
    using Edge = QPair<int, qint64>;
    QSet<Edge> lostOutgoing, lostIncoming, keptIncoming;
    struct Count { int selected = 0, other = 0; qint64 shift = 0; };
    QHash<int, QMap<qint64, Count>> tracks;
    for (int i = 0; i < original.size(); ++i) {
        const auto& c = original.at(i);
        const bool remove = removed.contains(i);
        if (remove && c.track >= 0) lostOutgoing.insert({c.track, c.timelineEndMs()});
        if (!c.transitionStyle.isEmpty() && c.transitionOffsetMs < c.transitionMs
            && c.transitionOffsetMs + c.durationMs() > 0) {
            (remove ? lostIncoming : keptIncoming).insert(
                {c.track, c.timelineStartMs - c.transitionOffsetMs + c.transitionMs});
        }
        if (ripple) {
            auto& events = tracks[c.track];
            auto& start = events[c.timelineStartMs];
            auto& end = events[c.timelineEndMs()];
            ++(remove ? start.selected : start.other);
            --(remove ? end.selected : end.other);
        }
    }
    // Close exactly the time occupied solely by removed material. This
    // accounts for both sides of an overlap and preserves intentional gaps.
    for (auto& events : tracks) {
        qint64 cursor = 0, elapsed = 0;
        int cut = 0, kept = 0;
        for (auto it = events.begin(); it != events.end(); ++it) {
            if (cut > 0 && kept == 0) elapsed += it.key() - cursor;
            cursor = it.key();
            cut += it->selected;
            kept += it->other;
            it->shift = elapsed;
        }
    }
    lostIncoming.subtract(keptIncoming);
    TimelineIndex links(project);
    auto clips = original;
    for (int i = 0; i < original.size(); ++i) {
        const auto& old = original.at(i);
        if (removed.contains(i) || old.track < 0) continue;
        const bool clearIn = !old.transitionStyle.isEmpty() && lostOutgoing.contains(
            {old.track, old.timelineStartMs - old.transitionOffsetMs + old.transitionMs});
        const bool clearOut = lostIncoming.contains({old.track, old.timelineEndMs()});
        if (clearIn) {
            clips[i].transitionStyle.clear();
            clips[i].transitionMs = clips[i].transitionOffsetMs = 0;
        }
        if (!clearIn && !clearOut && !ripple) continue;
        const auto shift = ripple ? tracks[old.track].value(old.timelineStartMs).shift : 0;
        for (const auto j : links.group(i)) {
            auto& c = clips[j];
            if (clearIn && c.audioInFade.fromTransition) { c.audioInFade = {}; c.audioFadeInMs = 0; }
            if (clearOut && c.audioOutFade.fromTransition) { c.audioOutFade = {}; c.audioFadeOutMs = 0; }
            if (ripple) c.timelineStartMs = original.at(j).timelineStartMs - shift;
        }
    }
    QList<EditClip> remaining;
    remaining.reserve(clips.size() - removed.size());
    for (int i = 0; i < clips.size(); ++i) {
        if (removed.contains(i)) continue;
        auto& c = clips[i];
        if (ripple && c.track < 0 && links.peers(i).isEmpty())
            c.timelineStartMs -= tracks[c.track].value(c.timelineStartMs).shift;
        remaining.append(std::move(c));
    }
    project.clips = std::move(remaining);
}

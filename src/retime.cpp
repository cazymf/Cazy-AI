#include "retime.h"

#include "creative_tools.h"
#include "edit_commands.h"
#include "timeline_index.h"
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <functional>

QList<int> linkedClipGroup(const EditProject& project, int index)
{
    if (index < 0 || index >= project.clips.size()) return {};
    QList<int> group{index};
    const auto& clip = project.clips.at(index);
    if (clip.audioLink.isEmpty() || clip.audioUnlinked) return group;
    // Splits keep their link ID. Match the exact section, not every event sharing it.
    for (int i = 0; i < project.clips.size(); ++i) {
        const auto& other = project.clips.at(i);
        if ((other.track < 0) != (clip.track < 0) && !other.audioUnlinked
            && other.audioLink == clip.audioLink && other.path == clip.path
            && other.timelineStartMs == clip.timelineStartMs
            && other.startMs == clip.startMs && other.endMs == clip.endMs)
            group.append(i);
    }
    return group;
}

QList<int> expandedClipSelection(const EditProject& project, QSet<int> members, int focus)
{
    members.removeIf([&](int index) { return index < 0 || index >= project.clips.size(); });
    if (members.isEmpty() && focus >= 0 && focus < project.clips.size()) members.insert(focus);
    // A single click needs one scan. Select All already contains every peer.
    if (members.size() == 1) {
        auto indices = linkedClipGroup(project, *members.cbegin());
        std::sort(indices.begin(), indices.end(), std::greater<int>());
        return indices;
    }
    if (members.size() < project.clips.size()) {
        TimelineIndex links(project);
        // Expand only the explicit selection. Ambiguous matches must not
        // pull in another same-side clip via a shared opposite-side match.
        const auto explicitSelection = members;
        for (int index : explicitSelection)
            for (int peer : links.peers(index)) members.insert(peer);
    }
    auto indices = members.values();
    std::sort(indices.begin(), indices.end(), std::greater<int>());
    return indices;
}

int precedingClip(const EditProject& project, int index)
{
    if (index < 0 || index >= project.clips.size()) return -1;
    const auto& incoming = project.clips.at(index);
    int prior = -1;
    for (int i = 0; i < project.clips.size(); ++i) {
        const auto& item = project.clips.at(i);
        if (item.track == incoming.track && item.timelineStartMs < incoming.timelineStartMs
            && (prior < 0 || item.timelineStartMs > project.clips.at(prior).timelineStartMs))
            prior = i;
    }
    return prior;
}

qint64 maximumTransition(const EditProject& project, int index)
{
    const auto previous = precedingClip(project, index);
    if (previous < 0 || project.clips.at(index).track < 0) return 0;
    const auto usual = qMin<qint64>(10000, qMin(project.clips.at(index).durationMs(),
                                               project.clips.at(previous).durationMs()) / 2);
    // An intact overlap can occupy more than half after a speed edit.
    // Opening the inspector must leave its timing unchanged.
    return intactTransition(project, index) ? qMax(usual, project.clips.at(index).transitionMs) : usual;
}

namespace {
bool activeTransition(const EditClip& clip)
{
    return !clip.transitionStyle.isEmpty() && clip.transitionOffsetMs < clip.transitionMs
        && clip.transitionOffsetMs + clip.durationMs() > 0;
}

// Compressing time can round several keys to the same millisecond. Keep the
// values in order, using the nearest free time, or reject an impossible edit.
template<class Keys, class Remap>
bool mapTimes(Keys& keys, qint64 limit, Remap map)
{
    if (keys.size() > limit + 1) return false;
    qint64 last = -1;
    for (qsizetype i = 0; i < keys.size(); ++i) {
        last = qBound(last + 1, map(keys[i].timeMs), limit - (keys.size() - 1 - i));
        keys[i].timeMs = last;
    }
    return true;
}

bool retimeAnimation(const EditClip& original, EditClip& edited, QString& error)
{
    const auto duration = edited.durationMs();
    constexpr auto limit = EditProject::maxTimelineMs;
    const auto map = [&](qint64 local) -> qint64 {
        if (!local) return 0;
        if (local == original.durationMs()) return duration;
        return qRound64(edited.localTimeForSource(original.sourceForLocalTime(local)));
    };
    if (!mapTimes(edited.keyframes, duration, map)) {
        error = "Too many transform keys for this duration. Reduce speed or remove some keys.";
        return false;
    }
    for (auto& effect : edited.creativeEffects) {
        if (effect.keys.isEmpty() && effect.id != "camera.shake") continue;
        const auto offset = effect.keyOffsetMs;
        const auto origin = map(-offset);
        effect.keyOffsetMs = -origin;
        if (!mapTimes(effect.keys, limit, [&](qint64 ms){ return map(ms - offset) - origin; })
            || !validCreativeEffect(effect)) {
            error = "The speed change would move effect keys beyond the timeline.";
            return false;
        }
    }
    // A trimmed fade can start before its visible section. Map both ends
    // and recompute the visible portion from the rounded anchor values.
    const auto remapFade = [&](qint64& visible, ClipFade& anchor, bool out) {
        if (!visible && !anchor.spanMs) return;
        if (anchor.fromTransition) {
            // The overlap belongs to the timeline. Source retiming only
            // changes an independently authored audio envelope.
            visible = qBound<qint64>(0, anchor.spanMs - anchor.offsetMs, duration);
            return;
        }
        const auto distance = [&](qint64 ms) {
            return out ? duration - map(original.durationMs() - ms) : map(ms);
        };
        const auto previous = anchor.withDefault(visible);
        const auto first = distance(-previous.offsetMs);
        const auto last = distance(previous.spanMs - previous.offsetMs);
        const auto span = qBound<qint64>(1, last - first, limit);
        const auto offset = qBound(-limit, -first, limit);
        visible = qBound<qint64>(0, span - offset, duration);
        anchor = !offset && visible == span && !previous.fromTransition
            ? ClipFade{} : ClipFade{span, offset, previous.fromTransition};
    };
    remapFade(edited.fadeInMs, edited.videoInFade, false);
    remapFade(edited.fadeOutMs, edited.videoOutFade, true);
    remapFade(edited.audioFadeInMs, edited.audioInFade, false);
    remapFade(edited.audioFadeOutMs, edited.audioOutFade, true);
    return true;
}

bool shiftGroup(EditProject& result, const QSet<int>& moving, qint64 delta, QString& error)
{
    if (!delta) return true;
    for (const int i : moving) {
        auto& item = result.clips[i];
        if (item.timelineStartMs + delta < 0 || item.timelineEndMs() + delta > EditProject::maxTimelineMs) {
            error = "Moving the following clips would extend beyond the timeline.";
            return false;
        }
        item.timelineStartMs += delta;
    }
    return true;
}

bool newOverlap(const EditClip& oldA, const EditClip& oldB, const EditClip& a, const EditClip& b)
{
    if (a.track != b.track) return false;
    const auto overlap = [](const EditClip& x, const EditClip& y) {
        return qMax<qint64>(0, qMin(x.timelineEndMs(), y.timelineEndMs())
            - qMax(x.timelineStartMs, y.timelineStartMs));
    };
    return overlap(a, b) > overlap(oldA, oldB);
}

QSet<int> followingEvents(const EditProject& project, int index, TimelineIndex& timelineIndex)
{
    QSet<int> events;
    const auto& clip = project.clips.at(index);
    for (int i = 0; i < project.clips.size(); ++i) {
        const auto& other = project.clips.at(i);
        if (other.track != clip.track || i == index || other.timelineStartMs <= clip.timelineStartMs)
            continue;
        if (other.timelineStartMs < clip.timelineEndMs()
            && (!activeTransition(other) || (other.timelineStartMs - other.transitionOffsetMs + other.transitionMs != clip.timelineEndMs()
                && timelineIndex.preceding(i) != index))) continue;
        for (int peer : timelineIndex.group(i)) events.insert(peer);
    }
    return events;
}

// Check only clips on the same track whose new intervals intersect. The
// prefix maximum keeps earlier long clips visible behind short overlays.
class FixedSpans {
    struct Span { qint64 start, end, furthest; int id; };
    QHash<int, QList<Span>> tracks;

public:
    FixedSpans(const EditProject& project, const QSet<int>& moving, const QSet<int>& changing)
    {
        for (int i = 0; i < project.clips.size(); ++i) {
            if (moving.contains(i) || changing.contains(i)) continue;
            const auto& clip = project.clips.at(i);
            tracks[clip.track].append({clip.timelineStartMs, clip.timelineEndMs(), 0, i});
        }
        for (auto& track : tracks) {
            std::sort(track.begin(), track.end(), [](const Span& a, const Span& b) { return a.start < b.start; });
            qint64 furthest = 0;
            for (auto& span : track) span.furthest = furthest = qMax(furthest, span.end);
        }
    }

    template<class Match>
    bool intersects(const EditClip& clip, Match match) const
    {
        const auto track = tracks.constFind(clip.track);
        if (track == tracks.cend()) return false;
        auto it = std::lower_bound(track->cbegin(), track->cend(), clip.timelineEndMs(),
                                   [](const Span& a, qint64 time) { return a.start < time; });
        while (it != track->cbegin()) {
            --it;
            if (it->furthest <= clip.timelineStartMs) break;
            if (it->end > clip.timelineStartMs && match(it->id)) return true;
        }
        return false;
    }
};

bool checkMoves(const EditProject& before, const EditProject& after, const QSet<int>& moved,
                const QList<int>& changed, const QList<int>& allowed, QString& error)
{
    if (moved.isEmpty() && changed.isEmpty()) return true;
    const FixedSpans fixed(after, moved, QSet<int>(changed.cbegin(), changed.cend()));
    const auto collides = [&](int j, bool exemptions) {
        return fixed.intersects(after.clips.at(j), [&](int i) {
            return (!exemptions || !allowed.contains(i))
                && newOverlap(before.clips.at(i), before.clips.at(j), after.clips.at(i), after.clips.at(j));
        });
    };
    if (std::any_of(moved.cbegin(), moved.cend(), [&](int j) { return collides(j, false); })
        || std::any_of(changed.cbegin(), changed.cend(), [&](int j) { return collides(j, true); })) {
        error = "Another clip is in the way. Move it or enable ripple on this track.";
        return false;
    }
    return true;
}
}

bool duplicateTimelineGroup(EditProject& project, QList<int> indices, QSet<int>& inserted, QString& error)
{
    error.clear();
    inserted.clear();
    if (indices.isEmpty()) return false;
    TimelineIndex timelineIndex(project);
    QSet<int> members;
    for (int id : std::as_const(indices)) {
        if (id < 0 || id >= project.clips.size()) return false;
        for (int peer : timelineIndex.group(id)) members.insert(peer);
    }
    indices = members.values();
    std::sort(indices.begin(), indices.end());
    qint64 begin = EditProject::maxTimelineMs, end = 0;
    QSet<int> tracks;
    for (const int index : std::as_const(indices)) {
        const auto& item = project.clips.at(index);
        tracks.insert(item.track);
        begin = qMin(begin, item.timelineStartMs);
        end = qMax(end, item.timelineEndMs());
    }
    const auto delta = end - begin;
    if (delta <= 0 || end > EditProject::maxTimelineMs - delta) {
        error = "The duplicate would extend past the timeline limit.";
        return false;
    }
    // Move a transition as a unit, including split fragments starting before
    // the edit. Otherwise the duplicate obscures the incoming clip.
    QSet<int> moving;
    for (int id = 0; id < project.clips.size(); ++id) {
        const auto& item = project.clips.at(id);
        if (members.contains(id) || !tracks.contains(item.track)) continue;
        if (item.timelineStartMs < end && !(activeTransition(item)
            && item.timelineStartMs - item.transitionOffsetMs + item.transitionMs == end)) continue;
        for (int peer : timelineIndex.group(id)) moving.insert(peer);
    }
    auto next = project;
    if (!shiftGroup(next, moving, delta, error) || !checkMoves(project, next, moving, {}, {}, error))
        return false;
    // Preserve the crossfade on the pair that still shares the cut. A
    // split incoming transition can have several fragments at that edge.
    using Edge = QPair<int, qint64>;
    QHash<Edge, int> ends;
    for (const int index : std::as_const(indices)) {
        const auto& item = project.clips.at(index);
        if (item.track >= 0) ends.insert({item.track, item.timelineEndMs()}, index);
    }
    int first = indices.size() == 1 ? indices.first() + 1 : int(next.clips.size());
    QSet<int> detachIn, transferOut;
    for (int i = 0; i < project.clips.size(); ++i) {
        const auto& c = project.clips.at(i);
        if (c.transitionStyle.isEmpty() || c.track < 0) continue;
        const int previous = ends.value({c.track, c.timelineStartMs - c.transitionOffsetMs + c.transitionMs}, -1);
        if (members.contains(i) && previous < 0)
            for (int peer : timelineIndex.group(i)) detachIn.insert(peer);
        if (moving.contains(i) && previous >= 0 && activeTransition(c)) {
            // The incoming clip must composite over the copy.
            first = qMin(first, i);
            for (int peer : timelineIndex.group(previous)) transferOut.insert(peer);
        }
    }
    const FixedSpans fixed(next, moving, members);
    QList<EditClip> copies;
    QHash<QString, QString> links;
    for (const int index : std::as_const(indices)) {
        const auto& original = project.clips.at(index);
        auto copy = original;
        copy.timelineStartMs += delta;
        if (fixed.intersects(copy, [](int) { return true; })) {
            error = "The duplicate would overlap an unselected clip. Move the clip or include it in the selection.";
            return false;
        }
        if (!copy.audioLink.isEmpty()) {
            if (!links.contains(copy.audioLink))
                links.insert(copy.audioLink, QUuid::createUuid().toString(QUuid::Id128));
            copy.audioLink = links.value(copy.audioLink);
        }
        if (detachIn.contains(index)) {
            copy.transitionStyle.clear();
            copy.transitionMs = copy.transitionOffsetMs = 0;
            if (copy.audioInFade.fromTransition) { copy.audioInFade = {}; copy.audioFadeInMs = 0; }
        }
        if (transferOut.contains(index) && original.audioOutFade.fromTransition) {
            next.clips[index].audioOutFade = {};
            next.clips[index].audioFadeOutMs = 0;
        }
        copies.append(std::move(copy));
    }
    // Preserve the original layer order within the copies.
    for (int n = 0; n < copies.size(); ++n) {
        next.clips.insert(first + n, std::move(copies[n]));
        inserted.insert(first + n);
    }
    project = std::move(next);
    return true;
}

double sourceRateAt(const QList<VelocityKey>& keys, double fallback, qint64 sourceMs)
{
    if (keys.isEmpty()) return fallback;
    if (sourceMs <= keys.first().sourceMs) return keys.first().rate;
    for (qsizetype i = 1; i < keys.size(); ++i) {
        const auto& a = keys.at(i - 1);
        const auto& b = keys.at(i);
        if (sourceMs <= b.sourceMs)
            return std::lerp(a.rate, b.rate, double(sourceMs - a.sourceMs) / (b.sourceMs - a.sourceMs));
    }
    return keys.last().rate;
}

bool insertSpeedSection(const EditClip& original, const SpeedSection& section,
                        QList<VelocityKey>& result, QString& error)
{
    error.clear();
    if (original.startMs < 0 || original.endMs > EditProject::maxMediaMs
        || !std::isfinite(original.speed) || original.speed < .1 || original.speed > 4.
        || section.inMs < original.startMs || section.outMs > original.endMs || section.inMs >= section.outMs
        || section.easeMs < 1 || section.easeMs > EditProject::maxMediaMs
        || !std::isfinite(section.rate) || section.rate < .1 || section.rate > 4.
        || !validVelocityKeys(original.velocity)) {
        error = "Choose an end after the start, inside the trim, and a speed from 10% to 400%.";
        return false;
    }
    const auto first = qMax(original.startMs, section.inMs - section.easeMs);
    const auto last = qMin(original.endMs, section.outMs + section.easeMs);
    QList<VelocityKey> next;
    for (const auto& key : original.velocity)
        if (key.sourceMs < first) next.append(key);
    const auto value = [&](qint64 t) { return sourceRateAt(original.velocity, original.speed, t); };
    const auto ease = [&](qint64 a, double left, qint64 b, double right) {
        if (a == b) return;
        // Sample smoothstep on source time using the existing linear keys. Keep
        // exact endpoints and unique sample times even on 1–2 ms shoulders.
        const int intervals = int(qMin<qint64>(3, b - a));
        for (int i = 1; i < intervals; ++i) {
            const auto time = a + qRound64((b - a) * i / double(intervals));
            const double t = double(time - a) / (b - a);
            next.append({time, std::lerp(left, right, t * t * (3. - 2. * t))});
        }
    };
    if (first < section.inMs) {
        next.append({first, value(first)});
        ease(first, value(first), section.inMs, section.rate);
    }
    next.append({section.inMs, section.rate});
    next.append({section.outMs, section.rate});
    if (section.outMs < last) {
        ease(section.outMs, section.rate, last, value(last));
        next.append({last, value(last)});
    }
    for (const auto& key : original.velocity)
        if (key.sourceMs > last) next.append(key);
    if (!validVelocityKeys(next)) {
        error = "This section would exceed 24 speed points. Remove a point or widen the edited window.";
        return false;
    }
    result = std::move(next);
    return true;
}

bool retimeClip(EditProject& project, int index, double rate, const QList<VelocityKey>& keys,
                qint64 start, FollowMode following, QString& error)
{
    error.clear();
    const auto group = linkedClipGroup(project, index);
    if (group.isEmpty() || project.clips.at(index).isTitle() || !std::isfinite(rate)
        || rate < .1 || rate > 4 || !validVelocityKeys(keys)) {
        error = "Select media and use ordered speed keys from 10% to 400%.";
        return false;
    }
    const auto& original = project.clips.at(index);
    if (!keys.isEmpty() && keys.last().sourceMs > qMax(original.sourceDurationMs, original.endMs)) {
        error = "A speed key falls outside the source media.";
        return false;
    }
    EditProject result = project;
    int primary = index;
    for (const auto i : group) {
        const auto& old = project.clips.at(i);
        auto& clip = result.clips[i];
        if (old.track >= 0) primary = i;
        if (old.speed != rate || old.velocity != keys) clip.sampleOffsetMs = 0;
        clip.speed = rate;
        clip.velocity = keys;
        clip.timelineStartMs = start;
        if (start < 0 || clip.durationMs() < 1 || start > EditProject::maxTimelineMs - clip.durationMs()) {
            error = "The requested speed would put this clip outside the usable timeline.";
            return false;
        }
        // Transitions use timeline milliseconds. Scaling them with clip speed
        // breaks the overlap and can create projects that cannot be reopened.
        if (activeTransition(old) && (start != old.timelineStartMs
            || clip.durationMs() < clip.transitionMs - clip.transitionOffsetMs)) {
            error = "Shorten or remove the incoming transition before changing this clip.";
            return false;
        }
        if ((old.velocity != keys || old.speed != rate) && !retimeAnimation(old, clip, error)) return false;
    }
    TimelineIndex timelineIndex(project);
    const auto delta = result.clips.at(primary).timelineEndMs() - project.clips.at(primary).timelineEndMs();
    QSet<int> moved;
    if (delta && following == FollowMode::RippleTrack) {
        moved = followingEvents(project, primary, timelineIndex);
        if (!shiftGroup(result, moved, delta, error)) return false;
    }
    if (delta) {
        for (int i = 0; i < project.clips.size(); ++i) {
            const auto& next = project.clips.at(i);
            if (next.track != project.clips.at(primary).track || !activeTransition(next)
                || timelineIndex.preceding(i) != primary) continue;
            if (!moved.contains(i) || result.clips.at(i).timelineStartMs <= result.clips.at(primary).timelineStartMs) {
                error = "This clip feeds a transition. Use ripple or adjust the transition first.";
                return false;
            }
        }
    }
    if (following != FollowMode::KeepPositions && !checkMoves(project, result, moved, group, {}, error))
        return false;
    project = std::move(result);
    return true;
}

bool applyInspectorTiming(EditProject& project, int index, const EditClip& settings, QString& error)
{
    const auto& original = project.clips.at(index);
    const bool trimmed = settings.startMs != original.startMs || settings.endMs != original.endMs;
    // Removing a curve from a clip whose fallback speed is already 1×
    // changes the source clock just as much as editing the speed field.
    const bool speedChanged = settings.speed != original.speed || settings.velocity != original.velocity;
    EditProject result = project;
    if (trimmed && !settings.isTitle()) {
        for (const int i : linkedClipGroup(project, index))
            trimClip(result.clips[i], settings.startMs, settings.endMs, original.timelineStartMs);
    }
    // A confirmed reset can remove more keys than fit the shorter duration.
    // Validate only retained keys, including those of linked clips.
    if (speedChanged && settings.keyframes.isEmpty() && !original.keyframes.isEmpty())
        result.clips[index].keyframes.clear();
    if (speedChanged && !settings.isTitle() && !retimeClip(result, index, settings.speed, settings.velocity,
            settings.timelineStartMs, FollowMode::KeepPositions, error))
        return false;
    auto edited = settings;
    const auto& timed = result.clips.at(index);
    if (settings.isTitle()) {
        preserveClipFades(original, edited);
    } else if (trimmed || speedChanged) {
        const auto unchangedFade = [](qint64 oldValue, qint64& value, ClipFade& anchor,
                                     qint64 mapped, const ClipFade& mappedAnchor) {
            if (oldValue == value) {
                value = mapped;
                anchor = mappedAnchor;
            } else anchor = {};
        };
        unchangedFade(original.fadeInMs, edited.fadeInMs, edited.videoInFade, timed.fadeInMs, timed.videoInFade);
        unchangedFade(original.fadeOutMs, edited.fadeOutMs, edited.videoOutFade, timed.fadeOutMs, timed.videoOutFade);
        unchangedFade(original.audioFadeInMs, edited.audioFadeInMs, edited.audioInFade, timed.audioFadeInMs, timed.audioInFade);
        unchangedFade(original.audioFadeOutMs, edited.audioFadeOutMs, edited.audioOutFade, timed.audioFadeOutMs, timed.audioOutFade);
        edited.creativeEffects = timed.creativeEffects;
        edited.transitionOffsetMs = timed.transitionOffsetMs;
        edited.sampleOffsetMs = timed.sampleOffsetMs;
        if (original.keyframes == settings.keyframes) edited.keyframes = timed.keyframes;
        else if (!trimmed && std::equal(original.keyframes.cbegin(), original.keyframes.cend(),
            settings.keyframes.cbegin(), settings.keyframes.cend(),
            [](const auto& a, const auto& b) { return a.timeMs == b.timeMs; }))
            for (qsizetype k = 0; k < edited.keyframes.size(); ++k)
                edited.keyframes[k].timeMs = timed.keyframes.at(k).timeMs;
    } else preserveClipFades(original, edited);
    result.clips[index] = std::move(edited);
    project = std::move(result);
    return true;
}

bool intactTransition(const EditProject& project, int index)
{
    const auto previous = precedingClip(project, index);
    if (previous < 0) return false;
    const auto& clip = project.clips.at(index);
    return !clip.transitionStyle.isEmpty() && clip.transitionOffsetMs == 0
        && clip.durationMs() >= clip.transitionMs
        && clip.timelineStartMs + clip.transitionMs == project.clips.at(previous).timelineEndMs();
}

bool hasAutomaticCrossfade(const EditProject& project, int index)
{
    for (const auto i : linkedClipGroup(project, index))
        if (project.clips.at(i).builtInAudioEnabled() && project.clips.at(i).audioInFade.fromTransition) return true;
    for (const auto i : linkedClipGroup(project, precedingClip(project, index)))
        if (project.clips.at(i).builtInAudioEnabled() && project.clips.at(i).audioOutFade.fromTransition) return true;
    return false;
}

bool editTransition(EditProject& project, int& selection, int incoming, const TransitionEdit& edit, QString& error)
{
    error.clear();
    const int previous = precedingClip(project, incoming);
    const auto duration = edit.durationMs;
    const bool removing = edit.style.isEmpty();
    if (previous < 0 || (removing && (duration || project.clips.at(incoming).transitionStyle.isEmpty()))
        || (!removing && (duration < 100 || duration > maximumTransition(project, incoming)))) {
        error = "Select an incoming clip after another video. Both clips need at least 200 ms and the transition can use up to half of either clip.";
        return false;
    }
    if (!removing && !libraryTransitions().contains(edit.style)) {
        error = "Choose a transition from the library.";
        return false;
    }
    const auto& current = project.clips.at(incoming);
    if (!current.transitionStyle.isEmpty() && activeTransition(current) && !intactTransition(project, incoming)) {
        error = "This transition has been split, trimmed or moved. Restore the original overlap before changing it.";
        return false;
    }
    if (removing && !intactTransition(project, incoming)) {
        error = "Choose the intact transition on the incoming clip.";
        return false;
    }
    auto result = project;
    TimelineIndex timelineIndex(project);
    const auto incomingGroup = linkedClipGroup(project, incoming);
    const auto outgoingGroup = linkedClipGroup(project, previous);
    const auto newStart = project.clips.at(previous).timelineEndMs() - duration;
    const auto delta = newStart - project.clips.at(incoming).timelineStartMs;
    auto following = delta ? followingEvents(project, incoming, timelineIndex) : QSet<int>{};
    if (!shiftGroup(result, following, delta, error)) return false;
    const auto crossfade = [&](qint64& length, ClipFade& anchor) {
        if (!edit.replaceFades && !anchor.fromTransition && (length || anchor.spanMs)) return;
        length = edit.crossfadeAudio ? duration : 0;
        anchor = length ? ClipFade{length, 0, true} : ClipFade{};
    };
    for (const auto i : incomingGroup) {
        auto& item = result.clips[i];
        if (newStart > EditProject::maxTimelineMs - item.durationMs()) {
            error = "The transition would extend beyond the timeline.";
            return false;
        }
        item.timelineStartMs = newStart;
        crossfade(item.audioFadeInMs, item.audioInFade);
    }
    for (const auto i : outgoingGroup) {
        auto& item = result.clips[i];
        crossfade(item.audioFadeOutMs, item.audioOutFade);
    }
    if (!checkMoves(project, result, following, incomingGroup, outgoingGroup, error)) return false;
    auto& item = result.clips[incoming];
    item.transitionStyle = edit.style;
    item.transitionMs = duration;
    item.transitionOffsetMs = 0;
    if (intactTransition(project, incoming) && (removing || duration != current.transitionMs
            || edit.style != current.transitionStyle)) {
        // A split after the overlap retains the original anchor on its
        // suffix for undo/extension. Do not leave that stale copy behind.
        for (int i = 0; i < project.clips.size(); ++i) {
            const auto& old = project.clips.at(i);
            if (old.transitionOffsetMs < current.transitionMs || old.track != current.track
                || old.transitionStyle != current.transitionStyle || old.transitionMs != current.transitionMs
                || old.path != current.path || old.timelineStartMs - old.transitionOffsetMs != current.timelineStartMs)
                continue;
            auto& suffix = result.clips[i];
            suffix.transitionStyle.clear();
            suffix.transitionMs = suffix.transitionOffsetMs = 0;
            for (int peer : timelineIndex.group(i)) {
                auto& c = result.clips[peer];
                if (c.audioInFade.fromTransition) { c.audioInFade = {}; c.audioFadeInMs = 0; }
            }
        }
    }
    if (edit.replaceFades) {
        result.clips[previous].fadeOutMs = item.fadeInMs = 0;
        result.clips[previous].videoOutFade = item.videoInFade = {};
    }
    // Compositing follows layer order, which can differ from timeline order.
    if (!removing && incoming < previous) {
        result.clips.move(incoming, previous);
        if (selection == incoming) selection = previous;
        else if (selection > incoming && selection <= previous) --selection;
    }
    project = std::move(result);
    return true;
}

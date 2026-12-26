#include "ripple_trim.h"

#include "edit_commands.h"
#include "timeline_index.h"

#include <algorithm>
#include <utility>

namespace {
// The project stores milliseconds. Find the complete intersection of
// shifts that move every downstream boundary and sample origin by exactly
// N frames without opening tiny gaps or accumulating rounding errors.
struct Shift {
    EditFrameGrid grid;
    qint64 frames;
    qint64 first = 1, last = EditProject::maxTimelineMs;

    qint64 earliest(qint64 frame) const
    {
        auto ms = grid.time(frame) - 500 / grid.fps;
        while (grid.index(ms) < frame) ++ms;
        while (grid.index(ms - 1) >= frame) --ms;
        return ms;
    }

    void preserve(qint64 boundary)
    {
        const auto target = grid.index(boundary) - frames;
        first = qMax(first, boundary - earliest(target + 1) + 1);
        last = qMin(last, boundary - earliest(target));
    }
};

bool aligned(const EditProject& project, TimelineIndex& links, int index)
{
    const auto& clip = project.clips.at(index);
    if (clip.audioLink.isEmpty() || clip.audioUnlinked) return true;
    const auto peers = links.peers(index);
    if (peers.size() != 1 || links.peers(peers.first()).size() != 1) return false;
    const auto& peer = project.clips.at(peers.first());
    return clip.speed == peer.speed && clip.velocity == peer.velocity && clip.sampleOffsetMs == peer.sampleOffsetMs;
}

bool keepPart(const EditClip& clip, const Shift& shift, qint64 point, qint64 delta,
              RippleEdge edge, EditClip& retained)
{
    const auto start = clip.timelineStartMs;
    const auto duration = clip.durationMs() - delta;
    if (duration <= 0) return false;
    const bool front = edge == RippleEdge::Head;
    // Separate rounded spans on a ramp can add a millisecond to a split.
    // Check the adjacent local times and keep only exact output lengths.
    for (int adjustment : {0, -1, 1}) {
        EditClip left, right;
        if (!splitParts(clip, start + (front ? delta : duration) + adjustment, left, right)
            || shift.grid.index(left.timelineEndMs()) != point) continue;
        if (front) {
            if (right.durationMs() != duration) continue;
            if (!clip.isTitle()) {
                // Trim on the original clock first. After closing the gap,
                // frame zero must sample the same source as the cut frame.
                const auto original = start - clip.sampleOffsetMs;
                if (right.sampleOffsetMs != clip.sampleOffsetMs + left.durationMs()
                    || shift.grid.index(start - right.sampleOffsetMs) != shift.grid.index(original) - shift.frames)
                    continue;
            }
            right.timelineStartMs = start;
            retained = std::move(right);
        } else {
            if (left.durationMs() != duration) continue;
            retained = std::move(left);
        }
        return true;
    }
    return false;
}
}

RippleResult rippleToPlayhead(EditProject& project, const QSet<int>& selected, int track,
                              qint64 cursorMs, RippleEdge edge)
{
    const auto fps = project.canvas.fps;
    if (fps < 1 || fps > 240 || cursorMs < 0 || cursorMs > EditProject::maxTimelineMs)
        return {"Move the playhead inside the timeline."};
    const EditFrameGrid grid{fps};
    const auto point = grid.index(cursorMs);
    const bool front = edge == RippleEdge::Head;
    TimelineIndex links(project);
    QSet<int> active, later;
    QHash<int, int> lanes;
    const QString linkError = "Linked audio has a missing, ambiguous or misaligned partner. Relink or unlink it before trimming.";
    const QString overlap = "This trim crosses an overlap or transition. Adjust the transition or separate the clips first.";
    const QString clockError = "The cut cannot keep every event on its frame. Try the next or previous frame.";
    qint64 edgeMs = -1;
    const auto& clips = std::as_const(project.clips);
    for (int i = 0; i < clips.size(); ++i) {
        const auto& clip = clips.at(i);
        if (selected.isEmpty() ? clip.track != track : !selected.contains(i)) continue;
        if (point <= grid.index(clip.timelineStartMs) || point >= grid.index(clip.timelineEndMs())) continue;
        if (!aligned(project, links, i)) return {linkError};
        for (int item : links.group(i)) active.insert(item);
    }
    if (active.isEmpty()) return {selected.isEmpty()
        ? "Move inside a clip on the active track, at least one frame from either edge."
        : "Move inside a selected clip, at least one frame from either edge. Clear selection to use the active track."};
    for (int item : std::as_const(active)) {
        const auto& clip = clips.at(item);
        if (lanes.contains(clip.track) || (!clip.transitionStyle.isEmpty()
            && clip.transitionOffsetMs < clip.transitionMs && clip.transitionOffsetMs + clip.durationMs() > 0))
            return {overlap};
        lanes.insert(clip.track, item);
        const auto at = front ? clip.timelineStartMs : clip.timelineEndMs();
        if (edgeMs >= 0 && edgeMs != at) return {front
            ? "Selected clips have different starts. Select one clip or clips sharing the same start."
            : "Selected clips have different ends. Select one clip or clips sharing the same end."};
        edgeMs = at;
    }

    Shift shift{grid, qAbs(point - grid.index(edgeMs))};
    for (int item : std::as_const(active)) shift.preserve(clips.at(item).timelineEndMs());
    for (int i = 0; i < clips.size(); ++i) {
        const auto& clip = clips.at(i);
        const auto lane = lanes.constFind(clip.track);
        if (lane == lanes.cend() || active.contains(i)) continue;
        const auto& cut = clips.at(lane.value());
        if (clip.timelineEndMs() <= cut.timelineStartMs) continue;
        if (clip.timelineStartMs < cut.timelineEndMs()) return {overlap};
        if (!aligned(project, links, i)) return {linkError};
        later.insert(i);
        shift.preserve(clip.timelineStartMs);
        shift.preserve(clip.timelineEndMs());
        if (clip.sampleOffsetMs) shift.preserve(clip.timelineStartMs - clip.sampleOffsetMs);
    }
    for (int item : std::as_const(later)) {
        for (int peer : links.peers(item)) {
            if (!later.contains(peer))
                return {"A later clip is linked to another track. Include its track in the trim or unlink that clip first."};
        }
    }
    if (shift.first > shift.last) return {clockError};
    const auto closest = qBound(shift.first, grid.time(shift.frames), shift.last);
    QHash<int, EditClip> best;
    double error = 1.;
    qint64 shiftMs = 0;
    for (qint64 offset = 0; offset <= qMax(closest - shift.first, shift.last - closest) && error > 1.e-8; ++offset) {
        for (const int sign : {1, -1}) {
            const auto delta = closest + sign * offset;
            if (delta < shift.first || delta > shift.last || (!offset && sign < 0)) continue;
            QHash<int, EditClip> retained;
            double drift = 0;
            for (int item : std::as_const(active)) {
                EditClip trimmed;
                const auto& clip = clips.at(item);
                if (!keepPart(clip, shift, point, delta, edge, trimmed)) break;
                // A whole source millisecond can map to a fractional output
                // millisecond. Minimize the worst sample-phase residue for
                // the group, keeping the closest shift when equally good.
                if (front && !clip.isTitle()) {
                    const double elapsed = clip.localTimeForSource(trimmed.startMs);
                    drift = qMax(drift, qAbs(elapsed - qRound64(elapsed)));
                }
                retained.insert(item, std::move(trimmed));
            }
            if (retained.size() != active.size() || drift >= error - 1.e-8) continue;
            best = std::move(retained);
            error = drift;
            shiftMs = delta;
        }
    }
    if (best.isEmpty()) return {clockError};
    auto next = project;
    for (auto it = best.cbegin(); it != best.cend(); ++it) next.clips[it.key()] = it.value();
    for (const int item : std::as_const(later)) next.clips[item].timelineStartMs -= shiftMs;
    // A legacy ID may cover several sections. Never merge sections
    // merely because two cuts happen to coincide after the ripple.
    TimelineIndex moved(next);
    for (const auto* group : {&active, &later})
        for (int item : *group)
            if (moved.peers(item) != links.peers(item)) return {linkError};
    project = std::move(next);
    return {{}, front ? edgeMs : edgeMs - shiftMs, shift.frames, int(active.size()), int(later.size())};
}

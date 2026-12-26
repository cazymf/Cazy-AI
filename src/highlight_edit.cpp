#include "highlight_edit.h"
#include "edit_commands.h"
#include "project_files.h"

#include <QUuid>
#include <algorithm>
#include <utility>

namespace Highlights {
namespace {
qint64 pictureEnd(const EditClip& clip, EditFrameGrid grid)
{
    return qMax(grid.index(clip.timelineStartMs) + 1, grid.index(clip.timelineEndMs()));
}

// Work on the original clock before moving the excerpt. Each edge has an
// integer millisecond representation. A fast ramp may not have a source
// millisecond at exactly the desired boundary, so examine adjacent samples.
bool excerpt(const EditClip& source, const Span& region, EditFrameGrid grid, EditClip& result)
{
    const auto start = source.timelineStartMs;
    const auto first = grid.index(start), last = pictureEnd(source, grid);
    const auto a = qMax(first, region.first), b = qMin(last, region.end);
    const auto shift = region.destination - region.first;
    const auto in = a == first ? source.startMs : qRound64(source.sourceForLocalTime(grid.time(a) - start));
    const auto out = b == last ? source.endMs : qRound64(source.sourceForLocalTime(grid.time(b) - start));
    const auto oldOrigin = grid.index(start - source.sampleOffsetMs);
    for (const auto left : {0, -1, 1, -2, 2}) {
        if (a == first && left) continue;
        const auto x = in + left;
        if (x < source.startMs || x >= source.endMs) continue;
        const auto local = qRound64(source.localTimeForSource(x));
        if (grid.index(start + local) != a) continue;
        for (const auto right : {0, -1, 1, -2, 2}) {
            if (b == last && right) continue;
            const auto y = out + right;
            if (y <= x || y > source.endMs) continue;
            EditClip clip = source;
            if (x != source.startMs || y != source.endMs)
                trimClip(clip, x, y, start + local);
            if (clip.durationMs() <= 0 || pictureEnd(clip, grid) != b) continue;
            const auto target = qMax(0LL, grid.moved(start + local, shift));
            for (const auto offset : {0, -1, 1, -2, 2}) {
                clip.timelineStartMs = target + offset;
                if (clip.timelineStartMs < 0 || grid.index(clip.timelineStartMs) != a + shift
                    || pictureEnd(clip, grid) != b + shift) continue;
                if (!clip.isTitle() && grid.index(clip.timelineStartMs - clip.sampleOffsetMs) != oldOrigin + shift) continue;
                if (!clip.transitionStyle.isEmpty()
                    && grid.index(clip.timelineStartMs - clip.transitionOffsetMs)
                        != grid.index(start - source.transitionOffsetMs) + shift) continue;
                result = std::move(clip);
                return true;
            }
        }
    }
    return false;
}
}

Plan plan(const EditProject& project, const QList<TimelineMarker>& selected, int leadMs, int tailMs, QString& error)
{
    error.clear();
    if (selected.isEmpty()) { error = "Check at least one marker or range."; return {}; }
    if (!TimelineMarker::valid(selected, EditProject::maxTimelineMs)
        || leadMs < 0 || tailMs < 0 || leadMs > EditProject::maxTimelineMs || tailMs > EditProject::maxTimelineMs) {
        error = "Check the marker order, times and handles.";
        return {};
    }
    const EditFrameGrid grid{project.canvas.fps};
    qint64 total = 0;
    for (const auto& clip : project.clips) total = qMax(total, pictureEnd(clip, grid));
    QList<Span> parts;
    for (const auto& cue : selected) {
        const auto begin = cue.range() ? grid.index(cue.at) : qMax(0LL, grid.index(cue.at - leadMs));
        const auto end = cue.range() ? grid.index(cue.end) : qMin(total, grid.index(cue.at + tailMs));
        if (grid.index(cue.at) > total || (cue.range() && end > total) || begin >= end) {
            error = QString("“%1” at %2 is outside the timeline or contains no output frame. Adjust or uncheck it.")
                .arg(cue.title(), TimelineMarker::clock(cue.at));
            return {};
        }
        parts.append({begin, end, 0});
    }
    std::sort(parts.begin(), parts.end(), [](const Span& a, const Span& b) { return a.first < b.first; });
    Plan result;
    for (auto part : std::as_const(parts)) {
        if (!result.spans.isEmpty() && part.first <= result.spans.last().end)
            result.spans.last().end = qMax(result.spans.last().end, part.end);
        else {
            part.destination = result.frames();
            result.spans.append(part);
        }
    }
    return result;
}

bool assemble(const EditProject& source, const QList<TimelineMarker>& selected,
              int leadMs, int tailMs, EditProject& result, QString& error)
{
    const auto edit = plan(source, selected, leadMs, tailMs, error);
    if (edit.spans.isEmpty()) return false;
    if (!source.composition.isEmpty() || !source.studioMotion.isEmpty()) {
        error = "This project has a global motion scene. Assemble the highlights before applying that scene.";
        return false;
    }
    const EditFrameGrid grid{source.canvas.fps};
    auto draft = source;
    draft.clips.clear();
    draft.markers.clear();
    QList<QHash<QString, QString>> links(edit.spans.size());
    QList<bool> used(edit.spans.size(), false);
    qint64 finalFrame = 0, budget = ProjectFileGuard::limit;
    // Iterate in stack order. Binary search avoids clips × all highlights
    // when a long sequence has many disjoint selections.
    for (const auto& clip : source.clips) {
        const auto first = grid.index(clip.timelineStartMs), last = pictureEnd(clip, grid);
        auto it = std::lower_bound(edit.spans.cbegin(), edit.spans.cend(), first,
            [](const Span& s, qint64 frame) { return s.end <= frame; });
        for (; it != edit.spans.cend() && it->first < last; ++it) {
            const auto group = it - edit.spans.cbegin();
            EditClip part;
            if (!excerpt(clip, *it, grid, part)) {
                error = QString("The cut at %1 cannot retain the exact source frame. Move the range edge by one frame.")
                    .arg(TimelineMarker::clock(grid.time(it->first)));
                return false;
            }
            if (!part.audioLink.isEmpty()) {
                auto& id = links[group][part.audioLink];
                if (id.isEmpty()) id = QUuid::createUuid().toString(QUuid::Id128);
                part.audioLink = id;
            }
            finalFrame = qMax(finalFrame, pictureEnd(part, grid));
            // A very long asset intersecting thousands of disjoint spans
            // can produce a result far larger than the input. Bound growth
            // before appending it, then validate the entire draft below.
            budget -= EditProject::compactClipSize(part);
            if (budget < 0) {
                error = "The rough cut exceeds the 16 MB project limit. Choose fewer sections or tracks.";
                return false;
            }
            used[group] = true;
            draft.clips.append(std::move(part));
        }
    }
    if (used.contains(false) || finalFrame != edit.frames()) {
        error = "A chosen section is empty or the cut would end in a gap. Adjust its range or uncheck it.";
        return false;
    }
    // Preserve useful annotations, including notes inside the chosen shots.
    // Multiple labels falling on the same destination frame keep the first.
    for (const auto& region : edit.spans) {
        const auto sourceStart = qMax(0LL, grid.time(region.first) - 1000);
        for (auto i = TimelineMarker::find(source.markers, sourceStart); i < source.markers.size(); ++i) {
            auto mark = source.markers.at(i);
            const auto frame = grid.index(mark.at);
            if (frame >= region.end) break;
            if (frame < region.first) continue;
            const auto shift = region.destination - region.first;
            mark.at = grid.time(frame + shift);
            if (mark.end >= 0) {
                mark.end = grid.time(qMin(region.end, grid.index(mark.end)) + shift);
                if (mark.end <= mark.at) mark.end = -1;
            }
            if (draft.markers.isEmpty() || draft.markers.constLast().at != mark.at)
                draft.markers.append(std::move(mark));
        }
    }
    QByteArray bytes;
    if (!draft.encodeForSave(bytes, error)) return false;
    result = std::move(draft);
    return true;
}
} // namespace Highlights

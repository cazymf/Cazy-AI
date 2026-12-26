#include "quality_test_range.h"

#include <QMap>
#include <QSet>
#include <algorithm>
#include <utility>

namespace QualityTest {
namespace {
struct Segment {
    qint64 first;
    qint64 end;
    int weight;
    QString reason;
};

// Integrate a piecewise-constant cost curve once. A moving window can
// change slope only as one of its edges crosses an event, so even a long
// sparse project needs no per-frame allocation or media reads.
qint64 bestStart(const QList<Segment>& segments, qint64 first, qint64 end, qint64 width, qint64 preferred)
{
    if (end - first <= width) return first;
    QMap<qint64, qint64> changes{{first, 0}, {end, 0}};
    for (const auto& s : segments) {
        changes[s.first] += s.weight;
        changes[s.end] -= s.weight;
    }
    struct Point { qint64 at, prefix, slope; };
    QList<Point> curve;
    curve.reserve(changes.size());
    qint64 total = 0, slope = 0, previous = first;
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        total += slope * (it.key() - previous);
        slope += it.value();
        curve.append({it.key(), total, slope});
        previous = it.key();
    }
    const auto area = [&](qint64 frame) {
        const auto it = std::upper_bound(curve.cbegin(), curve.cend(), frame,
            [](qint64 at, const Point& p) { return at < p.at; }) - 1;
        return it->prefix + it->slope * (frame - it->at);
    };
    const auto quarter = width / 4;
    const auto score = [&](qint64 start) {
        // Reward context on either side of a transition or speed change.
        return 3 * (area(start + width) - area(start))
            + area(start + width - quarter) - area(start + quarter);
    };
    qint64 best = preferred, highest = score(preferred);
    for (const auto& p : std::as_const(curve)) {
        for (auto off : {qint64(0), quarter, width - quarter, width}) {
            const auto start = qBound(first, p.at - off, end - width);
            const auto value = score(start);
            if (value > highest || (value == highest && qAbs(start - preferred) < qAbs(best - preferred))) {
                highest = value;
                best = start;
            }
        }
    }
    return best;
}
}

Selection choose(const Source& source, Placement mode, int seconds, qint64 manualMs)
{
    const auto [from, to] = source.scope;
    const EditFrameGrid grid{source.fps};
    if (source.fps <= 0 || from < 0 || !grid.containsFrame(from, to))
        return {{}, 0, {}, "Select a timeline range with at least one frame."};
    const auto first = grid.index(from), end = grid.index(to);
    const auto width = qMin(end - first, qint64(qBound(3, seconds, 5)) * source.fps);
    const auto centered = qBound(first, grid.index(source.playheadMs) - width / 2, end - width);
    QList<Segment> segments;
    QSet<QPair<int, qint64>> tails;
    for (const auto& clip : source.clips)
        if (clip.track >= 0)
            tails.insert({clip.track, grid.index(clip.timelineEndMs())});
    for (const auto& c : source.clips) {
        if (c.track < 0) continue;
        const auto at = grid.index(c.timelineStartMs);
        const auto in = qMax(first, at), out = qMin(end, grid.index(c.timelineEndMs()));
        if (out <= in) continue;
        const auto add = [&](int weight, const QString& reason) {
            if (weight > 0) segments.append({in, out, weight, reason});
        };
        const auto highlight = [&](qint64 start, qint64 stop, int weight, const QString& reason) {
            const auto left = qMax(in, start), right = qMin(out, stop);
            if (right > left) segments.append({left, right, weight, reason});
        };
        add(1, {}); // A visible video track, including title layers.
        if (c.track > 0 || c.isTitle()) add(2, c.isTitle() ? "Title" : "Overlay");
        if (c.rifeInterpolation) add(12, "RIFE");
        else if (c.motionInterpolation) add(8, "Optical flow");
        if (c.motionBlurFrames > 1 || c.velocityShutter)
            add(qBound(2, c.motionBlurFrames, 6), "Motion blur");
        if (!c.velocity.isEmpty()) {
            add(3, "Speed ramp");
            for (const auto& key : c.velocity) {
                if (key.sourceMs < c.startMs || key.sourceMs > c.endMs) continue;
                const auto frame = grid.index(c.timelineStartMs + qRound64(c.localTimeForSource(key.sourceMs)));
                highlight(frame - source.fps / 2, frame + source.fps / 2, key.rate < .55 ? 6 : 3, "Speed ramp");
            }
        } else if (c.speed != 1.) {
            add(c.speed < .55 ? 3 : 1, "Retime");
        }
        if (!c.transitionStyle.isEmpty() && c.transitionMs > 0)
            highlight(at, grid.index(c.timelineStartMs - c.transitionOffsetMs + c.transitionMs), 10, "Transition");
        else if (tails.contains({c.track, at}) && at > first)
            highlight(at, at + source.fps / 3, 3, "Cut");
        const int effects = std::count_if(c.creativeEffects.cbegin(), c.creativeEffects.cend(),
            [](const CreativeEffect& fx) { return fx.enabled; });
        add(qMin(10, 2 * effects + (c.effect != ClipEffect::None ? 2 : 0)), "Effects");
        if (c.mask != MaskShape::None || c.blend != BlendMode::Normal) add(2, "Compositing");
        if (c.keyframes.size() > 1) add(2, "Animated transform");
        if (c.look != ClipLook::Normal || c.brightness != 0. || c.saturation != 1. || c.contrast != 1.)
            add(1, "Colour");
    }

    qint64 start = first;
    if (mode == Placement::Recommended)
        start = bestStart(segments, first, end, width, centered);
    else if (mode == Placement::Playhead)
        start = centered;
    else if (mode == Placement::Manual)
        start = qBound(first, grid.index(manualMs), end - width);

    Selection result{{start == first ? from : grid.time(start),
                      start + width == end ? to : grid.time(start + width)}, width};
    bool picture = false;
    QMap<QString, qint64> reasons;
    for (const auto& s : std::as_const(segments)) {
        const auto n = qMin(start + width, s.end) - qMax(start, s.first);
        if (n <= 0) continue;
        picture = true;
        if (!s.reason.isEmpty()) reasons[s.reason] += s.weight * n;
    }
    if (!picture) result.issue = "No video or title in this interval. Choose another position.";
    result.reasons = reasons.keys();
    std::stable_sort(result.reasons.begin(), result.reasons.end(), [&](const QString& a, const QString& b) {
        return reasons.value(a) > reasons.value(b);
    });
    return result;
}
}

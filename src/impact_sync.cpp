#include "impact_sync.h"

#include "creative_tools.h"
#include "impact_fx.h"
#include <QFileInfo>
#include <QImageReader>
#include <algorithm>
#include <tuple>

QList<int> impactSources(const EditProject& project, int video)
{
    return impactSources(project, QSet<int>{video});
}

QList<int> impactSources(const EditProject& project, const QSet<int>& selection)
{
    // Merge the visible intervals so one long bed is ranked by the time
    // it actually covers, independent of the number of stacked layers.
    using Span = std::pair<qint64, qint64>;
    QList<Span> intervals, spans;
    for (int i : selection) {
        if (i < 0 || i >= project.clips.size()) continue;
        const auto& shot = project.clips.at(i);
        if (shot.track >= 0 && !shot.isTitle())
            intervals.append(Span{shot.timelineStartMs, shot.timelineEndMs()});
    }
    if (intervals.isEmpty()) return {};
    std::sort(intervals.begin(), intervals.end());
    for (const auto& interval : std::as_const(intervals)) {
        if (spans.isEmpty() || spans.last().second < interval.first) spans.append(interval);
        else spans.last().second = qMax(spans.last().second, interval.second);
    }
    static const auto images = QImageReader::supportedImageFormats();
    struct Candidate {
        int index;
        std::tuple<bool, bool, bool, qint64> rank;
    };
    QList<Candidate> sources;
    for (int i = 0; i < project.clips.size(); ++i) {
        const auto& audio = project.clips.at(i);
        if (audio.path.isEmpty()) continue;
        const auto start = audio.timelineStartMs, end = audio.timelineEndMs();
        auto it = std::upper_bound(spans.cbegin(), spans.cend(), start,
                                   [](qint64 time, const Span& span) { return time < span.second; });
        qint64 overlap = 0;
        for (; it != spans.cend() && it->first < end; ++it)
            overlap += qMin(end, it->second) - qMax(start, it->first);
        if (overlap <= 0) continue;
        const bool measured = !audio.music.beats.isEmpty() || !audio.music.transients.isEmpty()
            || !audio.music.bassHits.isEmpty();
        if (!measured && (!audio.builtInAudioEnabled()
            || images.contains(QFileInfo(audio.path).suffix().toLower().toLatin1()))) continue;
        const bool audible = audio.builtInAudioEnabled() && audio.volume > 0.
            && project.trackVolumes.value(audio.track, 1.) > 0.;
        sources.append({i, {audible, measured, audio.track < 0, overlap}});
    }
    std::stable_sort(sources.begin(), sources.end(), [](const auto& a, const auto& b) {
        return a.rank > b.rank;
    });
    QList<int> indices;
    for (const auto& c : std::as_const(sources)) indices.append(c.index);
    return indices;
}

QString rhythmLabel(RhythmSource source)
{
    switch (source) {
    case RhythmSource::Beat: return "Music beats";
    case RhythmSource::Bass: return "Bass hits";
    case RhythmSource::Transient: return "Transients";
    case RhythmSource::Contacts: return "Hits and blocks";
    case RhythmSource::Hits: return "Hits only";
    case RhythmSource::Blocks: return "Blocks only";
    case RhythmSource::Counters: return "Counter markers";
    case RhythmSource::Highlights: return "Highlights";
    default: return "Single hit";
    }
}

namespace {
struct Target {
    int index;
    const EditClip* clip;
};

// Resolve each cue once, even over a dissolve or stack. Keep the order
// global across cuts, then project the result onto each trim's own lattice.
bool pattern(QList<Target> shots, const QList<double>& times, int fps,
             const RhythmTiming& timing, ImpactBatch& result, QString& error)
{
    result = {};
    error.clear();
    if (fps < 1 || fps > 240 || shots.isEmpty()
        || timing.minimumGapMs < 0 || timing.minimumGapMs > 5000 || timing.every < 1
        || timing.every > 16 || timing.skip < 0 || timing.skip >= timing.every) {
        error = "Select a video and a valid rhythm.";
        return false;
    }
    for (const auto& shot : shots) {
        if (shot.clip->track < 0 || shot.clip->isTitle() || shot.clip->path.isEmpty()
            || shot.clip->durationMs() <= 0) {
            error = "The selection contains a missing or invalid visual clip.";
            return false;
        }
    }
    std::sort(shots.begin(), shots.end(), [](const Target& a, const Target& b) {
        return std::tie(a.clip->timelineStartMs, a.index) < std::tie(b.clip->timelineStartMs, b.index);
    });
    const double rate = fps / 1000.;
    const auto gap = qMax(20, timing.minimumGapMs);
    struct Window {
        int index;
        qint64 end, first, last, origin, residue, length;
    };
    QList<Window> active;
    qsizetype next = 0;
    qint64 lastTime = -gap;
    for (const auto global : times) {
        active.removeIf([global](const auto& w) { return w.end <= global; });
        while (next < shots.size() && shots.at(next).clip->timelineStartMs <= global) {
            const auto& shot = shots.at(next++);
            const auto& video = *shot.clip;
            const auto end = video.timelineEndMs();
            if (global >= end) continue;
            const auto first = qRound64(video.timelineStartMs * rate);
            const auto origin = qRound64((video.timelineStartMs - video.sampleOffsetMs) * rate);
            active.append(Window{shot.index, end, first, qMax(first, qRound64(end * rate)-1),
                                 origin, video.sampleOffsetMs, video.durationMs()});
        }
        if (active.isEmpty() || result.markers++ % timing.every != timing.skip) continue;
        const auto frame = qRound64(global * rate);
        const auto instant = qRound64(frame * (1000. / fps));
        const auto local = [fps, frame](const Window& w) {
            const auto sample = qBound(w.first, frame, w.last);
            return qBound<qint64>(0, qRound64((sample - w.origin) * (1000. / fps)) - w.residue, w.length - 1);
        };
        // At fractional trim boundaries, clamping can bring two keys too
        // close on just one track. Keep or skip the whole event together.
        const bool crowded = (shots.size() > 1 && instant - lastTime < gap)
            || std::any_of(active.cbegin(), active.cend(), [&](const Window& w) {
                const auto it = result.peaks.constFind(w.index);
                return it != result.peaks.cend() && local(w) - it.value().last() < gap;
            });
        if (crowded) { ++result.merged; continue; }
        for (const auto& w : std::as_const(active))
            result.peaks[w.index].append(local(w));
        lastTime = instant;
        ++result.used;
    }
    if (!result.used) {
        error = result.markers ? "Move the first accent earlier in the pattern."
                               : "No markers of this type overlap the selected video.";
        return false;
    }
    return true;
}

bool cues(const QList<TimelineMarker>& markers, const EditClip* audio,
          RhythmSource clock, QList<double>& times, QString& error)
{
    if (markerClock(clock)) {
        if (!TimelineMarker::valid(markers, EditProject::maxTimelineMs)) {
            error = "Choose a valid timeline marker pattern.";
            return false;
        }
        for (const auto& marker : markers) {
            const bool hit = marker.kind == TimelineMarker::Contact;
            const bool block = marker.kind == TimelineMarker::Block;
            if ((clock == RhythmSource::Contacts && (hit || block)) || (clock == RhythmSource::Hits && hit)
                || (clock == RhythmSource::Blocks && block)
                || (clock == RhythmSource::Counters && marker.kind == TimelineMarker::Counter)
                || (clock == RhythmSource::Highlights && marker.kind == TimelineMarker::Highlight))
                times.append(double(marker.at)); // range start only, never the out point
        }
        if (!times.isEmpty()) return true;
        error = clock == RhythmSource::Contacts
            ? "Add Contact or Block markers, or send a marked render from Fight Studio."
            : "Add matching markers to the timeline first. A hit uses a Contact marker.";
        return false;
    }
    if (!audio || audio->path.isEmpty() || clock < RhythmSource::Beat || clock > RhythmSource::Transient) {
        error = "Select a soundtrack or choose timeline markers.";
        return false;
    }
    const auto& events = clock == RhythmSource::Beat ? audio->music.beats
        : clock == RhythmSource::Bass ? audio->music.bassHits : audio->music.transients;
    if (events.isEmpty()) {
        error = audio->music == ClipMusic{} ? "Analyze the soundtrack to find beats, bass hits and transients."
            : "No markers of this type were detected. Try a different rhythm or track.";
        return false;
    }
    for (const auto marker : events)
        if (marker >= audio->startMs && marker < audio->endMs)
            times.append(audio->timelineStartMs + audio->localTimeForSource(marker));
    return true;
}

bool oneClip(const EditClip& video, const QList<TimelineMarker>& markers, const EditClip* audio, int fps,
             const RhythmTiming& timing, ImpactSchedule& result, QString& error)
{
    result = {};
    error.clear();
    QList<double> times;
    ImpactBatch batch;
    if (markerClock(timing.clock) != (audio == nullptr)
        || !cues(markers, audio, timing.clock, times, error)
        || !pattern({{0, &video}}, times, fps, timing, batch, error)) {
        if (error.isEmpty()) error = "Choose a valid timing source.";
        return false;
    }
    result = {batch.peaks.value(0), batch.markers, batch.merged};
    return true;
}
}

bool markerImpactSchedule(const EditClip& video, const QList<TimelineMarker>& markers, int fps,
                          const RhythmTiming& timing, ImpactSchedule& result, QString& error)
{
    return oneClip(video, markers, nullptr, fps, timing, result, error);
}

bool impactSchedule(const EditClip& video, const EditClip& audio, int fps,
                    const RhythmTiming& timing, ImpactSchedule& result, QString& error)
{
    return oneClip(video, {}, &audio, fps, timing, result, error);
}

bool impactSchedule(const EditProject& project, const QSet<int>& selection, int source,
                    const RhythmTiming& timing, ImpactBatch& result, QString& error)
{
    result = {};
    error.clear();
    const auto* audio = source >= 0 && source < project.clips.size() ? &project.clips.at(source) : nullptr;
    QList<double> times;
    if (!cues(project.markers, audio, timing.clock, times, error)) return false;
    QList<Target> shots;
    for (int i : selection) {
        if (i < 0 || i >= project.clips.size()) {
            error = "The selection changed. Reopen the impact designer.";
            return false;
        }
        const auto& c = project.clips.at(i);
        if (c.track >= 0 && !c.isTitle()) shots.append(Target{i, &c});
    }
    return pattern(std::move(shots), times, project.canvas.fps, timing, result, error);
}

bool applyImpactSeries(EditClip& clip, const QString& style, const QList<qint64>& peaks,
                       int durationMs, int strength, bool flash, QString& error, QPointF center)
{
    error.clear();
    if (peaks.isEmpty() || peaks.first() < 0 || peaks.last() >= clip.durationMs()
        || std::adjacent_find(peaks.cbegin(), peaks.cend(),
                   [](auto a, auto b) { return b - a < 20; }) != peaks.cend()) {
        error = "Choose ordered peaks within the clip, at least 20 ms apart.";
        return false;
    }
    if (peaks.size() == 1)
        return applyImpact(clip, style, peaks.first(), durationMs, strength, flash, error, center);
    auto recipe = clip;
    recipe.creativeEffects.clear();
    if (!applyImpact(recipe, style, 0, durationMs, strength, flash, error, center)) return false;

    // Use the same keyed envelopes as a single hit. Compact multiple peaks
    // into editable stack layers. Preserve the 128-key project/preset limit.
    qsizetype perLayer = 128;
    for (const auto& fx : std::as_const(recipe.creativeEffects))
        perLayer = qMin<qsizetype>(perLayer, 128 / qMax<qsizetype>(1, fx.keys.size()));
    const auto available = 32 - clip.creativeEffects.size();
    const auto capacity = (available / recipe.creativeEffects.size()) * perLayer;
    if (peaks.size() > capacity) {
        error = QString("%1 hits need more layers than this clip has free (%2 hits fit). "
                        "Increase spacing or choose fewer markers.").arg(peaks.size()).arg(capacity);
        return false;
    }
    auto layers = clip.creativeEffects;
    for (qsizetype first = 0; first < peaks.size(); first += perLayer) {
        for (const auto& fx : std::as_const(recipe.creativeEffects)) {
            auto output = fx;
            output.keys.clear();
            const auto attack = fx.keyOffsetMs;
            const auto decay = durationMs - attack;
            output.keyOffsetMs -= peaks[first];
            for (qsizetype i = first; i < qMin(peaks.size(), first + perLayer); ++i) {
                // Shorten only the crowded side of a pulse. Two neighboring
                // envelopes share one zero crossing and never add brightness.
                const auto lead = i ? qMin(attack, (peaks[i] - peaks[i - 1]) * attack / durationMs) : attack;
                const auto tail = i + 1 < peaks.size() ? qMin(decay,
                    (peaks[i + 1] - peaks[i]) * decay / durationMs) : decay;
                for (auto key : fx.keys) {
                    const auto t = key.timeMs - attack;
                    key.timeMs = peaks[i] - peaks[first] + attack
                        + qRound64(t < 0 ? double(t * lead) / attack : double(t * tail) / decay);
                    if (!output.keys.isEmpty() && key.timeMs == output.keys.last().timeMs
                        && !key.value && !output.keys.last().value) continue;
                    output.keys.append(std::move(key));
                }
            }
            if (!validCreativeEffect(output)) {
                error = "These accents are too close or too long to represent. Increase spacing or reduce duration.";
                return false;
            }
            layers.append(std::move(output));
        }
    }
    clip.creativeEffects = std::move(layers);
    return true;
}

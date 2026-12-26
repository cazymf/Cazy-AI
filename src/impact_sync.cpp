#include "impact_sync.h"

#include "creative_tools.h"
#include "impact_fx.h"
#include <QFileInfo>
#include <QImageReader>
#include <algorithm>
#include <tuple>

QList<int> impactSources(const EditProject& project, int video)
{
    if (video < 0 || video >= project.clips.size()) return {};
    const auto& target = project.clips.at(video);
    static const auto images = QImageReader::supportedImageFormats();
    struct Candidate {
        int index;
        std::tuple<bool, bool, bool, qint64> rank;
    };
    QList<Candidate> sources;
    for (int i = 0; i < project.clips.size(); ++i) {
        const auto& audio = project.clips.at(i);
        const auto overlap = qMin(audio.timelineEndMs(), target.timelineEndMs())
            - qMax(audio.timelineStartMs, target.timelineStartMs);
        if (overlap <= 0 || audio.path.isEmpty()) continue;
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
bool pattern(const EditClip& video, const QList<double>& times, int fps, const RhythmTiming& timing,
             ImpactSchedule& result, QString& error)
{
    if (fps < 1 || fps > 240 || video.track < 0 || video.path.isEmpty()
        || timing.minimumGapMs < 0 || timing.minimumGapMs > 5000 || timing.every < 1
        || timing.every > 16 || timing.skip < 0 || timing.skip >= timing.every) {
        error = "Select a video and a valid rhythm.";
        return false;
    }
    // Anchor on the project's frame lattice, including the fractional
    // residue of a front trim. The actual peak stays at that project frame.
    const double rate = fps / 1000.;
    const auto first = qRound64(video.timelineStartMs * rate);
    const auto last = qMax(first, qRound64(video.timelineEndMs() * rate) - 1);
    const auto origin = qRound64((video.timelineStartMs - video.sampleOffsetMs) * rate);
    for (const auto global : times) {
        if (global < video.timelineStartMs || global >= video.timelineEndMs()) continue;
        if (result.markers++ % timing.every != timing.skip) continue;
        const auto frame = qBound(first, qRound64(global * rate), last);
        const auto peak = qBound<qint64>(0, qRound64((frame - origin) * (1000. / fps))
            - video.sampleOffsetMs, qMax<qint64>(0, video.durationMs() - 1));
        if (!result.localPeaks.isEmpty() && peak - result.localPeaks.last() < qMax(20, timing.minimumGapMs)) {
            ++result.merged;
            continue;
        }
        result.localPeaks.append(peak);
    }
    if (result.localPeaks.isEmpty()) {
        error = result.markers ? "Move the first accent earlier in the pattern."
                               : "No markers of this type overlap the selected video.";
        return false;
    }
    return true;
}

}

bool markerImpactSchedule(const EditClip& video, const QList<TimelineMarker>& markers, int fps,
                          const RhythmTiming& timing, ImpactSchedule& result, QString& error)
{
    result = {};
    error.clear();
    if (!markerClock(timing.clock) || !TimelineMarker::valid(markers, EditProject::maxTimelineMs)) {
        error = "Choose a valid timeline marker pattern.";
        return false;
    }
    QList<double> times;
    for (const auto& marker : markers) {
        const bool hit = marker.kind == TimelineMarker::Contact;
        const bool block = marker.kind == TimelineMarker::Block;
        const auto clock = timing.clock;
        if ((clock == RhythmSource::Contacts && (hit || block)) || (clock == RhythmSource::Hits && hit)
            || (clock == RhythmSource::Blocks && block)
            || (clock == RhythmSource::Counters && marker.kind == TimelineMarker::Counter)
            || (clock == RhythmSource::Highlights && marker.kind == TimelineMarker::Highlight))
            times.append(double(marker.at)); // range start only, never the out point
    }
    if (times.isEmpty()) {
        error = timing.clock == RhythmSource::Contacts
            ? "Add Contact or Block markers, or send a marked render from Fight Studio."
            : "Add matching markers to the timeline first. A hit uses a Contact marker.";
        return false;
    }
    return pattern(video, times, fps, timing, result, error);
}

bool impactSchedule(const EditClip& video, const EditClip& audio, int fps,
                    const RhythmTiming& timing, ImpactSchedule& result, QString& error)
{
    result = {};
    error.clear();
    if (fps < 1 || fps > 240 || video.track < 0 || video.path.isEmpty() || audio.path.isEmpty()
        || timing.minimumGapMs < 0 || timing.minimumGapMs > 5000 || timing.every < 1
        || timing.every > 16 || timing.skip < 0 || timing.skip >= timing.every) {
        error = "Select a video, an overlapping audio source and a valid rhythm.";
        return false;
    }
    const auto* markers = timing.clock == RhythmSource::Beat ? &audio.music.beats
        : timing.clock == RhythmSource::Bass ? &audio.music.bassHits
        : timing.clock == RhythmSource::Transient ? &audio.music.transients : nullptr;
    if (!markers || markers->isEmpty()) {
        error = audio.music == ClipMusic{} ? "Analyze the soundtrack to find beats, bass hits and transients."
            : "No markers of this type were detected. Try a different rhythm or track.";
        return false;
    }
    QList<double> times;
    for (const auto marker : *markers)
        if (marker >= audio.startMs && marker < audio.endMs)
            times.append(audio.timelineStartMs + audio.localTimeForSource(marker));
    return pattern(video, times, fps, timing, result, error);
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

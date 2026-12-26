#include "audio_envelope.h"

#include <algorithm>
#include <cmath>

namespace {
QString decimal(double value) { return QString::number(value, 'g', 16); }

struct Level {
    double sample, gain;
};

// Use a balanced choice tree. Thirty-two gain points cost at most six
// comparisons per channel and sample, even near the end of the clip.
QString expression(const QList<Level>& levels, int first, int last)
{
    if (last == first + 1) {
        const auto a = levels.at(first), b = levels.at(last);
        if (a.gain == b.gain) return decimal(a.gain);
        return QString("(%1+(n-%2)*(%3))")
            .arg(decimal(a.gain), decimal(a.sample), decimal((b.gain - a.gain) / (b.sample - a.sample)));
    }
    const int mid = (first + last) / 2;
    return QString("if(lt(n,%1),%2,%3)")
        .arg(decimal(levels.at(mid).sample), expression(levels, first, mid), expression(levels, mid, last));
}
}

double AudioEnvelope::gainAt(const EditClip& clip, double localMs)
{
    const auto& keys = clip.audioGainKeys;
    if (keys.isEmpty()) return 1.;
    double left = clip.localTimeForSource(keys.first().sourceMs);
    if (localMs <= left) return keys.first().gain;
    for (qsizetype i = 1; i < keys.size(); ++i) {
        const double right = clip.localTimeForSource(keys.at(i).sourceMs);
        if (localMs < right)
            return std::lerp(keys.at(i - 1).gain, keys.at(i).gain, (localMs - left) / (right - left));
        left = right;
    }
    return keys.last().gain;
}

QString AudioEnvelope::filter(const EditClip& clip, double scale, qint64 firstSample, qint64 samples, int sampleRate)
{
    // The samples presented here have already been stretched and trimmed.
    // FFmpeg's frame-evaluated volume can skip a whole accent inside a PCM
    // packet. Use the post-trim sample index for the changing regions.
    const double samplesPerMs = sampleRate / 1000.;
    QList<Level> levels{{0., gainAt(clip, firstSample / samplesPerMs)}};
    for (const auto& key : clip.audioGainKeys) {
        const double sample = clip.localTimeForSource(key.sourceMs) * samplesPerMs - firstSample;
        if (sample > 0 && sample < samples) levels.append({sample, key.gain});
    }
    levels.append({double(samples), gainAt(clip, (firstSample + samples) / samplesPerMs)});
    const double initial = levels.first().gain;
    if (std::all_of(levels.cbegin(), levels.cend(), [initial](const Level& v) { return v.gain == initial; }))
        return "volume=" + decimal(scale * initial);
    return QString("aeval=exprs='val(ch)*%1*(%2)':c=same")
        .arg(decimal(scale), expression(levels, 0, int(levels.size()) - 1));
}

bool AudioEnvelope::insert(EditClip& clip, const Change& change, QString& error)
{
    error.clear();
    const auto duration = clip.localTimeForSource(clip.endMs);
    if (!std::isfinite(change.atMs) || change.atMs < 0 || change.atMs >= duration
        || change.attackMs < 1 || change.holdMs < 1
        || change.releaseMs < 1 || !std::isfinite(change.level) || change.level < 0 || change.level > 2) {
        error = "Choose a time in the clip, positive durations and a gain from 0 to 200%.";
        return false;
    }
    const auto source = [&](double local) {
        if (local <= 0) return clip.startMs;
        if (local >= duration) return clip.endMs;
        return qBound(clip.startMs, qRound64(clip.sourceForLocalTime(local)), clip.endMs);
    };
    const auto end = qMin(duration, change.atMs + change.holdMs);
    const auto from = source(change.atMs - change.attackMs);
    const auto on = source(change.atMs), off = source(end);
    const auto to = source(end + change.releaseMs);
    if (on >= off || (from == on && on != clip.startMs) || (to == off && off != clip.endMs)) {
        error = "Use longer times. Each change needs at least 1 ms of source audio.";
        return false;
    }
    QList<EditClip::AudioGainKey> next;
    for (const auto& key : clip.audioGainKeys)
        if (key.sourceMs < from) next.append(key);
    if (from < on) next.append({from, gainAt(clip, clip.localTimeForSource(from))});
    next.append({on, change.level});
    next.append({off, change.level});
    if (to > off) next.append({to, gainAt(clip, clip.localTimeForSource(to))});
    for (const auto& key : clip.audioGainKeys)
        if (key.sourceMs > to) next.append(key);
    if (next.size() > EditClip::maxAudioGainKeys) {
        error = "This change would exceed 32 gain points. Remove some points and try again.";
        return false;
    }
    clip.audioGainKeys = std::move(next);
    return true;
}

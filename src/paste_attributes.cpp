#include "paste_attributes.h"
#include "creative_tools.h"
#include "edit_commands.h"

#include <QFileInfo>
#include <cmath>

bool sameTimelineSource(const EditClip& a, const EditClip& b)
{
    return a.track == b.track && a.timelineStartMs == b.timelineStartMs && a.path == b.path
        && a.startMs == b.startMs && a.endMs == b.endMs;
}

namespace {
// Stretch relative to the source's visible start, even when the first key
// is before its trim. Do not push keys outside a short clip to force a fit.
template<class Keys>
bool stretch(Keys& keys, double ratio, qint64 limit, qint64 previousOffset = 0, qint64 newOffset = 0)
{
    if (keys.isEmpty()) return true;
    const auto at = [=](qint64 ms) { return qRound64((ms - previousOffset) * ratio) + newOffset; };
    const auto first = qMax<qint64>(0, at(keys.first().timeMs));
    const auto last = at(keys.last().timeMs);
    if (last > limit || last - first + 1 < keys.size()) return false;
    qint64 lower = first;
    for (qsizetype i = 0; i < keys.size(); ++i) {
        auto& time = keys[i].timeMs;
        time = qBound(lower, at(time), last - (keys.size() - i - 1));
        lower = time + 1;
    }
    return true;
}

bool mappedLayer(CreativeEffect& layer, double ratio)
{
    if (ratio == 1.) return validCreativeEffect(layer);
    const auto before = layer.keyOffsetMs;
    layer.keyOffsetMs = qRound64(before * ratio);
    if (qAbs(layer.keyOffsetMs) > EditProject::maxTimelineMs) return false;
    return stretch(layer.keys, ratio, EditProject::maxTimelineMs, before, layer.keyOffsetMs)
        && validCreativeEffect(layer);
}
}

bool pasteClipAttributes(const EditClip& source, EditClip& destination,
                         const AttributePaste& settings, QString& error)
{
    error.clear();
    if (source.path.isEmpty() || destination.path.isEmpty() || source.track < 0 || destination.track < 0
        || source.durationMs() < 1 || destination.durationMs() < 1) {
        error = "Choose video or still-image clips for both source and destination.";
        return false;
    }
    if (settings.empty()) { error = "Choose at least one attribute or effect."; return false; }
    const auto sourceLength = source.durationMs();
    const auto length = destination.durationMs();
    const double ratio = settings.fit ? double(length) / sourceLength : 1.;
    auto next = destination;
    if (settings.color) {
        next.brightness = source.brightness;
        next.contrast = source.contrast;
        next.saturation = source.saturation;
        next.look = source.look;
    }
    if (settings.crop) {
        next.cropLeft = source.cropLeft;
        next.cropRight = source.cropRight;
        next.cropTop = source.cropTop;
        next.cropBottom = source.cropBottom;
    }
    if (settings.blendMask) {
        next.blend = source.blend;
        next.mask = source.mask;
        next.maskWidth = source.maskWidth;
        next.maskHeight = source.maskHeight;
        next.maskFeather = source.maskFeather;
    }
    if (settings.inspectorEffect) next.effect = source.effect;
    if (settings.motionBlur) next.motionBlurFrames = source.motionBlurFrames;
    if (settings.transform) {
        next.transform = source.transform;
        next.keyframes = source.keyframes;
        if (settings.fit) {
            if (!stretch(next.keyframes, ratio, length)) {
                error = "Transform keys are too dense for the destination. Keep their spacing or use a longer shot.";
                return false;
            }
        } else if (!next.keyframes.isEmpty() && next.keyframes.last().timeMs > length) {
            // Cut at the same eased position as a timeline trim. A local
            // 1x clock avoids involving either clip's source-rate curve.
            EditClip animation;
            animation.endMs = animation.sourceDurationMs = sourceLength;
            animation.keyframes = source.keyframes;
            trimClip(animation, 0, length, 0);
            next.keyframes = std::move(animation.keyframes);
        }
    }
    if (!settings.layers.isEmpty()) {
        if (settings.replace) next.creativeEffects.clear();
        for (const int index : settings.layers) {
            if (index < 0 || index >= source.creativeEffects.size()) {
                error = "The copied effect list has changed. Copy the source again.";
                return false;
            }
        }
        if (next.creativeEffects.size() + settings.layers.size() > 32) {
            error = "The stack would exceed 32 layers. Choose fewer effects or replace the stack.";
            return false;
        }
        for (int i = 0; i < source.creativeEffects.size(); ++i) {
            if (!settings.layers.contains(i)) continue;
            auto fx = source.creativeEffects.at(i);
            if (!mappedLayer(fx, ratio)) {
                error = "The destination cannot fit all effect keys. Keep their spacing or select fewer layers.";
                return false;
            }
            next.creativeEffects.append(std::move(fx));
        }
    }
    destination = std::move(next);
    return true;
}

bool pasteSelectedAttributes(EditProject& project, const EditClip& source, const QList<int>& indices,
                             const AttributePaste& settings, int& changed, QString& error)
{
    changed = 0;
    error.clear();
    auto next = project;
    QSet<int> seen;
    int count = 0;
    for (int i : indices) {
        if (seen.contains(i)) continue;
        if (i < 0 || i >= next.clips.size()) {
            error = "The timeline changed. Select the destination clips again.";
            return false;
        }
        seen.insert(i);
        auto& clip = next.clips[i];
        if (clip.path.isEmpty() || clip.track < 0) continue;
        if (!pasteClipAttributes(source, clip, settings, error)) {
            error.prepend(QString("%1 at %2 s. ").arg(QFileInfo(clip.path).fileName())
                            .arg(clip.timelineStartMs / 1000., 0, 'f', 3));
            return false;
        }
        if (clip != project.clips.at(i)) ++count;
    }
    if (!count) {
        error = "No clips would change. Check the selected attributes and destinations.";
        return false;
    }
    changed = count;
    project = std::move(next);
    return true;
}

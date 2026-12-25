#include "impact_fx.h"

#include "creative_tools.h"
#include <algorithm>
#include <cmath>

const QList<ImpactStyle>& impactStyles()
{
    static const QList<ImpactStyle> styles{
        {"impact.strike", "Impact punch", "Fast push-in, brief shake and a short light hit", 360},
        {"impact.burst", "Prismatic burst", "Lens bloom, color separation, punch and recoil", 510},
        {"impact.recoil", "Camera recoil", "Tight handheld kick with a damped return", 300},
        {"impact.rush", "Rush focus", "Horizontal speed blur that snaps into focus on the beat", 490},
        {"impact.dream", "Dream bloom", "Warm light and a slower, softer push toward the subject", 950},
        {"impact.manga", "Manga rush", "Converging speed lines, lens dispersion and a quick camera recoil", 420,true},
        {"impact.wave", "Shock ring", "A single expanding shockwave with a short color fringe and camera kick", 580,true}
    };
    return styles;
}

const ImpactStyle* findImpactStyle(const QString& id)
{
    for (const auto& style : impactStyles())
        if (style.id == id) return &style;
    return nullptr;
}

bool applyImpact(EditClip& clip, const QString& style, qint64 localMs, int durationMs, int strength,
                 bool flash, QString& error, QPointF center)
{
    error.clear();
    const auto* recipe = findImpactStyle(style);
    if (!recipe || clip.track < 0 || clip.path.isEmpty() || localMs < 0
        || localMs >= clip.durationMs() || durationMs < 120 || durationMs > 3000 || strength < 1 || strength > 200) {
        error = "Choose an impact in a video or image clip, a duration of 120–3000 ms, and strength of 1–200%.";
        return false;
    }
    if (recipe->hasCenter && !(center.x() >= 0 && center.x() <= 1 && center.y() >= 0 && center.y() <= 1)) {
        error = "The impact center must be within the image.";
        return false;
    }
    const auto hit = qRound(durationMs * (style == "impact.rush" ? .4 : style == "impact.dream" ? .36
                                          : style == "impact.manga" ? .33 : .2));
    const auto gain = strength / 100.;
    QList<CreativeEffect> stack;
    // Each layer is an ordinary editable stack entry. Keeping the original
    // envelope on a trimmed shot allows handles to be extended again later.
    const auto add = [&](const QString& id, double amount, double attack, double decay, QString easing = "ease-out") {
        const double scaled = id == "retro.rgb" ? qMax(1, qRound(amount * gain))
                            : id == "style.focus_lines" ? qMin(100.,amount * gain) : amount * gain;
        CreativeEffect fx{id, scaled};
        fx.keyOffsetMs = hit - localMs;
        fx.keys = {{qMax(0, hit - qRound(attack * hit)), 0, "linear"},
                   {hit, scaled, "ease-in"},
                   {hit + qMax(1, qRound(decay * (durationMs - hit))), 0, easing}};
        stack.append(std::move(fx));
    };
    if (style == "impact.strike") {
        add("camera.zoom", 13, 1., 1.);
        add("camera.shake", 1.45, .2, .85);
        if (flash) add("color.exposure", .95, .4, .32);
    } else if (style == "impact.burst") {
        add("camera.zoom", 18, .94, 1.);
        add("camera.shake", 1.8, .3, .75);
        add("retro.rgb", 8, .52, .45);
        add("light.bloom", .49, 1., .92);
        if (flash) add("color.exposure", .8, .32, .33);
    } else if (style == "impact.recoil") {
        add("camera.zoom", 5, .55, 1.);
        add("camera.shake", 2.2, .26, 1.);
    } else if (style == "impact.rush") {
        add("camera.zoom", 22, 1., 1.);
        CreativeEffect streak{"blur.horizontal", 12 * gain};
        streak.keyOffsetMs = hit - localMs;
        streak.keys = {{0, 0}, {qRound(hit * .68), 12 * gain, "ease-in"}, {hit, 0, "ease-out"}};
        stack.append(streak);
        if (flash) add("color.exposure", .53, .18, .43);
    } else if (recipe->hasCenter) {
        const bool manga = style == "impact.manga";
        add("camera.zoom", manga ? 16. : 9., 1., 1.);
        add("camera.shake", manga ? 1.1 : 1.5, .35, .7);
        // Consecutive radial passes share a single GPU upload. Their origin
        // belongs to the layer input before the camera transform.
        if (manga) {
            add("style.focus_lines",72.,1.,1.);
            stack.last().centerX = center.x();
            stack.last().centerY = center.y();
        } else {
            CreativeEffect wave{"distort.shockwave",24};
            wave.keyOffsetMs = hit - localMs;
            wave.centerX = center.x();
            wave.centerY = center.y();
            // Progress expands in one direction. Both 100 and 0 are clear
            // frames. Hold the clear endpoint until the next pulse starts.
            wave.keys = {{qRound(.54 * hit),0,"hold"},{hit,24,"linear"},{durationMs,100,"ease-out"}};
            stack.append(wave);
        }
        add("distort.prism",manga ? 21. : 32., .64,.54);
        stack.last().centerX = center.x();
        stack.last().centerY = center.y();
        if (flash) add("color.exposure",manga ? .48 : .68,.35,.31);
    } else {
        add("light.halation", .42, 1., 1., "smoothstep");
        add("light.bloom", .39, .9, .88, "smoothstep");
        add("camera.zoom", 7, 1., 1., "smoothstep");
    }
    if (stack.size() + clip.creativeEffects.size() > 32) {
        error = QString("This impact needs %1 effect slots. Remove or combine layers first.").arg(stack.size());
        return false;
    }
    for (const auto& effect : std::as_const(stack)) {
        if (!validCreativeEffect(effect)) {
            error = "The impact could not be placed at the requested time or strength.";
            return false;
        }
    }
    clip.creativeEffects.append(stack);
    return true;
}

bool isCameraEffect(const CreativeEffect& effect)
{
    return effect.id == "camera.zoom" || effect.id == "camera.shake";
}

bool isLightEffect(const CreativeEffect& effect)
{
    return effect.id == "light.bloom" || effect.id == "light.halation" || effect.id == "light.streak";
}

CameraMotion cameraMotion(const EditClip& clip, const QString& localSeconds)
{
    QStringList scale, x, y;
    for (const auto& fx : clip.creativeEffects) {
        if (!isCameraEffect(fx)) continue;
        const auto envelope = creativeEnvelope(fx, localSeconds);
        if (fx.id == "camera.zoom") {
            scale << envelope;
            continue;
        }
        // The clock follows each layer across cuts and preview ranges.
        // Non-harmonic components avoid a simple side-to-side oscillation.
        const auto t = QString("(%1+(%2))").arg(localSeconds).arg(fx.keyOffsetMs / 1000., 0, 'f', 6);
        const auto amp = QString("(%1)/100").arg(envelope);
        x << QString("(%1)*(.62*sin(48.1*%2+.4)+.29*sin(85.7*%2+2.1))").arg(amp, t);
        y << QString("(%1)*(.57*sin(57.3*%2+2.6)+.26*sin(97.4*%2))").arg(amp, t);
        // Overscan is proportional to the instantaneous displacement limit.
        scale << QString("2.35*(%1)").arg(envelope);
    }
    if (scale.isEmpty()) return {};
    const auto shift = [](const QStringList& offsets) {
        return offsets.isEmpty() ? QString{} : QString("clip(%1,-.08,.08)").arg(offsets.join('+'));
    };
    return {QString("(1+min(.75,(%1)/100))").arg(scale.join('+')), shift(x), shift(y)};
}

QStringList glowGraph(const CreativeEffect& effect, QStringList& mask, const QString& instance,
                     int canvasShortEdge, int fps, qint64 firstFrame, qint64 frames)
{
    if (!isLightEffect(effect) || !validCreativeEffect(effect) || fps < 1 || frames < 1 || firstFrame < 0)
        return {};

    // Use the same rounded millisecond clock as creativeRenderFilters.
    // Each [start,end) covers a nonzero portion of the local render window,
    // including runs outside the keys when the nearest key stays nonzero.
    const auto frameFor = [&](qint64 ms) {
        const auto t = ms - effect.keyOffsetMs;
        if (t <= 0) return qint64(0);
        return qBound<qint64>(0, ((2 * t - 1) * fps + 1999) / 2000 - firstFrame, frames);
    };
    QList<std::pair<qint64, qint64>> spans;
    const auto cover = [&](qint64 start, qint64 end) {
        if (start >= end) return;
        if (!spans.isEmpty() && spans.last().second == start)
            spans.last().second = end;
        else
            spans.append({start, end});
    };
    const auto& keys = effect.keys;
    if (keys.isEmpty()) {
        if (effect.value > 0) cover(0, frames);
    } else {
        if (keys.first().value > 0) cover(0, frameFor(keys.first().timeMs));
        for (qsizetype i = 1; i < keys.size(); ++i) {
            const auto& left = keys.at(i - 1);
            const auto& right = keys.at(i);
            if (!left.value && (!right.value || right.easing == "hold")) continue;
            cover(frameFor(left.timeMs + (left.value == 0)), frameFor(right.timeMs));
        }
        if (keys.last().value > 0) cover(frameFor(keys.last().timeMs), frames);
    }
    if (spans.isEmpty()) return {"null"};
    QString gate;
    if (spans.size() > 1 || spans.first().first || spans.first().second != frames) {
        QStringList enabled;
        for (const auto& [start, end] : std::as_const(spans))
            enabled << QString("between(n,%1,%2)").arg(start).arg(end - 1);
        gate = ":enable='" + enabled.join('+') + "'";
    }

    auto filters = creativeRenderFilters(effect, fps, firstFrame, frames, instance);
    if (filters.isEmpty()) return {};
    // Take a copy of the coverage at this exact point in the effect stack.
    // Later flips must still affect the original matte independently.
    const auto coverage = "[" + instance + "coverage]";
    const auto onward = "[" + instance + "onward]";
    const auto highlights = "[" + instance + "highlights]";
    mask << "split=2" + coverage + onward + ";" + onward + "null";
    // The final filter is the existing keyframed blend. Feed it a soft-knee
    // highlight pass. Keeping that pass separate leaves the source detail sharp.
    const auto blend = filters.takeLast();
    const auto main = "[" + instance + "main]";
    const auto bright = "[" + instance + "bright]";
    const auto glow = "[" + instance + "glow]";
    const bool warm = effect.id == "light.halation";
    const bool streak = effect.id == "light.streak";
    const double factor = qBound(.15, canvasShortEdge / 1080., 4.);
    const auto knee = [&](double tint) {
        return QString("'clip((val-%1)*%2,0,255)'").arg(warm ? 156 : 140).arg(2.22 * tint, 0, 'f', 5);
    };
    const auto highlight = QString("lutrgb=r=%1:g=%2:b=%3").arg(knee(streak ? .65 : 1.),
        knee(warm ? .26 : .95), knee(warm ? .065 : 1.));
    const auto softness = QString("gblur=sigma=%1:sigmaV=%2:steps=2")
        .arg(factor * (streak ? 85 : warm ? 12 : 20), 0, 'f', 4)
        .arg(factor * (streak ? 2 : warm ? 12 : 20), 0, 'f', 4);
    // Multiply the RGB highlights by the gray matte before diffusion. FFmpeg's
    // two-input premultiply can negotiate an opaque alpha for a gray plane.
    filters << "format=gbrp";
    filters << "split=2" + main + bright + ";" + bright + highlight + gate + highlights + ";"
        + highlights + coverage + "blend=all_mode=multiply" + gate + "," + softness + gate + glow + ";"
        + main + glow + blend + gate;
    return filters;
}

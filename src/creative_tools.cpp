#include "creative_tools.h"
#include "impact_fx.h"
#include "impact_sync.h"
#include "radial_fx.h"
#include "edit_commands.h"
#include "retime.h"
#include "gl_transition_renderer.h"
#include "lyrics_analysis.h"
#include "reference_style.h"
#include <QFontDatabase>
#include <QJsonArray>
#include <QMap>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace {
const QMap<QString, QString>& glPorts()
{
    static const QMap<QString, QString> ports{
#include "gl_transition_ports.inc"
    };
    return ports;
}
}

QString libraryTransitionExpression(const QString& style)
{
    // FFmpeg's xfade custom progress runs backwards (A=1 → B=0).
    // Work on the RGB planes. Give the dip a short fully neutral center.
    if (style == "cai.DipToBlack")
        return "if(gt(P,0.5),A,B)*clip((abs(2*P-1)-0.1)/0.9,0,1)";
    if (style == "cai.DipToWhite")
        return "255-(255-if(gt(P,0.5),A,B))*clip((abs(2*P-1)-0.1)/0.9,0,1)";
    if (style == "cai.SoftDissolve")
        return "sqrt(max(0,B*B+(A*A-B*B)*P*P*(3-2*P)))";
    return glPorts().value(style);
}

QStringList libraryTransitions()
{
    static const auto styles = QStringLiteral(
        "fade wipeleft wiperight wipeup wipedown slideleft slideright slideup slidedown circlecrop rectcrop distance "
        "fadeblack fadewhite radial smoothleft smoothright smoothup smoothdown circleopen circleclose vertopen "
        "vertclose horzopen horzclose dissolve pixelize diagtl diagtr diagbl diagbr hlslice hrslice vuslice vdslice "
        "hblur fadegrays wipetl wipetr wipebl wipebr squeezeh squeezev zoomin fadefast fadeslow hlwind hrwind vuwind "
        "vdwind coverleft coverright coverup coverdown revealleft revealright revealup revealdown").split(' ');
    static const auto gpuStyles = [] {
        auto names = GlTransitionRenderer::catalog();
        for (auto& name : names)
            name.prepend("gpu.");
        return names;
    }();
    static const QStringList catalog = QStringList{"fade", "cai.DipToBlack", "cai.DipToWhite", "cai.SoftDissolve"}
        + styles.mid(1) + glPorts().keys() + gpuStyles;
    return catalog;
}

bool validLibraryTransition(const EditClip& clip)
{
    if (clip.transitionStyle.isEmpty())
        return clip.transitionMs == 0 && clip.transitionOffsetMs == 0;
    return libraryTransitions().contains(clip.transitionStyle) && clip.transitionMs >= 100 && clip.transitionMs <= 10000
        && clip.transitionOffsetMs >= -EditProject::maxTimelineMs && clip.transitionOffsetMs <= EditProject::maxTimelineMs;
}

QList<TransformKeyframe> titleAnimationKeys(const EditClip& clip, const QString& animation)
{
    const auto duration = clip.durationMs();
    if (duration < 12 || (animation != "fade" && animation != "pop" && animation != "rise")) return {};
    auto entrance = clip.transform;
    entrance.opacity *= .2;
    if (animation == "pop") entrance.scale = qMax(.05, entrance.scale * .76);
    if (animation == "rise") entrance.y = qMin(2.0, entrance.y + .065);
    const auto enterMs = qMin(160LL, duration / 3);
    const auto exitMs = qMin(120LL, duration / 4);
    auto exit = clip.transform;
    exit.opacity = 0;
    return {{0, entrance}, {enterMs, clip.transform}, {duration - exitMs, clip.transform}, {duration, exit}};
}

const QList<CreativeTool>& creativeTools()
{
    static const QList<CreativeTool> tools{
        // gblur only inherits sigmaV from sigma at init. Update both for each key.
        {"blur.gaussian", "Gaussian blur", "Motion", "sigma", 0.1, 30, 4, "gblur=sigma=%1:sigmaV=%1"},
        {"blur.horizontal", "Horizontal directional blur", "Motion", "sigma", 0, 30, 6, "gblur=sigma=%1:sigmaV=0"},
        {"blur.vertical", "Vertical directional blur", "Motion", "sigma", 0.1, 30, 6, "gblur=sigma=0:sigmaV=%1"},
        {"blur.zoom", "Radial zoom blur", "GPU motion", "percent", 0, 65, 24, ""},
        {"blur.spin", "Spin blur", "GPU motion", "degrees", -45, 45, 14, ""},
        {"light.rays", "Light rays", "GPU light", "strength", 0, 1.5, .65, ""},
        {"style.focus_lines", "Anime focus lines", "GPU motion", "percent", 0, 100, 58, ""},
        {"distort.shockwave", "Shockwave", "GPU motion", "progress", 0, 100, 40, ""},
        {"distort.prism", "Prism dispersion", "GPU light", "percent", 0, 100, 36, ""},
        {"distort.chroma", "Chroma displacement", "Distortion", "pixels", 1, 32, 6, "chromashift=cbh=%1:crh=-%1", true},
        {"distort.lens", "Lens distortion", "Distortion", "coefficient", -0.5, 0.5, 0.18, "lenscorrection=k1=%1"},
        {"retro.rgb", "RGB split", "Retro", "pixels", 0, 32, 6, "rgbashift=rh=%1:bh=-%1", true},
        {"camera.zoom", "Punch zoom", "Motion", "percent", 0, 55, 12, ""},
        {"camera.shake", "Camera shake", "Motion", "percent", 0, 6, 1.2, ""},
        {"light.bloom", "Highlight bloom", "Light", "strength", 0, 1, .62, "blend=all_mode=screen:c0_opacity=%1:c1_opacity=%1:c2_opacity=%1"},
        {"light.halation", "Warm halation", "Light", "strength", 0, 1, .5, "blend=all_mode=screen:c0_opacity=%1:c1_opacity=%1:c2_opacity=%1"},
        {"light.streak", "Lens streaks", "Light", "strength", 0, 1, .78, "blend=all_mode=screen:c0_opacity=%1:c1_opacity=%1:c2_opacity=%1"},
        {"retro.grain", "Film grain", "Retro", "strength", 1, 40, 12, "noise=all_seed=4271:all_strength=%1:all_flags=u", true},
        {"color.cas", "Contrast adaptive sharpening", "Color", "strength", 0, 1, 0.45, "cas=strength=%1"},
        {"color.deband", "Debanding", "Color", "threshold", 0.002, 0.12, 0.02, "deband=1thr=%1:2thr=%1:3thr=%1"},
        {"color.hue", "Hue rotation", "Color", "degrees", -180, 180, 30, "hue=h=%1"},
        {"color.lift", "Brightness", "Color", "amount", -0.5, 0.5, 0.12, "lutyuv=y='clip(val+219*%1,16,235)'"},
        {"color.contrast", "Contrast", "Color", "amount", 0.1, 3, 1.25, "lutyuv=y='clip((val-126)*%1+126,16,235)'"},
        {"color.saturation", "Saturation", "Color", "amount", 0, 3, 1.3, "hue=s=%1"},
        {"color.vignette", "Vignette", "Color", "radians", 0.01, 1.3, 0.54, "vignette=angle=%1"},
        {"color.vibrance", "Vibrance", "Color", "amount", -1, 1, 0.35, "vibrance=intensity=%1"},
        {"color.exposure", "Exposure", "Color", "stops", -3, 3, 0.5, "exposure=exposure=%1"},
        {"color.chroma_denoise", "Chroma denoise", "Color", "threshold", 1, 80, 30, "chromanr=thres=%1", true},
        {"color.isolate_red", "Isolate red", "Color", "similarity", 0.01, 0.4, 0.14, "colorhold=color=red:similarity=%1:blend=0.1"},
        {"style.mosaic", "Mosaic", "Stylization", "pixels", 2, 64, 12, "pixelize=width=%1:height=%1", true},
        {"style.negative", "Negative", "Stylization", "", 0, 0, 0, "negate"},
        {"style.mirror", "Horizontal mirror", "Stylization", "", 0, 0, 0, "hflip"},
        {"style.flip", "Vertical flip", "Stylization", "", 0, 0, 0, "vflip"},
        {"color.monochrome", "Classic monochrome", "Color", "", 0, 0, 0, "hue=s=0"},
        {"color.sepia", "Sepia tone", "Color", "", 0, 0, 0, "lutyuv=u=104:v=147"},
        {"color.warm", "Warm amber grade", "Color", "", 0, 0, 0, "lutyuv=u='clip(val-12,16,240)':v='clip(val+10,16,240)'"},
        {"color.cool", "Cool blue grade", "Color", "", 0, 0, 0, "lutyuv=u='clip(val+12,16,240)':v='clip(val-8,16,240)'"},
        {"color.highkey", "High-key soft grade", "Color", "", 0, 0, 0, "lutyuv=y='clip(16+219*pow(clip((val-16)/219,0,1),0.7),16,235)'"},
        {"color.lowkey", "Low-key dark grade", "Color", "", 0, 0, 0, "lutyuv=y='clip(16+219*pow(clip((val-16)/219,0,1),1.5),16,235)'"},
        {"style.posterize", "Graphic posterize", "Stylization", "", 0, 0, 0, "lutyuv=y='16+round((val-16)/31)*31':u='128+round((val-128)/32)*32':v='128+round((val-128)/32)*32'"},
        {"style.solarize", "Solarize highlights", "Stylization", "", 0, 0, 0, "lutyuv=y='if(gte(val,126),251-val,val)'"},
    };
    return tools;
}

namespace {
const CreativeTool* findTool(const QString& id)
{
    const auto& tools = creativeTools();
    const auto match = std::find_if(tools.cbegin(), tools.cend(), [&id](const auto& tool) { return id == tool.id; });
    return match == tools.cend() ? nullptr : &*match;
}

bool applyTransition(EditProject& project, int& selection, int target, const QJsonObject& settings, QString& error)
{
    const auto style = settings.value("style").toString();
    const auto duration = settings.value("durationMs").toInteger();
    if (settings.size() != 2 || style.isEmpty()) {
        error = "Choose a valid library transition and duration.";
        return false;
    }
    const bool audio = project.clips.at(target).transitionStyle.isEmpty() || hasAutomaticCrossfade(project, target);
    return editTransition(project, selection, target, {style, duration, audio}, error);
}

bool canAnimate(const QString& id)
{
    const auto* tool = findTool(id);
    return tool && *tool->parameter && id != "retro.grain" && id != "color.lift" && id != "color.contrast";
}

bool expressionAnimation(const QString& id)
{
    return id == "color.hue" || id == "color.saturation" || id == "color.vignette";
}

QStringList easingNames() { return {"linear", "hold", "ease-in", "ease-out", "smoothstep"}; }

double ease(double p, const QString& mode)
{
    if (mode == "hold") return p >= 1 ? 1 : 0;
    if (mode == "ease-in") return p * p;
    if (mode == "ease-out") return p * (2 - p);
    if (mode == "smoothstep") return p * p * (3 - 2 * p);
    return p;
}

QString easedExpression(const QString& p, const QString& mode)
{
    if (mode == "hold") return QString("gte(%1,1)").arg(p);
    if (mode == "ease-in") return QString("pow(%1,2)").arg(p);
    if (mode == "ease-out") return QString("(1-pow(1-%1,2))").arg(p);
    if (mode == "smoothstep") return QString("(pow(%1,2)*(3-2*%1))").arg(p);
    return p;
}

enum class EditOperation { Move, Trim, TrimRange, Split, Duplicate, CutRange, Remove, ClearEffects,
    MotionBlur, TransitionDuration, RemoveTransition, CutAtBeats, AlignImpact, BeatRamp, VelocityMotion, Impact, RhythmImpact };

struct EditParameter {
    const char* name;
    qint64 minimum;
    qint64 maximum;
    QJsonValue fallback;
    bool flag = false;
    bool normalized = false;
};

struct EditTool {
    QString id;
    QString description;
    EditOperation operation;
    QList<EditParameter> parameters;
};

const QList<EditTool>& editingTools()
{
    static const QList<EditTool> tools = [] {
    QList<EditTool> commands{
        {"clip.move", "Move a clip to a timeline position and track", EditOperation::Move,
            {{"timelineMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined},
             {"track", -EditProject::maxTracks, EditProject::maxTracks - 1, QJsonValue::Null}}},
        {"clip.trim", "Trim source in and out, preserving animation and fades", EditOperation::Trim,
            {{"inMs", 0, EditProject::maxMediaMs, QJsonValue::Undefined},
             {"outMs", 0, EditProject::maxMediaMs, QJsonValue::Undefined}}},
        {"clip.trimRange", "Keep a range on the target clip using absolute timeline milliseconds", EditOperation::TrimRange,
            {{"startMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined},
             {"endMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined}}},
        {"clip.cutRange", "Remove a range from the target clip while keeping the rest at its original timeline position",
            EditOperation::CutRange, {{"startMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined},
             {"endMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined}}},
        {"clip.cutAtBeats", "Split the target video clip at detected beats within this timeline range",
            EditOperation::CutAtBeats, {{"startMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined},
             {"endMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined}}},
        {"clip.alignImpact", "Move the clip so a user-specified impact time lines up with the nearest detected beat",
            EditOperation::AlignImpact, {{"impactMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined}}},
        {"clip.beatRamp", "Slow down at an impact timeline position and speed back up. Move the clip so the impact lands on the nearest beat or bass hit.",
            EditOperation::BeatRamp, {{"impactMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined},
                {"slowPercent", 10, 100, 45}, {"leadSourceMs", 40, 10000, 450}, {"exitSourceMs", 40, 10000, 450},
                {"bassHit", 0, 0, false, true}}},
        {"clip.velocityMotion", "Interpolate source frames before compositing. Set rife true to use local RIFE GPU or interpolate true for optical flow. Shutter degrees control vector blur, with 0 disabling blur.",
            EditOperation::VelocityMotion, {{"interpolate", 0, 0, QJsonValue::Null, true},
                {"rife", 0, 0, QJsonValue::Null, true},
                {"shutter", 0, 360, QJsonValue::Null}}},
        {"clip.motionBlur", "Set motion trail strength for a video clip using 1 to 8 frames, with 1 disabling the blur",
            EditOperation::MotionBlur, {{"frames", 1, 8, QJsonValue::Undefined}}},
        {"transition.duration", "Change the duration of the clip's existing library transition",
            EditOperation::TransitionDuration, {{"durationMs", 100, 10000, QJsonValue::Undefined}}},
        {"transition.remove", "Remove the selected clip's transition and restore a cut",
            EditOperation::RemoveTransition, {}},
        {"clip.split", "Split a clip at a timeline position", EditOperation::Split,
            {{"timelineMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined}}},
        {"clip.duplicate", "Insert a copy after the target, shifting later clips on its track", EditOperation::Duplicate, {}},
        {"clip.remove", "Remove a clip, optionally closing the gap on its track", EditOperation::Remove,
            {{"ripple", 0, 0, false, true}}},
        {"effects.clear", "Clear the registered effect stack", EditOperation::ClearEffects, {}},
    };
    for (const auto& style : impactStyles()) {
        commands.append({style.id, style.description + ". Place the peak at a timeline time.", EditOperation::Impact,
            {{"impactMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined},
             {"durationMs", 120, 3000, style.durationMs}, {"strength", 1, 200, 100}, {"flash", 0, 0, true, true}}});
        commands.append({style.id + ".sync",
            style.description + ". Rhythm from audio: 1 beats, 2 bass, 3 transients. From timeline markers only: "
            "4 hits and blocks, 5 hits, 6 blocks, 7 counters, 8 highlights. A hit means Contact. "
            "Count every Nth marker after skipping the first K, where K is less than N.",
            EditOperation::RhythmImpact,
            {{"sourceIndex", -1, 99999, -1}, {"rhythm", 1, int(RhythmSource::Highlights), 1}, {"every", 1, 16, 1}, {"skip", 0, 15, 0},
             {"gapMs", 20, 5000, 150}, {"durationMs", 120, 3000, style.durationMs},
             {"strength", 1, 200, 100}, {"flash", 0, 0, false, true}}});
        if (style.hasCenter) {
            for (const qsizetype i : {commands.size()-2, commands.size()-1})
                for (const auto* axis : {"centerX","centerY"})
                    commands[i].parameters.append({axis,0,1,.5,false,true});
        }
    }
    return commands;
    }();
    return tools;
}

bool keepTimelineRanges(EditProject& project, int& selection, int target, const QJsonObject& settings, QString& error)
{
    const auto ranges = settings.value("ranges").toArray();
    const auto& original = project.clips[target];
    if (settings.size() != 1 || ranges.isEmpty() || ranges.size() > 64 || original.track < 0
        || original.isTitle() || !original.transitionStyle.isEmpty()) {
        error = "Keep between one and 64 detected ranges on one video clip without a library transition.";
        return false;
    }
    const auto origin = original.timelineStartMs;
    qint64 previous = origin;
    qint64 cursor = origin;
    QList<EditClip> retained;
    for (const auto& item : ranges) {
        const auto range = item.toObject();
        const auto start = range.value("startMs").toInteger(-1);
        const auto end = range.value("endMs").toInteger(-1);
        if (range.size() != 2 || start < previous || end <= start || end > original.timelineEndMs()) {
            error = "Detected ranges must be ordered, nonoverlapping, and inside the target clip.";
            return false;
        }
        const auto in = qRound64(original.sourceForLocalTime(start - origin));
        const auto out = end == original.timelineEndMs() ? original.endMs
            : qRound64(original.sourceForLocalTime(end - origin));
        if (!original.visibleTrim(in, out, cursor, project.canvas.fps)) {
            error = "A detected range contains no project frame.";
            return false;
        }
        auto fragment = original;
        trimClip(fragment, in, out, cursor);
        cursor = fragment.timelineEndMs();
        retained.append(std::move(fragment));
        previous = end;
    }
    project.clips.removeAt(target);
    for (int i = 0; i < retained.size(); ++i)
        project.clips.insert(target + i, retained.at(i));
    if (selection > target)
        selection += int(retained.size()) - 1;
    return true;
}

bool setVelocity(EditProject& project, int target, const QList<VelocityKey>& keys, qint64 position, QString& error)
{
    return retimeClip(project, target, project.clips.at(target).speed, keys, position,
                      FollowMode::RequireSpace, error);
}

bool setVelocityAction(EditProject& project, int target, const QJsonObject& settings, QString& error)
{
    const auto values = settings.value("points");
    QList<VelocityKey> keys;
    if (settings.size() != 1 || !values.isArray() || values.toArray().size() > 24 || values.toArray().size() == 1) {
        error = "Provide 2 to 24 velocity points, or an empty list to clear the curve.";
        return false;
    }
    const auto& clip = project.clips.at(target);
    for (const auto& value : values.toArray()) {
        const auto point = value.toObject();
        const auto source = point.value("sourceMs").toInteger(-1);
        if (point.size() != 2 || source < 0 || source > qMax(clip.endMs, clip.sourceDurationMs)) {
            error = "Velocity points must reference valid source timestamps.";
            return false;
        }
        keys.append({source, point.value("rate").toDouble(0)});
    }
    return setVelocity(project, target, keys, clip.timelineStartMs, error);
}

bool addTextOverlay(EditProject& project, int& selection, int target, const QJsonObject& settings, QString& error)
{
    const auto source = project.clips.at(target);
    const auto text = settings.value("text").toString();
    const auto position = settings.value("position").toString("center");
    if (source.track < 0 || source.isTitle() || source.path.isEmpty() || text.trimmed().isEmpty()
        || text.size() > 4096 || (position != "top" && position != "center" && position != "bottom")
        || (settings.contains("position") && !settings.value("position").isString())
        || settings.size() != (settings.contains("position") ? 2 : 1)
        || source.durationMs() < 1 || source.timelineStartMs < 0
        || source.timelineEndMs() > EditProject::maxTimelineMs) {
        error = "Select a video or image clip and provide nonempty overlay text (up to 4,096 characters).";
        return false;
    }
    const auto start = source.timelineStartMs;
    const auto end = source.timelineEndMs();
    auto track = project.videoTracks - 1;
    const auto occupied = std::any_of(project.clips.cbegin(), project.clips.cend(), [track, start, end](const EditClip& clip) {
        return clip.track == track && clip.timelineStartMs < end && clip.timelineEndMs() > start;
    });
    if (occupied || track <= source.track) {
        if (project.videoTracks >= EditProject::maxTracks) {
            error = "Free the top video track over the selected clip before adding an overlay.";
            return false;
        }
        track = project.videoTracks++;
    }
    EditClip title;
    title.title = text;
    title.track = track;
    title.timelineStartMs = start;
    title.endMs = end - start;
    title.transform.y = position == "top" ? -.30 : position == "bottom" ? .30 : 0;
    title.titleStyle.outlineWidth = 2;
    selection = int(project.clips.size());
    project.clips.append(std::move(title));
    return true;
}

QList<TransformKeyframe> lyricOpeningKeys(const EditClip& title, const QString& animation)
{
    if (animation == "none") return {};
    auto opening = title.transform;
    opening.opacity = animation == "pop" ? .55 : 0;
    if (animation == "pop") opening.scale = .88;
    if (animation == "rise") opening.y += .05;
    return {{0, opening}, {qMin(100LL, title.endMs / 2), title.transform}};
}

bool placeLyrics(EditProject& project, int& selection, int target, const QJsonObject& settings, QString& error)
{
    const auto source = project.clips.at(target);
    const auto words = settings.value("words").toArray();
    const auto animate = settings.value("animated");
    const auto reference = settings.value("referenceStyle");
    auto remaining = settings;
    remaining.remove("words");
    remaining.remove("animated");
    remaining.remove("referenceStyle");
    if (source.isTitle() || words.isEmpty() || words.size() > maxLyricWords
        || !settings.value("words").isArray() || !remaining.isEmpty()
        || (!animate.isUndefined() && !animate.isBool())) {
        error = "Provide timed words for a source-backed clip and optionally choose per-word animation.";
        return false;
    }
    if (!reference.isUndefined() && (!reference.isObject() || !validateLyricReferenceStyle(reference.toObject(), error))) {
        if (error.isEmpty()) error = "Provide a valid reference lyric style object.";
        return false;
    }
    const auto style = reference.toObject();
    const auto layouts = style.value("layouts").toArray();
    QList<EditClip> titles;
    auto previous = source.timelineStartMs;
    for (const auto& entry : words) {
        const auto word = entry.toObject();
        const auto start = word.value("startMs").toInteger(-1);
        const auto end = word.value("endMs").toInteger(-1);
        const auto text = word.value("text").toString().simplified();
        if (word.size() != 3 || text.isEmpty() || text.size() > 80 || start < previous || end <= start || end - start < 24
            || end > source.timelineEndMs()) {
            error = "Lyric words must be consecutive timed entries within the audio clip, with at least 24 ms per entry.";
            return false;
        }
        EditClip title;
        title.title = text;
        title.titleSize = 82;
        title.timelineStartMs = start;
        title.endMs = end - start;
        title.transform.y = .27;
        const auto animation = style.isEmpty() ? (animate.toBool(true) ? QString("pop") : QString("none"))
                                               : style.value("animation").toString();
        if (!style.isEmpty()) {
            const auto layout = layouts.at(titles.size() % layouts.size()).toObject();
            title.title = style.value("uppercase").toBool() ? text.toUpper() : text;
            title.titleStyle.family = style.value("font").toString();
            title.titleSize = layout.value("size").toInt();
            title.transform.x = layout.value("x").toDouble();
            title.transform.y = layout.value("y").toDouble();
            title.blend = style.value("blend") == "difference" ? BlendMode::Difference : BlendMode::Normal;
        }
        title.keyframes = lyricOpeningKeys(title, animation);
        titles.append(std::move(title));
        previous = end;
    }
    auto track = project.videoTracks - 1;
    const auto start = titles.first().timelineStartMs;
    const auto end = titles.last().timelineEndMs();
    const auto conflicts = std::any_of(project.clips.cbegin(), project.clips.cend(), [track, start, end](const EditClip& clip) {
        return clip.track == track && clip.timelineStartMs < end && clip.timelineEndMs() > start;
    });
    if (conflicts) {
        if (project.videoTracks == EditProject::maxTracks) {
            error = "Free the top video track in the requested lyric range to place editable titles.";
            return false;
        }
        track = project.videoTracks++;
    }
    for (auto& title : titles)
        title.track = track;
    selection = int(project.clips.size());
    project.clips += titles;
    return true;
}

QJsonArray titleStyleParameters()
{
    QJsonArray parameters;
    for (const auto* name : {"font", "color", "gradientEnd", "glowColor", "outlineColor", "animation"})
        parameters.append(QJsonObject{{"name", name}, {"type", "string"}});
    const auto add = [&parameters](const char* name, int minimum, int maximum) {
        parameters.append(QJsonObject{{"name", name}, {"type", "integer"}, {"minimum", minimum}, {"maximum", maximum}});
    };
    add("glowRadius", 0, 48);
    add("outlineWidth", 0, 24);
    add("letterSpacing", -8, 48);
    add("revealMs", 0, 1200);
    add("size", 8, 300);
    parameters.append(QJsonObject{{"name", "wholeTrack"}, {"type", "boolean"}, {"default", false}});
    return parameters;
}

bool customTitleMotion(const EditClip& clip)
{
    if (clip.keyframes.isEmpty()) return false;
    // Old projects have no preset provenance. Recognize only exact matches,
    // including every transform channel, key time and easing handle.
    for (const auto* name : {"fade", "rise", "pop"}) {
        if (clip.keyframes == titleAnimationKeys(clip, name) || clip.keyframes == lyricOpeningKeys(clip, name))
            return false;
    }
    return true;
}

bool styleTitle(EditProject& project, int target, const QJsonObject& settings, QString& error)
{
    const auto& selected = project.clips.at(target);
    if (!selected.isTitle() || settings.isEmpty()) {
        error = "Select an editable title and choose at least one text style change.";
        return false;
    }
    auto remaining = settings;
    static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    for (const auto& item : titleStyleParameters()) {
        const auto definition = item.toObject();
        const auto name = definition.value("name").toString();
        const auto value = remaining.take(name);
        if (value.isUndefined())
            continue;
        const auto kind = definition.value("type").toString();
        const auto number = value.toInteger(-1000);
        const auto text = value.toString();
        const bool valid = kind == "integer" ? number >= definition.value("minimum").toInt() && number <= definition.value("maximum").toInt()
            : kind == "boolean" ? value.isBool()
            : !value.isString() ? false
            : name == "font" ? (text.isEmpty() || (text.size() <= 128
                && QFontDatabase::families().contains(text, Qt::CaseInsensitive)))
            : name == "animation" ? QStringList{"none", "fade", "pop", "rise"}.contains(text)
            : (name == "gradientEnd" && text.isEmpty()) || hex.match(text).hasMatch();
        if (!valid) {
            error = "Invalid title style parameter: " + name;
            return false;
        }
    }
    if (!remaining.isEmpty()) {
        error = "Unsupported title style parameter.";
        return false;
    }
    const int track = selected.track;
    const bool wholeTrack = settings.value("wholeTrack").toBool();
    for (int index = 0; index < project.clips.size(); ++index) {
        auto& clip = project.clips[index];
        if (!clip.isTitle() || (index != target && (!wholeTrack || clip.track != track)))
            continue;
        auto& style = clip.titleStyle;
        style.family = settings.value("font").toString(style.family);
        style.gradientEnd = settings.value("gradientEnd").toString(style.gradientEnd);
        style.glowColor = settings.value("glowColor").toString(style.glowColor);
        style.outlineColor = settings.value("outlineColor").toString(style.outlineColor);
        style.glowRadius = settings.value("glowRadius").toInt(style.glowRadius);
        style.outlineWidth = settings.value("outlineWidth").toInt(style.outlineWidth);
        style.letterSpacing = settings.value("letterSpacing").toInt(style.letterSpacing);
        if (settings.contains("revealMs")) {
            style.revealMs = settings.value("revealMs").toInt(style.revealMs);
            clip.restartReveal();
        }
        clip.titleColor = settings.value("color").toString(clip.titleColor);
        clip.titleSize = settings.value("size").toInt(clip.titleSize);
        const auto animation = settings.value("animation").toString();
        if (animation.isEmpty())
            continue;
        if (customTitleMotion(clip)) {
            error = "A title has custom transform keys. Keep the current motion or replace it in Title generator.";
            return false;
        }
        clip.keyframes = titleAnimationKeys(clip, animation);
    }
    return true;
}

// Match the timeline's linked A/V edit semantics. Work from the back so
// inserts and erases cannot invalidate the remaining original indices.
QList<int> linkedDescending(const EditProject& project, int index)
{
    auto group = linkedClipGroup(project, index);
    std::sort(group.begin(), group.end(), std::greater<int>());
    return group;
}

bool splitLinked(EditProject& project, int& target, int& selection, qint64 position)
{
    const auto group = linkedDescending(project, target);
    const auto id = group.size() > 1 ? QUuid::createUuid().toString(QUuid::Id128) : QString{};
    for (const auto peer : group) {
        if (!splitClip(project, peer, position)) return false;
        if (!id.isEmpty()) project.clips[peer + 1].audioLink = id;
        if (selection > peer) ++selection;
        if (target > peer) ++target;
    }
    return true;
}

void removeLinked(EditProject& project, int target, int& selection, bool ripple)
{
    const auto peers = linkedDescending(project, target);
    removeTimelineClips(project, peers, ripple);
    for (const auto peer : peers) {
        if (selection >= peer) selection = selection == peer ? -1 : selection - 1;
    }
}

bool editTimeline(EditProject& project, int& selection, int target, const EditTool& tool,
    const QJsonObject& settings, QString& error)
{
    auto unused = settings;
    for (const auto& parameter : tool.parameters) {
        const auto value = settings.value(parameter.name);
        if (value.isUndefined() && !parameter.fallback.isUndefined())
            continue;
        const auto numeric = value.toInteger(parameter.minimum - 1);
        const bool invalid = parameter.flag ? !value.isBool()
            : parameter.normalized ? !(value.toDouble(-1.) >= 0. && value.toDouble(-1.) <= 1.)
            : numeric < parameter.minimum || numeric > parameter.maximum;
        if (invalid) {
            error = QString("Invalid or missing parameter: %1").arg(parameter.name);
            return false;
        }
        unused.remove(parameter.name);
    }
    if (!unused.isEmpty()) {
        error = "Unsupported timeline parameter.";
        return false;
    }
    auto& clip = project.clips[target];
    const QPointF impactCenter(settings.value("centerX").toDouble(.5),settings.value("centerY").toDouble(.5));
    switch (tool.operation) {
    case EditOperation::RhythmImpact: {
        const auto* style = findImpactStyle(tool.id.chopped(5));
        if (!style) { error = "Unknown impact type."; return false; }
        const RhythmTiming timing{RhythmSource(settings.value("rhythm").toInt(1)), settings.value("every").toInt(1),
            settings.value("skip").toInt(0), settings.value("gapMs").toInt(150)};
        ImpactSchedule schedule;
        const int source = settings.value("sourceIndex").toInt(-1);
        if (markerClock(timing.clock)) {
            if (source >= 0) {
                error = "Choose timeline markers or a soundtrack as the timing source.";
                return false;
            }
            if (!markerImpactSchedule(clip, project.markers, project.canvas.fps, timing, schedule, error)) return false;
        } else {
            const auto candidates = impactSources(project, target);
            const int index = source < 0 ? candidates.value(0, -1) : source;
            if (!candidates.contains(index)) {
                error = "Choose an overlapping soundtrack in the impact designer.";
                return false;
            }
            if (!impactSchedule(clip, project.clips.at(index), project.canvas.fps, timing, schedule, error)) return false;
        }
        return applyImpactSeries(clip, style->id, schedule.localPeaks, settings.value("durationMs").toInt(style->durationMs),
            settings.value("strength").toInt(100), settings.value("flash").toBool(false), error, impactCenter);
    }
    case EditOperation::Impact: {
        const auto* style = findImpactStyle(tool.id);
        if (!style) { error = "Unknown impact type."; return false; }
        return applyImpact(clip, tool.id, settings.value("impactMs").toInteger() - clip.timelineStartMs,
            settings.value("durationMs").toInt(style->durationMs), settings.value("strength").toInt(100),
            settings.value("flash").toBool(true), error, impactCenter);
    }
    case EditOperation::Move: {
        const auto position = settings.value("timelineMs").toInteger();
        const auto track = settings.value("track").toInt(clip.track);
        if (!project.containsTrack(track) || (clip.isTitle() && track < 0)
            || (!clip.audioLink.isEmpty() && (track < 0) != (clip.track < 0))
            || position > EditProject::maxTimelineMs - clip.durationMs()) {
            error = "The clip cannot be placed on that track or at that position.";
            return false;
        }
        for (const auto peer : linkedClipGroup(project, target))
            project.clips[peer].timelineStartMs = position;
        clip.track = track;
        clip.timelineStartMs = position;
        break;
    }
    case EditOperation::Trim: {
        const auto in = settings.value("inMs").toInteger();
        const auto out = settings.value("outMs").toInteger();
        const auto bound = clip.sourceDurationMs > 0 ? clip.sourceDurationMs : clip.endMs;
        if (!clip.visibleTrim(in, out, clip.timelineStartMs, project.canvas.fps) || out > bound
            || clip.timelineStartMs + qRound64(clip.sourceSpan(in, out)) > EditProject::maxTimelineMs) {
            error = "The trim exceeds the source bounds or contains no project frame.";
            return false;
        }
        for (const auto peer : linkedClipGroup(project, target)) {
            auto& item = project.clips[peer];
            trimClip(item, in, out, item.timelineStartMs);
        }
        break;
    }
    case EditOperation::TrimRange:
    case EditOperation::CutRange: {
        const auto start = settings.value("startMs").toInteger();
        const auto end = settings.value("endMs").toInteger();
        const auto origin = clip.timelineStartMs;
        if (start < origin || end <= start || end > clip.timelineEndMs()) {
            error = "The timeline range must be inside the target clip.";
            return false;
        }
        const auto in = qRound64(clip.sourceForLocalTime(start - origin));
        const auto out = end == clip.timelineEndMs() ? clip.endMs
            : qRound64(clip.sourceForLocalTime(end - origin));
        if (!clip.visibleTrim(in, out, start, project.canvas.fps)) {
            error = "The range must cover at least one project frame.";
            return false;
        }
        if (tool.operation == EditOperation::TrimRange) {
            for (int peer : linkedClipGroup(project, target))
                trimClip(project.clips[peer], in, out, start);
            break;
        }
        const bool keepLeft = start > origin;
        const bool keepRight = end < clip.timelineEndMs();
        if ((keepLeft && !clip.visibleTrim(clip.startMs, in, origin, project.canvas.fps))
            || (keepRight && !clip.visibleTrim(out, clip.endMs, end, project.canvas.fps))) {
            error = "A remaining fragment would contain no project frame.";
            return false;
        }
        if (!keepLeft && !keepRight) {
            removeLinked(project, target, selection, false);
        } else {
            const auto group = linkedDescending(project, target);
            const auto id = group.size() > 1 ? QUuid::createUuid().toString(QUuid::Id128) : QString{};
            for (int peer : group) {
                auto& item = project.clips[peer];
                if (keepLeft && keepRight) {
                    auto right = item;
                    trimClip(right, out, right.endMs, end);
                    if (!id.isEmpty()) right.audioLink = id;
                    trimClip(item, item.startMs, in, origin);
                    project.clips.insert(peer + 1, std::move(right));
                    if (selection > peer) ++selection;
                } else if (keepLeft) {
                    trimClip(item, item.startMs, in, origin);
                } else {
                    trimClip(item, out, item.endMs, end);
                }
            }
        }
        break;
    }
    case EditOperation::CutAtBeats: {
        const auto start = settings.value("startMs").toInteger();
        const auto end = settings.value("endMs").toInteger();
        if (clip.track < 0 || start < clip.timelineStartMs || end > clip.timelineEndMs() || end <= start) {
            error = "Choose a beat-cut range inside a video clip.";
            return false;
        }
        auto beats = timelineBeats(project);
        beats.removeIf([&](qint64 beat) {
            return beat < start || beat >= end || beat <= clip.timelineStartMs || beat >= clip.timelineEndMs();
        });
        if (beats.isEmpty() || beats.size() > 256) {
            error = "Choose a range with 1 to 256 detected beats.";
            return false;
        }
        for (auto beat = beats.crbegin(); beat != beats.crend(); ++beat) {
            if (!splitLinked(project, target, selection, *beat)) {
                error = "A detected beat would leave a fragment without a project frame.";
                return false;
            }
        }
        break;
    }
    case EditOperation::AlignImpact: {
        const auto impact = settings.value("impactMs").toInteger();
        const auto beats = timelineBeats(project);
        if (clip.track < 0 || beats.isEmpty() || impact < clip.timelineStartMs || impact >= clip.timelineEndMs()) {
            error = "Choose an impact time inside a video clip and analyze the music first.";
            return false;
        }
        const auto nearest = std::min_element(beats.cbegin(), beats.cend(), [impact](qint64 first, qint64 second) {
            return qAbs(first - impact) < qAbs(second - impact);
        });
        const auto start = clip.timelineStartMs + *nearest - impact;
        if (start < 0 || start + clip.durationMs() > EditProject::maxTimelineMs) {
            error = "The nearest beat would place the clip outside the timeline.";
            return false;
        }
        for (int peer : linkedClipGroup(project, target))
            project.clips[peer].timelineStartMs = start;
        break;
    }
    case EditOperation::BeatRamp: {
        const auto impact = settings.value("impactMs").toInteger();
        const auto beats = settings.value("bassHit").toBool() ? timelineBassHits(project) : timelineBeats(project);
        if (clip.track < 0 || clip.isTitle() || beats.isEmpty()
            || impact <= clip.timelineStartMs || impact >= clip.timelineEndMs()) {
            error = "Place the playhead on an impact inside the selected video clip and analyze the music first.";
            return false;
        }
        const auto source = qRound64(clip.sourceForLocalTime(impact - clip.timelineStartMs));
        if (source <= clip.startMs || source >= clip.endMs) {
            error = "Choose an impact farther from the edge of the selected video clip.";
            return false;
        }
        const QList<VelocityKey> keys{
            {qMax(clip.startMs, source - settings.value("leadSourceMs").toInteger(450)), clip.speed},
            {source, qMin(clip.speed, settings.value("slowPercent").toInt(45) / 100.0)},
            {qMin(clip.endMs, source + settings.value("exitSourceMs").toInteger(450)), clip.speed}};
        auto ramp = clip;
        ramp.velocity = keys;
        const auto localImpact = qRound64(ramp.localTimeForSource(source));
        const auto firstFit = std::lower_bound(beats.cbegin(), beats.cend(), localImpact);
        const auto lastFit = std::upper_bound(firstFit, beats.cend(),
            EditProject::maxTimelineMs - ramp.durationMs() + localImpact);
        if (firstFit == lastFit) {
            error = "No detected marker can fit this speed ramp inside the timeline.";
            return false;
        }
        const auto nearest = *std::min_element(firstFit, lastFit, [impact](auto first, auto second) {
            return qAbs(first - impact) < qAbs(second - impact);
        });
        return setVelocity(project, target, keys, nearest - localImpact, error);
    }
    case EditOperation::VelocityMotion:
        if (clip.isTitle() || clip.track < 0 || settings.isEmpty()) {
            error = "Select a video clip and choose interpolation, a shutter angle, or both.";
            return false;
        }
        if (settings.value("rife").toBool() && !settings.value("interpolate").toBool(true)) {
            error = "RIFE requires frame interpolation.";
            return false;
        }
        if (settings.contains("interpolate") || settings.contains("rife")) {
            clip.rifeInterpolation = settings.value("rife").toBool();
            clip.motionInterpolation = clip.rifeInterpolation || settings.value("interpolate").toBool(clip.motionInterpolation);
        }
        clip.velocityShutter = settings.value("shutter").toInt(clip.velocityShutter);
        break;
    case EditOperation::MotionBlur:
        if (clip.track < 0 || clip.isTitle()) {
            error = "Choose a source-backed video clip for motion blur.";
            return false;
        }
        clip.motionBlurFrames = settings.value("frames").toInt();
        break;
    case EditOperation::RemoveTransition:
        return editTransition(project, selection, target, {}, error);
    case EditOperation::TransitionDuration:
        if (clip.transitionStyle.isEmpty() || clip.transitionOffsetMs != 0) {
            error = "Choose an incoming clip with an intact library transition.";
            return false;
        }
        return applyTransition(project, selection, target, {{"style", clip.transitionStyle},
            {"durationMs", settings.value("durationMs")}}, error);
    case EditOperation::Split:
        if (!splitLinked(project, target, selection, settings.value("timelineMs").toInteger())) {
            error = "Split inside the clip with at least one project frame on either side.";
            return false;
        }
        break;
    case EditOperation::Duplicate: {
        QSet<int> copies;
        const auto track = clip.track;
        if (!duplicateTimelineGroup(project, {target}, copies, error)) return false;
        if (selection == target) {
            for (int copy : copies)
                if (project.clips.at(copy).track == track) selection = copy;
        } else if (!copies.isEmpty() && selection >= *std::min_element(copies.cbegin(), copies.cend()))
            selection += int(copies.size());
        break;
    }
    case EditOperation::Remove:
        removeLinked(project, target, selection, settings.value("ripple").toBool());
        break;
    case EditOperation::ClearEffects:
        clip.creativeEffects.clear();
        break;
    }
    return true;
}
}

bool hasCustomTitleMotion(const EditClip& clip) { return customTitleMotion(clip); }

QJsonObject creativeManifest()
{
    QJsonArray tools;
    for (const auto& tool : creativeTools()) {
        QJsonObject parameter;
        if (*tool.parameter)
            parameter = {{"name", tool.parameter}, {"minimum", tool.minimum}, {"maximum", tool.maximum},
                {"default", tool.defaultValue}, {"type", tool.integral ? "integer" : "number"}};
        const bool radial = isRadialEffect({tool.id});
        QJsonArray center;
        if (radial)
            for (const auto* name : {"centerX", "centerY"})
                center.append(QJsonObject{{"name", name}, {"type", "number"}, {"minimum", 0}, {"maximum", 1},
                        {"default", .5}, {"required", false}});
        QJsonObject entry{{"id", tool.id}, {"description", tool.description}, {"category", tool.category},
            {"parameter", parameter}, {"input", "Video or still-image clip"}, {"output", "Ordered clip effect"},
            {"renderer", radial ? "FFmpeg OpenCL GPU, normalized image center" : "Shared FFmpeg preview and export"},
            {"keyframes", canAnimate(tool.id)},
            {"easing", canAnimate(tool.id) ? QJsonArray::fromStringList(easingNames()) : QJsonArray{}}, {"undo", true}};
        if (radial) entry.insert("parameters", center);
        tools.append(entry);
    }
    for (const auto& tool : editingTools()) {
        QJsonArray parameters;
        for (const auto& definition : tool.parameters) {
            QJsonObject value{{"name", definition.name}, {"type", definition.flag ? "boolean" : definition.normalized ? "number" : "integer"},
                {"required", definition.fallback.isUndefined()}};
            if (!definition.flag) {
                value.insert("minimum", definition.minimum);
                value.insert("maximum", definition.maximum);
            }
            if (!definition.fallback.isUndefined() && !definition.fallback.isNull())
                value.insert("default", definition.fallback);
            parameters.append(value);
        }
        tools.append(QJsonObject{{"id", tool.id}, {"description", tool.description}, {"category", "Timeline"},
            {"parameters", parameters}, {"input", "Existing timeline clip"}, {"output", "Updated project"},
            {"undo", true}, {"keyframes", false}});
    }
    tools.append(QJsonObject{{"id", "transition.library"}, {"description", "Overlap the selected video clip with its preceding clip on the same track and apply an FFmpeg transition"},
        {"category", "Transition"}, {"parameters", QJsonArray{
            QJsonObject{{"name", "style"}, {"type", "enum"}, {"choices", QJsonArray::fromStringList(libraryTransitions())}, {"required", true}},
            QJsonObject{{"name", "durationMs"}, {"type", "integer"}, {"minimum", 100}, {"maximum", 10000}, {"required", true}}}},
        {"input", "Two adjacent video clips"}, {"output", "Shared video and audio transition"}, {"undo", true}, {"keyframes", false}});
    tools.append(QJsonObject{{"id", "clip.keepRanges"},
        {"description", "Keep detected absolute timeline intervals, packing them inside the selected clip's own span"},
        {"category", "Timeline"}, {"parameters", QJsonArray{QJsonObject{{"name", "ranges"}, {"type", "array"},
            {"required", true}}}}, {"undo", true}, {"keyframes", false}});
    tools.append(QJsonObject{{"id", "clip.velocity"},
        {"description", "Set a continuous velocity curve using 2 to 24 ordered absolute source timestamps and speed multipliers. An empty array resets the curve."},
        {"category", "Timeline"}, {"parameters", QJsonArray{QJsonObject{{"name", "points"}, {"type", "array"},
            {"required", true}}}}, {"undo", true}, {"keyframes", false}});
    tools.append(QJsonObject{{"id", "text.add"}, {"category", "Text"},
        {"description", "Add an editable text overlay above the selected video or still image for its full timeline duration. Position is top, center or bottom."},
        {"parameters", QJsonArray{
            QJsonObject{{"name", "text"}, {"type", "string"}, {"minLength", 1}, {"maxLength", 4096}, {"required", true}},
            QJsonObject{{"name", "position"}, {"type", "enum"}, {"choices", QJsonArray{"top", "center", "bottom"}}, {"default", "center"}}}},
        {"undo", true}, {"keyframes", false}});
    tools.append(QJsonObject{{"id", "text.placeLyrics"},
        {"description", "Create editable lyric title clips on the top video track from ordered word timestamps already obtained through transcription or a timed reference."},
        {"category", "Text"}, {"parameters", QJsonArray{
            QJsonObject{{"name", "words"}, {"type", "array"}, {"required", true}},
            QJsonObject{{"name", "animated"}, {"type", "boolean"}, {"default", true}},
            QJsonObject{{"name", "referenceStyle"}, {"type", "object"}}}},
        {"undo", true}, {"keyframes", false}});
    tools.append(QJsonObject{{"id", "text.style"}, {"category", "Text"},
        {"description", "Style editable titles with an installed font, #RRGGBB colors, gradient, glow, outline, character reveal and a transition. Animation choices: none, fade, pop, rise. wholeTrack applies to every title on the selected track."},
        {"parameters", titleStyleParameters()}, {"undo", true}, {"keyframes", false}});
    for (const auto& mode : {QString("undo"), QString("redo")})
        tools.append(QJsonObject{{"id", "history." + mode}, {"description", mode + " the last eligible editor change as a single action"},
            {"category", "History"}, {"parameters", QJsonArray{}}, {"undo", true}, {"keyframes", false}});
    return {{"version", 4}, {"target", "Optional zero-based clipIndex or targetTimelineMs with optional targetTrack. Use only one target type. Defaults to selection."},
        {"tools", tools}};
}

QJsonObject creativeActionSchema()
{
    const QJsonObject sourceTime{{"type", "integer"}, {"minimum", 0}, {"maximum", EditProject::maxTimelineMs}};
    QJsonArray schemas;
    for (const auto& item : creativeManifest().value("tools").toArray()) {
        const auto tool = item.toObject();
        const auto id = tool.value("id").toString();
        QJsonObject properties{{"tool", QJsonObject{{"type", "string"}, {"const", id}}}};
        QJsonArray required{"tool"};
        if (tool.value("category").toString() != "History") {
            properties.insert("clipIndex", QJsonObject{{"type", "integer"}, {"minimum", 0}});
            properties.insert("targetTimelineMs", sourceTime);
            properties.insert("targetTrack", QJsonObject{{"type", "integer"}, {"minimum", -EditProject::maxTracks},
                {"maximum", EditProject::maxTracks - 1}});
            QJsonObject fields;
            QJsonArray fieldRequired;
            auto parameterDefinitions = tool.value("parameters").toArray();
            const auto scalar = tool.value("parameter").toObject();
            if (!scalar.isEmpty())
                parameterDefinitions.append(scalar);
            for (const auto& value : parameterDefinitions) {
                auto definition = value.toObject();
                const auto name = definition.take("name").toString();
                if (definition.take("required").toBool())
                    fieldRequired.append(name);
                if (definition.value("type").toString() == "enum") {
                    definition.insert("type", "string");
                    definition.insert("enum", definition.take("choices"));
                }
                if (name == "ranges") {
                    const QJsonObject range{{"type", "object"}, {"required", QJsonArray{"startMs", "endMs"}},
                        {"properties", QJsonObject{{"startMs", sourceTime}, {"endMs", sourceTime}}},
                        {"additionalProperties", false}};
                    definition.insert("items", range);
                    definition.insert("minItems", 1);
                    definition.insert("maxItems", 64);
                }
                if (name == "points") {
                    const QJsonObject point{{"type", "object"}, {"required", QJsonArray{"sourceMs", "rate"}},
                        {"properties", QJsonObject{{"sourceMs", QJsonObject{{"type", "integer"}, {"minimum", 0},
                            {"maximum", EditProject::maxMediaMs}}}, {"rate", QJsonObject{{"type", "number"},
                            {"minimum", 0.1}, {"maximum", 4.0}}}}}, {"additionalProperties", false}};
                    definition.insert("items", point);
                    definition.insert("maxItems", 24);
                }
                if (name == "words") {
                    const QJsonObject word{{"type", "object"}, {"required", QJsonArray{"text", "startMs", "endMs"}},
                        {"properties", QJsonObject{{"startMs", sourceTime}, {"endMs", sourceTime},
                            {"text", QJsonObject{{"type", "string"}, {"minLength", 1}, {"maxLength", 80}}}}},
                        {"additionalProperties", false}};
                    definition.insert("items", word);
                    definition.insert("minItems", 1);
                    definition.insert("maxItems", maxLyricWords);
                }
                if (id == "text.placeLyrics" && name == "referenceStyle")
                    definition = lyricReferenceStyleSchema();
                if (id == "text.style" && name == "animation")
                    definition.insert("enum", QJsonArray{"none", "fade", "pop", "rise"});
                if (id == "text.style" && (name == "color" || name.endsWith("Color") || name == "gradientEnd"))
                    definition.insert("pattern", name == "gradientEnd" ? QString("^(#[0-9a-fA-F]{6})?$") : QString("^#[0-9a-fA-F]{6}$"));
                if (id == "text.style" && name == "font")
                    definition.insert("maxLength", 128);
                if (!name.isEmpty())
                    fields.insert(name, definition);
            }
            const QJsonObject parameters{{"type", "object"}, {"properties", fields}, {"required", fieldRequired},
                {"additionalProperties", false}};
            properties.insert("parameters", parameters);
            if (findTool(id)) properties.insert("enabled", QJsonObject{{"type", "boolean"}});
            if (!fieldRequired.isEmpty())
                required.append("parameters");
            if (tool.value("keyframes").toBool()) {
                auto value = scalar;
                value.remove("name");
                value.remove("default");
                const QJsonObject keyProperties{{"timeMs", sourceTime}, {"value", value},
                    {"easing", QJsonObject{{"type", "string"}, {"enum", tool.value("easing")}}}};
                const QJsonObject key{{"type", "object"}, {"properties", keyProperties}, {"additionalProperties", false},
                    {"required", QJsonArray{"timeMs", "value"}}};
                properties.insert("keyframes", QJsonObject{{"type", "array"}, {"items", key}, {"maxItems", 128}});
            }
        }
        schemas.append(QJsonObject{{"type", "object"}, {"properties", properties}, {"required", required},
            {"additionalProperties", false}});
    }
    const QJsonObject plan{{"type", "array"}, {"items", QJsonObject{{"anyOf", schemas}}},
        {"minItems", 1}, {"maxItems", 24}};
    return {{"type", "object"}, {"properties", QJsonObject{{"actions", plan}}},
        {"additionalProperties", false}, {"required", QJsonArray{"actions"}}};
}

bool validateCopilotPlan(const EditProject& project, int selection, QJsonArray& actions, QString& error)
{
    if (actions.isEmpty() || actions.size() > 24) {
        error = "Return one to 24 supported actions.";
        return false;
    }
    auto repaired = actions;
    for (int index = 0; index < repaired.size(); ++index) {
        if (!repaired[index].isObject()) {
            error = QString("Action %1 is not an object.").arg(index + 1);
            return false;
        }
        auto action = repaired[index].toObject();
        const auto id = action.value("tool").toString();
        if (id == "history.undo" || id == "history.redo") {
            if (repaired.size() != 1 || action.size() != 1) {
                error = "History actions must be sent alone without a clip target or parameters.";
                return false;
            }
            error.clear();
            return true;
        }
        const auto* effect = findTool(id);
        if (effect && *effect->parameter) {
            const auto raw = action.value("parameters");
            auto parameters = raw.toObject();
            const QString canonical = effect->parameter;
            if (parameters.size() == 1 && !parameters.contains(canonical)) {
                const auto provided = parameters.constBegin();
                const auto name = provided.key().toLower();
                const QStringList aliases{"intensity", "strength", "amount", "level"};
                if (aliases.contains(name) && provided.value().isDouble()) {
                    const auto value = provided.value();
                    parameters = QJsonObject{{canonical, value}};
                }
            }
            if (raw.isUndefined() || (raw.isObject() && parameters.isEmpty()))
                parameters.insert(canonical, effect->defaultValue);
            if (raw.isUndefined() || raw.isObject())
                action.insert("parameters", parameters);
        }
        repaired.replace(index, action);
    }
    auto copy = project;
    if (!applyCreativeBatch(copy, selection, repaired, error))
        return false;
    actions = std::move(repaired);
    return true;
}

bool creativeCanAnimate(const QString& id) { return canAnimate(id); }
QStringList creativeEasings() { return easingNames(); }

bool validCreativeEffect(const CreativeEffect& effect)
{
    if ((effect.centerX != .5 || effect.centerY != .5)
        && (!isRadialEffect(effect) || !(effect.centerX >= 0 && effect.centerX <= 1
                                      && effect.centerY >= 0 && effect.centerY <= 1))) return false;
    const auto* tool = findTool(effect.id);
    if (!tool || (!effect.keys.isEmpty() && !canAnimate(effect.id)) || effect.keys.size() > 128
        || effect.keyOffsetMs < -EditProject::maxTimelineMs || effect.keyOffsetMs > EditProject::maxTimelineMs)
        return false;
    const auto validValue = [tool](double value) {
        return std::isfinite(value) && value >= tool->minimum && value <= tool->maximum
            && (!tool->integral || std::floor(value) == value);
    };
    qint64 previous = -1;
    for (const auto& key : effect.keys) {
        if (key.timeMs <= previous || key.timeMs > EditProject::maxTimelineMs || !validValue(key.value)
            || !easingNames().contains(key.easing))
            return false;
        previous = key.timeMs;
    }
    return validValue(effect.value);
}

double creativeValueAt(const CreativeEffect& effect, qint64 timeMs)
{
    if (effect.keys.isEmpty())
        return effect.value;
    timeMs += effect.keyOffsetMs;
    auto left = effect.keys.first();
    for (const auto& right : effect.keys) {
        if (timeMs <= left.timeMs)
            return left.value;
        if (timeMs <= right.timeMs)
            return std::lerp(left.value, right.value,
                ease(double(timeMs - left.timeMs) / double(right.timeMs - left.timeMs), right.easing));
        left = right;
    }
    return left.value;
}

QString creativeEnvelope(const CreativeEffect& effect, const QString& localSeconds)
{
    const auto number = [](double v) { return QString::number(v, 'f', 9); };
    if (effect.keys.isEmpty()) return number(effect.value);
    if (effect.keys.size() == 1) return number(effect.keys.first().value);
    // Compare on the same integral millisecond clock as creativeValueAt.
    const auto time = QStringLiteral("floor((%1)*1000+(%2)+0.500001)").arg(localSeconds).arg(effect.keyOffsetMs);
    // A balanced decision tree bounds evaluator depth for long curves.
    const auto range = [&](auto&& self, int first, int last) -> QString {
        if (last == first + 1) {
            const auto& a = effect.keys.at(first);
            const auto& b = effect.keys.at(last);
            if (a.value == b.value) return number(a.value);
            const auto phase = QStringLiteral("clip((%1-%2)/%3,0,1)").arg(time).arg(a.timeMs).arg(b.timeMs - a.timeMs);
            return QStringLiteral("(%1+(%2)*(%3))").arg(number(a.value), number(b.value - a.value),
                                                       easedExpression(phase, b.easing));
        }
        const auto mid = (first + last) / 2;
        return QStringLiteral("if(lt(%1,%2),%3,%4)").arg(time).arg(effect.keys.at(mid).timeMs)
            .arg(self(self, first, mid), self(self, mid, last));
    };
    return range(range, 0, int(effect.keys.size()) - 1);
}

QString creativeFilter(const CreativeEffect& effect, double offsetSeconds)
{
    if (!validCreativeEffect(effect) || isCameraEffect(effect) || isRadialEffect(effect))
        return {};
    const auto& tool = *findTool(effect.id);
    const QString filter = QString::fromLatin1(tool.filter);
    if (!*tool.parameter)
        return filter;
    if (!effect.keys.isEmpty() && expressionAnimation(effect.id)) {
        const QString time = QStringLiteral("(t+(%1))").arg(offsetSeconds, 0, 'f', 10);
        return filter.arg("'" + creativeEnvelope(effect, time) + "'") + (effect.id == "color.vignette" ? ":eval=frame" : "");
    }
    return tool.integral ? filter.arg(qRound(effect.value)) : filter.arg(effect.value, 0, 'f', 6);
}
QStringList creativeRenderFilters(const CreativeEffect& effect, int fps, qint64 firstFrame, qint64 frames, const QString& instance)
{
    if (!validCreativeEffect(effect) || isRadialEffect(effect))
        return {};
    if (effect.keys.isEmpty() || expressionAnimation(effect.id))
        return {creativeFilter(effect, firstFrame / double(fps))};
    auto initial = effect;
    initial.keys.clear();
    initial.value = creativeValueAt(effect, qRound64(firstFrame * 1000.0 / fps));
    const auto* tool = findTool(effect.id);
    if (tool->integral)
        initial.value = qRound(initial.value);
    const auto filter = creativeFilter(initial);
    const auto equal = filter.indexOf('=');
    const auto name = filter.left(equal) + "@" + instance;
    const auto entries = QString::fromLatin1(tool->filter).mid(equal + 1).split(':');
    QString commands;
    QString previous;
    for (qint64 frame = 0; frame < frames; ++frame) {
        const auto time = qRound64((firstFrame + frame) * 1000.0 / fps);
        const auto value = creativeValueAt(effect, time);
        const auto formatted = tool->integral ? QString::number(qRound(value)) : QString::number(value, 'f', 6);
        if (formatted == previous)
            continue;
        previous = formatted;
        QStringList updates;
        for (const auto& entry : entries) {
            const auto separator = entry.indexOf('=');
            if (entry.mid(separator + 1).contains("%1"))
                updates << name + " " + entry.left(separator) + " " + entry.mid(separator + 1).arg(formatted);
        }
        if (!updates.isEmpty())
            commands += QString::number(qMax(0.0, (frame - .25) / fps), 'f', 9) + " " + updates.join(',') + ";";
    }
    return {"sendcmd=commands='" + commands + "'", name + filter.mid(equal)};
}

bool executeCreativeAction(EditClip& clip, const QJsonObject& action, QString& error)
{
    const auto id = action.value("tool").toString();
    const auto* tool = findTool(id);
    if (!tool || clip.track < 0 || clip.path.isEmpty() || clip.creativeEffects.size() >= 32) {
        error = "Choose a registered tool and a source-backed video or image clip with fewer than 32 effects.";
        return false;
    }
    const auto parameters = action.value("parameters");
    auto requested = parameters.toObject();
    CreativeEffect effect{id, tool->defaultValue};
    if (action.contains("enabled")) {
        if (!action.value("enabled").isBool()) {
            error = "The effect's enabled setting must be true or false.";
            return false;
        }
        effect.enabled = action.value("enabled").toBool();
    }
    if (isRadialEffect(effect)) {
        if (requested.contains("centerX")) effect.centerX = requested.take("centerX").toDouble(qQNaN());
        if (requested.contains("centerY")) effect.centerY = requested.take("centerY").toDouble(qQNaN());
    }
    if ((!parameters.isUndefined() && !parameters.isObject()) || requested.size() > 1
        || (!requested.isEmpty() && (!*tool->parameter || !requested.value(tool->parameter).isDouble()))) {
        error = "The action contains an unsupported parameter.";
        return false;
    }
    effect.value = requested.value(tool->parameter).toDouble(tool->defaultValue);
    const auto keys = action.value("keyframes");
    if (!keys.isUndefined() && (!keys.isArray() || keys.toArray().size() > 128)) {
        error = "Keyframes must be an array of at most 128 points.";
        return false;
    }
    for (const auto& item : keys.toArray()) {
        const auto key = item.toObject();
        effect.keys.append({key.value("timeMs").toInteger(-1), key.value("value").toDouble(qQNaN()),
            key.value("easing").toString("linear")});
    }
    if (action.contains("keyOffsetMs"))
        effect.keyOffsetMs = action.value("keyOffsetMs").toInteger(EditProject::maxTimelineMs + 1);
    if (!validCreativeEffect(effect)) {
        error = "The effect parameter is out of range or has the wrong numeric type.";
        return false;
    }
    clip.creativeEffects.append(effect);
    error.clear();
    return true;
}

bool applyCreativeBatch(EditProject& project, int& selection, const QJsonArray& actions, QString& error)
{
    if (actions.isEmpty() || actions.size() > 256) {
        error = "Submit between 1 and 256 actions.";
        return false;
    }
    auto next = project;
    int active = selection;
    for (int i = 0; i < actions.size(); ++i) {
        const auto action = actions[i].toObject();
        const auto target = action.value("clipIndex");
        const auto time = action.value("targetTimelineMs");
        const auto track = action.value("targetTrack");
        int index = target.isUndefined() ? active : target.toInt(-1);
        if (!time.isUndefined()) {
            index = -1;
            const auto at = time.toInteger(-1);
            const auto lane = track.toInt(EditProject::maxTracks);
            if (target.isUndefined() && at >= 0 && (track.isUndefined() || next.containsTrack(lane))) {
                for (int candidate = 0; candidate < next.clips.size(); ++candidate) {
                    const auto& clip = next.clips[candidate];
                    if (clip.timelineStartMs > at || clip.timelineEndMs() <= at
                        || (!track.isUndefined() && clip.track != lane))
                        continue;
                    if (index >= 0) {
                        error = QString("Action %1 targets overlapping clips. Select a clip or specify its track.").arg(i + 1);
                        return false;
                    }
                    index = candidate;
                }
            }
        } else if (!track.isUndefined()) {
            index = -1;
        }
        const auto parameters = action.value("parameters");
        if (!actions[i].isObject() || index < 0 || index >= next.clips.size()
            || (!parameters.isUndefined() && !parameters.isObject())) {
            error = QString("Action %1 has an invalid clip target or parameters.").arg(i + 1);
            return false;
        }
        const auto id = action.value("tool").toString();
        const auto& tools = editingTools();
        const auto tool = std::find_if(tools.cbegin(), tools.cend(), [&id](const auto& entry) { return entry.id == id; });
        const auto success = id == "transition.library" ? applyTransition(next, active, index, parameters.toObject(), error)
            : id == "clip.keepRanges" ? keepTimelineRanges(next, active, index, parameters.toObject(), error)
            : id == "clip.velocity" ? setVelocityAction(next, index, parameters.toObject(), error)
            : id == "text.add" ? addTextOverlay(next, active, index, parameters.toObject(), error)
            : id == "text.placeLyrics" ? placeLyrics(next, active, index, parameters.toObject(), error)
            : id == "text.style" ? styleTitle(next, index, parameters.toObject(), error)
            : tool == tools.cend()
            ? executeCreativeAction(next.clips[index], action, error)
            : editTimeline(next, active, index, *tool, parameters.toObject(), error);
        if (!success) {
            error.prepend(QString("Action %1: ").arg(i + 1));
            return false;
        }
    }
    project = std::move(next);
    selection = active;
    error.clear();
    return true;
}

QJsonObject creativePreset(const EditClip& clip)
{
    QJsonArray actions;
    for (const auto& effect : clip.creativeEffects) {
        const auto* tool = findTool(effect.id);
        if (!tool || !validCreativeEffect(effect))
            return {};
        QJsonObject parameters;
        if (*tool->parameter)
            parameters.insert(tool->parameter, effect.value);
        if (effect.centerX != .5) parameters.insert("centerX", effect.centerX);
        if (effect.centerY != .5) parameters.insert("centerY", effect.centerY);
        QJsonObject settings{{"tool", effect.id}, {"parameters", parameters}};
        if (!effect.enabled) settings.insert("enabled", false);
        actions.append(settings);
        if (!effect.keys.isEmpty() || effect.keyOffsetMs != 0) {
            auto action = actions.last().toObject();
            QJsonArray keys;
            for (const auto& key : effect.keys)
                keys.append(QJsonObject{{"timeMs", key.timeMs}, {"value", key.value}, {"easing", key.easing}});
            if (!keys.isEmpty()) action.insert("keyframes", keys);
            if (effect.keyOffsetMs)
                action.insert("keyOffsetMs", effect.keyOffsetMs);
            actions[actions.size() - 1] = action;
        }
    }
    return {{"format", "cazyfx"}, {"version", 1}, {"actions", actions}};
}

bool applyCreativePreset(EditClip& clip, const QJsonObject& preset, QString& error)
{
    const auto actions = preset.value("actions").toArray();
    if (preset.value("format") != QStringLiteral("cazyfx") || preset.value("version").toInt() != 1
        || actions.isEmpty() || actions.size() > 32) {
        error = "This file is not a supported effect preset.";
        return false;
    }
    auto next = clip;
    for (const auto& action : actions) {
        if (!executeCreativeAction(next, action.toObject(), error))
            return false;
    }
    clip = std::move(next);
    return true;
}

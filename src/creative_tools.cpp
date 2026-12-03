#include "creative_tools.h"
#include "edit_commands.h"
#include <QJsonArray>
#include <algorithm>
#include <cmath>

const QList<CreativeTool>& creativeTools()
{
    static const QList<CreativeTool> tools{
        {"blur.gaussian", "Gaussian blur", "Motion", "sigma", 0.1, 30, 4, "gblur=sigma=%1"},
        {"blur.horizontal", "Horizontal directional blur", "Motion", "sigma", 0.1, 30, 6, "gblur=sigma=%1:sigmaV=0"},
        {"blur.vertical", "Vertical directional blur", "Motion", "sigma", 0.1, 30, 6, "gblur=sigma=0:sigmaV=%1"},
        {"distort.chroma", "Chroma displacement", "Distortion", "pixels", 1, 32, 6, "chromashift=cbh=%1:crh=-%1", true},
        {"distort.lens", "Lens distortion", "Distortion", "coefficient", -0.5, 0.5, 0.18, "lenscorrection=k1=%1"},
        {"retro.rgb", "RGB split", "Retro", "pixels", 1, 32, 6, "rgbashift=rh=%1:bh=-%1", true},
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

enum class EditOperation { Move, Trim, Split, Remove, ClearEffects };

struct EditParameter {
    const char* name;
    qint64 minimum;
    qint64 maximum;
    QJsonValue fallback;
    bool flag = false;
};

struct EditTool {
    QString id;
    QString description;
    EditOperation operation;
    QList<EditParameter> parameters;
};

const QList<EditTool>& editingTools()
{
    static const QList<EditTool> tools{
        {"clip.move", "Move a clip to a timeline position and track", EditOperation::Move,
            {{"timelineMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined},
             {"track", -EditProject::maxTracks, EditProject::maxTracks - 1, QJsonValue::Undefined}}},
        {"clip.trim", "Trim source in and out, preserving animation and fades", EditOperation::Trim,
            {{"inMs", 0, EditProject::maxMediaMs, QJsonValue::Undefined},
             {"outMs", 0, EditProject::maxMediaMs, QJsonValue::Undefined}}},
        {"clip.split", "Split a clip at a timeline position", EditOperation::Split,
            {{"timelineMs", 0, EditProject::maxTimelineMs, QJsonValue::Undefined}}},
        {"clip.remove", "Remove a clip, optionally closing the gap on its track", EditOperation::Remove,
            {{"ripple", 0, 0, false, true}}},
        {"effects.clear", "Clear the registered effect stack", EditOperation::ClearEffects, {}},
    };
    return tools;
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
        if (parameter.flag ? !value.isBool() : numeric < parameter.minimum || numeric > parameter.maximum) {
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
    switch (tool.operation) {
    case EditOperation::Move: {
        const auto position = settings.value("timelineMs").toInteger();
        const auto track = settings.value("track").toInt();
        if (!project.containsTrack(track) || (clip.isTitle() && track < 0)
            || position > EditProject::maxTimelineMs - clip.durationMs()) {
            error = "The clip cannot be placed on that track or at that position.";
            return false;
        }
        clip.track = track;
        clip.timelineStartMs = position;
        break;
    }
    case EditOperation::Trim: {
        const auto in = settings.value("inMs").toInteger();
        const auto out = settings.value("outMs").toInteger();
        const auto bound = clip.sourceDurationMs > 0 ? clip.sourceDurationMs : clip.endMs;
        if (out - in < 40 || out > bound
            || clip.timelineStartMs + qRound64((out - in) / clip.speed) > EditProject::maxTimelineMs) {
            error = "The trim exceeds the source bounds or leaves less than 40 milliseconds.";
            return false;
        }
        trimClip(clip, in, out, clip.timelineStartMs);
        break;
    }
    case EditOperation::Split:
        if (!splitClip(project, target, settings.value("timelineMs").toInteger())) {
            error = "Split inside the clip with at least 40 source milliseconds on either side.";
            return false;
        }
        if (selection > target)
            ++selection;
        break;
    case EditOperation::Remove:
        removeClip(project, target, settings.value("ripple").toBool());
        if (selection == target)
            selection = -1;
        else if (selection > target)
            --selection;
        break;
    case EditOperation::ClearEffects:
        clip.creativeEffects.clear();
        break;
    }
    return true;
}
}

QJsonObject creativeManifest()
{
    QJsonArray tools;
    for (const auto& tool : creativeTools()) {
        QJsonObject parameter;
        if (*tool.parameter)
            parameter = {{"name", tool.parameter}, {"minimum", tool.minimum}, {"maximum", tool.maximum},
                {"default", tool.defaultValue}, {"type", tool.integral ? "integer" : "number"}};
        tools.append(QJsonObject{{"id", tool.id}, {"description", tool.description}, {"category", tool.category},
            {"parameter", parameter}, {"input", "Video or still-image clip"}, {"output", "Ordered clip effect"},
            {"renderer", "FFmpeg CPU filters in shared preview and export"}, {"keyframes", false}, {"undo", true}});
    }
    for (const auto& tool : editingTools()) {
        QJsonArray parameters;
        for (const auto& definition : tool.parameters) {
            QJsonObject value{{"name", definition.name}, {"type", definition.flag ? "boolean" : "integer"},
                {"required", definition.fallback.isUndefined()}};
            if (!definition.flag) {
                value.insert("minimum", definition.minimum);
                value.insert("maximum", definition.maximum);
            }
            if (!definition.fallback.isUndefined())
                value.insert("default", definition.fallback);
            parameters.append(value);
        }
        tools.append(QJsonObject{{"id", tool.id}, {"description", tool.description}, {"category", "Timeline"},
            {"parameters", parameters}, {"input", "Existing timeline clip"}, {"output", "Updated project"},
            {"undo", true}, {"keyframes", false}});
    }
    return {{"version", 2}, {"target", "Optional zero-based clipIndex, resolved in action order. Defaults to selection."},
        {"tools", tools}};
}

bool validCreativeEffect(const CreativeEffect& effect)
{
    const auto* tool = findTool(effect.id);
    return tool && std::isfinite(effect.value) && effect.value >= tool->minimum && effect.value <= tool->maximum
        && (!tool->integral || std::floor(effect.value) == effect.value);
}

QString creativeFilter(const CreativeEffect& effect)
{
    if (!validCreativeEffect(effect))
        return {};
    const auto& tool = *findTool(effect.id);
    const QString filter = QString::fromLatin1(tool.filter);
    if (!*tool.parameter)
        return filter;
    return tool.integral ? filter.arg(qRound(effect.value)) : filter.arg(effect.value, 0, 'f', 6);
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
    const auto requested = parameters.toObject();
    if ((!parameters.isUndefined() && !parameters.isObject()) || requested.size() > 1
        || (!requested.isEmpty() && (!*tool->parameter || !requested.value(tool->parameter).isDouble()))) {
        error = "The action contains an unsupported parameter.";
        return false;
    }
    const CreativeEffect effect{id, requested.value(tool->parameter).toDouble(tool->defaultValue)};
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
        const int index = target.isUndefined() ? active : target.toInt(-1);
        const auto parameters = action.value("parameters");
        if (!actions[i].isObject() || index < 0 || index >= next.clips.size()
            || (!parameters.isUndefined() && !parameters.isObject())) {
            error = QString("Action %1 has an invalid clip target or parameters.").arg(i + 1);
            return false;
        }
        const auto id = action.value("tool").toString();
        const auto& tools = editingTools();
        const auto tool = std::find_if(tools.cbegin(), tools.cend(), [&id](const auto& entry) { return entry.id == id; });
        const auto success = tool == tools.cend()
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
        actions.append(QJsonObject{{"tool", effect.id}, {"parameters", parameters}});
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

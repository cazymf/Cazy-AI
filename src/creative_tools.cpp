#include "creative_tools.h"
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
    return {{"version", 1}, {"tools", tools}};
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

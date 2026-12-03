#include "studio_template.h"
#include "studio_fx.h"

#include <QFileInfo>
#include <algorithm>
#include <cmath>

namespace {
bool optionalNumber(const QJsonObject& object, const char* key, double lower, double upper)
{
    const auto value = object.value(key);
    const auto number = value.toDouble(lower - 1);
    return value.isUndefined() || (number >= lower && number <= upper);
}

void templateTransform(EditClip& clip, double x, double y, double scale)
{
    const auto old = clip.transform;
    clip.transform.x = x;
    clip.transform.y = y;
    clip.transform.scale = scale;
    for (auto& key : clip.keyframes) {
        key.transform.x = qBound(-2.0, key.transform.x + x - old.x, 2.0);
        key.transform.y = qBound(-2.0, key.transform.y + y - old.y, 2.0);
        key.transform.scale = qBound(.05, key.transform.scale * scale / old.scale, 4.0);
    }
}

double capturedPosition(double offset)
{
    return qBound(0.0, offset + .5, 1.0);
}
}

int studioTemplateQuality(const QString& name)
{
    if (name == "High" || name == "TikTok Optimized") return 17;
    if (name == "Balanced") return 21;
    if (name == "Smaller File") return 27;
    if (name == "TikTok Ultra") return 15;
    if (name == "TikTok Maximum") return 13;
    return -1;
}

bool validTemplateStyle(const QJsonObject& style)
{
    if (!optionalNumber(style, "foreground_scale", .25, 4) || !optionalNumber(style, "caption_scale", .25, 4))
        return false;
    for (const auto* key : {"foreground_x", "foreground_y", "caption_x", "caption_y"})
        if (!optionalNumber(style, key, 0, 1))
            return false;
    const auto caption = style.value("caption");
    const auto framing = style.value("frame_all_modes");
    return (caption.isUndefined() || (caption.isString() && caption.toString().size() <= 4096))
        && (framing.isUndefined() || framing.isBool());
}

bool validTemplateRender(const QJsonObject& render)
{
    if (render.isEmpty())
        return true;
    const QStringList pipelines{"NVIDIA Fast", "AI Anime (Real-ESRGAN)", "AI General (Real-ESRGAN)",
        "RIFE AI + Anime", "Standard editor"};
    const QStringList sampling{"Fast (30 FPS)", "Balanced (60 FPS)", "Every output frame"};
    return pipelines.contains(render.value("pipeline").toString())
        && sampling.contains(render.value("sampling").toString())
        && studioTemplateQuality(render.value("quality").toString()) >= 0;
}

void applyTemplateFraming(EditClip& clip, const QJsonObject& style)
{
    if (clip.track < 0 || clip.isTitle() || (!style.contains("foreground_x") && !style.contains("foreground_y")
        && !style.contains("foreground_scale")))
        return;
    templateTransform(clip, style.value("foreground_x").toDouble(.5) - .5,
        style.value("foreground_y").toDouble(.5) - .5, style.value("foreground_scale").toDouble(1.65));
}

void applyTemplateCaption(EditClip& clip, const ProjectCanvas& canvas, const QJsonObject& style)
{
    if (!style.contains("caption_x") && !style.contains("caption_y") && !style.contains("caption_scale") && !style.contains("caption"))
        return;
    const auto studioPixels = qMax(20, qRound(canvas.width / 31.0));
    clip.titleSize = qBound(8, qRound(studioPixels * style.value("caption_scale").toDouble(1) * 1080 / canvas.height), 300);
    templateTransform(clip, style.value("caption_x").toDouble(.5) - .5, style.value("caption_y").toDouble(.8) - .5, 1);
    const auto wording = style.value("caption").toString();
    if (!wording.trimmed().isEmpty())
        clip.title = wording;
}

std::optional<EditClip> templateTitleFor(const EditProject& project, const EditClip& video)
{
    if (video.track != 0 || project.videoTracks < 2 || project.templateStyle.value("caption").toString().trimmed().isEmpty())
        return {};
    EditClip title;
    title.track = 1;
    title.timelineStartMs = video.timelineStartMs;
    title.endMs = qMin(EditProject::maxMediaMs, video.durationMs());
    applyTemplateCaption(title, project.canvas, project.templateStyle);
    return title;
}

bool applyStudioTemplate(EditProject& project, const QJsonObject& settings, const QDir& base, QString& error)
{
    error.clear();
    const auto format = settings.value("format").toObject();
    const auto canvas = settings.value("canvas").toObject();
    const auto style = settings.value("style").toObject();
    const auto render = settings.value("render").toObject();
    const auto motion = settings.value("vector_motion").toObject();
    const auto mode = canvas.value("mode").toString();
    const auto width = format.value("width").toInt();
    const auto height = format.value("height").toInt();
    const auto fps = format.value("fps").toInt();
    const auto fileFx = settings.value("effects");
    if (settings.value("version").toInt() != 1 || !settings.value("style").isObject()
        || !settings.value("render").isObject() || (!settings.value("vector_motion").isUndefined()
        && !settings.value("vector_motion").isObject()) || (!fileFx.isUndefined() && !fileFx.isArray())
        || width < 16 || width > 7680 || width % 2 || height < 16 || height > 4320 || height % 2
        || fps < 1 || fps > 240 || (mode != "black" && mode != "blur" && mode != "fill")
        || !optionalNumber(canvas, "blur", 0, 100) || !optionalNumber(canvas, "brightness", 0, 150)
        || !validTemplateStyle(style) || !validTemplateRender(render) || !validStudioMotion(motion)) {
        error = "This editing template contains invalid canvas, style or export settings.";
        return false;
    }
    QJsonArray stack;
    for (const auto& value : fileFx.toArray()) {
        auto effect = value.toObject();
        const auto lut = effect.value("lut").toString();
        if (!lut.isEmpty() && QFileInfo(lut).isRelative())
            effect.insert("lut", QDir::cleanPath(base.absoluteFilePath(lut)));
        stack.append(effect);
    }
    if (!validStudioFx(stack)) {
        error = "This editing template contains invalid Visual FX.";
        return false;
    }
    project.canvas = {width, height, fps, mode == "blur" ? CanvasMode::Blurred : mode == "fill" ? CanvasMode::Fill : CanvasMode::Fit,
        qRound(canvas.value("blur").toDouble(50)), qRound(canvas.value("brightness").toDouble(85))};
    project.templateStyle = style;
    project.templateRender = render;
    project.studioFx = stack;
    project.studioMotion = motion;
    if (style.isEmpty())
        return true;
    const auto replaceWording = !style.value("caption").toString().trimmed().isEmpty();
    if (replaceWording && project.videoTracks < 2)
        project.videoTracks = 2;
    QList<EditClip> titles;
    for (auto& clip : project.clips) {
        if (clip.isTitle()) {
            applyTemplateCaption(clip, project.canvas, style);
            continue;
        }
        if (project.canvas.mode == CanvasMode::Blurred || style.value("frame_all_modes").toBool())
            applyTemplateFraming(clip, style);
        if (!replaceWording || clip.track != 0)
            continue;
        const auto existing = std::any_of(project.clips.cbegin(), project.clips.cend(), [&clip](const EditClip& other) {
            return other.isTitle() && other.timelineStartMs < clip.timelineEndMs()
                && other.timelineEndMs() > clip.timelineStartMs;
        });
        if (!existing)
            if (const auto title = templateTitleFor(project, clip))
                titles.append(*title);
    }
    project.clips.append(titles);
    return true;
}

QJsonObject captureStudioTemplate(const EditProject& project, int selection, bool includeCaption)
{
    auto style = project.templateStyle;
    if (!includeCaption)
        style.remove("caption");
    if (selection >= 0 && selection < project.clips.size()) {
        const auto& clip = project.clips.at(selection);
        if (clip.isTitle()) {
            style.insert("caption_x", capturedPosition(clip.transform.x));
            style.insert("caption_y", capturedPosition(clip.transform.y));
            const auto pixels = qMax(20, qRound(project.canvas.width / 31.0));
            const auto scale = clip.titleSize * clip.transform.scale * project.canvas.height / (1080.0 * pixels);
            style.insert("caption_scale", qBound(.25, scale, 4.0));
            if (includeCaption)
                style.insert("caption", clip.title);
        } else if (clip.track >= 0) {
            style.insert("frame_all_modes", true);
            style.insert("foreground_x", capturedPosition(clip.transform.x));
            style.insert("foreground_y", capturedPosition(clip.transform.y));
            style.insert("foreground_scale", qBound(.25, clip.transform.scale, 4.0));
        }
    }
    const auto& canvas = project.canvas;
    return {{"version", 1}, {"format", QJsonObject{{"width", canvas.width}, {"height", canvas.height}, {"fps", canvas.fps}}},
        {"canvas", QJsonObject{{"mode", canvas.mode == CanvasMode::Blurred ? "blur" : canvas.mode == CanvasMode::Fill ? "fill" : "black"},
            {"blur", canvas.blur}, {"brightness", canvas.brightness}}}, {"style", style},
        {"render", project.templateRender}, {"effects", project.studioFx}, {"vector_motion", project.studioMotion}};
}

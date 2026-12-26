#include "edit_project.h"
#include "project_files.h"
#include "composition_engine.h"
#include "creative_tools.h"
#include "edit_commands.h"
#include "studio_fx.h"
#include "studio_template.h"
#include "finishing_preset.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <limits>
#include <algorithm>
#include <initializer_list>

namespace {
constexpr qint64 projectFileLimit = ProjectFileGuard::limit;
constexpr int extendedEditSchema = 5;

QJsonObject encodeTransform(const ClipTransform& transform)
{
    return {{"x", transform.x}, {"y", transform.y}, {"scale", transform.scale},
        {"rotation", transform.rotation}, {"opacity", transform.opacity}};
}

ClipTransform decodeTransform(const QJsonObject& data)
{
    return {data.value("x").toDouble(0), data.value("y").toDouble(0), data.value("scale").toDouble(1),
        data.value("rotation").toDouble(0), data.value("opacity").toDouble(1)};
}

bool between(double x, double low, double high)
{
    return x >= low && x <= high;
}

bool validProjectSettings(const EditProject& project)
{
    const auto& canvas = project.canvas;
    if (canvas.width < 16 || canvas.width > 7680 || canvas.width % 2
        || canvas.height < 16 || canvas.height > 4320 || canvas.height % 2
        || !between(canvas.fps, 1, 240) || !between(int(canvas.mode), 0, int(CanvasMode::Blurred))
        || !between(canvas.blur, 0, 100) || !between(canvas.brightness, 0, 150))
        return false;
    if (!between(project.videoTracks, 1, EditProject::maxTracks)
        || !between(project.audioTracks, 1, EditProject::maxTracks) || !between(project.masterVolume, 0, 2))
        return false;
    for (auto volume = project.trackVolumes.cbegin(); volume != project.trackVolumes.cend(); ++volume) {
        if (!project.containsTrack(volume.key()) || !between(volume.value(), 0, 2))
            return false;
    }
    for (auto gain = project.mutedTrackGains.cbegin(); gain != project.mutedTrackGains.cend(); ++gain) {
        if (gain.key() >= 0 || !project.containsTrack(gain.key())
            || project.trackVolumes.value(gain.key(), 1.) != 0. || !(gain.value() > 0. && gain.value() <= 2.))
            return false;
    }
    for (auto effect = project.trackAudioEffects.cbegin(); effect != project.trackAudioEffects.cend(); ++effect)
        if (!project.containsTrack(effect.key()) || effect.value() < TrackAudioEffect::BassBoost
            || effect.value() > TrackAudioEffect::Compressor)
            return false;
    QString compositionError;
    return (project.composition.isEmpty() || Composition::validate(project.composition, compositionError)) && validStudioFx(project.studioFx) && validStudioMotion(project.studioMotion)
        && validTemplateStyle(project.templateStyle) && validTemplateRender(project.templateRender)
        && Finishing::validProjectRecipe(project.finishingRecipe);
}

bool validTransform(const ClipTransform& t)
{
    return between(t.x, -2, 2) && between(t.y, -2, 2) && between(t.scale, .05, 4)
        && between(t.rotation, -360, 360) && between(t.opacity, 0, 1);
}

QJsonObject encodeClip(const EditClip& clip)
{
    QJsonArray frames;
    for (const auto& frame : clip.keyframes)
        frames.append(QJsonObject{{"timeMs", frame.timeMs}, {"transform", encodeTransform(frame.transform)},
            {"ease", QJsonArray{frame.ease.first, frame.ease.second}}});
    QJsonObject result {
        {"path", clip.path}, {"inMs", clip.startMs}, {"outMs", clip.endMs},
        {"sourceMs", clip.sourceDurationMs}, {"timelineMs", clip.timelineStartMs}, {"track", clip.track},
        {"speed", clip.speed}, {"volume", clip.volume}, {"pan", clip.pan}, {"look", int(clip.look)},
        {"transform", encodeTransform(clip.transform)}, {"keyframes", frames},
        {"cropLeft", clip.cropLeft}, {"cropTop", clip.cropTop},
        {"cropRight", clip.cropRight}, {"cropBottom", clip.cropBottom},
        {"brightness", clip.brightness}, {"contrast", clip.contrast}, {"saturation", clip.saturation},
        {"fadeIn", clip.fadeInMs}, {"fadeOut", clip.fadeOutMs},
        {"audioFadeIn", clip.audioFadeInMs}, {"audioFadeOut", clip.audioFadeOutMs},
        {"motionBlurFrames", clip.motionBlurFrames}, {"blend", int(clip.blend)}, {"mask", int(clip.mask)},
        {"maskWidth", clip.maskWidth}, {"maskHeight", clip.maskHeight}, {"maskFeather", clip.maskFeather},
        {"effect", int(clip.effect)}, {"title", clip.title}, {"titleColor", clip.titleColor},
        {"titleSize", clip.titleSize}
    };
    if (!clip.audioGainKeys.isEmpty()) {
        QJsonArray points;
        for (const auto& key : clip.audioGainKeys)
            points.append(QJsonArray{key.sourceMs, key.gain});
        result.insert("audioGainKeys", points);
    }
    if (clip.audioUnlinked)
        result.insert("audioUnlinked", true);
    if (!clip.audioLink.isEmpty())
        result.insert("audioLink", clip.audioLink);
    if (!clip.velocity.isEmpty()) {
        QJsonArray keys;
        for (const auto& key : clip.velocity)
            keys.append(QJsonObject{{"sourceMs", key.sourceMs}, {"rate", key.rate}});
        result.insert("velocity", keys);
    }
    if (clip.motionInterpolation)
        result.insert("motionInterpolation", true);
    if (clip.rifeInterpolation)
        result.insert("rifeInterpolation", true);
    if (clip.sampleOffsetMs)
        result.insert("sampleOffsetMs", clip.sampleOffsetMs);
    if (clip.velocityShutter)
        result.insert("velocityShutter", clip.velocityShutter);
    if (!clip.gameplayMarkers.isEmpty()) {
        QJsonArray markers;
        for (const auto& marker : clip.gameplayMarkers)
            markers.append(QJsonObject{{"sourceMs", marker.sourceMs}, {"evidence", marker.evidence}, {"sourceFps", marker.sourceFps}});
        result.insert("gameplayMarkers", markers);
    }
    if (clip.revealBaseMs)
        result.insert("revealTiming", QJsonArray{clip.revealBaseMs, clip.revealAdvanceMs});
    const auto& titleStyle = clip.titleStyle;
    if (titleStyle != TitleStyle{})
        result.insert("titleStyle", QJsonObject{{"family", titleStyle.family}, {"gradientEnd", titleStyle.gradientEnd},
            {"glowColor", titleStyle.glowColor}, {"outlineColor", titleStyle.outlineColor}, {"glowRadius", titleStyle.glowRadius},
            {"outlineWidth", titleStyle.outlineWidth}, {"letterSpacing", titleStyle.letterSpacing}, {"revealMs", titleStyle.revealMs},
            {"bold", titleStyle.bold}, {"italic", titleStyle.italic}, {"alignment", titleStyle.alignment},
            {"textAlpha", titleStyle.textAlpha}, {"background", titleStyle.background}, {"backgroundAlpha", titleStyle.backgroundAlpha},
            {"leading", titleStyle.leading}, {"shadowAlpha", titleStyle.shadowAlpha}, {"shadowColor", titleStyle.shadowColor},
            {"shadowX", titleStyle.shadowX}, {"shadowY", titleStyle.shadowY}, {"shadowFeather", titleStyle.shadowFeather}, {"shearX", titleStyle.shearX}});
    QJsonObject fadeAnchors;
    const auto recordFade = [&fadeAnchors](const QString& key, const ClipFade& fade) {
        if (fade.spanMs > 0)
            fadeAnchors.insert(key, QJsonArray{fade.spanMs, fade.offsetMs});
    };
    recordFade("videoIn", clip.videoInFade);
    recordFade("videoOut", clip.videoOutFade);
    recordFade("audioIn", clip.audioInFade);
    recordFade("audioOut", clip.audioOutFade);
    if (clip.audioInFade.fromTransition) result.insert("autoAudioIn", true);
    if (clip.audioOutFade.fromTransition) result.insert("autoAudioOut", true);
    if (!fadeAnchors.isEmpty())
        result.insert("fadeAnchors", fadeAnchors);
    QJsonArray stack;
    for (const auto& effect : clip.creativeEffects) {
        QJsonObject entry{{"id", effect.id}, {"value", effect.value}};
        if (!effect.keys.isEmpty()) {
            QJsonArray keys;
            for (const auto& key : effect.keys)
                keys.append(QJsonObject{{"timeMs", key.timeMs}, {"value", key.value}, {"easing", key.easing}});
            entry.insert("keys", keys);
        }
        if (effect.keyOffsetMs)
            entry.insert("keyOffsetMs", effect.keyOffsetMs);
        if (effect.centerX != .5) entry.insert("centerX", effect.centerX);
        if (effect.centerY != .5) entry.insert("centerY", effect.centerY);
        if (!effect.enabled) entry.insert("enabled", false);
        stack.append(entry);
    }
    if (!stack.isEmpty())
        result.insert("creativeEffects", stack);
    if (clip.music != ClipMusic{}) {
        const auto encodeTimes = [](const QList<qint64>& times) {
            QJsonArray values;
            for (const auto time : times)
                values.append(time);
            return values;
        };
        result.insert("music", QJsonObject{{"bpm", clip.music.bpm}, {"beats", encodeTimes(clip.music.beats)},
            {"transients", encodeTimes(clip.music.transients)}, {"bassHits", encodeTimes(clip.music.bassHits)}});
    }
    if (!clip.transitionStyle.isEmpty()) {
        result.insert("transition", QJsonObject{{"style", clip.transitionStyle}, {"durationMs", clip.transitionMs},
            {"offsetMs", clip.transitionOffsetMs}});
    }
    return result;
}

// Historical projects omit defaults. A value of the wrong type is not
// an omission: quietly converting it to a default loses the user's edit
// on the next save. Check only the fields read by this schema.
bool typedFields(const QJsonObject& object, QJsonValue::Type type, std::initializer_list<const char*> names)
{
    for (const auto* name : names) {
        const auto value = object.value(QLatin1StringView(name));
        if (!value.isUndefined() && value.type() != type) return false;
    }
    return true;
}

bool integerFields(const QJsonObject& object, std::initializer_list<const char*> names)
{
    for (const auto* name : names) {
        const auto value = object.value(QLatin1StringView(name));
        constexpr int invalid = std::numeric_limits<int>::min();
        if (!value.isUndefined() && value.toInt(invalid) == invalid) return false;
    }
    return true;
}

bool typedTransform(const QJsonValue& value)
{
    return value.isUndefined() || (value.isObject() && typedFields(value.toObject(), QJsonValue::Double,
        {"x", "y", "scale", "rotation", "opacity"}));
}

bool typedClip(const QJsonObject& data, int schema)
{
    if (!typedFields(data, QJsonValue::String, {"path"})
        || !typedFields(data, QJsonValue::Double, {"speed", "volume"}) || !integerFields(data, {"look"}))
        return false;
    if (schema == 2) return true;
    if (!typedFields(data, QJsonValue::Double, {"pan", "cropLeft", "cropTop", "cropRight", "cropBottom",
            "brightness", "contrast", "saturation", "maskWidth", "maskHeight", "maskFeather"})
        || !integerFields(data, {"sourceMs", "fadeIn", "fadeOut", "audioFadeIn", "audioFadeOut",
            "motionBlurFrames", "blend", "mask", "effect", "titleSize"})
        || !typedFields(data, QJsonValue::String, {"audioLink", "title", "titleColor"})
        || !typedFields(data, QJsonValue::Bool, {"audioUnlinked", "autoAudioIn", "autoAudioOut"})
        || !typedFields(data, QJsonValue::Object, {"fadeAnchors", "titleStyle"})
        || !typedFields(data, QJsonValue::Array, {"keyframes"}) || !typedTransform(data.value("transform")))
        return false;
    for (const auto& item : data.value("keyframes").toArray()) {
        const auto frame = item.toObject();
        if (!item.isObject() || !typedTransform(frame.value("transform"))) return false;
        if (frame.contains("ease")) {
            const auto ease = frame.value("ease").toArray();
            if (ease.size() != 2 || !ease[0].isDouble() || !ease[1].isDouble()) return false;
        }
    }
    if (schema >= 4 && data.contains("transition")) {
        const auto transition = data.value("transition");
        if (!transition.isObject() || !integerFields(transition.toObject(), {"offsetMs"})) return false;
    }
    if (data.contains("titleStyle")) {
        const auto style = data.value("titleStyle").toObject();
        if (!typedFields(style, QJsonValue::String, {"family", "gradientEnd", "glowColor",
                "outlineColor", "background", "shadowColor"})
            || !typedFields(style, QJsonValue::Double, {"leading", "shearX"})
            || !typedFields(style, QJsonValue::Bool, {"bold", "italic"})
            || !integerFields(style, {"letterSpacing", "alignment", "textAlpha", "backgroundAlpha",
                "shadowAlpha", "shadowX", "shadowY", "shadowFeather"}))
            return false;
    }
    return true;
}

EditClip decodeClip(const QJsonObject& data, int schema, qint64 legacyPosition)
{
    auto integer = [&data](const char* name, qint64 fallback = 0) { return data.value(name).toInteger(fallback); };
    auto number = [&data](const char* name, double fallback = 0) { return data.value(name).toDouble(fallback); };
    EditClip clip;
    clip.path = data.value("path").toString();
    clip.startMs = integer("inMs", -1);
    clip.endMs = integer("outMs", -1);
    clip.speed = number("speed", 1);
    clip.volume = number("volume", 1);
    clip.look = static_cast<ClipLook>(data.value("look").toInt());
    if (schema == 2) {
        clip.timelineStartMs = legacyPosition;
        return clip;
    }
    clip.timelineStartMs = integer("timelineMs", -1);
    if (data.contains("sampleOffsetMs"))
        clip.sampleOffsetMs = data.value("sampleOffsetMs").toInteger(EditProject::maxTimelineMs + 1);
    if (data.contains("audioGainKeys")) {
        const auto points = data.value("audioGainKeys");
        if (!points.isArray() || points.toArray().size() > EditClip::maxAudioGainKeys) {
            clip.audioGainKeys.append({-1, 0});
        } else {
            for (const auto& value : points.toArray()) {
                const auto point = value.toArray();
                clip.audioGainKeys.append({point.size() == 2 ? point[0].toInteger(-1) : -1,
                    point.size() == 2 ? point[1].toDouble(-1) : -1});
            }
        }
    }
    clip.audioLink = data.value("audioLink").toString();
    clip.audioUnlinked = data.value("audioUnlinked").toBool();
    if (data.contains("gameplayMarkers")) {
        const auto markers = data.value("gameplayMarkers");
        if (!markers.isArray() || markers.toArray().size() > 512) {
            clip.gameplayMarkers.append({-1, {}, 0});
        } else {
            for (const auto& value : markers.toArray()) {
                const auto marker = value.toObject();
                clip.gameplayMarkers.append({marker.value("sourceMs").toInteger(-1), marker.value("evidence").toString(),
                    marker.value("sourceFps").toInt()});
            }
        }
    }
    const auto interpolation = data.value("motionInterpolation");
    clip.motionInterpolation = interpolation.toBool();
    const auto rife = data.value("rifeInterpolation");
    clip.rifeInterpolation = rife.toBool();
    if ((!interpolation.isUndefined() && !interpolation.isBool()) || (!rife.isUndefined() && !rife.isBool()))
        clip.velocityShutter = -1;
    else
        clip.velocityShutter = data.contains("velocityShutter") ? data.value("velocityShutter").toInt(-1) : 0;
    if (data.contains("velocity")) {
        const auto velocity = data.value("velocity");
        if (!velocity.isArray() || velocity.toArray().size() > 24) {
            clip.velocity.append({-1, 0});
        } else {
            for (const auto& value : velocity.toArray()) {
                const auto key = value.toObject();
                clip.velocity.append({key.value("sourceMs").toInteger(-1), key.value("rate").toDouble(0)});
            }
        }
    }
    clip.sourceDurationMs = integer("sourceMs");
    clip.track = data.value("track").toInt(std::numeric_limits<int>::min());
    clip.pan = number("pan");
    clip.transform = decodeTransform(data.value("transform").toObject());
    for (const auto& item : data.value("keyframes").toArray()) {
        const auto frame = item.toObject();
        const auto ease = frame.value("ease").toArray();
        TransformEase curve;
        if (ease.size() == 2) curve = {ease[0].toDouble(-1), ease[1].toDouble(-1)};
        clip.keyframes.append({frame.value("timeMs").toInteger(-1), decodeTransform(frame.value("transform").toObject()), curve});
    }
    clip.cropLeft = number("cropLeft");
    clip.cropTop = number("cropTop");
    clip.cropRight = number("cropRight");
    clip.cropBottom = number("cropBottom");
    clip.brightness = number("brightness");
    clip.contrast = number("contrast", 1);
    clip.saturation = number("saturation", 1);
    clip.fadeInMs = integer("fadeIn");
    clip.fadeOutMs = integer("fadeOut");
    clip.audioFadeInMs = integer("audioFadeIn");
    clip.audioFadeOutMs = integer("audioFadeOut");
    const auto fadeAnchors = data.value("fadeAnchors").toObject();
    const auto readFade = [&fadeAnchors](const QString& key) {
        if (!fadeAnchors.contains(key))
            return ClipFade{};
        const auto values = fadeAnchors.value(key).toArray();
        if (values.size() != 2 || !values[0].isDouble() || !values[1].isDouble())
            return ClipFade{-1, 0};
        return ClipFade{values[0].toInteger(-1), values[1].toInteger(std::numeric_limits<qint64>::min())};
    };
    clip.videoInFade = readFade("videoIn");
    clip.videoOutFade = readFade("videoOut");
    clip.audioInFade = readFade("audioIn");
    clip.audioOutFade = readFade("audioOut");
    clip.audioInFade.fromTransition = data.value("autoAudioIn").toBool();
    clip.audioOutFade.fromTransition = data.value("autoAudioOut").toBool();
    clip.motionBlurFrames = data.value("motionBlurFrames").toInt(1);
    clip.blend = static_cast<BlendMode>(data.value("blend").toInt());
    clip.mask = static_cast<MaskShape>(data.value("mask").toInt());
    clip.maskWidth = number("maskWidth", 1);
    clip.maskHeight = number("maskHeight", 1);
    clip.maskFeather = number("maskFeather");
    clip.effect = static_cast<ClipEffect>(data.value("effect").toInt());
    if (schema >= 4 && data.contains("transition")) {
        const auto transition = data.value("transition").toObject();
        clip.transitionStyle = transition.value("style").toString();
        clip.transitionMs = transition.value("durationMs").toInteger(-1);
        clip.transitionOffsetMs = transition.value("offsetMs").toInteger();
    }
    if (schema >= 4 && data.contains("creativeEffects")) {
        const auto stack = data.value("creativeEffects");
        if (!stack.isArray() || stack.toArray().size() > 32) {
            clip.creativeEffects.append(CreativeEffect{});
        } else {
            for (const auto& entry : stack.toArray()) {
                const auto item = entry.toObject();
                CreativeEffect effect{item.value("id").toString(), item.value("value").toDouble(qQNaN())};
                const auto keys = item.value("keys");
                if (item.contains("keyOffsetMs"))
                    effect.keyOffsetMs = item.value("keyOffsetMs").toInteger(EditProject::maxTimelineMs + 1);
                if (item.contains("centerX")) effect.centerX = item.value("centerX").toDouble(qQNaN());
                if (item.contains("centerY")) effect.centerY = item.value("centerY").toDouble(qQNaN());
                if (item.contains("enabled")) {
                    if (!item.value("enabled").isBool()) effect.value = qQNaN();
                    effect.enabled = item.value("enabled").toBool();
                }
                if (!keys.isUndefined() && (!keys.isArray() || keys.toArray().size() > 128))
                    effect.value = qQNaN();
                else
                    for (const auto& point : keys.toArray()) {
                        const auto key = point.toObject();
                        effect.keys.append({key.value("timeMs").toInteger(-1), key.value("value").toDouble(qQNaN()),
                            key.value("easing").toString("linear")});
                    }
                clip.creativeEffects.append(std::move(effect));
            }
        }
    }
    if (data.contains("music")) {
        const auto music = data.value("music").toObject();
        clip.music.bpm = music.value("bpm").toDouble(-1);
        const auto readTimes = [&music](const QString& key) -> QList<qint64> {
            const auto values = music.value(key);
            if (!values.isArray() || values.toArray().size() > ClipMusic::maxMarkers)
                return {-1};
            QList<qint64> times;
            for (const auto& value : values.toArray())
                times.append(value.toInteger(-1));
            return times;
        };
        clip.music.beats = readTimes("beats");
        clip.music.transients = readTimes("transients");
        clip.music.bassHits = readTimes("bassHits");
    }
    if (data.contains("revealTiming")) {
        const auto clock = data.value("revealTiming").toArray();
        clip.revealBaseMs = clock.size() == 2 ? clock.at(0).toInteger(-1) : -1;
        clip.revealAdvanceMs = clock.size() == 2 ? clock.at(1).toInteger(-1) : -1;
        if (clip.revealBaseMs == 0) clip.revealBaseMs = -1;
    }
    clip.title = data.value("title").toString();
    clip.titleColor = data.value("titleColor").toString("#ffffff");
    clip.titleSize = data.value("titleSize").toInt(72);
    if (data.contains("titleStyle")) {
        const auto style = data.value("titleStyle").toObject();
        clip.titleStyle = {style.value("family").toString(), style.value("gradientEnd").toString(),
            style.value("glowColor").toString(), style.value("outlineColor").toString(), style.value("glowRadius").toInt(-1),
            style.value("outlineWidth").toInt(-1), style.value("letterSpacing").toInt(100), style.value("revealMs").toInt(-1)};
        auto& title = clip.titleStyle;
        title.bold = style.value("bold").toBool(true);
        title.italic = style.value("italic").toBool(false);
        title.alignment = style.value("alignment").toInt(1);
        title.textAlpha = style.value("textAlpha").toInt(255);
        title.background = style.value("background").toString("#000000");
        title.backgroundAlpha = style.value("backgroundAlpha").toInt(0);
        title.leading = style.value("leading").toDouble(1);
        title.shadowAlpha = style.value("shadowAlpha").toInt(0);
        title.shadowColor = style.value("shadowColor").toString("#000000");
        title.shadowX = style.value("shadowX").toInt(5);
        title.shadowY = style.value("shadowY").toInt(5);
        title.shadowFeather = style.value("shadowFeather").toInt(0);
        title.shearX = style.value("shearX").toDouble(0);
    }
    return clip;
}

bool validClip(const EditClip& c, const EditProject& project)
{
    if (c.gameplayMarkers.size() > 512 || (!c.gameplayMarkers.isEmpty() && c.isTitle()))
        return false;
    qint64 previousMarker = -1;
    for (const auto& marker : c.gameplayMarkers) {
        if (marker.sourceMs <= previousMarker || marker.sourceMs > EditProject::maxMediaMs
            || marker.evidence.size() > 320 || marker.sourceFps < 1 || marker.sourceFps > 240)
            return false;
        previousMarker = marker.sourceMs;
    }
    if ((c.revealBaseMs || c.revealAdvanceMs) && (!c.isTitle() || c.titleStyle.revealMs <= 0
        || c.revealBaseMs <= 0 || c.revealBaseMs > EditProject::maxTimelineMs
        || c.revealAdvanceMs < 0 || c.revealAdvanceMs > EditProject::maxTimelineMs)) return false;
    const auto& style = c.titleStyle;
    static const QRegularExpression titleColorPattern(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    if (style != TitleStyle{} && (!c.isTitle() || style.family.size() > 128
        || (!style.gradientEnd.isEmpty() && !titleColorPattern.match(style.gradientEnd).hasMatch())
        || !titleColorPattern.match(style.glowColor).hasMatch() || !titleColorPattern.match(style.outlineColor).hasMatch()
        || style.glowRadius < 0 || style.glowRadius > 48 || style.outlineWidth < 0 || style.outlineWidth > 24
        || style.letterSpacing < -8 || style.letterSpacing > 48 || style.revealMs < 0 || style.revealMs > 1200
        || !between(style.alignment, 0, 2) || !between(style.textAlpha, 0, 255)
        || !titleColorPattern.match(style.background).hasMatch() || !between(style.backgroundAlpha, 0, 255)
        || !between(style.leading, .5, 3) || !between(style.shadowAlpha, 0, 255)
        || !titleColorPattern.match(style.shadowColor).hasMatch() || !between(style.shadowX, -100, 100)
        || !between(style.shadowY, -100, 100) || !between(style.shadowFeather, 0, 48)
        || !between(style.shearX, -1, 1)))
        return false;
    if (!validVelocityKeys(c.velocity) || c.velocityShutter < 0 || c.velocityShutter > 360
        || c.sampleOffsetMs < -EditProject::maxTimelineMs || c.sampleOffsetMs > EditProject::maxTimelineMs
        || (c.sampleOffsetMs && c.isTitle())
        || (c.rifeInterpolation && !c.motionInterpolation)
        || ((c.motionInterpolation || c.velocityShutter) && (c.isTitle() || c.track < 0))
        || (c.isTitle() && !c.velocity.isEmpty())
        || !validLibraryTransition(c) || !validAudioLink(c.audioLink) || (c.isTitle() && !c.audioLink.isEmpty()))
        return false;
    if (c.creativeEffects.size() > 32 || (!c.creativeEffects.isEmpty() && c.path.isEmpty()))
        return false;
    for (const auto& effect : c.creativeEffects)
        if (!validCreativeEffect(effect))
            return false;
    if ((c.path.isEmpty() && !c.isTitle()) || (c.isTitle() && (c.startMs != 0 || c.track < 0))
        || !project.containsTrack(c.track) || c.startMs < 0 || c.endMs <= c.startMs
        || c.endMs > EditProject::maxMediaMs || c.sourceDurationMs < 0
        || c.sourceDurationMs > EditProject::maxMediaMs || (c.sourceDurationMs && c.endMs > c.sourceDurationMs)
        || !between(c.speed, .1, 4) || !between(c.volume, 0, 2) || !between(c.pan, -1, 1)
        || c.timelineStartMs < 0 || c.timelineStartMs > EditProject::maxTimelineMs || c.durationMs() <= 0
        || c.timelineEndMs() > EditProject::maxTimelineMs)
        return false;

    if (c.audioGainKeys.size() > EditClip::maxAudioGainKeys || (c.isTitle() && !c.audioGainKeys.isEmpty()))
        return false;
    qint64 previousGain = -1;
    for (const auto& key : c.audioGainKeys) {
        if (key.sourceMs <= previousGain || key.sourceMs > EditProject::maxMediaMs || !between(key.gain, 0, 2))
            return false;
        previousGain = key.sourceMs;
    }

    const auto validTimes = [](const QList<qint64>& times) {
        if (times.size() > ClipMusic::maxMarkers)
            return false;
        qint64 prior = -1;
        for (const auto time : times) {
            if (time <= prior || time > EditProject::maxMediaMs)
                return false;
            prior = time;
        }
        return true;
    };
    if (!between(c.music.bpm, 0, 400) || (c.isTitle() && c.music != ClipMusic{})
        || !validTimes(c.music.beats) || !validTimes(c.music.transients) || !validTimes(c.music.bassHits))
        return false;
    const auto duration = c.durationMs();
    const auto validFade = [duration](qint64 value, const ClipFade& anchor) {
        if (value < 0 || value > duration)
            return false;
        if (anchor.spanMs == 0)
            return anchor.offsetMs == 0 && !anchor.fromTransition;
        return anchor.spanMs > 0 && anchor.spanMs <= EditProject::maxTimelineMs
            && anchor.offsetMs >= -EditProject::maxTimelineMs && anchor.offsetMs <= EditProject::maxTimelineMs
            && value == qBound<qint64>(0, anchor.spanMs - anchor.offsetMs, duration);
    };
    const auto validCropAxis = [](double first, double second) {
        return first >= 0 && second >= 0 && first + second <= .95 + 1e-12;
    };
    static const QRegularExpression hexColor("\\A#[0-9A-Fa-f]{6}\\z");
    if (!validTransform(c.transform) || !validCropAxis(c.cropLeft, c.cropRight) || !validCropAxis(c.cropTop, c.cropBottom)
        || !between(c.brightness, -1, 1) || !between(c.contrast, 0, 3) || !between(c.saturation, 0, 3)
        || !validFade(c.fadeInMs, c.videoInFade) || !validFade(c.fadeOutMs, c.videoOutFade)
        || !validFade(c.audioFadeInMs, c.audioInFade) || !validFade(c.audioFadeOutMs, c.audioOutFade)
        || c.motionBlurFrames < 1 || c.motionBlurFrames > 8
        || !between(int(c.look), 0, int(ClipLook::Warm)) || !between(int(c.blend), 0, int(BlendMode::Difference))
        || !between(int(c.effect), 0, int(ClipEffect::EdgeGlow)) || !between(int(c.mask), 0, int(MaskShape::Ellipse))
        || !between(c.maskWidth, .01, 1) || !between(c.maskHeight, .01, 1) || !between(c.maskFeather, 0, 1)
        || c.title.size() > 4096 || !hexColor.match(c.titleColor).hasMatch() || !between(c.titleSize, 8, 300))
        return false;

    qint64 previous = -1;
    for (const auto& key : c.keyframes) {
        if (key.timeMs <= previous || key.timeMs > duration || !validTransform(key.transform) || !between(key.ease.first, 0, 1) || !between(key.ease.second, 0, 1))
            return false;
        previous = key.timeMs;
    }
    return true;
}
}

void EditProject::setTrackGain(int track, double gain)
{
    const double previous = trackVolumes.value(track, 1.);
    if (!containsTrack(track) || !between(gain, 0, 2) || previous == gain) return;
    if (track < 0 && gain == 0. && previous != 1.)
        mutedTrackGains.insert(track, previous);
    else
        mutedTrackGains.remove(track);
    if (gain == 1.)
        trackVolumes.remove(track);
    else
        trackVolumes.insert(track, gain);
}

qint64 EditProject::firstEventMs() const
{
    if (clips.isEmpty()) return 0;
    auto first = clips.first().timelineStartMs;
    for (const auto& clip : clips)
        first = qMin(first, clip.timelineStartMs);
    return first;
}

qint64 EditProject::durationMs() const
{
    qint64 length = 0;
    for (const auto& clip : clips)
        length = qMax(length, clip.timelineEndMs());
    return length;
}

bool EditProject::save(const QString& path, QString& error, ProjectFileGuard* guard) const
{
    if (guard) guard->conflict = false;
    QByteArray bytes;
    return encodeForSave(bytes, error) && ProjectFileGuard::publish(path, bytes, error, guard);
}

qsizetype EditProject::compactClipSize(const EditClip& clip)
{
    return QJsonDocument(encodeClip(clip)).toJson(QJsonDocument::Compact).size();
}

bool EditProject::encodeForSave(QByteArray& bytes, QString& error) const
{
    bytes.clear();
    if (!validProjectSettings(*this)) {
        error = "The project contains invalid track or volume settings.";
        return false;
    }
    // The 0.8.1 reader accepts schema 4 but would drop these newer edits on
    // resave. Keep plain projects compatible, including after undo or removal.
    int schema = markers.isEmpty() && finishingRecipe.isEmpty() ? 4 : extendedEditSchema;
    QJsonArray edits;
    for (const auto& clip : clips) {
        if (!validClip(clip, *this)) {
            error = "A clip contains invalid settings.";
            return false;
        }
        if (clip.revealBaseMs || clip.revealAdvanceMs) schema = extendedEditSchema;
        edits.append(encodeClip(clip));
    }
    QJsonObject object{
        {"format", "cazy-ai"}, {"schema", schema}, {"media", QJsonArray::fromStringList(media)}, {"clips", edits},
        {"videoTracks", videoTracks}, {"audioTracks", audioTracks}, {"masterVolume", masterVolume}
    };
    if (!TimelineMarker::valid(markers, maxTimelineMs)) {
        error = "A timeline marker has an invalid time, name or type.";
        return false;
    }
    if (!markers.isEmpty()) object.insert("timelineMarkers", TimelineMarker::encode(markers));
    if (canvas != ProjectCanvas{}) {
        object.insert("canvas", QJsonObject{{"width", canvas.width}, {"height", canvas.height},
            {"fps", canvas.fps}, {"mode", int(canvas.mode)}, {"blur", canvas.blur}, {"brightness", canvas.brightness}});
    }
    if (!directorHistory.isEmpty()) {
        QJsonArray messages;
        if (directorHistory.size() > DirectorMessage::maxHistory) {
            error = "The Director history has too many entries.";
            return false;
        }
        for (const auto& message : directorHistory) {
            if (!message.valid()) {
                error = "A Director message or attachment is invalid. The previous project file was preserved.";
                return false;
            }
            messages.append(QJsonObject{{"role", message.role}, {"text", message.text},
                {"attachments", QJsonArray::fromStringList(message.attachments)}});
        }
        object.insert("directorHistory", messages);
    }
    QJsonObject volumes;
    for (auto volume = trackVolumes.cbegin(); volume != trackVolumes.cend(); ++volume) {
        if (volume.value() != 1.0)
            volumes.insert(QString::number(volume.key()), volume.value());
    }
    if (!volumes.isEmpty())
        object.insert("trackVolumes", volumes);
    if (!mutedTrackGains.isEmpty()) {
        QJsonObject gains;
        for (auto gain = mutedTrackGains.cbegin(); gain != mutedTrackGains.cend(); ++gain)
            gains.insert(QString::number(gain.key()), gain.value());
        object.insert("mutedTrackGains", gains);
    }
    if (!trackAudioEffects.isEmpty()) {
        QJsonObject effects;
        for (auto effect = trackAudioEffects.cbegin(); effect != trackAudioEffects.cend(); ++effect)
            effects.insert(QString::number(effect.key()), int(effect.value()));
        object.insert("trackAudioEffects", effects);
    }
    if (!studioFx.isEmpty())
        object.insert("studioFx", studioFx);
    if (!composition.isEmpty()) object.insert("composition", composition);
    if (!studioMotion.isEmpty())
        object.insert("studioMotion", studioMotion);
    if (!templateStyle.isEmpty())
        object.insert("templateStyle", templateStyle);
    if (!templateRender.isEmpty())
        object.insert("templateRender", templateRender);
    if (!finishingRecipe.isEmpty()) object.insert("finishingRecipe", finishingRecipe);
    // Legacy timelines gain many explicit defaults on their first save.
    // Keep readable JSON when it fits and drop only whitespace before
    // rejecting a large project. Normal saves and recovery share this path.
    const QJsonDocument document(object);
    bytes = document.toJson();
    if (bytes.size() > projectFileLimit) {
        bytes.clear();
        bytes = document.toJson(QJsonDocument::Compact);
    }
    if (bytes.size() > projectFileLimit) {
        error = "This project exceeds the 16 MB limit even in compact form. Remove unused clips or keyframes "
                "or split the timeline across projects, then save again. No file was replaced.";
        return false;
    }
    return true;
}

bool EditProject::load(const QString& path, EditProject& project, QString& error, QByteArray* fileData)
{
    QByteArray bytes;
    if (!ProjectFileGuard::read(path, bytes, error)) return false;
    const auto object = QJsonDocument::fromJson(bytes).object();
    const auto schema = object.value("schema").toInt();
    error = "The file is not a supported Cazy AI project.";
    if (object.value("format").toString() != "cazy-ai" || schema < 1 || schema > extendedEditSchema
        || !object.value("media").isArray() || (schema >= 2 && !object.value("clips").isArray()))
        return false;

    EditProject loaded;
    if (!TimelineMarker::decode(object.value("timelineMarkers"), maxTimelineMs, loaded.markers)) {
        error = "The timeline markers contain invalid or duplicate entries.";
        return false;
    }
    if (object.contains("canvas")) {
        const auto canvas = object.value("canvas").toObject();
        if (canvas.isEmpty())
            return false;
        loaded.canvas = {canvas.value("width").toInt(-1), canvas.value("height").toInt(-1),
            canvas.value("fps").toInt(-1), CanvasMode(canvas.value("mode").toInt(-1)),
            canvas.value("blur").toInt(-1), canvas.value("brightness").toInt(-1)};
    }
    if (schema >= 3) {
        if (!typedFields(object, QJsonValue::Double, {"masterVolume"})) {
            error = "The project's master volume must be a number.";
            return false;
        }
        loaded.videoTracks = object.value("videoTracks").toInt(-1);
        loaded.audioTracks = object.value("audioTracks").toInt(-1);
        loaded.masterVolume = object.value("masterVolume").toDouble(1);
        const auto volumesValue = object.value("trackVolumes");
        if (!volumesValue.isUndefined() && !volumesValue.isObject())
            return false;
        const auto volumes = volumesValue.toObject();
        for (auto volume = volumes.constBegin(); volume != volumes.constEnd(); ++volume) {
            bool ok = false;
            const auto track = volume.key().toInt(&ok);
            const auto gain = volume.value().toDouble(-1);
            if (!ok || QString::number(track) != volume.key() || !loaded.containsTrack(track) || !between(gain, 0, 2))
                return false;
            if (gain != 1.0)
                loaded.trackVolumes.insert(track, gain);
        }
        const auto remembered = object.value("mutedTrackGains");
        if (!remembered.isUndefined() && !remembered.isObject())
            return false;
        const auto gains = remembered.toObject();
        for (auto gain = gains.constBegin(); gain != gains.constEnd(); ++gain) {
            bool ok = false;
            const auto track = gain.key().toInt(&ok);
            if (!ok || QString::number(track) != gain.key())
                return false;
            loaded.mutedTrackGains.insert(track, gain.value().toDouble(-1));
        }
        const auto effectsValue = object.value("trackAudioEffects");
        if (!effectsValue.isUndefined() && !effectsValue.isObject())
            return false;
        const auto effects = effectsValue.toObject();
        for (auto effect = effects.constBegin(); effect != effects.constEnd(); ++effect) {
            bool ok = false;
            const auto track = effect.key().toInt(&ok);
            const auto value = effect.value().toInt(-1);
            if (!ok || QString::number(track) != effect.key() || !loaded.containsTrack(track)
                || value < int(TrackAudioEffect::BassBoost) || value > int(TrackAudioEffect::Compressor))
                return false;
            loaded.trackAudioEffects.insert(track, TrackAudioEffect(value));
        }
        const auto studioFx = object.value("studioFx");
        if (!studioFx.isUndefined() && !studioFx.isArray())
            return false;
        loaded.studioFx = studioFx.toArray();
        const auto studioMotion = object.value("studioMotion");
        if (!studioMotion.isUndefined() && !studioMotion.isObject())
            return false;
        loaded.studioMotion = studioMotion.toObject();
        if (object.contains("composition") && !object.value("composition").isObject()) return false;
        loaded.composition = object.value("composition").toObject();
        const auto templateStyle = object.value("templateStyle");
        const auto templateRender = object.value("templateRender");
        if ((!templateStyle.isUndefined() && !templateStyle.isObject())
            || (!templateRender.isUndefined() && !templateRender.isObject()))
            return false;
        loaded.templateStyle = templateStyle.toObject();
        loaded.templateRender = templateRender.toObject();
        if (object.contains("finishingRecipe") && !object.value("finishingRecipe").isObject()) return false;
        loaded.finishingRecipe = object.value("finishingRecipe").toObject();
    }
    if (!validProjectSettings(loaded))
        return false;
    for (const auto& source : object.value("media").toArray()) {
        if (!source.isString()) {
            error = "An item in the project's media list is not a file path.";
            return false;
        }
        if (!source.toString().isEmpty() && !loaded.media.contains(source.toString()))
            loaded.media.append(source.toString());
    }

    qint64 legacyPosition = 0;
    if (schema >= 2) {
        for (const auto& edit : object.value("clips").toArray()) {
            if (!edit.isObject() || !typedClip(edit.toObject(), schema)) {
                error = QString("Timeline clip %1 contains a setting of the wrong type.").arg(loaded.clips.size() + 1);
                return false;
            }
            auto clip = decodeClip(edit.toObject(), schema, legacyPosition);
            if (!validClip(clip, loaded)) {
                error = "A timeline clip has invalid editing settings.";
                return false;
            }
            legacyPosition = clip.timelineEndMs();
            if (!clip.path.isEmpty() && !loaded.media.contains(clip.path))
                loaded.media.append(clip.path);
            loaded.clips.append(std::move(clip));
        }
    }
    if (object.contains("directorHistory")) {
        const auto entries = object.value("directorHistory");
        if (!entries.isArray() || entries.toArray().size() > DirectorMessage::maxHistory)
            return false;
        for (const auto& entry : entries.toArray()) {
            const auto item = entry.toObject();
            const auto role = item.value("role").toString();
            const auto text = item.value("text").toString();
            const auto files = item.value("attachments");
            if (!files.isArray() || files.toArray().size() > DirectorMessage::maxAttachments)
                return false;
            DirectorMessage message{role, text};
            for (const auto& attachment : files.toArray())
                message.attachments.append(attachment.toString());
            if (!message.valid())
                return false;
            loaded.directorHistory.append(std::move(message));
        }
    }
    project = std::move(loaded);
    if (fileData) *fileData = std::move(bytes);
    error.clear();
    return true;
}

namespace {
QList<qint64> timelineMusicTimes(const EditProject& project, QList<qint64> ClipMusic::* markers)
{
    QList<qint64> times;
    for (const auto& clip : project.clips)
        for (const auto source : clip.music.*markers)
            if (source >= clip.startMs && source < clip.endMs)
                times.append(clip.timelineStartMs + qRound64(clip.localTimeForSource(source)));
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    return times;
}
}

QList<qint64> timelineBeats(const EditProject& project)
{
    return timelineMusicTimes(project, &ClipMusic::beats);
}

QList<qint64> timelineBassHits(const EditProject& project)
{
    return timelineMusicTimes(project, &ClipMusic::bassHits);
}

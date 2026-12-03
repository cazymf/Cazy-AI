#include "studio_import.h"
#include "edit_commands.h"
#include "studio_fx.h"
#include "studio_template.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>

namespace {
qint64 milliseconds(const QJsonValue& value, double fallback = -1)
{
    const auto seconds = value.toDouble(fallback);
    if (!std::isfinite(seconds) || seconds < 0 || seconds > EditProject::maxTimelineMs / 1000.0)
        return -1;
    return qRound64(seconds * 1000);
}

QString studioPath(const QDir& directory, const QJsonValue& value)
{
    const auto file = value.toString();
    return file.isEmpty() ? QString{} : QDir::cleanPath(directory.absoluteFilePath(file));
}

void addMedia(EditProject& destination, const QString& media)
{
    if (!destination.media.contains(media))
        destination.media.append(media);
}

TrackAudioEffect studioAudioEffect(const QJsonObject& track)
{
    const auto effect = track.value("effect").toString();
    if (effect == "Bass boost") return TrackAudioEffect::BassBoost;
    if (effect == "Voice clarity") return TrackAudioEffect::VoiceClarity;
    if (effect == "Low-pass") return TrackAudioEffect::LowPass;
    if (effect == "Compressor") return TrackAudioEffect::Compressor;
    return TrackAudioEffect::None;
}

double trackVolume(const QJsonObject& track)
{
    return track.value("mute").toBool() ? 0.0 : qBound(0.0, track.value("volume").toDouble(1), 2.0);
}

bool addAudioSegments(EditProject& destination, const QDir& folder, const QJsonArray& segments, int track)
{
    for (const auto& item : segments) {
        const auto data = item.toObject();
        EditClip clip;
        clip.path = studioPath(folder, data.value("path"));
        clip.track = track;
        clip.timelineStartMs = milliseconds(data.value("position"), 0);
        clip.startMs = milliseconds(data.value("start"), 0);
        const auto length = milliseconds(data.value("duration"));
        clip.speed = data.value("speed").toDouble(1);
        clip.volume = data.value("volume").toDouble(1);
        clip.audioFadeInMs = milliseconds(data.value("fade_in"), 0);
        clip.audioFadeOutMs = milliseconds(data.value("fade_out"), 0);
        clip.audioLink = track == -2 ? data.value("link").toString() : QString{};
        if (clip.path.isEmpty() || clip.timelineStartMs < 0 || clip.startMs < 0 || length <= 0
            || !std::isfinite(clip.speed) || clip.speed < .1 || clip.speed > 4
            || clip.volume < 0 || clip.volume > 2 || clip.audioFadeInMs < 0 || clip.audioFadeOutMs < 0
            || !validAudioLink(clip.audioLink)
            || clip.timelineStartMs + length > EditProject::maxTimelineMs)
            return false;
        clip.endMs = clip.startMs + qRound64(length * clip.speed);
        if (clip.endMs > EditProject::maxMediaMs || clip.endMs <= clip.startMs)
            return false;
        clip.audioFadeInMs = qMin(clip.audioFadeInMs, clip.durationMs());
        clip.audioFadeOutMs = qMin(clip.audioFadeOutMs, clip.durationMs());
        addMedia(destination, clip.path);
        destination.clips.append(std::move(clip));
    }
    return true;
}
}

bool importStudioProject(const QString& path, EditProject& project, QStringList& notes, QString& error)
{
    QFile file(path);
    error.clear();
    notes.clear();
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) {
        error = "Could not open the Studio project or it exceeds the project size limit.";
        return false;
    }
    const auto source = QJsonDocument::fromJson(file.readAll()).object();
    const auto entries = source.value("clips");
    if (source.value("format") != QStringLiteral("cazy-studio") || source.value("version").toInt() != 1
        || !entries.isArray()) {
        error = "Select a Cazy Studio project saved in its version 1 JSON format.";
        return false;
    }
    const auto folder = QFileInfo(path).dir();
    EditProject imported;
    imported.canvas = {source.value("width").toInt(1280), source.value("height").toInt(720),
        source.value("fps").toInt(30), source.value("canvas_mode").toString() == "blur" ? CanvasMode::Blurred : CanvasMode::Fit,
        qRound(qBound(0.0, source.value("canvas_blur").toDouble(50), 100.0)),
        qRound(qBound(0.0, source.value("canvas_brightness").toDouble(85), 150.0))};
    const auto& canvas = imported.canvas;
    if (canvas.width < 16 || canvas.width > 7680 || canvas.width % 2
        || canvas.height < 16 || canvas.height > 4320 || canvas.height % 2
        || canvas.fps < 1 || canvas.fps > 240 || canvas.blur < 0 || canvas.blur > 100
        || canvas.brightness < 0 || canvas.brightness > 150) {
        error = "The Studio project canvas is outside Cazy AI's supported format.";
        return false;
    }

    const auto tracks = source.value("cazy_track_settings").toObject();
    const auto gameplay = tracks.value("gameplay").toObject();
    const auto music = tracks.value("music").toObject();
    const auto gameGain = trackVolume(gameplay);
    if (gameGain != 1) {
        imported.trackVolumes.insert(0, gameGain);
        imported.trackVolumes.insert(-2, gameGain);
    }
    const auto musicGain = trackVolume(music);
    if (musicGain != 1)
        imported.trackVolumes.insert(-1, musicGain);
    const auto gameEffect = studioAudioEffect(gameplay);
    if (gameEffect != TrackAudioEffect::None) {
        imported.trackAudioEffects.insert(0, gameEffect);
        imported.trackAudioEffects.insert(-2, gameEffect);
    }
    const auto musicEffect = studioAudioEffect(music);
    if (musicEffect != TrackAudioEffect::None)
        imported.trackAudioEffects.insert(-1, musicEffect);
    const auto detachedLinks = source.value("cazy_audio_links").toArray();
    qint64 cursor = 0;
    int index = 0;
    for (const auto& item : entries.toArray()) {
        const auto data = item.toObject();
        const auto kind = data.value("kind").toString();
        EditClip clip;
        clip.path = studioPath(folder, data.value("path"));
        clip.startMs = milliseconds(data.value("start"));
        clip.endMs = milliseconds(data.value("end"));
        clip.timelineStartMs = cursor;
        clip.speed = data.value("speed").toDouble(1);
        clip.volume = data.value("volume").toDouble(1);
        if (clip.path.isEmpty() || (kind != "video" && kind != "image")
            || clip.startMs < 0 || clip.endMs <= clip.startMs || clip.endMs > EditProject::maxMediaMs
            || !std::isfinite(clip.speed) || clip.speed < .1 || clip.speed > 4 || clip.volume < 0 || clip.volume > 2
            || clip.timelineEndMs() > EditProject::maxTimelineMs) {
            error = QString("Studio clip %1 contains an unsupported or invalid source range.").arg(index + 1);
            return false;
        }
        if (index < detachedLinks.size()) {
            clip.audioLink = detachedLinks.at(index).toString();
            if (!validAudioLink(clip.audioLink)) {
                error = "The Studio project has an invalid gameplay audio link.";
                return false;
            }
        }
        if (canvas.mode == CanvasMode::Blurred) {
            clip.transform.scale = qBound(.25, data.value("foreground_scale").toDouble(1.65), 4.0);
            clip.transform.x = qBound(0.0, data.value("foreground_x").toDouble(.5), 1.0) - .5;
            clip.transform.y = qBound(0.0, data.value("foreground_y").toDouble(.5), 1.0) - .5;
        }
        imported.clips.append(clip);
        addMedia(imported, clip.path);

        const auto caption = data.value("caption").toString();
        if (!caption.trimmed().isEmpty()) {
            if (caption.size() > 4096) {
                error = QString("Studio clip %1 has a caption longer than 4,096 characters.").arg(index + 1);
                return false;
            }
            EditClip title;
            title.title = caption;
            title.track = 1;
            title.timelineStartMs = cursor;
            title.endMs = clip.durationMs();
            const auto size = qMax(20, qRound(canvas.width / 31.0))
                * qBound(.25, data.value("caption_scale").toDouble(1.0), 4.0);
            title.titleSize = qBound(8, qRound(size * 1080 / canvas.height), 300);
            title.transform.x = qBound(0.0, data.value("caption_x").toDouble(.5), 1.0) - .5;
            title.transform.y = qBound(0.0, data.value("caption_y").toDouble(.8), 1.0) - .5;
            imported.clips.append(std::move(title));
        }
        cursor += clip.durationMs();
        ++index;
    }

    if (!addAudioSegments(imported, folder, source.value("cazy_music_segments").toArray(), -1)
        || !addAudioSegments(imported, folder, source.value("cazy_detached_audio").toArray(), -2)) {
        error = "A Studio music or detached gameplay audio segment has invalid settings.";
        return false;
    }
    if (!source.contains("cazy_music_segments") && !source.value("music_path").toString().isEmpty()) {
        const auto offset = milliseconds(source.value("music_offset"), 0);
        if (offset >= 0 && offset < cursor) {
            const QJsonObject song{{"path", source.value("music_path")}, {"position", offset / 1000.0},
                {"duration", (cursor - offset) / 1000.0}, {"volume", source.value("music_volume").toDouble(.28)}};
            if (!addAudioSegments(imported, folder, {song}, -1)) {
                error = "The legacy Studio music settings are invalid.";
                return false;
            }
            notes.append("The legacy background song is fitted to the imported timeline duration.");
        }
    }
    for (const auto& entry : source.value("cazy_visual_fx").toArray()) {
        auto item = entry.toObject();
        if (!item.value("lut").toString().isEmpty())
            item.insert("lut", studioPath(folder, item.value("lut")));
        imported.studioFx.append(item);
    }
    if (!validStudioFx(imported.studioFx)) {
        error = "The Studio project contains an invalid Visual FX stack.";
        return false;
    }
    imported.studioMotion = source.value("vector_motion").toObject();
    if (!validStudioMotion(imported.studioMotion)) {
        error = "The Studio project contains invalid Vector Motion settings.";
        return false;
    }
    const auto templateStyle = source.value("template_clip_defaults").toObject();
    if (validTemplateStyle(templateStyle))
        imported.templateStyle = templateStyle;
    const QJsonObject recipe{{"pipeline", source.value("render_pipeline")}, {"sampling", source.value("render_sampling")},
        {"quality", source.value("render_quality")}};
    if (validTemplateRender(recipe))
        imported.templateRender = recipe;
    if (tracks.value("video").toObject().value("mute").toBool())
        notes.append("Studio video track mute needs to be reapplied.");
    int missing = 0;
    for (const auto& media : imported.media)
        missing += QFileInfo(media).isFile() ? 0 : 1;
    if (missing)
        notes.append(QString("%1 linked sources could not be found at their original paths.").arg(missing));
    project = std::move(imported);
    return true;
}

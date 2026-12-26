#include "finishing_preset.h"
#include "media_types.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>
#include <QSettings>
#include <QTemporaryFile>
#include <algorithm>
#include <cmath>

namespace Finishing {
namespace {
constexpr int maxBytes = 16 * 1024;

// No paths, model repositories, custom weights, source trims, code or
// output locations. Unknown options need an explicit schema change.
const QMap<QString, QStringList> deliveryChoices{
    {"preset", {"Clean", "Smooth", "Ultra", "TikTok Master"}},
    {"resolution", {"Source", "1080p Landscape", "1440p Landscape", "4K Landscape",
                    "1080p TikTok 9:16", "1440p Vertical 9:16", "4K Vertical 9:16"}},
    {"fit", {"Fill / crop", "Fit / black bars"}},
    {"fps", {"Source", "30", "60", "120", "240"}},
    {"encoder", {"Auto / NVIDIA NVENC", "CPU x264", "HEVC / NVIDIA NVENC", "AV1 / NVIDIA NVENC"}},
    {"quality", {"High", "Maximum", "Balanced"}},
    {"frame_method", {"Native / Duplicate", "Optical Flow", "RIFE AI"}},
    {"motion_blur_mode", {"Temporal mix", "Adaptive temporal smoothing", "Cazy Fluid Motion",
                          "Cazy Fluid Motion / Optical Flow", "Cazy Fluid Motion / RIFE GPU"}},
    {"fluid_shutter", {"90", "180", "270", "360"}},
    {"fluid_gpu_quality", {"Fast", "Balanced", "Maximum"}},
    {"fluid_scene_guard", {"On", "Off"}},
    {"upscale", {"Lanczos", "Real-ESRGAN Anime", "Real-ESRGAN General"}},
    {"ai_speed", {"Fast (30 FPS)", "Balanced (60 FPS)", "Every output frame"}}
};
const QMap<QString, QPair<int, int>> deliveryRanges{
    {"motion_blur", {0, 3}}, {"denoise", {0, 3}}, {"sharpen", {0, 100}},
    {"contrast", {80, 130}}, {"saturation", {80, 150}}
};

bool number(const QJsonValue& value, double low, double high, bool discrete = false)
{
    const auto n = value.toDouble();
    return value.isDouble() && n >= low && n <= high && (!discrete || std::floor(n) == n);
}

bool validGrade(const QJsonObject& grade)
{
    return grade.size() == 4 && number(grade.value("look"), 0, int(ClipLook::Warm), true)
        && number(grade.value("brightness"), -1, 1) && number(grade.value("contrast"), 0, 3)
        && number(grade.value("saturation"), 0, 3);
}

bool validMix(const QJsonObject& mix)
{
    const auto tracks = mix.value("tracks").toArray();
    constexpr auto limit = EditProject::maxTracks;
    if (mix.size() != 2 || !number(mix.value("master"), 0, 2)
        || tracks.isEmpty() || tracks.size() > 2 * limit) return false;
    QSet<int> seen;
    for (const auto& row : tracks) {
        const auto track = row.toObject();
        const auto index = track.value("index").toInt();
        if (!number(track.value("index"), -limit, limit - 1, true) || seen.contains(index)
            || !number(track.value("gain"), 0, 2)
            || !number(track.value("effect"), 0, int(TrackAudioEffect::Compressor), true)
            || track.size() != (track.contains("restore") ? 4 : 3)) return false;
        if (track.contains("restore") && (index >= 0 || track.value("gain").toDouble() != 0.
            || !number(track.value("restore"), 0, 2) || track.value("restore").toDouble() <= 0.)) return false;
        seen.insert(index);
    }
    return true;
}

QString libraryKey(const QString& name)
{
    return QString::fromLatin1(name.normalized(QString::NormalizationForm_C).toCaseFolded().toUtf8().toHex());
}

bool parse(const QByteArray& bytes, QJsonObject& result, QString& error)
{
    if (bytes.isEmpty() || bytes.size() > maxBytes) {
        error = "Choose a nonempty finishing preset up to 16 KB.";
        return false;
    }
    const auto value = QJsonDocument::fromJson(bytes).object();
    if (!validate(value, error)) return false;
    result = value;
    return true;
}

bool updateNamed(const QJsonObject& preset, QString& error, bool remove)
{
    if (!validate(preset, error)) return false;
    QSettings store;
    store.beginGroup("finishing/v1");
    store.sync();
    const auto key = libraryKey(preset.value("name").toString());
    const auto bytes = QJsonDocument(preset).toJson(QJsonDocument::Compact);
    if (remove) {
        if (store.value(key).toByteArray() != bytes) {
            error = "The preset changed. Reopen the library before deleting it.";
            return false;
        }
        store.remove(key);
    } else {
        if (store.contains(key)) {
            error = "That name is already in use. Choose another name.";
            return false;
        }
        store.setValue(key, bytes);
    }
    store.sync();
    if (store.status() == QSettings::NoError) return true;
    error = "Could not update the finishing preset library.";
    return false;
}
}

QStringList choices(const QString& field) { return deliveryChoices.value(field); }
QPair<int, int> limits(const QString& field) { return deliveryRanges.value(field); }

bool validName(const QString& name)
{
    if (name.isEmpty() || name.size() > 64 || name.trimmed() != name) return false;
    for (const auto c : name) {
        if (!c.isPrint() || QStringLiteral("<>:/\\|?*\"").contains(c)) return false;
    }
    return true;
}

bool validDelivery(const QJsonObject& settings)
{
    if (settings.size() != deliveryChoices.size() + deliveryRanges.size() + 1
        || !settings.value("preserveCanvas").isBool()) return false;
    for (auto i = deliveryChoices.cbegin(); i != deliveryChoices.cend(); ++i) {
        const auto value = settings.value(i.key());
        if (i.key() == "fps" || i.key() == "fluid_shutter") {
            if (!number(value, 0, 360, true)) return false;
            if (i.key() == "fps" && value.toInt() == 0) continue;
            if (!i.value().contains(QString::number(value.toInt()))) return false;
        } else if (!i.value().contains(value.toString())) return false;
    }
    for (auto i = deliveryRanges.cbegin(); i != deliveryRanges.cend(); ++i)
        if (!number(settings.value(i.key()), i.value().first, i.value().second, true)) return false;
    if (settings.value("preserveCanvas").toBool() && settings.value("resolution") != "Source") return false;
    return !settings.value("motion_blur_mode").toString().startsWith("Cazy Fluid Motion")
        || (settings.value("frame_method") == "Native / Duplicate" && settings.value("upscale") == "Lanczos");
}

bool validProjectRecipe(const QJsonObject& recipe)
{
    return recipe.isEmpty() || (recipe.size() == 3 && recipe.value("version").toInt() == 1
        && validName(recipe.value("name").toString()) && validDelivery(recipe.value("delivery").toObject()));
}

bool validate(const QJsonObject& preset, QString& error)
{
    if (preset.value("version").toInt() != 1) error = "Choose a version 1 CAI finishing preset.";
    else if (!validName(preset.value("name").toString())) error = "Use 1 to 64 visible characters without path symbols.";
    else if (preset.contains("grade") && !validGrade(preset.value("grade").toObject())) error = "Invalid color settings.";
    else if (preset.contains("mix") && !validMix(preset.value("mix").toObject())) error = "Invalid track mix.";
    else if (preset.contains("delivery") && !validDelivery(preset.value("delivery").toObject()))
        error = "Incompatible or unknown Quality Lab settings.";
    else if (preset.size() <= 2 || preset.size() != 2 + int(preset.contains("grade"))
            + int(preset.contains("mix")) + int(preset.contains("delivery")))
        error = "The preset contains missing or unknown sections.";
    else return true;
    return false;
}

QJsonObject delivery(const QJsonObject& controls, bool preserveCanvas)
{
    QJsonObject out{{"preserveCanvas", preserveCanvas}};
    for (auto i = deliveryChoices.cbegin(); i != deliveryChoices.cend(); ++i)
        out.insert(i.key(), controls.value(i.key()));
    for (auto i = deliveryRanges.cbegin(); i != deliveryRanges.cend(); ++i)
        out.insert(i.key(), controls.value(i.key()));
    if (preserveCanvas) out.insert("resolution", "Source");
    return validDelivery(out) ? out : QJsonObject{};
}

QSet<int> videos(const EditProject& project, const QSet<int>& selection, bool all)
{
    QSet<int> result;
    for (int i = 0; i < project.clips.size(); ++i) {
        const auto& clip = project.clips.at(i);
        if ((all || selection.contains(i)) && clip.track >= 0 && !clip.isTitle() && !isStillImage(clip.path))
            result.insert(i);
    }
    return result;
}

QJsonObject capture(const EditProject& project, int source, const QJsonObject& delivery)
{
    QJsonObject out{{"version", 1}, {"name", "Current settings"}};
    if (videos(project, {source}, false).contains(source)) {
        const auto& clip = project.clips.at(source);
        out.insert("grade", QJsonObject{{"look", int(clip.look)}, {"brightness", clip.brightness},
            {"contrast", clip.contrast}, {"saturation", clip.saturation}});
    }
    QJsonArray tracks;
    for (int track = -project.audioTracks; track < project.videoTracks; ++track) {
        QJsonObject row{{"index", track}, {"gain", project.trackVolumes.value(track, 1.)},
            {"effect", int(project.trackAudioEffects.value(track))}};
        if (project.mutedTrackGains.contains(track)) row.insert("restore", project.mutedTrackGains.value(track));
        tracks.append(row);
    }
    out.insert("mix", QJsonObject{{"master", project.masterVolume}, {"tracks", tracks}});
    if (validDelivery(delivery)) out.insert("delivery", delivery);
    return out;
}

bool apply(EditProject& next, const QJsonObject& preset, const QSet<int>& targets, QString& error)
{
    if (!validate(preset, error)) return false;
    if (preset.contains("grade")) {
        if (targets.isEmpty() || videos(next, targets, false) != targets) {
            error = "Choose one or more videos for the color settings.";
            return false;
        }
        const auto grade = preset.value("grade").toObject();
        for (const auto i : targets) {
            auto& clip = next.clips[i];
            clip.look = ClipLook(grade.value("look").toInt());
            clip.brightness = grade.value("brightness").toDouble();
            clip.contrast = grade.value("contrast").toDouble();
            clip.saturation = grade.value("saturation").toDouble();
        }
    }
    if (preset.contains("mix")) {
        const auto mix = preset.value("mix").toObject();
        next.masterVolume = mix.value("master").toDouble();
        for (const auto& row : mix.value("tracks").toArray()) {
            const auto track = row.toObject();
            const int index = track.value("index").toInt();
            if (!next.containsTrack(index)) continue;
            const auto gain = track.value("gain").toDouble();
            const auto effect = TrackAudioEffect(track.value("effect").toInt());
            next.setTrackGain(index, gain);
            if (track.contains("restore")) next.mutedTrackGains.insert(index, track.value("restore").toDouble());
            else next.mutedTrackGains.remove(index);
            if (effect == TrackAudioEffect::None) next.trackAudioEffects.remove(index);
            else next.trackAudioEffects.insert(index, effect);
        }
    }
    if (preset.contains("delivery")) {
        next.finishingRecipe = {{"version", 1}, {"name", preset.value("name")},
                                {"delivery", preset.value("delivery")}};
    }
    return true;
}

QList<QJsonObject> library(int& unreadable)
{
    unreadable = 0;
    QSettings store;
    store.beginGroup("finishing/v1");
    QList<QJsonObject> presets;
    for (const auto& key : store.childKeys()) {
        QString error;
        QJsonObject result;
        if (parse(store.value(key).toByteArray(), result, error)
            && libraryKey(result.value("name").toString()) == key) presets.push_back(result);
        else ++unreadable;
    }
    std::sort(presets.begin(), presets.end(), [](const auto& a, const auto& b) {
        return a.value("name").toString().localeAwareCompare(b.value("name").toString()) < 0;
    });
    return presets;
}

bool saveNamed(const QJsonObject& preset, QString& error)
{
    return updateNamed(preset, error, false);
}

bool removeNamed(const QJsonObject& preset, QString& error)
{
    return updateNamed(preset, error, true);
}

bool loadFile(const QString& path, QJsonObject& preset, QString& error)
{
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) {
        error = "Could not open that finishing preset.";
        return false;
    }
    const auto bytes = file.read(maxBytes + 1);
    if (file.error() != QFileDevice::NoError || !file.atEnd()) {
        error = "Cannot read the preset or it exceeds 16 KB.";
        return false;
    }
    return parse(bytes, preset, error);
}

bool writeFile(const QString& path, const QJsonObject& preset, QString& error)
{
    if (!validate(preset, error)) return false;
    if (!path.endsWith(".cazyfinish", Qt::CaseInsensitive) || QFileInfo::exists(path)) {
        error = "Choose a new .cazyfinish file. Existing files are kept.";
        return false;
    }
    const auto bytes = QJsonDocument(preset).toJson(QJsonDocument::Indented);
    QTemporaryFile output(QFileInfo(path).absolutePath() + "/.cazy-preset-XXXXXX");
    if (!output.open() || output.write(bytes) != bytes.size() || !output.flush()) {
        error = "Could not write the finishing preset.";
        return false;
    }
    output.close();
    if (!output.rename(path)) {
        error = "Could not save the preset. Check permissions and choose an unused file name.";
        return false;
    }
    output.setAutoRemove(false);
    return true;
}
}

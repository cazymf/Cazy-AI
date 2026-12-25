#include "studio_fx.h"
#include "storage_paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>
#include <algorithm>
#include <array>

namespace {
const QJsonObject& studioFxCatalog()
{
    static const auto catalog = [] {
        QFile resource(":/quality-lab/studio_fx_catalog.json");
        return resource.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(resource.readAll()).object() : QJsonObject{};
    }();
    return catalog;
}
}

QStringList studioFxNames()
{
    QStringList names;
    for (const auto& entry : studioFxCatalog().value("effects").toArray())
        names.append(entry.toString());
    return names;
}

QJsonObject studioFxProfiles()
{
    return studioFxCatalog().value("profiles").toObject();
}

bool validStudioFx(const QJsonArray& stack)
{
    if (stack.size() > 24)
        return false;
    const auto names = studioFxNames();
    struct Parameter { const char* key; int minimum; int maximum; };
    constexpr std::array parameters{Parameter{"amount", 0, 100}, Parameter{"red", -100, 100},
        Parameter{"green", -100, 100}, Parameter{"blue", -100, 100},
        Parameter{"shadows", -100, 100}, Parameter{"highlights", -100, 100}};
    for (const auto& entry : stack) {
        const auto item = entry.toObject();
        if (!names.contains(item.value("name").toString()))
            return false;
        const auto enabled = item.value("enabled");
        const auto lut = item.value("lut");
        if ((!enabled.isUndefined() && !enabled.isBool()) || (!lut.isUndefined() && !lut.isString()))
            return false;
        for (const auto& parameter : parameters) {
            const auto value = item.value(parameter.key);
            const auto number = value.toDouble(parameter.minimum - 1);
            if (!value.isUndefined() && !(number >= parameter.minimum && number <= parameter.maximum))
                return false;
        }
    }
    return true;
}

bool activeStudioFx(const QJsonArray& stack)
{
    return std::any_of(stack.cbegin(), stack.cend(), [](const auto& entry) {
        const auto item = entry.toObject();
        return item.value("enabled").toBool(true) && item.value("amount").toDouble(50) > 0;
    });
}

QString studioCompatibilityFFmpeg()
{
    const auto own = QDir(cazyStorageConfig().primary).filePath("Dependencies/QualityLab/ffmpeg-win-x86_64-v7.1.exe");
    const auto studio = QDir(qEnvironmentVariable("LOCALAPPDATA"))
        .filePath("CazyStudio/ffmpeg-compat/ffmpeg-win-x86_64-v7.1.exe");
    for (const auto& path : {own, studio})
        if (QDir::isAbsolutePath(path) && QFileInfo(path).isFile())
            return path;
    return {};
}

QJsonObject studioMotionPresets()
{
    return studioFxCatalog().value("vectorPresets").toObject();
}

bool validStudioMotion(const QJsonObject& settings)
{
    const auto defaults = studioMotionPresets().value("Off").toObject();
    struct Parameter { const char* key; int minimum; int maximum; };
    constexpr std::array parameters{Parameter{"amount", 0, 200}, Parameter{"shutter", 0, 360},
        Parameter{"sensitivity", 0, 100}, Parameter{"max_distance", 1, 120}, Parameter{"ghost_guard", 0, 100}};
    for (const auto& parameter : parameters) {
        const auto value = settings.value(parameter.key);
        const auto number = value.toDouble(parameter.minimum - 1);
        if (!value.isUndefined() && !(number >= parameter.minimum && number <= parameter.maximum))
            return false;
    }
    for (const auto* key : {"enabled", "scene_guard", "edge_protection"}) {
        const auto value = settings.value(key);
        if (!value.isUndefined() && !value.isBool())
            return false;
    }
    const auto name = settings.value("quality").toString(defaults.value("quality").toString("High"));
    return name == "Fast" || name == "Balanced" || name == "High" || name == "Ultra";
}

bool activeStudioMotion(const QJsonObject& settings)
{
    return settings.value("enabled").toBool() && settings.value("amount").toDouble(85) > 0
        && settings.value("shutter").toDouble(270) > 0;
}

QString studioMotionPython()
{
    const auto runtime = QDir(cazyStorageConfig().primary).filePath("Dependencies/VectorMotion/Scripts/python.exe");
    return QDir::isAbsolutePath(runtime) && QFileInfo(runtime).isFile() ? runtime : QStandardPaths::findExecutable("python");
}

QString studioRifeExecutable()
{
    // A project may choose the method, never the executable.
    const auto root = cazyStorageConfig().primary;
    if (!QDir::isAbsolutePath(root)) return {};
    const QDir folder(QDir(root).filePath("Dependencies/QualityLab/RIFE"));
    const auto exe = folder.filePath("rife-ncnn-vulkan.exe");
    if (!QFileInfo(exe).isFile()) return {};
    for (const auto* model : {"rife-v4.6", "models/rife-v4.6", "../models/rife-v4.6"}) {
        const QDir dir(folder.filePath(model));
        if (QFileInfo(dir.filePath("flownet.param")).size() > 0 && QFileInfo(dir.filePath("flownet.bin")).size() > 0)
            return exe;
    }
    return {};
}

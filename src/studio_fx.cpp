#include "studio_fx.h"
#include "storage_paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>
#include <algorithm>
#include <array>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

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

QString studioMediaRoot()
{
    const auto primary = cazyStorageConfig().primary;
    if (!primary.isEmpty()) return QDir::isAbsolutePath(primary) ? primary : QString();
    const auto local = qEnvironmentVariable("LOCALAPPDATA");
    return QDir::isAbsolutePath(local) ? QDir(local).filePath("CazyAI") : QString();
}

QString studioCompatibilityFFmpeg()
{
    // Discovery only. Both workers verify the executable digest off the UI thread.
    const auto root = studioMediaRoot();
    const auto primary = cazyStorageConfig().primary;
    const auto cache = primary.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                                         : QDir(primary).filePath("Cache");
    QStringList paths;
    if (!root.isEmpty()) paths.append(QDir(root).filePath("Dependencies/QualityLab"));
    const auto local = qEnvironmentVariable("LOCALAPPDATA");
    if (QDir::isAbsolutePath(local)) paths.append(QDir(local).filePath("CazyStudio/ffmpeg-compat"));
    if (QDir::isAbsolutePath(cache)) paths.append(QDir(cache).filePath("QualityLab/CazyStudio/ffmpeg-compat"));
    for (const auto& folder : paths) {
        const auto path = QDir(folder).filePath("ffmpeg-win-x86_64-v7.1.exe");
        if (QFileInfo(path).isFile())
            return path;
    }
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

namespace {
#ifdef Q_OS_WIN
bool localFolder(const QString& folder)
{
    // Never search relative paths, UNC shares, or disconnected network drives.
    if (folder.size() < 3 || folder.mid(1, 2) != ":/" || !folder.front().isLetter()) return false;
    const auto drive = QDir::toNativeSeparators(folder.first(3)).toStdWString();
    const auto type = GetDriveTypeW(drive.c_str());
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK;
}

QString localPython(const QString& folder)
{
    if (!localFolder(folder)) return {};
    const auto program = QDir(folder).filePath("python.exe");
    QFile file(program);
    // An unconfigured Store alias is a zero-length reparse point. Do not
    // launch it, a PATHEXT shell wrapper, or a detached venv launcher.
    if (QFileInfo(program).size() < 4096 || !file.open(QFile::ReadOnly) || file.read(2) != "MZ") return {};
    auto home = folder;
    QFile venv(QDir::cleanPath(folder + "/../pyvenv.cfg"));
    if (venv.exists()) {
        if (!venv.open(QFile::ReadOnly) || venv.size() > 65536) return {};
        home.clear();
        for (const auto& line : venv.readAll().split('\n')) {
            const auto equals = line.indexOf('=');
            if (equals > 0 && line.left(equals).trimmed() == "home") {
                home = QDir::fromNativeSeparators(QString::fromUtf8(line.mid(equals + 1).trimmed()));
                break;
            }
        }
        if (!localFolder(home) || !QFileInfo(QDir(home).filePath("python.exe")).isFile()) return {};
    }
    // A local Python 3 installation is needed to import the bundled workers.
    // No extra process or package imports on the editor's UI thread.
    const QDir base(home);
    if (base.entryList({"python39.dll", "python3[0-9][0-9]*.dll"}, QDir::Files).isEmpty()
        || !QFileInfo(base.filePath("Lib/json/__init__.py")).isFile()) return {};
    return program;
}
#endif

QString pythonForStudio(bool motion)
{
#ifdef Q_OS_WIN
    QStringList folders;
    for (const auto& path : qEnvironmentVariable("PATH").split(';', Qt::SkipEmptyParts)) {
        auto item = path.trimmed();
        if (item.size() > 1 && item.front() == '"' && item.back() == '"') item = item.mid(1, item.size() - 2);
        folders.append(QDir::fromNativeSeparators(item));
    }
    const auto root = studioMediaRoot();
    if (!root.isEmpty()) {
        const QDir base(QDir(root).filePath("Dependencies"));
        const QStringList managed{base.filePath("VectorMotion/Scripts"), base.filePath("QualityLab/RealBasicVSRPython/Scripts")};
        // Vector Motion and RIFE need NumPy and OpenCV. Native Quality Lab
        // and Studio FX use only the standard library, so prefer the user's PATH.
        if (motion) folders = managed + folders;
        else folders << managed << base.filePath("CopilotAudio/Scripts");
    }
    for (const auto& folder : folders) {
        const auto runtime = localPython(folder);
        if (!runtime.isEmpty()) return runtime;
    }
    return {};
#else
    Q_UNUSED(motion)
    return QStandardPaths::findExecutable("python");
#endif
}
}

QString studioPython() { return pythonForStudio(false); }
QString studioMotionPython() { return pythonForStudio(true); }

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

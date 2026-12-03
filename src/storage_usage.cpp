#include "storage_paths.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QSet>

QList<CazyResourceUsage> cazyResourceUsage(const CazyStorageConfig& config, const QString& application)
{
    QList<CazyResourceUsage> usage;
    QSet<QString> visited;
    const auto add = [&usage, &visited](const QString& category, const QString& root, const QStringList& folders) {
        if (root.isEmpty())
            return;
        qint64 bytes = 0;
        int available = 0;
        bool skips = false;
        for (const auto& name : folders) {
            const QFileInfo folder(QDir(root).filePath(name));
            if (!folder.isDir() || folder.isSymLink() || folder.isJunction() || !folder.isReadable()) {
                skips |= folder.exists();
                continue;
            }
            const auto canonical = folder.canonicalFilePath();
            if (canonical.isEmpty() || visited.contains(canonical))
                continue;
            visited.insert(canonical);
            ++available;
            QStringList directories{canonical};
            while (!directories.isEmpty()) {
                QDirIterator current(directories.takeLast(), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot
                    | QDir::Hidden | QDir::System | QDir::NoSymLinks);
                while (current.hasNext()) {
                    const auto entry = current.nextFileInfo();
                    if (entry.isSymLink() || entry.isJunction())
                        continue;
                    if (entry.isFile())
                        bytes += qMax<qint64>(0, entry.size());
                    else if (entry.isDir() && visited.contains(entry.absoluteFilePath()))
                        continue;
                    else if (entry.isDir() && entry.isReadable())
                        directories.append(entry.absoluteFilePath());
                    else
                        skips |= entry.isDir();
                }
            }
        }
        usage.append({category, available ? bytes : -1, skips});
    };
    add("Application", application, {"."});
    add("Primary models", config.primary, {"Models"});
    add("Archived models", config.secondary, {"ModelLibrary"});
    add("Primary creative assets", config.primary, {"ActiveAssets", "Effects", "Shaders", "Transitions", "Presets"});
    add("Archived creative assets", config.secondary, {"AssetLibrary", "StockFootage", "AudioLibrary",
        "SoundEffects", "Music", "Textures", "Templates", "LUTs"});
    add("Plugins", config.primary, {"Plugins"});
    add("Cache and temporary data", config.primary, {"Cache", "Temp"});
    add("Projects", config.primary, {"Projects"});
    add("Archived projects, exports and backups", config.secondary, {"ArchivedProjects", "FinishedExports", "Backups"});
    add("Source, builds and dependencies", config.primary, {"Development", "Dependencies", "SDKs", "Build", "Logs"});
    return usage;
}

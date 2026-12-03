#include "storage_paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <winioctl.h>
#endif

namespace {
QString usableFolder(const QString& root, const QString& subfolder)
{
    if (root.isEmpty() || !QFileInfo(root).isDir())
        return {};
    const QStorageInfo drive(root);
    if (!drive.isValid() || !drive.isReady() || drive.isReadOnly())
        return {};
    const auto folder = QDir(root).filePath(subfolder);
    return QDir().mkpath(folder) && QFileInfo(folder).isWritable() ? folder : QString{};
}

QString storageDirectory(const QString& name, QStandardPaths::StandardLocation fallback)
{
    const auto local = usableFolder(cazyStorageConfig().primary, name);
    if (!local.isEmpty())
        return local;
    const auto standard = QStandardPaths::writableLocation(fallback);
    if (!standard.isEmpty())
        QDir().mkpath(standard);
    return standard;
}
}

CazyStorageConfig cazyStorageConfig()
{
    const QDir install(QCoreApplication::applicationDirPath());
    auto parent = install;
    const bool knownLayout = (install.dirName().compare("Application", Qt::CaseInsensitive) == 0
        || install.dirName().compare("App", Qt::CaseInsensitive) == 0)
        && parent.cdUp() && parent.dirName().compare("CazyAI", Qt::CaseInsensitive) == 0;
    const auto primary = knownLayout ? parent.absolutePath() : QString{};
    const QSettings settings;
    return {
        settings.value("storage/primary", primary).toString(),
        settings.value("storage/secondary").toString(),
        qMax<qint64>(0, settings.value("storage/reserveBytes", 100LL * 1024 * 1024 * 1024).toLongLong()),
        settings.value("storage/autoCache", true).toBool(),
        qMax<qint64>(0, settings.value("storage/minimumCacheBytes", 64LL * 1024 * 1024).toLongLong())
    };
}

bool saveCazyStorageConfig(const CazyStorageConfig& config, QString& error)
{
    if (config.reserveBytes < 0 || config.minimumCacheBytes < 0 || (!config.primary.isEmpty() && !QDir::isAbsolutePath(config.primary))
        || (!config.secondary.isEmpty() && !QDir::isAbsolutePath(config.secondary))) {
        error = "Use absolute storage paths and a nonnegative reserve.";
        return false;
    }
    if ((!config.primary.isEmpty() && usableFolder(config.primary, "Cache").isEmpty())
        || (!config.secondary.isEmpty() && usableFolder(config.secondary, "FinishedExports").isEmpty())) {
        error = "A selected storage directory is unavailable or read-only.";
        return false;
    }
    QSettings settings;
    const auto write = [&settings](const QString& key, const QString& value) {
        if (value.isEmpty())
            settings.remove(key);
        else
            settings.setValue(key, QDir::cleanPath(value));
    };
    write("storage/primary", config.primary);
    write("storage/secondary", config.secondary);
    settings.setValue("storage/reserveBytes", config.reserveBytes);
    settings.setValue("storage/autoCache", config.autoCache);
    settings.setValue("storage/minimumCacheBytes", config.minimumCacheBytes);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        error = "Could not persist storage settings.";
        return false;
    }
    error.clear();
    return true;
}

QString cazyCacheDirectory()
{
    return storageDirectory("Cache", QStandardPaths::CacheLocation);
}

QString cazyProjectsDirectory()
{
    return storageDirectory("Projects", QStandardPaths::MoviesLocation);
}

QString cazyTempDirectory()
{
    return usableFolder(cazyStorageConfig().primary, "Temp");
}

QString cazyStorageMedia(const QString& folder)
{
#ifdef Q_OS_WIN
    const auto root = QStorageInfo(folder).rootPath();
    if (root.size() < 2 || root[1] != ':' || !root[0].isLetter())
        return {};
    const auto volume = QStringLiteral("\\\\.\\") + root.left(2);
    const auto handle = CreateFileW(reinterpret_cast<LPCWSTR>(volume.utf16()), 0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return {};
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageDeviceSeekPenaltyProperty;
    query.QueryType = PropertyStandardQuery;
    DEVICE_SEEK_PENALTY_DESCRIPTOR drive{};
    DWORD returned = 0;
    const bool ok = DeviceIoControl(handle, IOCTL_STORAGE_QUERY_PROPERTY,
        &query, sizeof(query), &drive, sizeof(drive), &returned, nullptr) && returned >= sizeof(drive);
    CloseHandle(handle);
    if (ok)
        return drive.IncursSeekPenalty ? QString("HDD") : QString("SSD");
#endif
    return {};
}

QString cazyExportsDirectory()
{
    const auto archive = usableFolder(cazyStorageConfig().secondary, "FinishedExports");
    return archive.isEmpty() ? cazyProjectsDirectory() : archive;
}

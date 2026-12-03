#include "storage_paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <limits>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName("CazyAIStorageTest");
    app.setApplicationName("CazyAIStorageTest");
    QTemporaryDir settingsRoot;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsRoot.path());
    const auto root = QDir(QDir::cleanPath(QCoreApplication::applicationDirPath() + "/.."));
    const auto cache = cazyCacheDirectory();
    const auto projects = cazyProjectsDirectory();
    if (cache != root.filePath("Cache") || !QFileInfo(cache).isDir())
        return 1;
    if (projects != root.filePath("Projects") || !QFileInfo(projects).isDir())
        return 2;
    QTemporaryDir primary;
    QTemporaryDir archive;
    QString error;
    if (!saveCazyStorageConfig({primary.path(), archive.path(), 64LL * 1024 * 1024}, error))
        return 3;
    if (cazyTempDirectory() != QDir(primary.path()).filePath("Temp") ||
        cazyExportsDirectory() != QDir(archive.path()).filePath("FinishedExports") ||
        cazyStorageConfig().reserveBytes != 64LL * 1024 * 1024)
        return 4;
    if (saveCazyStorageConfig({primary.filePath("missing"), archive.path(), 0}, error))
        return 5;
    const auto outside = qEnvironmentVariable("CAZY_TEST_SECONDARY");
    if (!outside.isEmpty()) {
        QTemporaryDir external(QDir(outside).filePath("storage-test-XXXXXX"));
        const auto originalPath = external.filePath("fixture.txt");
        QFile file(originalPath);
        if (!file.open(QIODevice::WriteOnly) || file.write("creative content") != 16)
            return 6;
        file.close();
        const auto refused = stageCazyAsset(originalPath, {primary.path(), {}, std::numeric_limits<qint64>::max()});
        const auto first = stageCazyAsset(originalPath, {primary.path(), {}, 0});
        const auto second = stageCazyAsset(originalPath, {primary.path(), {}, 0});
        if (refused.error.isEmpty() || !first.error.isEmpty() || first.file == originalPath || first.reused
            || !second.reused || second.file != first.file || !QFile::exists(originalPath))
            return 7;
    }
    return 0;
}

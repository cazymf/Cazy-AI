#include "storage_paths.h"
#include "ollama_storage.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFile>
#include <QFuture>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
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
    const auto portable = primary.filePath("Development/PreviewApp");
    if (!QDir().mkpath(portable) || !QDir().mkpath(primary.filePath("Models")))
        return 8;
    const auto writeFixture = [](const QString& path, const QByteArray& data) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    if (!writeFixture(QDir(portable).filePath("editor"), "editor")
        || !writeFixture(primary.filePath("Development/source"), "source file")
        || !writeFixture(primary.filePath("Models/weights"), "weights"))
        return 9;
    const auto measured = cazyResourceUsage({primary.path(), archive.path()}, portable);
    const auto usageBytes = [&measured](const QString& category) -> qint64 {
        for (const auto& item : measured)
            if (item.category == category)
                return item.bytes;
        return -2;
    };
    if (usageBytes("Application") != 6 || usageBytes("Source, builds and dependencies") != 11
        || usageBytes("Primary models") != 7 || usageBytes("Archived models") != -1)
        return 10;
    const auto ollama = QDir(archive.filePath("ModelLibrary/Ollama"));
    const auto tags = ollama.filePath("manifests/registry.ollama.ai/library/fixture");
    const auto blobs = ollama.filePath("blobs");
    const auto digest = QCryptographicHash::hash("blob", QCryptographicHash::Sha256).toHex();
    const QByteArray layer = "{\"digest\":\"sha256:" + digest + "\",\"size\":4}";
    const QByteArray manifest = "{\"config\":" + layer + ",\"layers\":[" + layer + "]}";
    if (!QDir().mkpath(tags) || !QDir().mkpath(blobs)
        || !writeFixture(QDir(tags).filePath("present"), manifest)
        || !writeFixture(QDir(tags).filePath("invalid"), "{}")
        || !writeFixture(QDir(blobs).filePath("sha256-" + QString::fromLatin1(digest)), "blob"))
        return 15;
    const auto localModels = cazyDiskModels({primary.path(), archive.path()});
    if (localModels.size() != 2 || localModels[0].name != "fixture:invalid"
        || localModels[0].bytes != -1 || localModels[1].name != "fixture:present"
        || localModels[1].location != "Archive disk" || localModels[1].bytes != 4
        || localModels[1].status != "Files present")
        return 16;
    const auto copyModel = [&](const CazyStorageConfig& config) {
        QPromise<CazyModelCopy> copy;
        copy.start();
        const auto result = copyCazyDiskModel(localModels[1], config, copy);
        copy.finish();
        return result.copied;
    };
    const auto targetBlob = primary.filePath("Models/Ollama/blobs/sha256-" + QString::fromLatin1(digest));
    const auto targetManifest = primary.filePath("Models/Ollama/manifests/registry.ollama.ai/library/fixture/present");
    if (copyModel({primary.path(), archive.path(), std::numeric_limits<qint64>::max()}) || QFile::exists(targetManifest))
        return 18;
    if (!copyModel({primary.path(), archive.path(), 0}) || !QFile::exists(targetManifest)
        || !copyModel({primary.path(), archive.path(), 0}) || !QFile::exists(localModels[1].manifest))
        return 19;
    if (!writeFixture(targetBlob, "bad!") || copyModel({primary.path(), archive.path(), 0}))
        return 20;
    if (!writeFixture(QDir(blobs).filePath("sha256-" + QString::fromLatin1(digest)), "bad")
        || cazyDiskModels({primary.path(), archive.path()}).last().status != "Missing or incomplete files")
        return 17;

    // Build an older, timestamp-free copy index on one volume. Large
    // generations use the original while the first integrity check runs.
    const auto source = archive.filePath("legacy.bin");
    const QByteArray content(2 * 1024 * 1024, 'A');
    const auto folder = primary.filePath("Cache/ManagedAssets");
    const auto sha = [](const QByteArray& bytes) {
        return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    };
    const auto copy = QDir(folder).filePath(sha(content) + ".bin");
    if (!QDir().mkpath(folder) || !writeFixture(source, content) || !writeFixture(copy, content)) return 21;
    const QFileInfo original(source);
    const auto index = QDir(folder).filePath(sha(original.canonicalFilePath().toUtf8()) + ".source.json");
    QJsonObject record{{"cached", QFileInfo(copy).fileName()}, {"bytes", original.size()},
        {"modified", original.lastModified().toMSecsSinceEpoch()}};
    const CazyStorageConfig local{primary.path(), archive.path(), 0};
    if (!writeFixture(index, QJsonDocument(record).toJson())) return 22;
    QElapsedTimer wait;
    wait.start();
    while (resolveCazyAsset(source, local) != copy && wait.elapsed() < 5000) QThread::msleep(2);
    if (resolveCazyAsset(source, local) != copy || !QFile::rename(source, source + ".offline")
        || resolveCazyAsset(source, local) != copy || resolveCazyAsset(archive.filePath("other/legacy.bin"), local) == copy)
        return 23;
    const auto verifiedTime = QFileInfo(copy).lastModified();
    record.insert("cachedModified", verifiedTime.toMSecsSinceEpoch());
    if (!writeFixture(index, QJsonDocument(record).toJson()) || resolveCazyAsset(source, local) != copy)
        return 24;
    if (!writeFixture(copy, QByteArray(content.size(), 'X'))) return 25;
    QFile changed(copy);
    if (!changed.open(QIODevice::ReadWrite)
        || !changed.setFileTime(verifiedTime.addSecs(3), QFileDevice::FileModificationTime)) return 26;
    changed.close();
    if (resolveCazyAsset(source, local) != source || !QFile::rename(source + ".offline", source)
        || resolveCazyAsset(source, local) != source || !QFile::exists(copy)) return 27;

    const auto outside = qEnvironmentVariable("CAZY_TEST_SECONDARY");
    if (!outside.isEmpty()) {
        QTemporaryDir external(QDir(outside).filePath("storage-test-XXXXXX"));
        const auto originalPath = external.filePath("fixture.txt");
        QFile file(originalPath);
        if (!file.open(QIODevice::WriteOnly) || file.write("creative content") != 16)
            return 6;
        file.close();
        const CazyStorageConfig archivePolicy{primary.path(), external.path(), 0, true, 16};
        auto disabled = archivePolicy;
        disabled.autoCache = false;
        auto largeOnly = archivePolicy;
        largeOnly.minimumCacheBytes = 17;
        if (!cazyArchiveAsset(originalPath, archivePolicy) || cazyArchiveAsset(originalPath, disabled)
            || cazyArchiveAsset(originalPath, largeOnly))
            return 13;
        QPromise<CazyStagedAsset> cancelledTransfer;
        cancelledTransfer.start();
        auto cancelled = cancelledTransfer.future();
        cancelled.cancel();
        const auto cancelledCopy = stageCazyAsset(originalPath, archivePolicy, &cancelledTransfer);
        cancelledTransfer.finish();
        if (cancelledCopy.error.isEmpty() || resolveCazyAsset(originalPath, archivePolicy) != originalPath)
            return 14;
        const auto refused = stageCazyAsset(originalPath, {primary.path(), {}, std::numeric_limits<qint64>::max()});
        const auto first = stageCazyAsset(originalPath, {primary.path(), {}, 0});
        const auto second = stageCazyAsset(originalPath, {primary.path(), {}, 0});
        if (refused.error.isEmpty() || !first.error.isEmpty() || first.file == originalPath || first.reused
            || !second.reused || second.file != first.file || !QFile::exists(originalPath))
            return 7;
        const CazyStorageConfig config{primary.path(), archive.path(), 0};
        if (resolveCazyAsset(originalPath, config) != first.file || cazyArchiveAsset(originalPath, archivePolicy))
            return 11;
        if (!QFile::rename(originalPath, originalPath + ".offline")
            || resolveCazyAsset(originalPath, config) != first.file
            || !QFile::rename(originalPath + ".offline", originalPath)) return 28;
        if (!writeFixture(first.file, QByteArray(16, '!'))) return 29;
        QFile damaged(first.file);
        if (!damaged.open(QIODevice::ReadWrite)
            || !damaged.setFileTime(QDateTime::currentDateTimeUtc().addSecs(5), QFileDevice::FileModificationTime))
            return 30;
        damaged.close();
        if (resolveCazyAsset(originalPath, config) != originalPath || !cazyArchiveAsset(originalPath, archivePolicy))
            return 31;
        const auto repaired = stageCazyAsset(originalPath, archivePolicy);
        if (!repaired.error.isEmpty() || repaired.reused || resolveCazyAsset(originalPath, config) != first.file)
            return 32;
        if (!writeFixture(originalPath, "edited source") || resolveCazyAsset(originalPath, config) != originalPath)
            return 12;
    }
    return 0;
}

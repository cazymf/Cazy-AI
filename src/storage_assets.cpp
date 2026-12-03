#include "storage_paths.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>

namespace {
QString sourceCacheFolder(const CazyStorageConfig& config)
{
    return QDir(config.primary).filePath("Cache/ManagedAssets");
}

QString sourceIndexPath(const QString& folder, const QFileInfo& source)
{
    const auto id = QCryptographicHash::hash(source.canonicalFilePath().toUtf8(), QCryptographicHash::Sha256).toHex();
    return QDir(folder).filePath(QString::fromLatin1(id) + ".source.json");
}

QJsonObject sourceStamp(const QFileInfo& source)
{
    return {{"bytes", source.size()}, {"modified", source.lastModified().toMSecsSinceEpoch()}};
}

bool recordSource(const QString& folder, const QFileInfo& source, const QString& cached)
{
    auto record = sourceStamp(source);
    record.insert("cached", QFileInfo(cached).fileName());
    const auto bytes = QJsonDocument(record).toJson(QJsonDocument::Compact);
    QSaveFile index(sourceIndexPath(folder, source));
    return index.open(QIODevice::WriteOnly) && index.write(bytes) == bytes.size() && index.commit();
}
}

QString resolveCazyAsset(const QString& path, const CazyStorageConfig& config)
{
    const QFileInfo original(path);
    if (config.primary.isEmpty() || !original.isFile() || original.isSymLink())
        return path;
    const auto folder = sourceCacheFolder(config);
    QFile index(sourceIndexPath(folder, original));
    if (!index.open(QIODevice::ReadOnly) || index.size() > 1024)
        return path;
    auto record = QJsonDocument::fromJson(index.readAll()).object();
    const auto cachedName = record.take("cached").toString();
    const auto hash = QFileInfo(cachedName).completeBaseName();
    static const QRegularExpression validHash("^[0-9a-f]{64}$");
    if (record != sourceStamp(original) || QFileInfo(cachedName).fileName() != cachedName
        || !validHash.match(hash).hasMatch())
        return path;
    const QFileInfo cached(QDir(folder).filePath(cachedName));
    return cached.isFile() && !cached.isSymLink() && cached.isReadable() && cached.size() == original.size()
        ? cached.absoluteFilePath() : path;
}

CazyStagedAsset stageCazyAsset(const QString& path, const CazyStorageConfig& config)
{
    const QFileInfo original(path);
    if (!original.isFile() || original.isSymLink() || !QFileInfo(config.primary).isDir())
        return {{}, "Choose a regular source file and an available primary workspace.", false};
    const QStorageInfo primary(config.primary);
    if (!primary.isReady() || !primary.isValid() || primary.isReadOnly())
        return {{}, "The primary drive is unavailable or read-only.", false};
    if (!primary.device().isEmpty() && primary.device() == QStorageInfo(original.absolutePath()).device())
        return {original.absoluteFilePath(), {}, true};

    const auto originalStamp = sourceStamp(original);
    const auto canonical = original.canonicalFilePath();
    QFile source(canonical);
    QCryptographicHash digest(QCryptographicHash::Sha256);
    if (!source.open(QIODevice::ReadOnly) || !digest.addData(&source))
        return {{}, "Could not read the source file.", false};
    const auto expected = digest.result();
    const auto sourceIsCurrent = [&] {
        const QFileInfo now(path);
        return now.canonicalFilePath() == canonical && sourceStamp(now) == originalStamp;
    };
    if (!sourceIsCurrent())
        return {{}, "The source changed during staging.", false};
    const auto folder = sourceCacheFolder(config);
    if (!QDir().mkpath(folder))
        return {{}, "Could not create the managed asset cache.", false};
    const auto suffix = original.suffix().left(16).toLower();
    const auto destination = QDir(folder).filePath(QString::fromLatin1(expected.toHex())
        + (suffix.isEmpty() ? QString{} : "." + suffix));

    QFile existing(destination);
    if (existing.exists()) {
        QCryptographicHash check(QCryptographicHash::Sha256);
        if (existing.open(QIODevice::ReadOnly) && check.addData(&existing) && check.result() == expected
            && sourceIsCurrent() && recordSource(folder, original, destination))
            return {destination, {}, true};
        existing.close();
    }
    const auto available = QStorageInfo(folder).bytesAvailable();
    if (available < 0 || available < config.reserveBytes || original.size() > available - config.reserveBytes)
        return {{}, "Staging this asset would cross the primary free-space reserve.", false};

    QSaveFile output(destination);
    QCryptographicHash copied(QCryptographicHash::Sha256);
    if (!source.seek(0) || !output.open(QIODevice::WriteOnly))
        return {{}, "Could not prepare the staged asset.", false};
    while (!source.atEnd()) {
        const auto block = source.read(4 * 1024 * 1024);
        if (block.isEmpty() || output.write(block) != block.size())
            return {{}, "The copy was interrupted. The original is still available.", false};
        copied.addData(block);
    }
    if (copied.result() != expected || !sourceIsCurrent())
        return {{}, "The source changed during staging.", false};
    if (!output.commit())
        return {{}, "Could not publish the verified cached file.", false};
    if (!recordSource(folder, original, destination))
        return {{}, "The copy was verified, but its source index could not be saved.", false};
    return {destination, {}, false};
}

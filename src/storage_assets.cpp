#include "storage_paths.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStorageInfo>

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

    QFile source(original.absoluteFilePath());
    QCryptographicHash digest(QCryptographicHash::Sha256);
    if (!source.open(QIODevice::ReadOnly) || !digest.addData(&source))
        return {{}, "Could not read the source file.", false};
    const auto expected = digest.result();
    const auto folder = QDir(config.primary).filePath("Cache/ManagedAssets");
    if (!QDir().mkpath(folder))
        return {{}, "Could not create the managed asset cache.", false};
    const auto suffix = original.suffix().left(16).toLower();
    const auto destination = QDir(folder).filePath(QString::fromLatin1(expected.toHex())
        + (suffix.isEmpty() ? QString{} : "." + suffix));

    QFile existing(destination);
    if (existing.exists()) {
        QCryptographicHash check(QCryptographicHash::Sha256);
        if (existing.open(QIODevice::ReadOnly) && check.addData(&existing) && check.result() == expected)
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
    if (copied.result() != expected || original.size() != source.size())
        return {{}, "The source changed during staging.", false};
    if (!output.commit())
        return {{}, "Could not publish the verified cached file.", false};
    return {destination, {}, false};
}

#include "storage_paths.h"

#include <QCache>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFuture>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMutex>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QThreadPool>
#include <memory>

namespace {
QString sourceCacheFolder(const CazyStorageConfig& config)
{
    return QDir(config.primary).filePath("Cache/ManagedAssets");
}

QString sourceIndexPath(const QString& folder, const QFileInfo& source)
{
    // canonicalFilePath is empty when an archive drive is detached. Only
    // try the original absolute path, never a match by basename.
    auto path = source.canonicalFilePath();
    if (path.isEmpty()) path = QDir::cleanPath(source.absoluteFilePath());
    const auto id = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QDir(folder).filePath(QString::fromLatin1(id) + ".source.json");
}

QJsonObject sourceStamp(const QFileInfo& source)
{
    return {{"bytes", source.size()}, {"modified", source.lastModified().toMSecsSinceEpoch()}};
}

bool recordSource(const QString& folder, const QFileInfo& source, const QString& cached)
{
    auto record = sourceStamp(source);
    const QFileInfo copy(cached);
    if (!copy.isFile() || copy.isSymLink() || copy.size() != source.size()) return false;
    record.insert("cached", copy.fileName());
    record.insert("cachedModified", copy.lastModified().toMSecsSinceEpoch());
    const auto bytes = QJsonDocument(record).toJson(QJsonDocument::Compact);
    QSaveFile index(sourceIndexPath(folder, source));
    return index.open(QIODevice::WriteOnly) && index.write(bytes) == bytes.size() && index.commit();
}

// Old indexes lack a timestamp for the verified copy. Check their recorded
// digest once per file generation. Large online assets can use the original
// while the local copy is checked, without blocking playback or launching
// duplicate reads for every preview request.
bool verifyCachedCopy(const QFileInfo& copy, const QString& digest, bool online, bool& pending)
{
    struct Checks {
        QMutex lock;
        QCache<QString, QFuture<bool>> entries{256};
        QThreadPool worker;
        Checks() { worker.setMaxThreadCount(1); }
    };
    static Checks checks;
    const auto generation = copy.absoluteFilePath() + '\n' + QString::number(copy.size())
        + '\n' + QString::number(copy.lastModified().toMSecsSinceEpoch());
    QFuture<bool> result;
    std::shared_ptr<QPromise<bool>> task;
    {
        QMutexLocker guard(&checks.lock);
        if (const auto* known = checks.entries.object(generation)) {
            result = *known;
        } else {
            task = std::make_shared<QPromise<bool>>();
            task->start();
            result = task->future();
            checks.entries.insert(generation, new QFuture<bool>(result));
        }
    }
    if (task) {
        auto verify = [task, copy, digest] {
            QFile file(copy.absoluteFilePath());
            QCryptographicHash hash(QCryptographicHash::Sha256);
            bool ok = file.open(QIODevice::ReadOnly);
            while (ok && !file.atEnd()) {
                if (QCoreApplication::closingDown()) { ok = false; break; }
                const auto data = file.read(4 * 1024 * 1024);
                ok = !data.isEmpty();
                hash.addData(data);
            }
            const QFileInfo current(copy.absoluteFilePath());
            task->addResult(ok && file.error() == QFileDevice::NoError && !current.isSymLink()
                && sourceStamp(current) == sourceStamp(copy) && hash.result().toHex() == digest.toLatin1());
            task->finish();
        };
        if (online && copy.size() > 1024 * 1024) checks.worker.start(std::move(verify));
        else verify();
    }
    pending = online && !result.isFinished();
    return !pending && result.result();
}

QString resolveAsset(const QString& path, const CazyStorageConfig& config, bool& pending)
{
    const QFileInfo original(path);
    if (path.isEmpty() || config.primary.isEmpty() || original.isSymLink())
        return path;
    const bool online = original.isFile();
    if (!online && (!original.isAbsolute() || original.exists()))
        return path;
    const auto folder = sourceCacheFolder(config);
    QFile index(sourceIndexPath(folder, original));
    if (!index.open(QIODevice::ReadOnly) || index.size() > 1024)
        return path;
    auto record = QJsonDocument::fromJson(index.readAll()).object();
    const auto cachedName = record.take("cached").toString();
    const auto checked = record.take("cachedModified");
    const auto hash = QFileInfo(cachedName).completeBaseName();
    static const QRegularExpression validHash("^[0-9a-f]{64}$");
    if ((online && record != sourceStamp(original)) || record.size() != 2
        || record.value("modified").toInteger(-1) < 0 || QFileInfo(cachedName).fileName() != cachedName
        || !validHash.match(hash).hasMatch())
        return path;
    const QFileInfo cached(QDir(folder).filePath(cachedName));
    if (!cached.isFile() || cached.isSymLink() || !cached.isReadable()
        || cached.size() != record.value("bytes").toInteger(-1))
        return path;
    if (checked.toInteger(-1) == cached.lastModified().toMSecsSinceEpoch())
        return cached.absoluteFilePath();
    if ((!online || checked.isUndefined()) && verifyCachedCopy(cached, hash, online, pending))
        return cached.absoluteFilePath();
    return path;
}
}

QString resolveCazyAsset(const QString& path, const CazyStorageConfig& config)
{
    bool pending = false;
    return resolveAsset(path, config, pending);
}

bool cazyArchiveAsset(const QString& path, const CazyStorageConfig& config)
{
    if (!config.autoCache || config.primary.isEmpty() || config.secondary.isEmpty())
        return false;
    const QFileInfo source(path);
    const auto root = QFileInfo(config.secondary).canonicalFilePath();
    const auto child = source.canonicalFilePath();
#ifdef Q_OS_WIN
    constexpr auto pathCase = Qt::CaseInsensitive;
#else
    constexpr auto pathCase = Qt::CaseSensitive;
#endif
    const auto prefix = root.endsWith('/') ? root : root + '/';
    if (root.isEmpty() || !child.startsWith(prefix, pathCase) || !source.isFile()
        || source.isSymLink() || source.size() < config.minimumCacheBytes)
        return false;
    const QStorageInfo primary(config.primary);
    const QStorageInfo archive(root);
    bool pending = false;
    return primary.isValid() && archive.isValid() && primary.isReady() && archive.isReady()
        && !primary.isReadOnly() && primary.rootPath().compare(archive.rootPath(), pathCase) != 0
        && resolveAsset(path, config, pending) == path && !pending;
}

CazyStagedAsset stageCazyAsset(const QString& path, const CazyStorageConfig& config,
    QPromise<CazyStagedAsset>* transfer)
{
    const QFileInfo original(path);
    if (!original.isFile() || original.isSymLink() || !QFileInfo(config.primary).isDir())
        return {{}, "Choose a regular source file and an available primary workspace.", false};
    const QStorageInfo primary(config.primary);
    if (!primary.isReady() || !primary.isValid() || primary.isReadOnly())
        return {{}, "The primary drive is unavailable or read-only.", false};
    if (!primary.device().isEmpty() && primary.device() == QStorageInfo(original.absolutePath()).device())
        return {original.absoluteFilePath(), {}, true};

    const auto folder = sourceCacheFolder(config);
    if (!QDir().mkpath(folder))
        return {{}, "Could not create the managed asset cache.", false};
    QLockFile lock(QDir(folder).filePath(".staging.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock())
        return {{}, "Another Cazy AI instance is staging media.", false};

    const auto originalStamp = sourceStamp(original);
    const auto canonical = original.canonicalFilePath();
    QFile source(canonical);
    QCryptographicHash digest(QCryptographicHash::Sha256);
    if (!source.open(QIODevice::ReadOnly))
        return {{}, "Could not read the source file.", false};
    const auto cancelled = [transfer] { return transfer && transfer->isCanceled(); };
    const auto progress = [transfer, &original](int start, qint64 read) {
        if (transfer && original.size() > 0)
            transfer->setProgressValue(start + qMin(49, int(50.0 * read / original.size())));
    };
    if (transfer)
        transfer->setProgressRange(0, 100);
    while (!source.atEnd()) {
        if (cancelled())
            return {{}, "Transfer cancelled.", false};
        const auto block = source.read(4 * 1024 * 1024);
        if (block.isEmpty())
            return {{}, "Could not read the source file.", false};
        digest.addData(block);
        progress(0, source.pos());
    }
    const auto expected = digest.result();
    const auto sourceIsCurrent = [&] {
        const QFileInfo now(path);
        return now.canonicalFilePath() == canonical && sourceStamp(now) == originalStamp;
    };
    if (!sourceIsCurrent())
        return {{}, "The source changed during staging.", false};

    const auto suffix = original.suffix().left(16).toLower();
    const auto destination = QDir(folder).filePath(QString::fromLatin1(expected.toHex())
        + (suffix.isEmpty() ? QString{} : "." + suffix));

    if (cancelled())
        return {{}, "Transfer cancelled.", false};
    QFile existing(destination);
    if (existing.exists()) {
        QCryptographicHash check(QCryptographicHash::Sha256);
        if (existing.open(QIODevice::ReadOnly)) {
            while (!existing.atEnd()) {
                if (cancelled())
                    return {{}, "Transfer cancelled.", false};
                const auto block = existing.read(4 * 1024 * 1024);
                if (block.isEmpty())
                    break;
                check.addData(block);
                progress(50, existing.pos());
            }
            if (existing.error() == QFileDevice::NoError && check.result() == expected && !cancelled()
                && sourceIsCurrent() && recordSource(folder, original, destination))
                return {destination, {}, true};
        }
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
        if (cancelled())
            return {{}, "Transfer cancelled.", false};
        const auto block = source.read(4 * 1024 * 1024);
        if (block.isEmpty() || output.write(block) != block.size())
            return {{}, "The copy was interrupted. The original is still available.", false};
        copied.addData(block);
        progress(50, source.pos());
    }
    if (copied.result() != expected || !sourceIsCurrent())
        return {{}, "The source changed during staging.", false};
    if (cancelled())
        return {{}, "Transfer cancelled.", false};
    if (!output.commit())
        return {{}, "Could not publish the verified cached file.", false};
    if (!recordSource(folder, original, destination))
        return {{}, "The copy was verified, but its source index could not be saved.", false};
    return {destination, {}, false};
}

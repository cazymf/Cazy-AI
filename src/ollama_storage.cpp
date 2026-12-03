#include "ollama_storage.h"
#include "storage_paths.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QHash>
#include <QLockFile>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <limits>

namespace {
QFileInfoList entries(const QString& root, QDir::Filters type)
{
    const QFileInfo directory(root);
    if (!directory.isDir() || directory.isSymLink() || directory.isJunction())
        return {};
    return QDir(root).entryInfoList(type | QDir::NoDotAndDotDot | QDir::NoSymLinks);
}

struct ManifestBlobs {
    QByteArray bytes;
    QHash<QString, qint64> files;
    qint64 size = 0;
    bool valid = false;
};

ManifestBlobs readManifest(const QString& path)
{
    ManifestBlobs result;
    QFile metadata(path);
    if (metadata.size() > 1024 * 1024 || !metadata.open(QIODevice::ReadOnly))
        return result;
    result.bytes = metadata.readAll();
    const auto manifest = QJsonDocument::fromJson(result.bytes).object();
    const auto config = manifest.value("config");
    const auto layers = manifest.value("layers");
    if (!config.isObject() || !layers.isArray())
        return result;

    static const QRegularExpression validDigest("^sha256:[0-9a-fA-F]{64}$");
    auto files = layers.toArray();
    files.append(config);
    for (const auto& entry : files) {
        const auto layer = entry.toObject();
        const auto digest = layer.value("digest").toString().toLower();
        const auto size = layer.value("size").toInteger(-1);
        if (!validDigest.match(digest).hasMatch() || size < 0)
            return result;
        const auto filename = "sha256-" + digest.mid(7);
        const auto prior = result.files.constFind(filename);
        if (prior != result.files.cend()) {
            if (prior.value() != size)
                return result;
            continue;
        }
        if (size > std::numeric_limits<qint64>::max() - result.size)
            return result;
        result.files.insert(filename, size);
        result.size += size;
    }
    result.valid = true;
    return result;
}

bool hasBlob(const QFileInfo& file, qint64 size)
{
    return file.isFile() && !file.isSymLink() && file.isReadable() && file.size() == size;
}

CazyDiskModel describe(const QString& name, const QDir& store, const QString& path, bool archived)
{
    CazyDiskModel result{name, archived ? "Archive disk" : "Primary disk", store.absolutePath(), path,
        -1, "Unknown manifest", archived};
    const auto manifest = readManifest(path);
    if (manifest.valid) {
        const QDir blobs(store.filePath("blobs"));
        bool available = true;
        for (auto blob = manifest.files.cbegin(); blob != manifest.files.cend(); ++blob)
            available &= hasBlob(QFileInfo(blobs.filePath(blob.key())), blob.value());
        result.bytes = manifest.size;
        result.status = available ? "Files present" : "Missing or incomplete files";
    }
    return result;
}

void addStore(const QString& root, bool archived, QList<CazyDiskModel>& results)
{
    if (!QDir::isAbsolutePath(root))
        return;
    const auto manifests = QDir(root).filePath("manifests");
    const QDir store(root);
    for (const auto& host : entries(manifests, QDir::Dirs)) {
        for (const auto& group : entries(host.absoluteFilePath(), QDir::Dirs)) {
            for (const auto& model : entries(group.absoluteFilePath(), QDir::Dirs)) {
                for (const auto& tag : entries(model.absoluteFilePath(), QDir::Files)) {
                    const auto namespaceAndModel = group.fileName() + '/' + model.fileName();
                    const bool publicRegistry = host.fileName() == "registry.ollama.ai";
                    const auto name = (publicRegistry && group.fileName() == "library" ? model.fileName()
                        : (publicRegistry ? QString{} : host.fileName() + '/') + namespaceAndModel)
                        + ':' + tag.fileName();
                    results.append(describe(name, store, tag.absoluteFilePath(), archived));
                }
            }
        }
    }
}
}

QList<CazyDiskModel> cazyDiskModels(const CazyStorageConfig& config)
{
    QList<CazyDiskModel> results;
    if (!config.primary.isEmpty())
        addStore(QDir(config.primary).filePath("Models/Ollama"), false, results);
    if (!config.secondary.isEmpty())
        addStore(QDir(config.secondary).filePath("ModelLibrary/Ollama"), true, results);
    return results;
}

namespace {
bool publish(QTemporaryFile& pending, const QString& destination)
{
    if (!pending.flush())
        return false;
    pending.close();
    if (!pending.rename(destination))
        return false;
    pending.setAutoRemove(false);
    return true;
}

bool realDirectory(const QString& path)
{
    const QFileInfo dir(path);
    return dir.isDir() && !dir.isSymLink() && !dir.isJunction();
}

bool validParents(QDir root, const QStringList& relative)
{
    if (!realDirectory(root.absolutePath()))
        return false;
    for (const auto& part : relative) {
        const auto child = root.filePath(part);
        if (!QFileInfo::exists(child) && !root.mkdir(part) && !QFileInfo::exists(child))
            return false;
        if (!realDirectory(child) || !root.cd(part))
            return false;
    }
    return true;
}
}

CazyModelCopy copyCazyDiskModel(const CazyDiskModel& model, const CazyStorageConfig& config,
    QPromise<CazyModelCopy>& transfer)
{
    if (transfer.isCanceled())
        return {false, "Model copy cancelled."};
    const auto workspace = model.archived ? config.primary : config.secondary;
    const auto sourceWorkspace = model.archived ? config.secondary : config.primary;
    if (!QDir::isAbsolutePath(workspace) || !QDir::isAbsolutePath(sourceWorkspace))
        return {false, "Configure both model storage drives."};

    const auto destParts = model.archived ? QStringList{"Models", "Ollama"} : QStringList{"ModelLibrary", "Ollama"};
    const auto srcParts = model.archived ? QStringList{"ModelLibrary", "Ollama"} : QStringList{"Models", "Ollama"};
    const QDir source(QDir(sourceWorkspace).filePath(srcParts.join('/')));
    const QDir destination(QDir(workspace).filePath(destParts.join('/')));
    const auto relativeManifest = QDir(source.filePath("manifests")).relativeFilePath(model.manifest);
    const auto parts = relativeManifest.split('/');
    if (source.absolutePath() != model.store || QDir::isAbsolutePath(relativeManifest) || parts.size() != 4 || parts.contains("..") || parts.contains(".")
        || !QFileInfo(model.manifest).isFile() || QFileInfo(model.manifest).isSymLink()
        || parts.contains("") || !realDirectory(source.filePath("blobs")))
        return {false, "The selected model no longer matches the configured store."};

    const auto manifest = readManifest(model.manifest);
    if (!manifest.valid)
        return {false, "This model manifest is incomplete or unsupported."};
    for (auto item = manifest.files.cbegin(); item != manifest.files.cend(); ++item)
        if (!hasBlob(QFileInfo(source.filePath("blobs/" + item.key())), item.value()))
            return {false, "The source store is missing part of this model."};

    if (!validParents(QDir(workspace), destParts) || !validParents(destination, {"blobs"}))
        return {false, "Could not open the destination model store."};
    QLockFile lock(destination.filePath(".cazy-model-copy.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock())
        return {false, "Could not lock the destination model store."};

    const auto settingsPath = QStringList{"manifests"} + parts.mid(0, 3);
    if (!validParents(destination, settingsPath))
        return {false, "Could not create the destination manifest directory."};
    const auto target = destination.filePath("manifests/" + parts.join('/'));
    const auto sameManifest = [&] {
        QFile file(target);
        return !QFileInfo(target).isSymLink() && file.size() == manifest.bytes.size()
            && file.open(QIODevice::ReadOnly) && file.readAll() == manifest.bytes;
    };
    if (QFileInfo::exists(target) && !sameManifest())
        return {false, "The destination already has a different model with this tag."};

    qint64 needed = 0;
    for (auto item = manifest.files.cbegin(); item != manifest.files.cend(); ++item) {
        const QFileInfo existing(destination.filePath("blobs/" + item.key()));
        if (!existing.exists())
            needed += item.value();
        else if (!hasBlob(existing, item.value()))
            return {false, "The destination already has an invalid file for this model."};
    }
    const auto available = QStorageInfo(destination.absolutePath()).bytesAvailable();
    const auto reserve = model.archived ? config.reserveBytes : 0;
    if (available < reserve || needed > available - reserve)
        return {false, "The copy would cross the destination free-space reserve."};

    transfer.setProgressRange(0, 100);
    qint64 processed = 0;
    for (auto item = manifest.files.cbegin(); item != manifest.files.cend(); ++item) {
        const auto blob = destination.filePath("blobs/" + item.key());
        const bool reuse = hasBlob(QFileInfo(blob), item.value());
        QFile input(reuse ? blob : source.filePath("blobs/" + item.key()));
        QTemporaryFile output(destination.filePath("blobs/.cazy-XXXXXX"));
        if (!input.open(QIODevice::ReadOnly) || (!reuse && !output.open()))
            return {false, "Could not open a model file for transfer."};

        QCryptographicHash digest(QCryptographicHash::Sha256);
        while (!input.atEnd()) {
            if (transfer.isCanceled())
                return {false, "Model copy cancelled."};
            const auto block = input.read(4 * 1024 * 1024);
            if (block.isEmpty() || (!reuse && output.write(block) != block.size()))
                return {false, "A model file could not be read or written."};
            digest.addData(block);
            processed += block.size();
            if (manifest.size > 0)
                transfer.setProgressValue(qMin(99, int(100.0 * processed / manifest.size)));
        }
        if (item.key().mid(7) != QString::fromLatin1(digest.result().toHex()))
            return {false, "A model file failed its SHA-256 check."};
        if (!reuse && !publish(output, blob))
            return {false, "A verified model file could not be published."};
    }

    if (transfer.isCanceled())
        return {false, "Model copy cancelled."};
    if (!sameManifest()) {
        QTemporaryFile pending(destination.filePath(".cazy-manifest-XXXXXX"));
        if (!pending.open() || pending.write(manifest.bytes) != manifest.bytes.size() || !publish(pending, target))
            return {false, "Could not publish the verified model manifest."};
    }
    transfer.setProgressValue(100);
    return {true, model.archived ? "Verified model copied to primary storage."
        : "Verified model copied to the archive."};
}

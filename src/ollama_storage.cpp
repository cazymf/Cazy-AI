#include "ollama_storage.h"
#include "storage_paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QHash>
#include <limits>

namespace {
QFileInfoList entries(const QString& root, QDir::Filters type)
{
    const QFileInfo directory(root);
    if (!directory.isDir() || directory.isSymLink() || directory.isJunction())
        return {};
    return QDir(root).entryInfoList(type | QDir::NoDotAndDotDot | QDir::NoSymLinks);
}

CazyDiskModel readManifest(const QString& name, const QString& location, const QString& path, const QDir& blobs)
{
    CazyDiskModel result{name, location, path, -1, "Unknown manifest"};
    QFile metadata(path);
    if (metadata.size() > 1024 * 1024 || !metadata.open(QIODevice::ReadOnly))
        return result;
    const auto manifest = QJsonDocument::fromJson(metadata.readAll()).object();
    const auto config = manifest.value("config");
    const auto layers = manifest.value("layers");
    if (!config.isObject() || !layers.isArray())
        return result;

    static const QRegularExpression validDigest("^sha256:[0-9a-fA-F]{64}$");
    QHash<QString, qint64> digests;
    qint64 bytes = 0;
    bool available = blobs.exists();
    auto files = layers.toArray();
    files.append(config);
    for (const auto& entry : files) {
        const auto layer = entry.toObject();
        const auto digest = layer.value("digest").toString().toLower();
        const auto size = layer.value("size").toInteger(-1);
        if (!validDigest.match(digest).hasMatch() || size < 0
            || size > std::numeric_limits<qint64>::max() - bytes)
            return result;
        const auto prior = digests.constFind(digest);
        if (prior != digests.cend()) {
            if (prior.value() != size)
                return result;
            continue;
        }
        digests.insert(digest, size);
        bytes += size;
        const QFileInfo blob(blobs.filePath("sha256-" + digest.mid(7)));
        available &= blob.isFile() && !blob.isSymLink() && blob.isReadable() && blob.size() == size;
    }
    result.bytes = bytes;
    result.status = available ? "Files present" : "Missing or incomplete files";
    return result;
}

void addStore(const QString& root, const QString& location, QList<CazyDiskModel>& results)
{
    if (!QDir::isAbsolutePath(root))
        return;
    const auto manifests = QDir(root).filePath("manifests");
    const QDir blobs(QDir(root).filePath("blobs"));
    for (const auto& host : entries(manifests, QDir::Dirs)) {
        for (const auto& group : entries(host.absoluteFilePath(), QDir::Dirs)) {
            for (const auto& model : entries(group.absoluteFilePath(), QDir::Dirs)) {
                for (const auto& tag : entries(model.absoluteFilePath(), QDir::Files)) {
                    const auto namespaceAndModel = group.fileName() + '/' + model.fileName();
                    const bool publicRegistry = host.fileName() == "registry.ollama.ai";
                    const auto name = (publicRegistry && group.fileName() == "library" ? model.fileName()
                        : (publicRegistry ? QString{} : host.fileName() + '/') + namespaceAndModel)
                        + ':' + tag.fileName();
                    results.append(readManifest(name, location, tag.absoluteFilePath(), blobs));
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
        addStore(QDir(config.primary).filePath("Models/Ollama"), "Primary disk", results);
    if (!config.secondary.isEmpty())
        addStore(QDir(config.secondary).filePath("ModelLibrary/Ollama"), "Archive disk", results);
    return results;
}

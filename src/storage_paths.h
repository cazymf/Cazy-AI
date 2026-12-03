#pragma once

#include <QList>
#include <QString>
#include <QPromise>

struct CazyStorageConfig {
    QString primary;
    QString secondary;
    qint64 reserveBytes = 100LL * 1024 * 1024 * 1024;
    bool autoCache = true;
    qint64 minimumCacheBytes = 64LL * 1024 * 1024;
};

CazyStorageConfig cazyStorageConfig();
bool saveCazyStorageConfig(const CazyStorageConfig& config, QString& error);
QString cazyCacheDirectory();
QString cazyProjectsDirectory();
QString cazyTempDirectory();
QString cazyExportsDirectory();
QString cazyStorageMedia(const QString& folder);

struct CazyStagedAsset {
    QString file;
    QString error;
    bool reused;
};

CazyStagedAsset stageCazyAsset(const QString& path, const CazyStorageConfig& config,
    QPromise<CazyStagedAsset>* transfer = nullptr);
bool cazyArchiveAsset(const QString& path, const CazyStorageConfig& config);

struct CazyResourceUsage {
    QString category;
    qint64 bytes;
    bool partial;
};

QList<CazyResourceUsage> cazyResourceUsage(const CazyStorageConfig& config, const QString& application);
QString resolveCazyAsset(const QString& path, const CazyStorageConfig& config);

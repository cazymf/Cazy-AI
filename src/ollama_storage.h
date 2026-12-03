#pragma once

#include <QList>
#include <QString>

struct CazyStorageConfig;

struct CazyDiskModel {
    QString name;
    QString location;
    QString manifest;
    qint64 bytes;
    QString status;
};

QList<CazyDiskModel> cazyDiskModels(const CazyStorageConfig& config);

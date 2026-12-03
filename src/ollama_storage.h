#pragma once

#include <QList>
#include <QPromise>
#include <QString>

struct CazyStorageConfig;

struct CazyDiskModel {
    QString name;
    QString location;
    QString store;
    QString manifest;
    qint64 bytes;
    QString status;
    bool archived = false;
};

QList<CazyDiskModel> cazyDiskModels(const CazyStorageConfig& config);

struct CazyModelCopy {
    bool copied;
    QString message;
};

CazyModelCopy copyCazyDiskModel(const CazyDiskModel& model, const CazyStorageConfig& config,
    QPromise<CazyModelCopy>& transfer);

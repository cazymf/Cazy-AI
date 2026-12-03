#pragma once

#include "edit_clip.h"
#include <QJsonArray>
#include <QMap>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QQueue>

class VisionScan final : public QObject {
    Q_OBJECT
public:
    explicit VisionScan(QObject* parent = nullptr);
    void start(const EditClip& clip, const QString& prompt, const QStringList& references);

signals:
    void activity(const QString& message);
    void evaluated(const QJsonArray& intervals, int samples, qint64 strideMs, const QString& visualSummary);
    void failed(const QString& reason);

private:
    void discover(const QList<int>& ports);
    void next();
    void classify(const QByteArray& jpeg);
    bool accept(const QJsonObject& result);
    void finish();
    QString cachedSample() const;

    struct Sample { QString state; QString description; };
    EditClip source;
    QString instruction;
    QString media;
    QString model;
    QString digest;
    QString cache;
    QJsonArray referenceImages;
    QQueue<qint64> queue;
    QMap<qint64, Sample> observations;
    qint64 current = 0;
    qint64 stride = 1000;
    int port = 0;
    int refined = 0;
    QProcess extractor;
    QNetworkAccessManager network;
};

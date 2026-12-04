#pragma once

#include "edit_clip.h"
#include <QJsonArray>
#include <QMap>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QQueue>

enum class VisualIntent { None, Inspect, KeepMatches, InspectAction, RampAction };
VisualIntent visualIntent(const QString& instruction);
QJsonArray confirmedVisualKeepRanges(const EditClip& clip, const QJsonArray& observations);

class VisionScan final : public QObject {
    Q_OBJECT
public:
    explicit VisionScan(QObject* parent = nullptr);
    ~VisionScan() override;
    void start(const EditClip& clip, const QString& prompt, const QStringList& references,
        const QString& preferredModel = {}, int preferredPort = 0, bool describesScene = false);

signals:
    void activity(const QString& message);
    void evaluated(const QJsonArray& intervals, int samples, qint64 strideMs, const QString& visualSummary,
        const QJsonArray& events);
    void failed(const QString& reason);

private:
    void discover(const QList<int>& ports);
    void next();
    void extractNextFrame();
    void classify();
    bool accept(const QJsonObject& result);
    void finish();
    QString cachedSample() const;

    struct Sample { QString state; QString description; qint64 eventMs = -1; };
    EditClip source;
    QString instruction;
    QString media;
    QString model;
    QString digest;
    QString cache;
    QString requestedModel;
    bool sceneDescription = false;
    bool temporal = false;
    bool characterComparison = false;
    QJsonArray referenceImages;
    QJsonArray frames;
    QList<qint64> times;
    QQueue<qint64> queue;
    QMap<qint64, Sample> observations;
    qint64 current = 0;
    qint64 stride = 1000;
    int port = 0;
    int refined = 0;
    QProcess extractor;
    QNetworkAccessManager network;
};

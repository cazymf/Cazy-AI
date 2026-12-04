#pragma once

#include "edit_clip.h"
#include <QJsonArray>
#include <QMap>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QQueue>
#include <QTemporaryDir>
#include <memory>

enum class VisualIntent { None, Inspect, KeepMatches, InspectAction, RampAction, InspectParty, KeepParty };
VisualIntent visualIntent(const QString& instruction);
QJsonArray confirmedVisualKeepRanges(const EditClip& clip, const QJsonArray& observations);

class VisionScan final : public QObject {
    Q_OBJECT
public:
    explicit VisionScan(QObject* parent = nullptr);
    ~VisionScan() override;
    void start(const EditClip& clip, const QString& prompt, const QStringList& references,
        const QString& preferredModel = {}, int preferredPort = 0, bool describesScene = false, int quality = 1,
        const QJsonArray& confirmedPartyContext = {});

signals:
    void activity(const QString& message);
    void evaluated(const QJsonArray& intervals, int samples, qint64 strideMs, const QString& visualSummary,
        const QJsonArray& events);
    void failed(const QString& reason);

private:
    void discover(const QList<int>& ports);
    void startEvidenceScan();
    void finishEvidenceScan();
    void populateQueue();
    void next();
    void extractNextFrame();
    void classify(int attempt = 0);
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
    QString partyTarget;
    QString evidenceSummary;
    bool sceneDescription = false;
    bool temporal = false;
    bool characterComparison = false;
    bool partyOnly = false;
    bool partyRequested = false;
    int profile = 1;
    int preferredPort = 0;
    int invalidLabels = 0;
    int recoveredLabels = 0;
    int sourceFrameRate = 120;
    QMap<qint64, QJsonObject> motion;
    QJsonArray parties;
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
    QProcess evidenceWorker;
    std::unique_ptr<QTemporaryDir> evidenceDirectory;
    QNetworkAccessManager network;
};

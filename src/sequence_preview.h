#pragma once

#include "video_export.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSize>
#include <QTemporaryDir>
#include <QTimer>
#include <optional>

struct PreviewSettings {
    int longEdge = 854;
    int maxFps = 30;
    bool adaptive = false;
    bool maximum = false;
    bool singleFrame = false;
    bool continuous = false;
    bool operator==(const PreviewSettings&) const = default;
};

// Reusing a path does not mean the source, proxy or rendered output
// still belongs to the same generation. No media bytes are read on hits.
struct PreviewFileStamp {
    QString path;
    qint64 bytes = -1;
    QDateTime modified;
    QDateTime created;
    static PreviewFileStamp read(const QFileInfo& file);
    bool unchanged() const;
    bool intact() const { return bytes > 0 && unchanged(); }
    bool operator==(const PreviewFileStamp&) const = default;
};

class PreviewSources {
public:
    using ProxyOrigins = QHash<QString, PreviewFileStamp>;
    static PreviewSources capture(const QList<EditClip>& clips, const QJsonArray& studioFx,
                                  qint64 start, qint64 end, int fps, const ProxyOrigins& proxyOrigins = {});
    bool unchanged() const;
private:
    QList<PreviewFileStamp> files;
};

ProjectCanvas matchCanvasToSource(ProjectCanvas canvas, const QSize& dimensions, double fps);
int automaticPreviewLongEdge(const ProjectCanvas& canvas, const QSize& monitorPixels);
qint64 pausedVideoSample(qint64 position, int fps, qint64 clipStart = 0);

class SequencePreview final : public QObject {
    Q_OBJECT

public:
    explicit SequencePreview(const QString& cacheDirectory, QObject* parent = nullptr);
    void request(const QList<EditClip>& clips, qint64 duration, double volume,
        qint64 position, bool play, quint64 revision, const QHash<int, double>& trackVolumes = {}, const ProjectCanvas& canvas = {},
        const QHash<int, TrackAudioEffect>& trackAudioEffects = {}, const PreviewSettings& previewSettings = {},
        const QJsonArray& studioFx = {}, const QJsonObject& studioMotion = {},
        const PreviewSources::ProxyOrigins& proxyOrigins = {});
    void cancel();
    bool warmOnPause = false;
    void stopWarming();
    quint64 reuseCount = 0;
    quint64 warmedCount = 0;

signals:
    void rendering();
    void renderProgress(int percent);
    void ready(const QString& path, qint64 start, qint64 duration, qint64 position, bool play);
    void unavailable(const QString& reason);

private:
    struct Request {
        QList<EditClip> clips;
        QHash<int, double> trackVolumes;
        ProjectCanvas canvas;
        QHash<int, TrackAudioEffect> trackAudioEffects;
        PreviewSettings previewSettings;
        QJsonArray studioFx;
        QJsonObject studioMotion;
        double volume;
        qint64 position;
        qint64 duration;
        bool play;
        quint64 revision;
        PreviewSources::ProxyOrigins proxyOrigins;
        bool sameInputs(const Request& other) const;
    };
    struct Range {
        qint64 start;
        qint64 duration;
        bool playable;
        quint64 revision;

        qint64 end() const { return start + duration; }
        bool contains(const Request& request) const;
    };
    struct Cache {
        QString path;
        Range range;
        qint64 renderMs;
        PreviewFileStamp output;
        PreviewSources sources;

        bool intact() const;
    };
    struct Job {
        Range range;
        PreviewSources sources;
        QElapsedTimer elapsed;
        bool prefetch;
        bool cancelled = false;
        bool announced = false;
        bool adaptive = false;
    };

    void drive();
    void start(const Request& request, const Range& range, bool prefetch);
    void renderFinished(bool success, const QString& result);
    void cancelJob();
    void startPrefetch();
    void schedulePrefetch();
    bool wantsPrefetch() const;
    qint64 followUpLength() const;
    void present(Cache cache);
    void discardPrefetched();
    void cleanRetired();
    void remember(Cache cache);
    qsizetype recentIndex(const Request& request) const;

    QTemporaryDir cacheDirectory;
    VideoExport renderer;
    QTimer prefetchDelay;
    QTimer idleDelay;
    std::optional<Request> idle;
    std::optional<Request> latestInputs;
    std::optional<quint64> latestRevision;
    std::optional<Request> waiting;
    std::optional<Request> playback;
    std::optional<Job> job;
    std::optional<Cache> current;
    std::optional<Cache> prefetched;
    std::optional<qint64> failedPrefetchAt;
    QList<Cache> recent;
    QStringList retiredFiles;
    quint64 renderId = 0;
    int adaptiveLongEdge = 1280;
};

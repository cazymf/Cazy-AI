#pragma once

#include "video_export.h"
#include "preview_stamp.h"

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
    bool smooth = false;
    // UI-only choice. Resolve before passing dimensions to a renderer.
    static constexpr int smoothChoice = -4;
    static constexpr qint64 shortEditMs = 12'000;
    bool singleMovie(qint64 duration) const
    {
        return continuous || ((smooth || longEdge == smoothChoice) && duration <= shortEditMs);
    }
    int displayEdge() const { return longEdge == smoothChoice ? 1280 : longEdge; }
    PreviewSettings forPlayback(int automaticEdge) const
    {
        auto result = *this;
        result.adaptive = longEdge == -1;
        result.maximum = longEdge == -2;
        result.smooth = longEdge == smoothChoice;
        result.longEdge = result.adaptive ? automaticEdge : result.maximum ? 0 : displayEdge();
        return result;
    }
    bool operator==(const PreviewSettings&) const = default;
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
QSize previewDimensions(const ProjectCanvas& canvas, int limit);
qint64 pausedVideoSample(qint64 position, int fps, qint64 clipStart = 0);

class SequencePreview final : public QObject {
    Q_OBJECT

public:
    explicit SequencePreview(const QString& cacheDirectory, QObject* parent = nullptr);
    void request(const QList<EditClip>& clips, qint64 duration, double volume,
        qint64 position, bool play, quint64 revision, const QHash<int, double>& trackVolumes = {}, const ProjectCanvas& canvas = {},
        const QHash<int, TrackAudioEffect>& trackAudioEffects = {}, const PreviewSettings& previewSettings = {},
        const QJsonArray& studioFx = {}, const QJsonObject& studioMotion = {},
        const PreviewSources::ProxyOrigins& proxyOrigins = {}, bool warmOnly = false);
    void cancel();
    bool warmOnPause = false;
    void stopWarming();
    quint64 reuseCount = 0;
    quint64 warmedCount = 0;
    quint64 remixedCount = 0;
    quint64 remixFallbacks = 0;
    void clear();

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
        bool samePictures(const Request& other) const;
        bool uninterrupted() const;
        bool canWarm() const;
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
    struct Alternate {
        Request inputs;
        Cache cache;
    };
    struct Job {
        Range range;
        PreviewSources sources;
        QElapsedTimer elapsed;
        bool prefetch;
        bool cancelled = false;
        bool announced = false;
        bool adaptive = false;
        std::optional<Cache> remix;
    };

    void drive();
    void start(const Request& request, Range range, bool prefetch, bool allowRemix = true);
    void changeInputs(const Request& next);
    void enforceBudget();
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
    QList<Alternate> alternatives;
    QStringList retiredFiles;
    quint64 renderId = 0;
    int adaptiveLongEdge = 1280;
};

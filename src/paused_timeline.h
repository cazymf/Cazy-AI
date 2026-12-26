#pragma once

#include "edit_project.h"
#include "sequence_preview.h"
#include "seek_cache.h"
#include <QCache>
#include <QFutureWatcher>
#include <QElapsedTimer>
#include <QTimer>
#include <atomic>
#include <memory>

// A paused timeline is a picture, never a second playing transport. The
// interactive path uses only visible source images. Effects that need the
// production renderer replace that picture once the cursor settles.
class PausedTimeline final : public QObject {
    Q_OBJECT
public:
    explicit PausedTimeline(QObject* parent = nullptr);
    ~PausedTimeline() override;
    void request(const EditProject& timeline, qint64 position, const PreviewSettings& options);
    void cancel();
    void clear();
    quint64 cacheHits() const { return hits; }
    qsizetype cachedBytes() const { return recent.totalCost(); }
    bool refining() const { return originalDelay.isActive() || finalDelay.isActive() || finalRequested; }
    bool hasRequest() const { return bool(wanted); }
    void setSeekCacheEnabled(bool enabled);
    QString seekCacheSummary() const { return seeks.summary(); }
    quint64 acceleratedSeeks() const { return accelerated; }
    quint64 reusedOriginals() const { return reused; }
    bool sharpening() const { return originalDelay.isActive(); }

signals:
    void picture(const QImage& image, qint64 position, bool refining);
    void unavailable(const QString& reason);

private:
    struct RawFrames;
    struct Request;
    struct Result {
        QImage image;
        bool refine = true;
        bool proxy = false;
        bool needsHistory = false;
        QList<PreviewFileStamp> slow;
        PausedFrames originals;
    };
    struct Cached {
        QImage image;
        PreviewSources sources;
    };
    void dispatch();
    void complete(const QImage& image);
    void startFinal();
    void failed(const QString& error);
    void scheduleFinal(int delay);

    std::shared_ptr<RawFrames> raw;
    std::shared_ptr<Request> wanted;
    std::shared_ptr<Request> decoding;
    std::shared_ptr<Request> rendering;
    QFutureWatcher<Result> worker;
    VideoExport renderer;
    SeekCache seeks;
    QTimer originalDelay;
    QTimer finalDelay;
    QTimer closeReaders;
    bool finalRequested = false;
    QElapsedTimer lastRequest;
    QCache<qint64, Cached> recent{128 * 1024 * 1024};
    QList<EditClip> cachedClips;
    ProjectCanvas cachedCanvas;
    PreviewSettings cachedSettings;
    QJsonArray cachedFx;
    QJsonObject cachedMotion;
    quint64 hits = 0, accelerated = 0, reused = 0;
};

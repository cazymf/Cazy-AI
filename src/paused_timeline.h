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
    bool refining() const;
    bool hasRequest() const { return bool(wanted); }
    void setSeekCacheEnabled(bool enabled);
    QString seekCacheSummary() const { return seeks.summary(); }
    bool hasSeekIndex(const QString& path) const { return seeks.snapshot().contains(path); }
    quint64 acceleratedSeeks() const { return accelerated; }
    quint64 reusedOriginals() const { return reused; }
    quint64 spatialFrames() const { return spatial; }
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
        bool usedSpatial = false;
        qsizetype spatialClip = -1;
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
    QElapsedTimer lastRequest, lastIndexedDraft;
    // Keep just the current edit and the last alternative. Comparing
    // the actual edit avoids stale pictures from a path- or hash-only key.
    struct Edit {
        quint64 id = 0;
        ProjectCanvas canvas;
        QList<EditClip> clips;
        QJsonArray fx;
        QJsonObject motion;

        bool matches(const EditProject& project) const
        {
            return id && canvas == project.canvas && clips == project.clips
                && fx == project.studioFx && motion == project.studioMotion;
        }
    };
    struct FrameKey {
        quint64 edit;
        qint64 frame;
        QSize size;
        int fps;
        bool maximum;

        bool operator==(const FrameKey&) const = default;
        friend size_t qHash(const FrameKey& key, size_t seed = 0) noexcept
        {
            return qHashMulti(seed, key.edit, key.frame, key.size.width(), key.size.height(), key.fps, key.maximum);
        }
    };
    QCache<FrameKey, Cached> recent{128 * 1024 * 1024};
    Edit currentEdit, previousEdit;
    quint64 nextEdit = 0;
    quint64 hits = 0, accelerated = 0, reused = 0, spatial = 0;
};

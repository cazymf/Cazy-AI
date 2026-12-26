#pragma once

#include "sequence_preview.h"
#include <QElapsedTimer>
#include <QFuture>
#include <QTimer>
#include <deque>
#include <memory>

class QAudioSink;
class QIODevice;

// Two bounded queues carry the compositor's uncompressed pictures and
// mixed stereo samples. Both use absolute frame numbers. A cut does not
// involve a player, a new clock, or opening another media file.
class ReviewTransport final : public QObject {
    Q_OBJECT
public:
    explicit ReviewTransport(QObject* parent = nullptr);
    ~ReviewTransport() override;
    bool cue(const QList<EditClip>& clips, const ExportSettings& settings,
             const PreviewSources::ProxyOrigins& origins, qint64 position, qint64 end, bool warm);
    void pause();
    void clear();
    void stopWarming();
    bool requested() const { return wantPlay; }
    bool playing() const { return advancing; }
    qint64 heldPosition() const;
    // Quick exact-time picture from this edit only. Always followed by
    // the ordinary paused renderer, which owns settled-frame quality.
    QImage cachedPicture(const QList<EditClip>& clips, const ProjectCanvas& canvas,
                         qint64 position, int stillRate);
    QPair<qint64, qint64> bufferedRange() const;
    bool busy() const { return warming || wantPlay || video.pending || audio.pending; }
    qsizetype cachedBytes() const;
    // A zero budget enforces the ordinary complete-movie fallback.
    void setPictureBudget(qint64 bytes);
    struct Statistics {
        quint64 videoStarts = 0, audioStarts = 0, hits = 0, shown = 0, skipped = 0, underruns = 0, seekHits = 0;
    };
    Statistics stats;
    void setMuted(bool value) { muted = value; }
    bool usingDevice() const { return bool(device); }
    quint64 stretchHits() const { return audio.worker.stretchHits(); }
signals:
    void startingPicture(const QImage& image, qint64 position, int fps);
    void picture(const QImage& image, qint64 position, int fps);
    void soundPeak(float level);
    void ended();
    void unavailable(const QString& message);
    void audioWarning(const QString& message);
private:
    struct Block {
        qint64 first, count;
        std::shared_ptr<VideoExport::ReviewBuffer> buffer;
        PreviewSources sources;
        QSize raster;
        qint64 pictureBytes() const { return qint64(raster.width()) * raster.height() * 3 / 2; }
        bool complete = false;
        qint64 end() const { return first + count; }
        bool covers(qint64 frame) const { return frame >= first && frame < end(); }
    };
    struct Lane {
        VideoExport worker;
        std::deque<Block> blocks;
        bool pending = false;
        bool audio = false;
        const Block* at(qint64 frame) const;
        void reset();
    };
    bool onePictureBlock() const { return until <= 12 * fps && until * frameBytes() <= pictureBudget; }
    qint64 pictureCapacity(QSize size) const;
    QSize pictureSize(qint64 start, qint64 stop) const;
    qint64 firstSectionEnd(const Lane& lane, qint64 start, qint64 end) const;
    void schedule(Lane& lane, qint64 target);
    void complete(Lane& lane, bool ok, const QString& reason);
    void tick();
    void fail(const QString& message);
    QImage decode(qint64 frame) const;
    void present(qint64 frame, const QImage& image);
    bool enough(qint64 frame) const;
    void startClock();
    void pump();
    void stopClock();
    qint64 samples(qint64 frames) const { return qRound64(frames * (48000. / fps)); }
    qint64 frameBytes() const { return qint64(options.width) * options.height * 3 / 2; }

    QImage startingFrame;
    Lane video, audio;
    QList<EditClip> edit;
    ExportSettings options;
    PreviewSources::ProxyOrigins proxies;
    qint64 pictureBudget = 512LL * 1024 * 1024;
    int fps = 30;
    qint64 first = 0, until = 0, lastShown = -1, written = 0;
    bool wantPlay = false, advancing = false, warming = false, muted = false;
    quint64 generation = 0;
    std::unique_ptr<QAudioSink> sink;
    QIODevice* device = nullptr;
    QTimer timer;
    QFuture<void> devices;
    QElapsedTimer clock, sourceCheck, preparing, pictureWork;
    // Restrict draft resolution only while a decoder is falling behind.
    int pressureEdge = 1280;
    qint64 easeAfter = 0;
};

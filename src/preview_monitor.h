#pragma once

#include "edit_clip.h"

#include <QCache>
#include <QImage>
#include <QAudioBufferOutput>
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QVideoFrame>
#include <QWidget>

class QLabel;
class QImage;
class QStackedLayout;
class QVideoWidget;

class PreviewMonitor final : public QWidget {
    Q_OBJECT
public:
    explicit PreviewMonitor(QWidget* parent = nullptr);
    QMediaPlayer* transport() { return &player; }
    QAudioBufferOutput* mixerMeter() { return &meter; }
    qsizetype cachedBytes() const { return images.totalCost(); }
    quint64 cacheHits() const { return hits; }
    void load(const QString& path, qint64 position, double speed, double volume, ClipLook effect, bool play, int fps = 0);
    void showStill(QImage frame);
    void showTimelineFrame(const QImage& frame);
    QSize timelineFrameSize() const;
    void setPlaybackLimit(int longEdge);
    QImage scopeSample() const;
    void clear();
    void pause();
    void showLive(QWidget* surface);
    bool showingLive() const { return external && !timelineFrame; }
    void setFraming(const EditClip& clip, const ClipTransform& transform, const ProjectCanvas& canvas,
        const QSize& sourceSize = {});
    void clearFraming();
    bool isLoading() const { return seekPending; }
    qint64 heldPosition() const;

signals:
    void sampleReady(qint64 timestamp, qint64 duration);
    void cueReady();
    void framingEdited(const ClipTransform& transform);
    void monitorResized();
    void pictureChanged();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void cue();
    void holdLastFrame();
    void setLook(ClipLook effect);
    void showFrame(const QVideoFrame& frame);

    QCache<QString, QImage> images{128 * 1024 * 1024};
    quint64 hits = 0;
    QAudioOutput audio;
    QMediaPlayer player;
    // Qt 6.8 can call the former player from a detached tap's destructor.
    // Keep the tap through mixer hand-offs, but destroy it BEFORE the player.
    QAudioBufferOutput meter;
    QVideoFrame lastFrame;
    QVideoWidget* video;
    QWidget* image;
    QLabel* empty;
    QStackedLayout* views;
    ClipLook look = ClipLook::Normal;
    qint64 pendingPosition = 0;
    int pendingFps = 0;
    bool seekPending = false;
    bool playPending = false;
    bool external = false;
    bool timelineFrame = false;
    int playbackLimit = 0;
    bool framing = false;
    bool holdingFrame = false;
    bool playedFrame = false;
};

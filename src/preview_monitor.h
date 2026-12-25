#pragma once

#include "edit_clip.h"

#include <QCache>
#include <QImage>
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QWidget>

class QLabel;
class QImage;
class QStackedLayout;
class QVideoFrame;
class QVideoWidget;

class PreviewMonitor final : public QWidget {
    Q_OBJECT
public:
    explicit PreviewMonitor(QWidget* parent = nullptr);
    QMediaPlayer* transport() { return &player; }
    qsizetype cachedBytes() const { return images.totalCost(); }
    quint64 cacheHits() const { return hits; }
    void load(const QString& path, qint64 position, double speed, double volume, ClipLook effect, bool play);
    void showStill(QImage frame);
    QImage scopeSample() const;
    void clear();
    void pause();
    void showLive(QWidget* surface);
    bool showingLive() const { return external; }
    void setFraming(const EditClip& clip, const ClipTransform& transform, const ProjectCanvas& canvas,
        const QSize& sourceSize = {});
    void clearFraming();
    bool isLoading() const { return seekPending; }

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
    void setLook(ClipLook effect);
    void showFrame(const QVideoFrame& frame);

    QCache<QString, QImage> images{128 * 1024 * 1024};
    quint64 hits = 0;
    QAudioOutput audio;
    QMediaPlayer player;
    QVideoWidget* video;
    QWidget* image;
    QLabel* empty;
    QStackedLayout* views;
    ClipLook look = ClipLook::Normal;
    qint64 pendingPosition = 0;
    bool seekPending = false;
    bool playPending = false;
    bool external = false;
    bool framing = false;
    bool holdingFrame = false;
};

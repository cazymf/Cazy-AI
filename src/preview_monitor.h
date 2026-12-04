#pragma once

#include "edit_clip.h"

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
    void load(const QString& path, qint64 position, double speed, double volume, ClipLook effect, bool play);
    void showStill(QImage frame);
    void clear();
    void pause();
    void showLive(QWidget* surface);
    bool showingLive() const { return external; }
    void setFraming(const EditClip& clip, const ClipTransform& transform, const ProjectCanvas& canvas,
        const QSize& sourceSize = {});
    void clearFraming();
    bool isLoading() const { return seekPending; }

signals:
    void cueReady();
    void framingEdited(const ClipTransform& transform);
    void monitorResized();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void cue();
    void setLook(ClipLook effect);
    void showFrame(const QVideoFrame& frame);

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

#pragma once
#include "video_export.h"

#include <QWidget>

class QSlider;
class QLabel;
class QPushButton;

// Silent, bounded diagnostic preview using the same clip compositor as export.
// No player, audio device, network request or second top-level video window.
class RenderLoop final : public QWidget {
public:
    explicit RenderLoop(const QString& prefix, QWidget* parent = nullptr);
    ~RenderLoop() override;
    enum class Timing { Duration, TimelineRange };
    void request(QList<EditClip> clips, const ProjectCanvas& canvas, qint64 start, qint64 length,
                 Timing timing = Timing::Duration);
    void reset(const QString& explanation);
    void focusWhilePaused(qint64 timelineMs);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void prepare();
    void showFrame(int frame);
    void fail(const QString& detail);
    void startLoop(bool play);

    QTemporaryDir scratch;
    VideoExport renderer;
    QProcess decoder;
    QTimer debounce, loop;
    quint64 version = 0, active = 0;
    QList<EditClip> input;
    ExportSettings settings;
    QByteArray pixels;
    int frames = 0, frameLimit = 0, resumeFrame = 0;
    bool autoPlay = true;
    QLabel *picture, *positionText;
    QSlider* position;
    QPushButton* play;
};

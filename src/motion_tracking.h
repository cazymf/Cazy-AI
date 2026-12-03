#pragma once

#include "edit_clip.h"

#include <QByteArray>
#include <QList>
#include <QPointF>
#include <QProcess>
#include <QSize>

struct MotionSample {
    qint64 timeMs = 0;
    QPointF position;
};

class MotionTracking final : public QObject {
    Q_OBJECT

public:
    explicit MotionTracking(QObject* parent = nullptr);
    ~MotionTracking() override;

    static bool isAvailable();
    bool isRunning() const;
    void start(const EditClip& reference, const QPointF& anchor, const QSize& canvas = QSize(1920, 1080));
    void cancel();

signals:
    void progressChanged(int percent);
    void finished(bool success, const QList<MotionSample>& samples, const QString& detail);

private:
    enum class Stop { None, Cancelled, Lost, NoTexture };

    void readFrames();
    void readErrors();
    void processFrame(const uchar* frame);
    void processFinished(int code, QProcess::ExitStatus status);
    void finish(bool success, const QString& detail);

    QProcess process;
    QByteArray pendingFrames;
    QByteArray errors;
    QByteArray pattern;
    QList<MotionSample> path;
    QSize frameSize;
    QPoint center;
    QPoint velocity;
    qint64 frameInterval = 0;
    int frameCount = 0;
    int expectedFrames = 0;
    int missed = 0;
    int progress = -1;
    bool running = false;
    Stop stop = Stop::None;
};

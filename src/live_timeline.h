#pragma once
#include "edit_project.h"
#include <QElapsedTimer>
#include <QGraphicsView>
#include <QTimer>
#include <map>
#include <memory>
#include <vector>

class QGraphicsVideoItem;
class QMediaPlayer;
class QAudioOutput;

class LiveTimeline final : public QGraphicsView {
    Q_OBJECT
public:
    explicit LiveTimeline(QWidget* parent);
    ~LiveTimeline() override;
    static bool supports(const EditProject& project);
    void cue(const EditProject& project, qint64 position, qint64 end, bool play);
    void pause();
    qint64 heldPosition(qint64 fallback) const;
    void release();
    bool measure = false;
    bool meterAudio = false;
    void setPlaybackLimit(int longEdge);
    int playbackLimit() const { return sampleLimit; }
    bool running() const { return advancing; }
signals:
    void positionChanged(qint64 position);
    void ended();
    void sampleReady(int stream, qint64 timestamp, qint64 duration);
    void seekFrame(qint64 timelineMs);
    void delivered(bool video, qint64 pts, qint64 clock);
    void failed(QString message);
    void audioPeakReady(int track, float peak);
protected:
    void resizeEvent(QResizeEvent* event) override;
private:
    struct Decoder;
    qint64 cuePosition(const EditClip& clip, qint64 position) const;
    void holdScene();
    void tick();
    Decoder& prepare(int index, qint64 position);
    EditProject sequence;
    std::map<int, std::unique_ptr<Decoder>> decoders;
    std::vector<std::unique_ptr<QGraphicsVideoItem>> handoff;
    QElapsedTimer clock;
    QTimer timer;
    int audioMaster = -1;
    int sampleLimit = 0;
    qint64 origin = 0, limit = 0;
    bool requested = false, advancing = false;
};

#pragma once

#include <QImage>
#include <functional>
#include <memory>

// One local video stream per worker. Positions and presentation timestamps
// are in microseconds relative to the source, independent of the audio clock.
class FrameReader final {
public:
    FrameReader();
    ~FrameReader();
    FrameReader(const FrameReader&) = delete;
    FrameReader& operator=(const FrameReader&) = delete;
    using Abort = std::function<bool()>;

    struct Picture {
        QImage image;
        qint64 pts = -1;
        bool sdr = false;
    };
    // Select the last picture strictly before the frame's upper sampling
    // edge. This preserves the compositor's half-open sample intervals.
    Picture before(const QString& source, qint64 edgeUs, const QSize& bounds, const Abort& abort = {});
    bool canStepTo(const QString& source, qint64 edgeUs) const;
    QImage poster(const QString& source, const QSize& bounds);
private:
    struct Decoder;
    std::unique_ptr<Decoder> decoder;
};

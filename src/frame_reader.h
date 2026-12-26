#pragma once

#include "preview_stamp.h"
#include <QImage>
#include <functional>
#include <memory>

// Unscaled, uncropped SDR YUV420P for one paused FX pass. Never use the
// display-sized draft, an indexed proxy or an unverified cached sample.
struct PausedSourceFrame {
    PreviewFileStamp source;
    qint64 edgeUs = 0;
    QSize size;
    int stream = -1;
    int matrix = 0, primaries = 0, transfer = 0, range = 0, chroma = 0;
    QByteArray planes;
    bool squareLimited709 = false;
    bool squareUntagged = false;
    bool spatialColor() const { return squareLimited709 != squareUntagged; }

    // One rawvideo input can carry a short shutter or several video
    // layers, provided every packet has the same layout and colour tags.
    static constexpr qsizetype maxSamples = 4, maxBytes = 24 * 1024 * 1024;
    bool compatible(const PausedSourceFrame& other) const
    {
        return size == other.size && matrix == other.matrix && primaries == other.primaries
            && transfer == other.transfer && range == other.range && chroma == other.chroma;
    }
};

// One local video stream per worker. Positions and presentation timestamps
// are in microseconds relative to the source, independent of the audio clock.
class FrameReader final {
public:
    enum class Usage { Interactive, Background };
    FrameReader();
    explicit FrameReader(Usage usage);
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
    // A zoomed-out source thumbnail may use a nearby sync picture within
    // its own cell. This separate operation cannot seed the effect cache.
    Picture filmstrip(const QString& source, qint64 atUs, qint64 lookbackUs, const Abort& abort);
    bool canStepTo(const QString& source, qint64 edgeUs) const;
    std::shared_ptr<const PausedSourceFrame> original(const QString& source, qint64 edgeUs) const;
    // Advance through a temporal effect's short history without scaling
    // or converting pictures the viewer will never show independently.
    std::shared_ptr<const PausedSourceFrame> readOriginal(const QString& source, qint64 edgeUs,
                                                          const Abort& abort, qint64 priorityEdgeUs = 0);
    QImage poster(const QString& source, const QSize& bounds);
private:
    bool read(const QString& source, qint64 edgeUs, const Abort& abort, const QSize& bounds,
              Picture* picture, qint64 priorityEdgeUs = 0, qint64 lookbackUs = 0);
    struct Decoder;
    Usage usage = Usage::Interactive;
    std::unique_ptr<Decoder> decoder;
};

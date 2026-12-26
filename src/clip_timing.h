#pragma once

#include <QList>
#include <QString>

// Project files store integer milliseconds. Derive each position from the
// project frame number so repeatedly adding a rounded frame cannot drift.
struct EditFrameGrid {
    int fps;
    qint64 index(qint64 ms) const { return qRound64(ms * (fps / 1000.)); }
    qint64 time(qint64 frame) const { return qRound64(frame * 1000. / qMax(1, fps)); }
    bool containsFrame(qint64 start, qint64 end) const { return end > start && index(end) > index(start); }
    qint64 moved(qint64 start, qint64 frames) const
    {
        const qint64 original = index(start), target = original + frames;
        const auto placed = time(target) + (start - time(original));
        // Some frame buckets are one millisecond shorter than their
        // neighbors. Retain off-grid placement within the target bucket.
        return placed + qBound(-1LL, target - index(placed), 1LL);
    }
    int firstOffset(qint64 anchor, qint64 minimumMs) const
    {
        const auto nearest = index(anchor + minimumMs) - index(anchor);
        return int(nearest + (moved(anchor, nearest) - anchor < minimumMs));
    }
    int lastOffset(qint64 anchor, qint64 maximumMs) const
    {
        const auto nearest = index(anchor + maximumMs) - index(anchor);
        return int(nearest - (moved(anchor, nearest) - anchor > maximumMs));
    }
};

struct VelocityKey {
    qint64 sourceMs = 0;
    double rate = 1.0;
    bool operator==(const VelocityKey&) const = default;
};

bool validVelocityKeys(const QList<VelocityKey>& keys);
double velocityPosition(const QList<VelocityKey>& keys, double rate, double sourceMs);
double velocitySource(const QList<VelocityKey>& keys, double rate, double positionMs);
QString velocityFilter(const QList<VelocityKey>& keys, double seekMs);

#pragma once

#include "edit_project.h"
#include <QPointF>

// Keep exactly one source as the clock. Combining different songs can put
// a second exposure key just a few frames after an intended beat.
enum class RhythmSource { Playhead, Beat, Bass, Transient };

struct RhythmTiming {
    RhythmSource clock = RhythmSource::Beat;
    int every = 1;
    int skip = 0;
    int minimumGapMs = 150;
};

struct ImpactSchedule {
    QList<qint64> localPeaks;
    int markers = 0;
    int merged = 0;
};

QList<int> impactSources(const EditProject& project, int video);
bool impactSchedule(const EditClip& video, const EditClip& audio, int fps,
                    const RhythmTiming& timing, ImpactSchedule& result, QString& error);
bool applyImpactSeries(EditClip& clip, const QString& style, const QList<qint64>& peaks,
                       int durationMs, int strength, bool flash, QString& error, QPointF center = {.5,.5});

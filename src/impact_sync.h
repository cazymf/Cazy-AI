#pragma once

#include "edit_project.h"
#include <QPointF>

// Numeric values are also used by saved Director plans. Keep one clock per
// pattern. A timing cue on the timeline must not follow a source speed curve.
enum class RhythmSource { Playhead, Beat, Bass, Transient, Contacts, Hits, Blocks, Counters, Highlights };
constexpr bool markerClock(RhythmSource source)
{
    return source >= RhythmSource::Contacts && source <= RhythmSource::Highlights;
}
QString rhythmLabel(RhythmSource source);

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
bool markerImpactSchedule(const EditClip& video, const QList<TimelineMarker>& markers, int fps,
                          const RhythmTiming& timing, ImpactSchedule& result, QString& error);
bool applyImpactSeries(EditClip& clip, const QString& style, const QList<qint64>& peaks,
                       int durationMs, int strength, bool flash, QString& error, QPointF center = {.5,.5});

#pragma once

#include "edit_project.h"
#include <QPointF>
#include <QMap>
#include <QSet>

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

struct ImpactBatch {
    QMap<int, QList<qint64>> peaks;
    int markers = 0, used = 0, merged = 0;
};

bool impactSchedule(const EditProject& project, const QSet<int>& selection, int source,
                    const RhythmTiming& timing, ImpactBatch& result, QString& error);
QList<int> impactSources(const EditProject& project, int video);
QList<int> impactSources(const EditProject& project, const QSet<int>& selection);
bool impactSchedule(const EditClip& video, const EditClip& audio, int fps,
                    const RhythmTiming& timing, ImpactSchedule& result, QString& error);
bool markerImpactSchedule(const EditClip& video, const QList<TimelineMarker>& markers, int fps,
                          const RhythmTiming& timing, ImpactSchedule& result, QString& error);
bool applyImpactSeries(EditClip& clip, const QString& style, const QList<qint64>& peaks,
                       int durationMs, int strength, bool flash, QString& error, QPointF center = {.5,.5});

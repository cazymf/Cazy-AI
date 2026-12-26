#pragma once

#include "edit_project.h"
#include <QSet>

// Keep manual overlaps intact during ordinary edits. A ramp can instead
// require free space, or move the following events on the same track.
enum class FollowMode { KeepPositions, RequireSpace, RippleTrack };

QList<int> linkedClipGroup(const EditProject& project, int index);
QList<int> expandedClipSelection(const EditProject& project, QSet<int> members, int focus);
bool duplicateTimelineGroup(EditProject& project, QList<int> indices, QSet<int>& inserted, QString& error);
bool retimeClip(EditProject& project, int index, double rate, const QList<VelocityKey>& keys,
                qint64 start, FollowMode following, QString& error);
double sourceRateAt(const QList<VelocityKey>& keys, double fallback, qint64 sourceMs);

struct SpeedSection {
    qint64 inMs = 0, outMs = 0; // Source timestamps including the trim.
    qint64 easeMs = 0; // Additional source time on each side.
    double rate = .2;
};
// Replace only the section and its shoulders. Embed the current rates at both
// boundaries so the original curve outside the edited window remains intact.
bool insertSpeedSection(const EditClip& original, const SpeedSection& section,
                        QList<VelocityKey>& result, QString& error);
bool applyInspectorTiming(EditProject& project, int index, const EditClip& settings, QString& error);
struct TransitionEdit {
    QString style; // Empty removes the overlap and restores a straight cut.
    qint64 durationMs = 0;
    bool crossfadeAudio = true;
    bool replaceFades = false;
};
bool editTransition(EditProject& project, int& selection, int index,
                    const TransitionEdit& edit, QString& error);
bool hasAutomaticCrossfade(const EditProject& project, int index);
bool intactTransition(const EditProject& project, int index);
int precedingClip(const EditProject& project, int index);
qint64 maximumTransition(const EditProject& project, int index);

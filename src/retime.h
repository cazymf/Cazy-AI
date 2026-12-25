#pragma once

#include "edit_project.h"
#include <QSet>

// Keep manual overlaps intact during ordinary edits. A ramp can instead
// require free space, or move the following events on the same track.
enum class FollowMode { KeepPositions, RequireSpace, RippleTrack };

QList<int> linkedClipGroup(const EditProject& project, int index);
bool duplicateTimelineGroup(EditProject& project, QList<int> indices, QSet<int>& inserted, QString& error);
bool retimeClip(EditProject& project, int index, double rate, const QList<VelocityKey>& keys,
                qint64 start, FollowMode following, QString& error);
bool applyInspectorTiming(EditProject& project, int index, const EditClip& settings, QString& error);
bool alignTransition(EditProject& project, int previous, int incoming, qint64 duration,
                     bool dip, QString& error);
int precedingClip(const EditProject& project, int index);
qint64 maximumTransition(const EditProject& project, int index);

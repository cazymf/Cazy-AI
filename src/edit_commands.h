#pragma once

#include "edit_project.h"

ClipTransform transformAt(const EditClip& clip, qint64 timeMs);
void preserveClipFades(const EditClip& previous, EditClip& edited);
void trimClip(EditClip& clip, qint64 sourceInMs, qint64 sourceOutMs, qint64 startMs);
bool splitClip(EditProject& project, int index, qint64 positionMs);
bool duplicateClip(EditProject& project, int index);
bool validAudioLink(const QString& link);
int detachGameplayAudio(EditProject& project, int index);
int relinkGameplayAudio(EditProject& project, int index);
void removeClip(EditProject& project, int index, bool ripple);
void removeTimelineClips(EditProject& project, const QList<int>& indices, bool ripple);

#pragma once

#include "edit_project.h"
#include <QSet>

ClipTransform transformAt(const EditClip& clip, qint64 timeMs);
void preserveClipFades(const EditClip& previous, EditClip& edited);
void trimClip(EditClip& clip, qint64 sourceInMs, qint64 sourceOutMs, qint64 startMs);
// Reconstruct existing event boundaries for playback at any delivery rate.
// New edits additionally require a visible project frame on each side.
bool splitParts(const EditClip& original, qint64 positionMs, EditClip& left, EditClip& right);
bool splitClip(EditProject& project, int index, qint64 positionMs);
bool duplicateClip(EditProject& project, int index);
bool validAudioLink(const QString& link);
int detachGameplayAudio(EditProject& project, int index);
struct AudioMergeReview {
    int videoCount = 0, audioCount = 0, unmatched = 0;
    bool trackMix = false;
    bool needsReview() const { return unmatched || trackMix; }
};
enum class AudioMergeMode { KeepEdits, RestoreOriginal };
AudioMergeReview inspectGameplayAudio(const EditProject& project, int index);
int relinkGameplayAudio(EditProject& project, int index, AudioMergeMode mode = AudioMergeMode::KeepEdits);

// If no explicit clips are selected only the top eligible event at the
// target track is considered. A linked pair is split as a single edit.
int splitTimelineSelection(EditProject& project, const QList<int>& selection, qint64 position,
                           int focus, int track, QSet<int>& newSelection);
void removeClip(EditProject& project, int index, bool ripple);
void removeTimelineClips(EditProject& project, const QList<int>& indices, bool ripple);

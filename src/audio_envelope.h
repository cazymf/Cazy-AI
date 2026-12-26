#pragma once

#include "edit_clip.h"

namespace AudioEnvelope {
// Points stay in source milliseconds. Interpolate their levels in playback
// time so that a trimmed, split or ramped copy uses the delivery clock.
double gainAt(const EditClip& clip, double localMs);
QString filter(const EditClip& clip, double scale, qint64 firstSample, qint64 samples, int sampleRate);

struct Change {
    double atMs; // local playback time of the start of the hold
    qint64 attackMs, holdMs, releaseMs;
    double level;
};
bool insert(EditClip& clip, const Change& change, QString& error);
}

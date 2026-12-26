#pragma once

#include "edit_clip.h"

#include <QPair>
#include <QStringList>

namespace QualityTest {
using Range = QPair<qint64, qint64>; // Absolute milliseconds, end exclusive.
struct Source {
    QList<EditClip> clips;
    Range scope;
    int fps = 0;
    qint64 playheadMs = 0;
};
enum class Placement { Recommended, Playhead, Manual, Beginning };

struct Selection {
    Range range;
    qint64 frames = 0;
    QStringList reasons;
    QString issue;
    bool valid() const { return issue.isEmpty() && frames > 0; }
};

// Predict relative work from the edit. This does not time the decoder or AI.
Selection choose(const Source& source, Placement mode, int seconds, qint64 manualMs = 0);
}

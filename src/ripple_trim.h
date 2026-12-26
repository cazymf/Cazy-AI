#pragma once

#include "edit_project.h"
#include <QSet>

enum class RippleEdge { Head, Tail };

struct RippleResult {
    QString error;
    qint64 cursorMs = 0;
    qint64 frames = 0;
    int channels = 0;
    int shifted = 0;
    explicit operator bool() const { return frames > 0 && error.isEmpty(); }
};

// One edit at a project frame. Only tracks with a selected event under
// the cursor and their exact linked sections participate. An empty
// selection uses the target track. Failed edits leave the snapshot intact.
RippleResult rippleToPlayhead(EditProject& project, const QSet<int>& selected, int track,
                              qint64 cursorMs, RippleEdge edge);

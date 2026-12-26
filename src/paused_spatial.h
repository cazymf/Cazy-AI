#pragma once

#include "edit_clip.h"
#include "frame_reader.h"

// The editor generates the graph exclusively from numeric transforms,
// built-in colour operations and a single validated original sample.
QString pausedSpatialGraph(const EditClip& clip, const QSize& source, const QSize& canvas, int fps,
                           qint64 sourceFrame, bool limited709);
QImage renderPausedSpatial(const EditClip& clip, const PausedSourceFrame& source, const QSize& canvas,
                           int fps, const FrameReader::Abort& abort, qint64 sourceFrame = -1);

#pragma once

#include "edit_clip.h"
#include <QPromise>

struct MusicAnalysisResult {
    ClipMusic music;
    QString error;
};

MusicAnalysisResult analyzeMusic(const EditClip& clip, QPromise<MusicAnalysisResult>& job);

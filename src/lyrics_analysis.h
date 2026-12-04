#pragma once

#include "edit_clip.h"
#include <QJsonArray>
#include <QPromise>

struct LyricsAnalysisResult {
    QJsonArray words;
    QString error;
};

inline constexpr int maxLyricWords = 300;

LyricsAnalysisResult analyzeLyrics(const EditClip& clip, qint64 sourceIn, qint64 sourceOut,
    bool isolateVocals, QPromise<LyricsAnalysisResult>& job);

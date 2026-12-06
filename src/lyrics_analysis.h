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


struct LyricCue {
    QString text;
    qint64 startMs = 0;
};

QList<int> matchLyricCues(const QList<LyricCue>& cues, const QJsonArray& transcript);

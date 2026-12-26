#pragma once

#include "edit_clip.h"
#include "director_history.h"
#include "timeline_marker.h"

#include <QList>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

struct ProjectFileGuard;

struct EditProject {
    static constexpr int maxTracks = 16;
    static constexpr qint64 maxMediaMs = 86'400'000;
    static constexpr qint64 maxTimelineMs = 7 * maxMediaMs;

    QStringList media;
    QList<EditClip> clips;
    ProjectCanvas canvas;
    QList<DirectorMessage> directorHistory;
    int videoTracks = 2;
    int audioTracks = 2;
    double masterVolume = 1.0;
    QHash<int, double> trackVolumes;
    QHash<int, TrackAudioEffect> trackAudioEffects;
    QJsonArray studioFx;
    QJsonObject studioMotion;
    QJsonObject composition;
    QJsonObject templateStyle;
    QJsonObject templateRender;
    // Only validated Quality Lab delivery fields, never source or output state.
    QJsonObject finishingRecipe;
    // Muted audio tracks retain their fader level across undo, saves and recovery.
    QHash<int, double> mutedTrackGains;
    QList<TimelineMarker> markers;

    qint64 firstEventMs() const;
    qint64 durationMs() const;
    void setTrackGain(int track, double gain);
    bool containsTrack(int track) const { return track >= -audioTracks && track < videoTracks; }
    bool operator==(const EditProject&) const = default;
    // Reuse exact save validation for edits that can multiply clip counts.
    static qsizetype compactClipSize(const EditClip& clip);
    bool encodeForSave(QByteArray& bytes, QString& error) const;
    bool save(const QString& path, QString& error, ProjectFileGuard* guard = nullptr) const;
    static bool load(const QString& path, EditProject& project, QString& error, QByteArray* fileData = nullptr);
};

QList<qint64> timelineBeats(const EditProject& project);
QList<qint64> timelineBassHits(const EditProject& project);

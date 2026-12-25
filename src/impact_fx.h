#pragma once

#include "edit_clip.h"
#include <QJsonObject>
#include <QPointF>
#include <QStringList>

struct ImpactStyle {
    QString id;
    QString name;
    QString description;
    int durationMs;
    bool hasCenter = false;
};

const QList<ImpactStyle>& impactStyles();
const ImpactStyle* findImpactStyle(const QString& id);
bool applyImpact(EditClip& clip, const QString& style, qint64 localMs, int durationMs, int strength,
                 bool flash, QString& error, QPointF center = {.5,.5});
bool isCameraEffect(const CreativeEffect& effect);
bool isLightEffect(const CreativeEffect& effect);
// Camera effects are evaluated on top of the user's independent transform.
struct CameraMotion {
    QString scale;
    QString x;
    QString y;
};
CameraMotion cameraMotion(const EditClip& clip, const QString& localSeconds);
QStringList glowGraph(const CreativeEffect& effect, QStringList& mask, const QString& instance,
                     int canvasShortEdge, int fps, qint64 firstFrame, qint64 frames);

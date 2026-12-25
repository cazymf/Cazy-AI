#pragma once
#include "edit_clip.h"
#include <QJsonObject>
#include <QJsonArray>

struct EditProject;

struct CreativeTool {
    const char* id;
    const char* description;
    const char* category;
    const char* parameter;
    double minimum;
    double maximum;
    double defaultValue;
    const char* filter;
    bool integral = false;
};

const QList<CreativeTool>& creativeTools();
QList<TransformKeyframe> titleAnimationKeys(const EditClip& clip, const QString& animation);
bool hasCustomTitleMotion(const EditClip& clip);
QJsonObject creativeManifest();
QJsonObject creativeActionSchema();
bool validateCopilotPlan(const EditProject& project, int selection, QJsonArray& actions, QString& error);
bool validCreativeEffect(const CreativeEffect& effect);
bool creativeCanAnimate(const QString& id);
QStringList creativeEasings();
QString creativeEnvelope(const CreativeEffect& effect, const QString& localSeconds);
QString creativeFilter(const CreativeEffect& effect, double offsetSeconds = 0);
double creativeValueAt(const CreativeEffect& effect, qint64 timeMs);
QStringList creativeRenderFilters(const CreativeEffect& effect, int fps, qint64 firstFrame, qint64 frames, const QString& instance);
bool executeCreativeAction(EditClip& clip, const QJsonObject& action, QString& error);
bool applyCreativeBatch(EditProject& project, int& selection, const QJsonArray& actions, QString& error);
QJsonObject creativePreset(const EditClip& clip);
bool applyCreativePreset(EditClip& clip, const QJsonObject& preset, QString& error);
QStringList libraryTransitions();
QString libraryTransitionExpression(const QString& style);
bool validLibraryTransition(const EditClip& clip);

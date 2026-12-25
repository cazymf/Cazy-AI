#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

QStringList studioFxNames();
QJsonObject studioFxProfiles();
bool validStudioFx(const QJsonArray& stack);
bool activeStudioFx(const QJsonArray& stack);
QString studioMediaRoot();
QString studioCompatibilityFFmpeg();
QJsonObject studioMotionPresets();
bool validStudioMotion(const QJsonObject& settings);
bool activeStudioMotion(const QJsonObject& settings);
QString studioPython();
QString studioMotionPython();
QString studioRifeExecutable();

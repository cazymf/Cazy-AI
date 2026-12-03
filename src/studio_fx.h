#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

QStringList studioFxNames();
QJsonObject studioFxProfiles();
bool validStudioFx(const QJsonArray& stack);
bool activeStudioFx(const QJsonArray& stack);
QString studioCompatibilityFFmpeg();

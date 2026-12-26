#pragma once

#include "edit_project.h"
#include <QSet>

// Finishing files are data only. The same allowlist is used to build the
// controls, capture a recipe, read a project and apply an imported preset.
namespace Finishing {
QStringList choices(const QString& field);
QPair<int, int> limits(const QString& field);

bool validName(const QString& name);
bool validDelivery(const QJsonObject& delivery);
bool validProjectRecipe(const QJsonObject& recipe);
bool validate(const QJsonObject& preset, QString& error);

QJsonObject delivery(const QJsonObject& controls, bool preserveCanvas);
QSet<int> videos(const EditProject& project, const QSet<int>& selection, bool all);
QJsonObject capture(const EditProject& project, int source, const QJsonObject& delivery);
bool apply(EditProject& next, const QJsonObject& preset, const QSet<int>& targets, QString& error);

// Named presets live outside project history. Files never overwrite an
// existing path, even if it appears while the picker is open.
QList<QJsonObject> library(int& unreadable);
bool saveNamed(const QJsonObject& preset, QString& error);
bool removeNamed(const QJsonObject& preset, QString& error);
bool loadFile(const QString& path, QJsonObject& preset, QString& error);
bool writeFile(const QString& path, const QJsonObject& preset, QString& error);
}

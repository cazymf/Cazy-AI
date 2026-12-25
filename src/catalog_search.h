#pragma once
#include "catalog_grid.h"

QString transitionLabel(QString id);
QString transitionCategory(const QString& id);
QString catalogKeywords(const CatalogTile& tile);
bool matchesCatalogQuery(const QString& keywords, QString query);
bool isSpeedQuery(const QString& query);
constexpr qint64 effectPresetLimit = 1024 * 1024;
QJsonObject readEffectPreset(const QString& path, QString& error);
bool writeEffectPreset(const QString& path, const EditClip& clip, QString& error);

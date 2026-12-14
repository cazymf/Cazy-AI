#pragma once
#include <QImage>
#include <QJsonObject>
#include <QPolygonF>
#include <QSize>
#include <QString>
#include <QTransform>
#include <optional>

namespace Composition
{
bool validate(const QJsonObject &scene, QString &error);
QImage render(const QJsonObject &scene, qint64 timeMs, QSize resolution = {});
QJsonObject example();
QJsonObject fightExample();
struct PathSample
{
    QPolygonF points;
    QTransform world;
    double localMs = 0;
};
std::optional<double> localTime(const QJsonObject &scene, const QString &layerId, qint64 timeMs);
std::optional<PathSample> samplePath(const QJsonObject &scene, const QString &layerId, qint64 timeMs,
                                     bool mask);
bool editPathPoint(QJsonObject &scene, const QString &layerId, qint64 timeMs, bool mask, int vertex,
                   QPointF worldPoint);
bool verify();
} // namespace Composition

#pragma once
#include <QImage>
#include <QJsonObject>
#include <QSize>
#include <QString>

namespace Composition
{
bool validate(const QJsonObject &scene, QString &error);
QImage render(const QJsonObject &scene, qint64 timeMs, QSize resolution = {});
QJsonObject example();
QJsonObject fightExample();
bool verify();
} // namespace Composition

#pragma once
#include <QJsonObject>
class QWidget;
bool editComposition(QWidget *parent, QJsonObject &scene, QString &rendered);

bool verifyCompositionExport();
bool exportCompositionFile(const QJsonObject &scene, const QString &path);

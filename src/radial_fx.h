#pragma once

#include "edit_clip.h"
#include <QStringList>

bool isRadialEffect(const CreativeEffect& effect);
QString radialCoverageConversion(qsizetype layer);

// Consecutive passes share one upload and preserve the independent matte.
// Directory and instance are private renderer state, never project parameters.
QStringList radialGraph(const QList<CreativeEffect>& passes, QStringList& mask,
                        const QString& instance, int fps, qint64 firstFrame, qint64 frames,
                        const QString& directory, QString& error);

QStringList radialDeviceOptions(QString& error);
QString radialDeviceError(const QStringList& arguments, const QByteArray& diagnostics);

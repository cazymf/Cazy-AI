#pragma once

#include <QList>
#include <QString>

QList<float> readAudioWaveform(const QString& path, qint64 inMs, qint64 outMs);

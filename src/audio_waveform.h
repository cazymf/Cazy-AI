#pragma once

#include <QList>
#include <QString>
#include <functional>

// Peaks are pre-fader source levels, aggregated across channels without
// phase cancellation. Call on a worker and poll cancellation there.
QList<float> readAudioWaveform(const QString& path, qint64 inMs, qint64 outMs, int columns = 180,
                               const std::function<bool()>& cancelled = {});

#pragma once

#include <QAudioBuffer>
#include <cmath>

inline float audioPeak(const QAudioBuffer& buffer)
{
    const auto format = buffer.format();
    const auto stride = format.bytesPerSample();
    if (!buffer.isValid() || stride <= 0) return 0.f;
    const auto* sample = buffer.constData<char>();
    float peak = 0.f;
    for (qsizetype i = 0; i < buffer.sampleCount(); ++i, sample += stride)
        peak = qMax(peak, std::abs(format.normalizedSampleValue(sample)));
    return peak;
}

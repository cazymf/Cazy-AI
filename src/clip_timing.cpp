#include "clip_timing.h"

#include <cmath>

namespace {
double slope(const VelocityKey& left, const VelocityKey& right)
{
    return (right.rate - left.rate) / double(right.sourceMs - left.sourceMs);
}

double elapsed(const VelocityKey& left, const VelocityKey& right, double distance)
{
    const auto k = slope(left, right);
    return qAbs(right.rate - left.rate) < 1e-8
        ? distance / left.rate : std::log1p(k * distance / left.rate) / k;
}

QString numeric(double value)
{
    return QString::number(value, 'g', 16);
}
}

bool validVelocityKeys(const QList<VelocityKey>& keys)
{
    if (keys.isEmpty())
        return true;
    if (keys.size() < 2 || keys.size() > 24)
        return false;
    qint64 previous = -1;
    for (const auto& key : keys) {
        if (key.sourceMs <= previous || key.sourceMs > 86'400'000
            || !std::isfinite(key.rate) || key.rate < .1 || key.rate > 4)
            return false;
        previous = key.sourceMs;
    }
    return true;
}

double velocityPosition(const QList<VelocityKey>& keys, double rate, double sourceMs)
{
    if (keys.isEmpty())
        return sourceMs / rate;
    if (sourceMs <= keys.first().sourceMs)
        return (sourceMs - keys.first().sourceMs) / keys.first().rate;
    double accumulated = 0;
    for (qsizetype i = 1; i < keys.size(); ++i) {
        const auto& from = keys.at(i - 1);
        const auto& to = keys.at(i);
        accumulated += elapsed(from, to, qMin(sourceMs, double(to.sourceMs)) - from.sourceMs);
        if (sourceMs <= to.sourceMs)
            return accumulated;
    }
    return accumulated + (sourceMs - keys.last().sourceMs) / keys.last().rate;
}

double velocitySource(const QList<VelocityKey>& keys, double rate, double positionMs)
{
    if (keys.isEmpty())
        return positionMs * rate;
    if (positionMs <= 0)
        return keys.first().sourceMs + positionMs * keys.first().rate;
    for (qsizetype i = 1; i < keys.size(); ++i) {
        const auto& from = keys.at(i - 1);
        const auto& to = keys.at(i);
        const auto span = elapsed(from, to, to.sourceMs - from.sourceMs);
        if (positionMs <= span) {
            const auto k = slope(from, to);
            return from.sourceMs + (qAbs(to.rate - from.rate) < 1e-8
                ? positionMs * from.rate : std::expm1(k * positionMs) * from.rate / k);
        }
        positionMs -= span;
    }
    return keys.last().sourceMs + positionMs * keys.last().rate;
}

QString velocityFilter(const QList<VelocityKey>& keys, double seekMs)
{
    if (keys.isEmpty())
        return {};
    const auto source = QString("(T*1000+%1)").arg(numeric(seekMs));
    auto mapped = QString("%1+(%2-%3)/%4").arg(numeric(velocityPosition(keys, 1, keys.last().sourceMs)),
        source, numeric(keys.last().sourceMs), numeric(keys.last().rate));
    for (qsizetype i = keys.size() - 1; i > 0; --i) {
        const auto& from = keys.at(i - 1);
        const auto& to = keys.at(i);
        const auto distance = QString("(%1-%2)").arg(source, numeric(from.sourceMs));
        const auto k = slope(from, to);
        const auto change = qAbs(to.rate - from.rate);
        QString delta;
        if (change < 1e-8) {
            delta = QString("%1/%2").arg(distance, numeric(from.rate));
        } else if (change < from.rate * 1e-4) {
            // FFmpeg has log but no log1p. On nearly flat ramps log(1+x)/k
            // can shift a trimmed clip's first PTS by a millisecond. Evaluate
            // log1p(x)/x through x^3 where |x| < 1e-4 over the entire segment.
            const auto x = QString("((%1)*%2)").arg(numeric(k / from.rate), distance);
            delta = QString("%1/%2*(1-%3*(0.5-%3*(1/3-%3/4)))").arg(distance, numeric(from.rate), x);
        } else {
            delta = QString("log(1+(%1)*%2/%3)/(%1)").arg(numeric(k), distance, numeric(from.rate));
        }
        mapped = QString("if(lt(%1,%2),%3+%4,%5)").arg(source, numeric(to.sourceMs),
            numeric(velocityPosition(keys, 1, from.sourceMs)), delta, mapped);
    }
    mapped = QString("if(lt(%1,%2),(%1-%2)/%3,%4)").arg(source, numeric(keys.first().sourceMs),
        numeric(keys.first().rate), mapped);
    return QString("setpts='((%1)-(%2))/1000/TB'").arg(mapped, numeric(velocityPosition(keys, 1, seekMs)));
}

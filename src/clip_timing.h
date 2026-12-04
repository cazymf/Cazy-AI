#pragma once

#include <QList>
#include <QString>

struct VelocityKey {
    qint64 sourceMs = 0;
    double rate = 1.0;
    bool operator==(const VelocityKey&) const = default;
};

bool validVelocityKeys(const QList<VelocityKey>& keys);
double velocityPosition(const QList<VelocityKey>& keys, double rate, double sourceMs);
double velocitySource(const QList<VelocityKey>& keys, double rate, double positionMs);
QString velocityFilter(const QList<VelocityKey>& keys, double seekMs);

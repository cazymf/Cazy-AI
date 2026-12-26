#pragma once

#include <QString>

class QSettings;
class QWidget;

// Optional, per-user workaround for a reproducible fault isolated to one
// logical processor. No detection heuristics, firmware changes or elevation.
namespace ProcessorPolicy {
inline constexpr char key[] = "runtime/processorCompatibility";

struct Available {
    quint64 current = 0;
    quint64 system = 0;
};

enum class Decision { Default, Inherited, Narrow, Invalid };
struct Plan {
    Decision decision = Decision::Default;
    quint64 mask = 0;
    int index = -1;
};

Available available();
QString encode(Available cpus, int index);
Plan evaluate(Available cpus, const QString& preference);
QString apply(QSettings& store);
bool configure(QWidget* parent, QSettings& store);
bool test();
}

#pragma once

#include "edit_project.h"

namespace Highlights {
// Times are source project *frame indices*. The second endpoint isn't
// included. Merging overlapping handles prevents repeated dialogue and hits.
struct Span {
    qint64 first, end, destination;
    bool operator==(const Span&) const = default;
};
struct Plan {
    QList<Span> spans;
    qint64 frames() const
    {
        if (spans.isEmpty()) return 0;
        const auto& tail = spans.last();
        return tail.destination + tail.end - tail.first;
    }
};
Plan plan(const EditProject& project, const QList<TimelineMarker>& selected,
          int leadMs, int tailMs, QString& error);
bool assemble(const EditProject& source, const QList<TimelineMarker>& selected,
              int leadMs, int tailMs, EditProject& result, QString& error);
}

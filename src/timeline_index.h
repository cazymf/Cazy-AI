#pragma once

#include "edit_project.h"

#include <QHash>
#include <QMap>

// Keep each lookup bound to a single, immutable edit snapshot. A shared
// audio ID can span many cuts. Exact split coordinates matter on both sides.
class TimelineIndex {
    struct Section {
        QString link, path;
        qint64 at, start, end;
        bool operator==(const Section&) const = default;
        friend size_t qHash(const Section& key, size_t seed = 0) noexcept {
            return qHashMulti(seed, key.link, key.path, key.at, key.start, key.end);
        }
    };
    static Section section(const EditClip& c) {
        return {c.audioLink, c.path, c.timelineStartMs, c.startMs, c.endMs};
    }
    struct Sides { QList<int> video, audio; };
    const QList<EditClip> clips;
    QHash<Section, Sides> pairs;
    QHash<int, QMap<qint64, int>> starts;

public:
    explicit TimelineIndex(const EditProject& project) : clips(project.clips) {}

    QList<int> peers(int index)
    {
        if (index < 0 || index >= clips.size()) return {};
        const auto& clip = clips.at(index);
        if (clip.audioUnlinked || clip.audioLink.isEmpty()) return {};
        if (pairs.isEmpty()) {
            for (int i = 0; i < clips.size(); ++i) {
                const auto& other = clips.at(i);
                if (other.audioUnlinked || other.audioLink.isEmpty()) continue;
                auto& sides = pairs[section(other)];
                (other.track < 0 ? sides.audio : sides.video).append(i);
            }
        }
        const auto match = pairs.constFind(section(clip));
        return clip.track < 0 ? match->video : match->audio;
    }

    QList<int> group(int index)
    {
        if (index < 0 || index >= clips.size()) return {};
        QList<int> result{index};
        result += peers(index);
        return result;
    }

    int preceding(int index)
    {
        if (index < 0 || index >= clips.size()) return -1;
        if (starts.isEmpty()) {
            // Keep the first layer when several items start at the same time.
            for (int i = int(clips.size()) - 1; i >= 0; --i)
                starts[clips.at(i).track].insert(clips.at(i).timelineStartMs, i);
        }
        const auto& clip = clips.at(index);
        const auto& track = *starts.constFind(clip.track);
        auto it = track.lowerBound(clip.timelineStartMs);
        return it == track.cbegin() ? -1 : (--it).value();
    }
};

#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <algorithm>
#include <array>
#include <utility>

// Markers belong to the sequence, independent of source trim and clip IDs.
// The end of a marked range is exclusive, just like a timeline export.
struct TimelineMarker {
    qint64 at = 0;
    qint64 end = -1;
    QString label;
    enum Kind { Highlight, Note, Windup, Contact, Block, Counter, Recovery, Camera, Count };
    Kind kind = Highlight;
    static constexpr int limit = 4096;
    static constexpr int nameLimit = 96;
    static constexpr std::array<const char*, Count> names{
        "Highlight", "Note", "Wind-up", "Contact", "Block", "Counter", "Recovery", "Camera"};
    static constexpr std::array<unsigned, Count> colors{
        0xffc663, 0x84bfff, 0x69dcc4, 0xff716b, 0xc8a4ff, 0xff9d5c, 0x91d37f, 0x69d4fb};
    bool operator==(const TimelineMarker&) const = default;
    bool range() const { return end > at; }
    QString title() const { return label.isEmpty() ? QString::fromLatin1(names[kind]) : label; }
    static QString clock(qint64 ms)
    {
        return QString("%1:%2:%3.%4").arg(ms/3600000, 2, 10, QChar('0'))
            .arg(ms/60000 % 60, 2, 10, QChar('0')).arg(ms/1000 % 60, 2, 10, QChar('0'))
            .arg(ms % 1000, 3, 10, QChar('0'));
    }
    static qsizetype find(const QList<TimelineMarker>& list, qint64 time)
    {
        return std::lower_bound(list.cbegin(), list.cend(), time,
            [](const TimelineMarker& marker, qint64 v) { return marker.at < v; }) - list.cbegin();
    }
    static bool valid(const QList<TimelineMarker>& list, qint64 maximum)
    {
        if (list.size() > limit) return false;
        qint64 last = -1;
        for (const auto& event : list) {
            if (event.at <= last || event.at > maximum
                || (event.end != -1 && (event.end <= event.at || event.end > maximum))
                || event.kind < Highlight || event.kind >= Count || event.label.size() > nameLimit
                || event.label != event.label.trimmed()
                || std::any_of(event.label.cbegin(), event.label.cend(), [](QChar c) {
                    return c.category() == QChar::Other_Control || c == QChar::LineSeparator || c == QChar::ParagraphSeparator;
                })) return false;
            last = event.at;
        }
        return true;
    }
    static QJsonArray encode(const QList<TimelineMarker>& list)
    {
        QJsonArray result;
        for (const auto& event : list) {
            QJsonObject json{{"ms", event.at}, {"kind", int(event.kind)}};
            if (event.range()) json.insert("endMs", event.end);
            if (!event.label.isEmpty()) json.insert("name", event.label);
            result.append(json);
        }
        return result;
    }
    static bool decode(const QJsonValue& input, qint64 maximum, QList<TimelineMarker>& result)
    {
        if (input.isUndefined()) { result.clear(); return true; }
        if (!input.isArray() || input.toArray().size() > limit) return false;
        QList<TimelineMarker> parsed;
        for (const auto& v : input.toArray()) {
            const auto o = v.toObject();
            const auto k = o.value("kind").toInt(-1);
            if (k < Highlight || k >= Count || (o.contains("name") && !o.value("name").isString())) return false;
            parsed.append({o.value("ms").toInteger(-1), o.contains("endMs") ? o.value("endMs").toInteger(-2) : -1,
                           o.value("name").toString(), Kind(k)});
        }
        if (!valid(parsed, maximum)) return false;
        result = std::move(parsed);
        return true;
    }
};

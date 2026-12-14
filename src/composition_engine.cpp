#include "composition_engine.h"
#include "edit_clip.h"
#include <QColor>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QJsonArray>
#include <QLineF>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <vector>

namespace Composition
{
namespace
{
double number(const QJsonObject &obj, const char *key, double fallback = 0)
{
    return obj.value(QLatin1StringView(key)).toDouble(fallback);
}
bool bounded(const QJsonObject &obj, const char *key, double low, double high, double fallback)
{
    const auto v = obj.value(QLatin1StringView(key));
    const double n = v.toDouble(fallback);
    return (v.isUndefined() || v.isDouble()) && std::isfinite(n) && n >= low && n <= high;
}
bool placement(const QJsonObject &o)
{
    return bounded(o, "x", -10000, 10000, 0) && bounded(o, "y", -10000, 10000, 0) &&
           bounded(o, "rotation", -36000, 36000, 0) && bounded(o, "scale", .01, 20, 1) &&
           bounded(o, "opacity", 0, 1, 1);
}
QString idOf(const QJsonObject &obj) { return obj.value("id").toString(); }
QJsonObject poseAt(const QJsonObject &layer, double time)
{
    const auto base = layer.value("transform").toObject();
    const auto keys = layer.value("keys").toArray();
    if (keys.isEmpty())
        return base;
    auto previous = keys.first().toObject();
    for (int i = 1; i < keys.size(); ++i)
    {
        const auto next = keys.at(i).toObject();
        const double start = number(previous, "time"), end = number(next, "time");
        if (time <= end)
        {
            const auto progress =
                TransformEase{number(previous, "ease1", 1. / 3), number(previous, "ease2", 2. / 3)}.value(
                    qBound(0., (time - start) / (end - start), 1.));
            QJsonObject result;
            for (const auto *property : {"x", "y", "rotation", "scale", "opacity"})
            {
                const double fallback =
                    QString(property) == "scale" || QString(property) == "opacity" ? 1 : 0;
                result[QString(property)] =
                    std::lerp(number(previous, property, number(base, property, fallback)),
                              number(next, property, number(base, property, fallback)), progress);
            }
            return result;
        }
        previous = next;
    }
    QJsonObject result = base;
    for (const auto &key : previous.keys())
        result.insert(key, previous.value(key));
    return result;
}
QJsonArray animatedMask(const QJsonObject &layer, double time)
{
    const auto keys = layer.value("maskKeys").toArray();
    if (keys.isEmpty())
        return layer.value("maskPoints").toArray();
    auto previous = keys.first().toObject();
    for (int i = 1; i < keys.size(); ++i)
    {
        const auto next = keys[i].toObject();
        const double start = number(previous, "time"), end = number(next, "time");
        if (time <= end)
        {
            auto a = previous.value("points").toArray(), b = next.value("points").toArray();
            const auto t = qBound(0., (time - start) / (end - start), 1.);
            QJsonArray out;
            for (int j = 0; j < a.size(); ++j)
            {
                auto p = a[j].toArray(), q = b[j].toArray();
                out.append(QJsonArray{std::lerp(p[0].toDouble(), q[0].toDouble(), t),
                                      std::lerp(p[1].toDouble(), q[1].toDouble(), t)});
            }
            return out;
        }
        previous = next;
    }
    return previous.value("points").toArray();
}
double remapTime(const QJsonObject &layer, double time)
{
    const auto keys = layer.value("timeMap").toArray();
    if (keys.isEmpty())
        return time;
    auto previous = keys.first().toObject();
    for (int i = 1; i < keys.size(); ++i)
    {
        const auto next = keys[i].toObject();
        const auto a = number(previous, "time"), b = number(next, "time");
        if (time <= b)
            return std::lerp(number(previous, "source"), number(next, "source"),
                             qBound(0., (time - a) / (b - a), 1.));
        previous = next;
    }
    return number(previous, "source");
}

QPainterPath shape(const QJsonObject &layer, bool mask = false, double time = 0)
{
    const auto type = layer.value(mask ? "mask" : "type").toString();
    const auto w = number(layer, "width", 100), h = number(layer, "height", 100);
    const QRectF rect(-w / 2, -h / 2, w, h);
    QPainterPath path;
    if (type == "ellipse")
        path.addEllipse(rect);
    else if (type == "polygon")
    {
        const auto points = mask ? animatedMask(layer, time) : layer.value("points").toArray();
        for (int i = 0; i < points.size(); ++i)
        {
            const auto p = points.at(i).toArray();
            QPointF point(p.at(0).toDouble(), p.at(1).toDouble());
            if (!i)
                path.moveTo(point);
            else
                path.lineTo(point);
        }
        path.closeSubpath();
    }
    else
        path.addRect(rect);
    return path;
}
quint32 hash(quint32 x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
double randomUnit(quint32 n) { return hash(n) / 4294967295.; }
QTransform layerTransform(const QJsonObject &layer, double time)
{
    const auto pose = poseAt(layer, time);
    const auto procedural = layer.value("oscillation").toObject();
    const double wave = number(procedural, "amplitude") *
                        std::sin(time * .001 * 6.28318530718 * number(procedural, "frequency", 1));
    const auto property = procedural.value("property").toString("rotation");
    QTransform result;
    result.translate(number(pose, "x") + (property == "x" ? wave : 0),
                     number(pose, "y") + (property == "y" ? wave : 0));
    result.rotate(number(pose, "rotation") + (property == "rotation" ? wave : 0));
    const auto scale = qBound(.01, number(pose, "scale", 1) + (property == "scale" ? wave : 0), 20.);
    result.scale(scale, scale);
    return result;
}
void drawLayer(QPainter &p, const QJsonObject &layer, double time,
               const QHash<QString, QList<QJsonObject>> &children, int depth)
{
    if (depth > 16 || time < number(layer, "start") || time >= number(layer, "end", 1e12))
        return;
    time = remapTime(layer,
                     (time - number(layer, "start")) * number(layer, "rate", 1) + number(layer, "offset"));
    const auto pose = poseAt(layer, time);
    const auto type = layer.value("type").toString();
    p.save();
    p.setWorldTransform(layerTransform(layer, time), true);
    p.setOpacity(p.opacity() * number(pose, "opacity", 1));
    if (layer.value("mask").toString() != "")
        p.setClipPath(shape(layer, true, time), Qt::IntersectClip);
    const auto blend = layer.value("blend").toString();
    if (blend == "add")
        p.setCompositionMode(QPainter::CompositionMode_Plus);
    else if (blend == "multiply")
        p.setCompositionMode(QPainter::CompositionMode_Multiply);
    else if (blend == "screen")
        p.setCompositionMode(QPainter::CompositionMode_Screen);
    QColor fill(layer.value("color").toString("#ffffff"));
    for (auto item : layer.value("effects").toArray())
    {
        auto effect = item.toObject();
        const auto amount = number(effect, "amount", 1);
        if (effect.value("type") == "opacity")
            fill.setAlphaF(fill.alphaF() * amount);
        else if (effect.value("type") == "tint")
        {
            const QColor tint(effect.value("color").toString());
            fill.setRedF(std::lerp(fill.redF(), tint.redF(), amount));
            fill.setGreenF(std::lerp(fill.greenF(), tint.greenF(), amount));
            fill.setBlueF(std::lerp(fill.blueF(), tint.blueF(), amount));
        }
    }
    p.setBrush(fill);
    p.setPen(QPen(QColor(layer.value("stroke").toString("#ffffff")), number(layer, "strokeWidth")));
    if (number(layer, "strokeWidth") == 0)
        p.setPen(Qt::NoPen);
    if (type == "rectangle" || type == "ellipse" || type == "polygon")
        p.drawPath(shape(layer));
    if (type == "image")
    {
        QImageReader reader(layer.value("source").toString());
        reader.setAutoTransform(true);
        const auto size = reader.size();
        if (size.width() > 4096 || size.height() > 4096)
            reader.setScaledSize(size.scaled(4096, 4096, Qt::KeepAspectRatio));
        const auto image = reader.read();
        if (!image.isNull())
        {
            const QRectF rect(-number(layer, "width", 100) / 2, -number(layer, "height", 100) / 2,
                              number(layer, "width", 100), number(layer, "height", 100));
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(rect, image);
        }
    }
    if (type == "text")
    {
        p.setPen(fill);
        QFont font("Segoe UI");
        font.setPixelSize(int(number(layer, "height", 60)));
        p.setFont(font);
        p.drawText(QRectF(-number(layer, "width", 500) / 2, -number(layer, "height", 60),
                          number(layer, "width", 500), number(layer, "height", 60) * 2),
                   Qt::AlignCenter, layer.value("text").toString());
    }
    if (type == "particles")
    {
        const auto count = int(number(layer, "count", 32));
        const auto seed = quint32(number(layer, "seed", 1));
        const auto speed = number(layer, "speed", 300);
        const auto life = number(layer, "life", 800);
        for (int i = 0; i < count; ++i)
        {
            const auto n = seed + quint32(i) * 4;
            const auto age = std::fmod(time + life * randomUnit(n), life) / life;
            if (time < 0)
                continue;
            const auto angle = randomUnit(n + 1) * 6.28318530718;
            const auto distance = age * speed * life * .001 * (.35 + .65 * randomUnit(n + 2));
            auto color = fill;
            color.setAlphaF((1 - age) * fill.alphaF());
            p.setBrush(color);
            p.drawEllipse(QPointF(std::cos(angle) * distance, std::sin(angle) * distance),
                          2 + 4 * randomUnit(n + 3), 2 + 4 * randomUnit(n + 3));
        }
    }
    for (const auto &child : children.value(idOf(layer)))
        drawLayer(p, child, time, children, depth + 1);
    p.restore();
}
} // namespace

static bool validPoints(const QJsonArray &points)
{
    if (points.size() < 3 || points.size() > 128)
        return false;
    for (auto point : points)
    {
        auto xy = point.toArray();
        if (xy.size() != 2 || !xy[0].isDouble() || !xy[1].isDouble() || qAbs(xy[0].toDouble()) > 10000 ||
            qAbs(xy[1].toDouble()) > 10000)
            return false;
    }
    return true;
}
bool validate(const QJsonObject &scene, QString &error)
{
    auto reject = [&](QString reason)
    {
        error = std::move(reason);
        return false;
    };
    if (scene.value("schema").toInt() != 1 || !bounded(scene, "width", 16, 3840, 1280) ||
        !bounded(scene, "height", 16, 2160, 720) || !bounded(scene, "duration", 40, 180000, 6000) ||
        !bounded(scene, "motionBlurSamples", 1, 8, 1) || !bounded(scene, "shutterMs", 0, 200, 16.67) ||
        !scene.value("layers").isArray())
        return reject("Invalid composition dimensions, duration, or layer list.");
    const auto layers = scene.value("layers").toArray();
    if (layers.size() > 128)
        return reject("Composition exceeds 128 layers.");
    QHash<QString, QString> parents;
    const QSet<QString> types{"group", "rectangle", "ellipse", "polygon", "text", "particles", "image"};
    for (auto item : layers)
    {
        const auto layer = item.toObject();
        const auto id = idOf(layer);
        const auto type = layer.value("type").toString();
        const auto parent = layer.value("parent").toString();
        if (id.isEmpty() || id.size() > 128 || parents.contains(id) || !types.contains(type))
            return reject("Invalid or duplicate layer: " + id);
        parents.insert(id, parent);
        if (!placement(layer.value("transform").toObject()) || !bounded(layer, "width", 1, 4096, 100) ||
            !bounded(layer, "height", 1, 4096, 100) || !bounded(layer, "rate", .05, 8, 1) ||
            !bounded(layer, "start", 0, 180000, 0) || !bounded(layer, "end", 0, 180000, 180000) ||
            !bounded(layer, "offset", 0, 180000, 0) || !bounded(layer, "strokeWidth", 0, 128, 0) ||
            layer.value("text").toString().size() > 4096 ||
            number(layer, "end", 180000) <= number(layer, "start"))
            return reject("Invalid layer settings: " + id);
        const auto mask = layer.value("mask").toString();
        if (!mask.isEmpty() && mask != "ellipse" && mask != "rectangle" && mask != "polygon")
            return reject("Invalid mask: " + id);
        if (!QColor(layer.value("color").toString("#ffffff")).isValid() ||
            !QColor(layer.value("stroke").toString("#ffffff")).isValid())
            return reject("Invalid color: " + id);
        if (type == "image" && (layer.value("source").toString().isEmpty() ||
                                !QFileInfo(layer.value("source").toString()).isAbsolute()))
            return reject("Image layer needs an absolute source path: " + id);
        for (const auto *key : {"points", "maskPoints"})
        {
            if ((QString(key) == "points" && type != "polygon") ||
                (QString(key) == "maskPoints" && mask != "polygon"))
                continue;
            const auto points = layer.value(QLatin1StringView(key)).toArray();
            if (!validPoints(points))
                return reject("Invalid polygon: " + id);
        }
        const auto effects = layer.value("effects").toArray();
        if (effects.size() > 16 || !QSet<QString>{"", "normal", "add", "multiply", "screen"}.contains(
                                       layer.value("blend").toString()))
            return reject("Invalid effect stack or blend: " + id);
        for (auto item : effects)
        {
            const auto effect = item.toObject();
            const auto type = effect.value("type").toString();
            if (!bounded(effect, "amount", 0, 1, 1) || (type != "opacity" && type != "tint") ||
                (type == "tint" && !QColor(effect.value("color").toString()).isValid()))
                return reject("Invalid composition effect: " + id);
        }
        const auto maskKeys = layer.value("maskKeys").toArray();
        if (maskKeys.size() > 256 || (!maskKeys.isEmpty() && mask != "polygon"))
            return reject("Invalid mask animation: " + id);
        double lastMask = -1;
        for (auto item : maskKeys)
        {
            const auto key = item.toObject();
            auto points = key.value("points").toArray();
            if (!bounded(key, "time", 0, 180000, -1) || number(key, "time", -1) <= lastMask ||
                !validPoints(points) || points.size() != layer.value("maskPoints").toArray().size())
                return reject("Invalid mask key: " + id);
            lastMask = number(key, "time");
        }
        const auto timeMap = layer.value("timeMap").toArray();
        if (timeMap.size() > 256)
            return reject("Too many time remapping keys: " + id);
        double lastTime = -1;
        for (auto item : timeMap)
        {
            const auto key = item.toObject();
            if (!bounded(key, "time", 0, 180000, -1) || number(key, "time", -1) <= lastTime ||
                !bounded(key, "source", 0, 180000, -1))
                return reject("Invalid time map: " + id);
            lastTime = number(key, "time");
        }
        if (!bounded(layer, "count", 1, 256, 32) || !bounded(layer, "seed", 0, 2147483647, 1) ||
            !bounded(layer, "life", 40, 10000, 800) || !bounded(layer, "speed", 0, 3000, 300))
            return reject("Invalid particle emitter: " + id);
        const auto osc = layer.value("oscillation").toObject();
        if (!bounded(osc, "amplitude", 0, 360, 0) || !bounded(osc, "frequency", 0, 20, 1) ||
            (!osc.isEmpty() &&
             !QSet<QString>{"x", "y", "rotation", "scale"}.contains(osc.value("property").toString())))
            return reject("Invalid oscillator: " + id);
        const auto keys = layer.value("keys").toArray();
        if (keys.size() > 256)
            return reject("Too many animation keys: " + id);
        double last = -1;
        for (auto item : keys)
        {
            const auto key = item.toObject();
            if (!placement(key) || !bounded(key, "time", 0, 180000, -1) || number(key, "time", -1) <= last ||
                !bounded(key, "ease1", 0, 1, 1. / 3) || !bounded(key, "ease2", 0, 1, 2. / 3))
                return reject("Invalid animation key: " + id);
            last = number(key, "time");
        }
    }
    for (auto id : parents.keys())
    {
        QSet<QString> seen;
        while (!id.isEmpty())
        {
            if (seen.contains(id) || !parents.contains(id) || seen.size() >= 16)
                return reject("Invalid parent or cyclic hierarchy.");
            seen.insert(id);
            id = parents.value(id);
        }
    }
    error.clear();
    return true;
}
static QImage renderSample(const QJsonObject &scene, qint64 timeMs, QSize resolution)
{
    const auto width = int(number(scene, "width", 1280)), height = int(number(scene, "height", 720));
    if (!resolution.isValid())
        resolution = QSize(width, height);
    QImage frame(resolution, QImage::Format_ARGB32_Premultiplied);
    frame.fill(Qt::transparent);
    QPainter p(&frame);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(double(resolution.width()) / width, double(resolution.height()) / height);
    QHash<QString, QList<QJsonObject>> children;
    for (auto item : scene.value("layers").toArray())
    {
        auto layer = item.toObject();
        children[layer.value("parent").toString()].append(layer);
    }
    for (auto layer : children.value(QString()))
        drawLayer(p, layer, timeMs, children, 0);
    return frame;
}
QImage render(const QJsonObject &scene, qint64 timeMs, QSize resolution)
{
    const auto count = qBound(1, scene.value("motionBlurSamples").toInt(1), 8);
    if (count == 1)
        return renderSample(scene, timeMs, resolution);
    const auto duration = scene.value("duration").toInteger(6000);
    const auto shutter = number(scene, "shutterMs", 16.67);
    auto image =
        renderSample(scene, qBound<qint64>(0, timeMs - qRound64(shutter / 2), duration - 1), resolution);
    if (image.isNull())
        return {};
    std::vector<quint16> sums(size_t(image.sizeInBytes()), 0);
    for (int i = 0; i < count; ++i)
    {
        if (i)
            image = renderSample(
                scene,
                qBound<qint64>(0, timeMs + qRound64(shutter * (double(i) / (count - 1) - .5)), duration - 1),
                resolution);
        const auto *data = image.constBits();
        for (size_t j = 0; j < sums.size(); ++j)
            sums[j] += data[j];
    }
    auto *data = image.bits();
    for (size_t j = 0; j < sums.size(); ++j)
        data[j] = uchar((sums[j] + count / 2) / count);
    return image;
}
struct LayerSample
{
    QJsonObject layer;
    QTransform world;
    double time;
};
static std::optional<LayerSample> sampleLayer(const QJsonObject &scene, const QString &layerId, qint64 timeMs)
{
    QHash<QString, QJsonObject> layers;
    for (auto item : scene.value("layers").toArray())
    {
        auto layer = item.toObject();
        layers.insert(idOf(layer), layer);
    }
    if (!layers.contains(layerId))
        return {};
    QList<QJsonObject> chain;
    QString id = layerId;
    QSet<QString> visited;
    while (!id.isEmpty())
    {
        if (!layers.contains(id) || visited.contains(id) || chain.size() >= 16)
            return {};
        visited.insert(id);
        auto layer = layers.value(id);
        chain.prepend(layer);
        id = layer.value("parent").toString();
    }
    double time = timeMs;
    QTransform world;
    for (const auto &layer : chain)
    {
        if (time < number(layer, "start") || time >= number(layer, "end", 1e12))
            return {};
        time = remapTime(layer, (time - number(layer, "start")) * number(layer, "rate", 1) +
                                    number(layer, "offset"));
        world = layerTransform(layer, time) * world;
    }
    return LayerSample{chain.last(), world, time};
}
std::optional<double> localTime(const QJsonObject &scene, const QString &layerId, qint64 timeMs)
{
    const auto sample = sampleLayer(scene, layerId, timeMs);
    if (!sample)
        return {};
    return sample->time;
}
std::optional<PathSample> samplePath(const QJsonObject &scene, const QString &layerId, qint64 timeMs,
                                     bool mask)
{
    const auto sample = sampleLayer(scene, layerId, timeMs);
    if (!sample)
        return {};
    const auto &world = sample->world;
    const auto time = sample->time;
    const auto &layer = sample->layer;
    if ((mask && layer.value("mask") != "polygon") || (!mask && layer.value("type") != "polygon"))
        return {};
    const auto points = mask ? animatedMask(layer, time) : layer.value("points").toArray();
    QPolygonF vertices;
    for (auto item : points)
    {
        auto xy = item.toArray();
        if (xy.size() != 2)
            return {};
        vertices.append(QPointF(xy[0].toDouble(), xy[1].toDouble()));
    }
    return PathSample{vertices, world, time};
}

bool editPathPoint(QJsonObject &scene, const QString &layerId, qint64 timeMs, bool mask, int vertex,
                   QPointF worldPoint)
{
    const auto sample = samplePath(scene, layerId, timeMs, mask);
    if (!sample || vertex < 0 || vertex >= sample->points.size())
        return false;
    bool invertible = false;
    const auto local = sample->world.inverted(&invertible).map(worldPoint);
    if (!invertible || !std::isfinite(local.x()) || !std::isfinite(local.y()))
        return false;
    auto points = sample->points;
    points[vertex] = QPointF(qBound(-10000., local.x(), 10000.), qBound(-10000., local.y(), 10000.));
    QJsonArray values;
    for (auto point : points)
        values.append(QJsonArray{point.x(), point.y()});
    auto layers = scene.value("layers").toArray();
    for (int i = 0; i < layers.size(); ++i)
    {
        auto layer = layers[i].toObject();
        if (idOf(layer) != layerId)
            continue;
        if (!mask)
            layer["points"] = values;
        else
        {
            const auto localMs = qRound64(sample->localMs);
            if (localMs < 0 || localMs > 180000)
                return false;
            auto existing = layer.value("maskKeys").toArray();
            if (existing.isEmpty())
            {
                layer["maskKeys"] =
                    QJsonArray{QJsonObject{{"time", 0}, {"points", layer.value("maskPoints")}}};
                existing = layer.value("maskKeys").toArray();
            }
            QJsonArray keys;
            bool inserted = false;
            const QJsonObject key{{"time", localMs}, {"points", values}};
            for (auto item : existing)
            {
                auto current = item.toObject();
                const auto time = current.value("time").toInteger();
                if (!inserted && time >= localMs)
                {
                    keys.append(key);
                    inserted = true;
                }
                if (time != localMs)
                    keys.append(current);
            }
            if (!inserted)
                keys.append(key);
            layer["maskKeys"] = keys;
        }
        layers[i] = layer;
        auto candidate = scene;
        candidate["layers"] = layers;
        QString error;
        if (!validate(candidate, error))
            return false;
        scene = candidate;
        return true;
    }
    return false;
}

QJsonObject example()
{
    return {{"schema", 1},
            {"width", 1280},
            {"height", 720},
            {"duration", 6000},
            {"layers",
             QJsonArray{
                 QJsonObject{{"id", "stage"},
                             {"name", "Stage"},
                             {"type", "group"},
                             {"transform", QJsonObject{{"x", 640}, {"y", 360}}}},
                 QJsonObject{
                     {"id", "ring"},
                     {"parent", "stage"},
                     {"name", "Orbit ring"},
                     {"type", "ellipse"},
                     {"width", 280},
                     {"height", 280},
                     {"color", "#8026a7d9"},
                     {"stroke", "#55eeff"},
                     {"strokeWidth", 5},
                     {"keys", QJsonArray{QJsonObject{{"time", 0}, {"scale", .2}, {"ease1", 0}, {"ease2", 1}},
                                         QJsonObject{{"time", 1400}, {"scale", 1.3}},
                                         QJsonObject{{"time", 6000}, {"scale", 1}}}}},
                 QJsonObject{{"id", "orbit"},
                             {"parent", "stage"},
                             {"name", "Orbit group"},
                             {"type", "group"},
                             {"keys", QJsonArray{QJsonObject{{"time", 0}, {"rotation", 0}},
                                                 QJsonObject{{"time", 6000}, {"rotation", 360}}}}},
                 QJsonObject{{"id", "diamond"},
                             {"parent", "orbit"},
                             {"name", "Diamond"},
                             {"type", "polygon"},
                             {"color", "#ff79c7"},
                             {"transform", QJsonObject{{"x", 180}}},
                             {"points", QJsonArray{QJsonArray{0, -35}, QJsonArray{35, 0}, QJsonArray{0, 35},
                                                   QJsonArray{-35, 0}}}},
                 QJsonObject{{"id", "sparks"},
                             {"parent", "stage"},
                             {"name", "Sparks"},
                             {"type", "particles"},
                             {"color", "#eac8ff"},
                             {"count", 60},
                             {"seed", 42},
                             {"speed", 440},
                             {"life", 1400}},
                 QJsonObject{{"id", "caption"},
                             {"parent", "stage"},
                             {"name", "Title"},
                             {"type", "text"},
                             {"text", "CAZY MOTION"},
                             {"width", 720},
                             {"height", 70},
                             {"color", "#ffffff"},
                             {"transform", QJsonObject{{"y", 230}}}}}}};
}
QJsonObject fightExample()
{
    QJsonArray layers;
    auto pose = [](double x, double y, double rotation = 0, double scale = 1.)
    { return QJsonObject{{"x", x}, {"y", y}, {"rotation", rotation}, {"scale", scale}}; };
    auto key = [&](int ms, double x, double y, double rotation = 0, double scale = 1.)
    {
        auto k = pose(x, y, rotation, scale);
        k["time"] = ms;
        k["ease1"] = 0;
        k["ease2"] = 1;
        return k;
    };
    auto group = [&](QString id, QString parent, QJsonObject transform, QJsonArray keys = {})
    {
        layers.append(QJsonObject{{"id", id},
                                  {"name", id},
                                  {"parent", parent},
                                  {"type", "group"},
                                  {"transform", transform},
                                  {"keys", keys}});
    };
    auto shapeLayer =
        [&](QString id, QString parent, QString type, QString color, int w, int h, QJsonObject transform)
    {
        layers.append(QJsonObject{{"id", id},
                                  {"name", id},
                                  {"parent", parent},
                                  {"type", type},
                                  {"color", color},
                                  {"width", w},
                                  {"height", h},
                                  {"transform", transform}});
    };
    group("camera", "", pose(640, 360),
          {key(0, 640, 360), key(1050, 640, 360), key(1120, 625, 351, 1, 1.07), key(1300, 640, 360),
           key(2600, 640, 360), key(2680, 650, 350, -1, 1.07), key(2900, 640, 360), key(4350, 640, 360),
           key(4420, 625, 360, 2, 1.12), key(4650, 640, 360)});
    shapeLayer("floor", "camera", "rectangle", "#263852", 1280, 6, pose(0, 238));
    auto fighter = [&](QString prefix, QString color, bool left)
    {
        const int sign = left ? 1 : -1;
        auto id = [&](const char *part) { return prefix + "_" + QString::fromLatin1(part); };
        group(id("root"), "camera", pose(-260 * sign, 40),
              {key(0, -260 * sign, 40), key(750, -180 * sign, 40, -5 * sign),
               key(1050, -90 * sign, 40, -11 * sign), key(1350, -160 * sign, 40), key(2350, -190 * sign, 40),
               key(2620, -90 * sign, 40, 8 * sign), key(3100, -200 * sign, 40), key(4100, -160 * sign, 40),
               key(4400, -45 * sign, 40, -12 * sign), key(4700, -175 * sign, 40),
               key(5999, -250 * sign, 40)});
        shapeLayer(id("torso"), id("root"), "rectangle", color, 70, 104, pose(0, -30));
        shapeLayer(id("head"), id("root"), "ellipse", color, 69, 69, pose(0, -117));
        shapeLayer(id("visor"), id("head"), "rectangle", "#101c30", 44, 10, pose(8 * sign, 0));
        for (int i = 0; i < 2; ++i)
        {
            const auto leg = id(i ? "leg_back" : "leg_front");
            const auto x = i ? -20 : 20;
            group(leg, id("root"), pose(x, 18),
                  {key(0, x, 18, 12 * sign * (i ? -1 : 1)), key(750, x, 18, -25 * sign * (i ? -1 : 1)),
                   key(1050, x, 18, 15 * sign), key(1400, x, 18), key(2350, x, 18, -18 * sign),
                   key(2650, x, 18, 20 * sign), key(3100, x, 18), key(4400, x, 18, 28 * sign),
                   key(4700, x, 18, 0)});
            shapeLayer(leg + "_thigh", leg, "rectangle", color, 27, 64, pose(0, 32));
            group(leg + "_knee", leg, pose(0, 64),
                  {key(0, 0, 64, 15), key(1050, 0, 64, 8), key(2650, 0, 64, 35), key(4400, 0, 64, 5)});
            shapeLayer(leg + "_shin", leg + "_knee", "rectangle", color, 24, 58, pose(0, 29));
        }
        for (int i = 0; i < 2; ++i)
        {
            const auto arm = id(i ? "arm_back" : "arm_front");
            const double x = (i ? -30 : 30) * sign;
            const double ready = (left ? -1 : 1) * 45;
            const double strike = -90 * sign;
            group(arm, id("root"), pose(x, -67, ready),
                  {key(0, x, -67, ready), key(850, x, -67, ready), key(1100, x, -67, i ? ready : strike),
                   key(1400, x, -67, ready), key(2460, x, -67, ready), key(2650, x, -67, i ? strike : ready),
                   key(3000, x, -67, ready), key(4270, x, -67, ready), key(4400, x, -67, i ? ready : strike),
                   key(4750, x, -67, ready)});
            shapeLayer(arm + "_upper", arm, "rectangle", color, 22, 58, pose(0, 29));
            group(arm + "_elbow", arm, pose(0, 58, -55 * sign),
                  {key(0, 0, 58, -55 * sign), key(1000, 0, 58, -55 * sign),
                   key(1100, 0, 58, i ? -55 * sign : 0), key(1400, 0, 58, -55 * sign),
                   key(2650, 0, 58, i ? 0 : -55 * sign), key(3000, 0, 58, -55 * sign),
                   key(4400, 0, 58, i ? -55 * sign : 0), key(4750, 0, 58, -55 * sign)});
            shapeLayer(arm + "_fore", arm + "_elbow", "rectangle", color, 20, 52, pose(0, 26));
            shapeLayer(arm + "_fist", arm + "_elbow", "ellipse", "#eefaff", 31, 31, pose(0, 54));
        }
    };
    fighter("cyan", "#36c8ee", true);
    fighter("magenta", "#fa68b3", false);
    for (int at : {1090, 2640, 4390})
    {
        const QString id = QString("impact_%1").arg(at);
        layers.append(QJsonObject{{"id", id},
                                  {"name", id},
                                  {"parent", "camera"},
                                  {"type", "particles"},
                                  {"start", at},
                                  {"end", at + 450},
                                  {"transform", pose(0, -35)},
                                  {"count", 38},
                                  {"seed", at},
                                  {"speed", 600},
                                  {"life", 450},
                                  {"color", "#fff198"},
                                  {"blend", "add"}});
    }
    return {{"schema", 1},      {"width", 1280},          {"height", 720},
            {"duration", 6000}, {"motionBlurSamples", 3}, {"layers", layers}};
}
bool verify()
{
    QString error;
    auto fight = fightExample();
    if (!validate(fight, error) || render(fight, 0, QSize(320, 180)) == render(fight, 1100, QSize(320, 180)))
        return false;
    auto scene = example();
    if (!validate(scene, error))
        return false;
    auto a = render(scene, 0, QSize(320, 180)), b = render(scene, 1800, QSize(320, 180));
    if (a.isNull() || a == b || a != render(scene, 0, QSize(320, 180)) || a.pixelColor(0, 0).alpha() != 0)
        return false;
    // Parent, animated polygon mask, and source-time mapping must agree in actual pixels.
    const QJsonArray left{QJsonArray{-10, -10}, QJsonArray{0, -10}, QJsonArray{0, 10}, QJsonArray{-10, 10}};
    const QJsonArray right{QJsonArray{0, -10}, QJsonArray{10, -10}, QJsonArray{10, 10}, QJsonArray{0, 10}};
    QJsonObject pixelFixture{
        {"schema", 1},
        {"width", 100},
        {"height", 100},
        {"duration", 1000},
        {"layers",
         QJsonArray{
             QJsonObject{{"id", "root"}, {"type", "group"}, {"transform", QJsonObject{{"x", 30}, {"y", 40}}}},
             QJsonObject{{"id", "child"},
                         {"parent", "root"},
                         {"type", "rectangle"},
                         {"width", 20},
                         {"height", 20},
                         {"mask", "polygon"},
                         {"maskPoints", left},
                         {"maskKeys", QJsonArray{QJsonObject{{"time", 0}, {"points", left}},
                                                 QJsonObject{{"time", 900}, {"points", right}}}},
                         {"timeMap", QJsonArray{QJsonObject{{"time", 0}, {"source", 0}},
                                                QJsonObject{{"time", 450}, {"source", 900}}}},
                         {"keys", QJsonArray{QJsonObject{{"time", 0}, {"x", 0}},
                                             QJsonObject{{"time", 900}, {"x", 30}}}}}}}};
    if (!validate(pixelFixture, error))
        return false;
    auto start = render(pixelFixture, 0), finish = render(pixelFixture, 450);
    if (start.pixelColor(25, 40).alpha() != 255 || start.pixelColor(35, 40).alpha() != 0 ||
        finish.pixelColor(55, 40).alpha() != 0 || finish.pixelColor(65, 40).alpha() != 255)
        return false;
    auto rotated = pixelFixture;
    auto rotatedLayers = rotated.value("layers").toArray();
    auto parent = rotatedLayers[0].toObject();
    parent["transform"] = QJsonObject{{"x", 30}, {"y", 40}, {"rotation", 90}, {"scale", 2}};
    rotatedLayers[0] = parent;
    rotated["layers"] = rotatedLayers;
    const auto rotatedSample = samplePath(rotated, "child", 0, true);
    const auto rotatedImage = render(rotated, 0);
    if (!rotatedSample || QLineF(rotatedSample->world.map(QPointF(-5, 0)), QPointF(30, 30)).length() > 1e-6 ||
        rotatedImage.pixelColor(30, 30).alpha() != 255 || rotatedImage.pixelColor(30, 50).alpha() != 0)
        return false;
    const auto sample = samplePath(pixelFixture, "child", 450, true);
    if (!sample || sample->localMs != 900 || sample->world.map(QPointF(0, 0)) != QPointF(60, 40))
        return false;
    if (!editPathPoint(pixelFixture, "child", 450, true, 1, QPointF(72, 28)))
        return false;
    auto edited = samplePath(pixelFixture, "child", 450, true);
    if (!edited || QLineF(edited->world.map(edited->points[1]), QPointF(72, 28)).length() > 1e-6)
        return false;
    auto layers = scene["layers"].toArray();
    auto root = layers[0].toObject();
    root["parent"] = "ring";
    layers[0] = root;
    scene["layers"] = layers;
    return !validate(scene, error);
}
} // namespace Composition

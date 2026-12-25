#include "catalog_search.h"
#include "creative_tools.h"

#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

namespace {
QString words(QString value)
{
    static const QRegularExpression boundary("([a-z0-9])([A-Z])");
    static const QRegularExpression separators("[^\\p{L}\\p{N}]+");
    return value.replace(boundary, "\\1 \\2").toCaseFolded().replace(separators, " ").simplified();
}
}

QString transitionLabel(QString id)
{
    id = id.section('.', -1);
    static const QRegularExpression boundary("([a-z0-9])([A-Z])");
    static const QRegularExpression direction("(left|right|up|down|black|white|open|close|fast|slow)$");
    id.replace(boundary, "\\1 \\2").replace('_', ' ').replace('-', ' ');
    if (!id.contains(' ')) id.replace(direction, " \\1");
    id = id.simplified();
    if (!id.isEmpty()) id[0] = id.at(0).toUpper();
    return id;
}

QString catalogKeywords(const CatalogTile& tile)
{
    auto labels = words(tile.name + " " + tile.id + " " + tile.category);
    if (labels.contains("bloom") || labels.contains("glow")) labels += " bloom glow halo light";
    if (labels.contains("rgb") || labels.contains("chroma")) labels += " chromatic aberration rgb split color shift";
    if (labels.contains("shake") || labels.contains("handheld")) labels += " shake jitter camera vibration";
    if (labels.contains("impact") || labels.contains("punch")) labels += " impact hit combat burst";
    if (tile.kind == CatalogKind::Impact && (tile.id == "impact.strike" || tile.id == "impact.burst" || tile.id == "impact.recoil"))
        labels += " shake punch zoom";
    if (tile.id == "impact.burst") labels += " flash glow explosion chromatic rgb";
    if (tile.id == "impact.rush") labels += " speed blur focus";
    if (labels.contains("halation") || labels.contains("streak")) labels += " glow light lens flare";
    if (labels.contains("whip")) labels += " swipe pan whip fast";
    if (labels.contains("wipe")) labels += " reveal slide wipe";
    if (labels.contains("zoom")) labels += " push punch zoom";
    if (labels.contains("fade") || labels.contains("dissolve")) labels += " fade cross dissolve mix";
    if (labels.contains("grain") || labels.contains("noise")) labels += " film grain noise";
    if (labels.contains("mirror") || labels.contains("flip")) labels += " mirror flip";
    if (labels.contains("vibran")) labels += " vibrant vibrance";
    if (labels.contains("blur")) labels += " soften";
    if (labels.contains("mono") || labels.contains("grayscale")) labels += " black and white monochrome bw";
    return labels + " " + QString(labels).remove(' ');
}

bool matchesCatalogQuery(const QString& keywords, QString query)
{
    const auto tokens = words(std::move(query)).split(' ', Qt::SkipEmptyParts);
    for (const auto& token : tokens)
        if (!keywords.contains(token)) return false;
    return true;
}

bool isSpeedQuery(const QString& query)
{
    const auto text = words(query);
    if (text.isEmpty()) return false;
    static const QRegularExpression timing(
        R"((?:^| )(?:slow(?:er|mo|motion)?|slo ?mo|flow|optical(?:flow)?|speed(?:ramp|up)?|ramp(?:ing)?|velocity|retim(?:e|ing)|time ?remap(?:ping)?|interpolat(?:e|ion)|rife|frame generation)(?: |$))");
    return timing.match(text).hasMatch();
}

QJsonObject readEffectPreset(const QString& path, QString& error)
{
    error.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { error = file.errorString(); return {}; }
    const auto data = file.read(effectPresetLimit + 1);
    if (data.size() > effectPresetLimit) {
        error = "The clip effect preset exceeds 1 MB.";
        return {};
    }
    const auto preset = QJsonDocument::fromJson(data).object();
    if (preset.isEmpty()) error = "Choose a valid CAI effect preset.";
    return preset;
}

bool writeEffectPreset(const QString& path, const EditClip& clip, QString& error)
{
    error.clear();
    const auto preset = creativePreset(clip);
    if (preset.isEmpty() || clip.creativeEffects.isEmpty() || clip.creativeEffects.size() > 32) {
        error = "Choose a valid clip effect stack.";
        return false;
    }
    const auto bytes = QJsonDocument(preset).toJson(QJsonDocument::Compact);
    if (bytes.size() > effectPresetLimit) {
        error = "The clip effect preset exceeds 1 MB.";
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

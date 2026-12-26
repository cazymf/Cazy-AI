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

QString transitionCategory(const QString& id)
{
    if (id.startsWith("gpu.CAI")) return "CAI signature";
    if (id.startsWith("gpu.")) return "GPU shaders";
    return id.startsWith("gl.") ? "GL ports" : "CPU transitions";
}

QString transitionLabel(QString id)
{
    if (id == "fade") return "Cross dissolve";
    if (id == "cai.DipToBlack") return "Dip to black";
    if (id == "cai.DipToWhite") return "Dip to white";
    if (id == "fadeblack") return "Fade through black";
    if (id == "fadewhite") return "Fade through white";
    if (id == "slideleft") return "Slide from right";
    if (id == "slideright") return "Slide from left";
    if (id == "slideup") return "Slide from bottom";
    if (id == "slidedown") return "Slide from top";
    id = id.section('.', -1);
    if (id.startsWith("CAI")) id.remove(0, 3);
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
    if (tile.id == "cai.DipToBlack") labels += " fade through black fade out in";
    if (tile.id == "cai.DipToWhite") labels += " fade through white flash";
    if (tile.id.startsWith("gpu.CAI")) labels += " signature gpu";
    if (tile.id == "gpu.CAIWhipPan") labels += " whip swipe shutter motion blur speed pan";
    if (tile.id == "gpu.CAIPunchZoom") labels += " impact radial punch zoom shake camera recoil";
    if (tile.id == "gpu.CAIFilmLeak") labels += " light leak amber warm glow burn flare flash";
    if (tile.id == "gpu.CAIGlassPrism") labels += " glass prism prismatic lens rgb chromatic aberration";
    if (tile.id == "gpu.CAIInkBloom") labels += " watercolor liquid ink wash brush reveal";
    if (tile.id == "gpu.CAIFocusPull") labels += " lens rack defocus focus pull bokeh blur";
    if (labels.contains("bloom") || labels.contains("glow")) labels += " bloom glow halo light";
    if (labels.contains("rgb") || labels.contains("chroma")) labels += " chromatic aberration rgb split color shift";
    if (labels.contains("shake") || labels.contains("handheld")) labels += " shake jitter camera vibration";
    if (labels.contains("impact") || labels.contains("punch")) labels += " impact hit combat burst";
    if (tile.kind == CatalogKind::Impact && (tile.id == "impact.strike" || tile.id == "impact.burst" || tile.id == "impact.recoil"))
        labels += " shake punch zoom";
    if (tile.id == "impact.burst") labels += " flash glow explosion chromatic rgb";
    if (tile.id == "impact.rush") labels += " speed blur focus";
    if (tile.id == "impact.manga") labels += " anime comic speed lines focus manga rush punch camera shake opencl";
    if (tile.id == "impact.wave") labels += " shockwave shock wave distortion impact ring explosion ripple opencl";
    if (tile.id == "blur.zoom") labels += " zoom burst motion speed lens radial blur opencl";
    if (tile.id == "blur.spin") labels += " rotation spin whirl twist circular radial blur opencl";
    if (tile.id == "light.rays") labels += " light rays shaft sunbeam god rays flare volumetric opencl";
    if (tile.id == "style.focus_lines") labels += " anime manga comic speed lines action impact radial burst streaks opencl";
    if (tile.id == "distort.shockwave") labels += " shock wave impact explosion ripple ring pulse expanding warp radial distortion opencl";
    if (tile.id == "distort.prism") labels += " edge prism prismatic dispersion lens chromatic aberration rgb split color fringe refraction radial opencl";
    if (tile.kind == CatalogKind::Impact) labels += " beat sync music audio rhythm bass transient";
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
    static const QRegularExpression focusLines(R"(\bspeed ?lines?\b)");
    auto text = words(query);
    text.remove(focusLines); // Comic speed lines do not change clip timing.
    if (text.isEmpty()) return false;
    static const QRegularExpression timing(
        R"((?:^| )(?:slow(?:er|mo|motion|down)?|slo ?mo|flow|optical(?:flow)?|speed(?:ramp|up)?|ramp(?:ing)?|velocity|retim(?:e|ing)|time ?(?:remap(?:ping)?|warp|stretch)|interpolat(?:e|ion)|rife|frame ?(?:generation|gen|interpolation|synthesis)|motion estimation|key ?frames?)(?: |$))");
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

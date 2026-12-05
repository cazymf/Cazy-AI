#include "reference_style.h"
#include "ollama_request.h"
#include "video_export.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPainter>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
#include <cmath>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
QJsonObject enumeration(const QJsonArray& values)
{
    return {{"type", "string"}, {"enum", values}};
}

QJsonObject number(double minimum, double maximum)
{
    return {{"type", "number"}, {"minimum", minimum}, {"maximum", maximum}};
}

QJsonObject layoutsSchema()
{
    const QJsonObject fields{{"x", number(-.4, .4)}, {"y", number(-.4, .4)},
        {"size", QJsonObject{{"type", "integer"}, {"minimum", 24}, {"maximum", 280}}}};
    const QJsonObject layout{{"type", "object"}, {"additionalProperties", false},
        {"required", QJsonArray{"x", "y", "size"}}, {"properties", fields}};
    return {{"type", "array"}, {"minItems", 1}, {"maxItems", 8},
        {"items", layout}};
}

QByteArray process(const QString& program, const QStringList& arguments,
    QPromise<ReferenceStyleResult>& job, int timeout = 10000)
{
    if (job.isCanceled()) return {};
    QProcess worker;
#ifdef Q_OS_WIN
    worker.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* details) {
        details->flags |= CREATE_NO_WINDOW;
    });
#endif
    worker.start(program, arguments);
    if (!worker.waitForStarted(3000)) return {};
    QElapsedTimer elapsed;
    elapsed.start();
    QByteArray output;
    while (worker.state() != QProcess::NotRunning) {
        worker.waitForFinished(50);
        output += worker.readAllStandardOutput();
        worker.readAllStandardError();
        if (job.isCanceled() || elapsed.elapsed() >= timeout || output.size() > 4 * 1024 * 1024) {
            worker.kill();
            worker.waitForFinished(3000);
            return {};
        }
    }
    output += worker.readAllStandardOutput();
    return worker.exitStatus() == QProcess::NormalExit && worker.exitCode() == 0 ? output : QByteArray{};
}

QJsonObject request(QNetworkAccessManager& network, int port, const QString& route,
    const QJsonObject* body, QPromise<ReferenceStyleResult>& job, int timeout)
{
    if (job.isCanceled()) return {};
    const auto options = cazyOllamaRequest(port, route, timeout);
    auto* reply = body ? network.post(options, QJsonDocument(*body).toJson(QJsonDocument::Compact))
                       : network.get(options);
    QEventLoop loop;
    QTimer cancel;
    cancel.setInterval(50);
    QElapsedTimer elapsed;
    elapsed.start();
    QObject::connect(&cancel, &QTimer::timeout, reply, [&] {
        if (job.isCanceled() || elapsed.elapsed() >= timeout || reply->bytesAvailable() > 256 * 1024)
            reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    cancel.start();
    if (!reply->isFinished()) loop.exec();
    const auto data = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray{};
    delete reply;
    return QJsonDocument::fromJson(data).object();
}

QString encoded(const QImage& image)
{
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG", 90);
    return QString::fromLatin1(jpeg.toBase64());
}

int visionRank(QString name)
{
    name = name.toLower();
    if (name == "qwen3-vl:8b-instruct" || name == "qwen3-vl:8b") return 4;
    if (name == "qwen2.5vl:7b") return 3;
    if (name == "qwen3-vl:4b-instruct" || name == "qwen3-vl:4b") return 2;
    if (name == "qwen2.5vl:3b") return 1;
    return 0;
}
}

QJsonObject lyricReferenceStyleSchema()
{
    return {{"type", "object"}, {"additionalProperties", false},
        {"required", QJsonArray{"font", "uppercase", "blend", "animation", "layouts"}},
        {"properties", QJsonObject{
            {"font", enumeration({"Times New Roman", "Arial", "Consolas"})},
            {"uppercase", QJsonObject{{"type", "boolean"}}},
            {"blend", enumeration({"normal", "difference"})},
            {"animation", enumeration({"none", "fade", "pop", "rise"})},
            {"layouts", layoutsSchema()}}}};
}

bool validateLyricReferenceStyle(const QJsonObject& style, QString& error)
{
    if (style.size() != 5 || !QStringList{"Times New Roman", "Arial", "Consolas"}.contains(style.value("font").toString())
        || !style.value("uppercase").isBool()
        || !QStringList{"normal", "difference"}.contains(style.value("blend").toString())
        || !QStringList{"none", "fade", "pop", "rise"}.contains(style.value("animation").toString())
        || !style.value("layouts").isArray() || style.value("layouts").toArray().isEmpty()
        || style.value("layouts").toArray().size() > 8) {
        error = "The lyric reference style is incomplete or unsupported.";
        return false;
    }
    if (!QFontDatabase::families().contains(style.value("font").toString(), Qt::CaseInsensitive)) {
        error = "The reference font is unavailable on this computer: " + style.value("font").toString();
        return false;
    }
    for (const auto& entry : style.value("layouts").toArray()) {
        const auto layout = entry.toObject();
        const auto x = layout.value("x").toDouble(10), y = layout.value("y").toDouble(10);
        const auto size = layout.value("size").toDouble();
        if (layout.size() != 3 || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(size)
            || x < -.4 || x > .4 || y < -.4 || y > .4 || size < 24 || size > 280 || std::floor(size) != size) {
            error = "Reference lyric layouts require bounded positions and whole font sizes.";
            return false;
        }
    }
    return true;
}

QString describeLyricReferenceStyle(const QJsonObject& style)
{
    return QString("%1 | %2 | %3 blend | %4 animation | %5 sampled layouts")
        .arg(style.value("font").toString(), style.value("uppercase").toBool() ? "uppercase" : "original case",
            style.value("blend").toString(), style.value("animation").toString())
        .arg(style.value("layouts").toArray().size());
}

bool requestsReferenceLyrics(const QString& prompt)
{
    static const QRegularExpression lyrics(R"(\b(?:lyrics?|lyric text|song words)\b)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression reference(R"(\b(?:reference|example|attached|like this|same style|match)\b)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression action(R"(\b(?:add|put|create|generate|sync|make|match|style)\b)", QRegularExpression::CaseInsensitiveOption);
    return lyrics.match(prompt).hasMatch() && reference.match(prompt).hasMatch() && action.match(prompt).hasMatch();
}

ReferenceStyleResult analyzeLyricReference(const QString& path, const QString& requestedModel,
    int requestedPort, QPromise<ReferenceStyleResult>& job)
{
    ReferenceStyleResult result;
    const auto fail = [&](const QString& error) { result.error = error; return result; };
    if (!QFileInfo(path).isFile() || QFileInfo(path).size() > 4LL * 1024 * 1024 * 1024)
        return fail("Choose one readable local reference video under 4 GB.");
    job.setProgressRange(0, 8);
    const auto data = process(VideoExport::ffprobeExecutable(), {"-v", "error", "-protocol_whitelist", "file",
        "-i", path, "-select_streams", "V:0", "-show_entries", "stream=width,height:format=duration", "-of", "json"}, job);
    const auto probe = QJsonDocument::fromJson(data).object();
    const auto duration = probe.value("format").toObject().value("duration").toString().toDouble();
    if (probe.value("streams").toArray().isEmpty() || !std::isfinite(duration) || duration < .5)
        return fail("The reference video could not be decoded. Choose a video with visible lyric text.");

    QNetworkAccessManager network;
    network.setProxy(QNetworkProxy::NoProxy);
    int port = 0, rank = 0;
    auto ports = cazyOllamaPorts();
    if (ports.contains(requestedPort)) { ports.removeAll(requestedPort); ports.prepend(requestedPort); }
    for (const auto candidate : ports) {
        const auto tags = request(network, candidate, "tags", nullptr, job, 1500);
        for (const auto& value : tags.value("models").toArray()) {
            const auto model = value.toObject();
            const auto name = model.value("name").toString();
            auto score = visionRank(name);
            if (!score || model.value("size").toInteger() > 13LL * 1024 * 1024 * 1024
                || model.value("digest").toString().isEmpty() || !model.value("remote_host").toString().isEmpty()) continue;
            if (name == requestedModel) score += 10;
            if (score > rank) { rank = score; port = candidate; result.model = name; }
        }
    }
    if (!port) return fail("Start Ollama with a local Qwen3-VL or Qwen2.5-VL model to analyze the reference video.");

    job.setProgressValue(1);
    QList<QImage> frames;
    // Include early word changes and later examples, with individual frames rather than a dense contact sheet.
    for (const auto fraction : {.025, .065, .12, .22, .42, .68}) {
        const auto seconds = qMin(duration - .1, duration * fraction);
        const auto bytes = process(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-ss",
            QString::number(seconds, 'f', 3), "-protocol_whitelist", "file", "-i", path,
            "-map", "0:V:0", "-frames:v", "1", "-vf", "scale=1024:1024:force_original_aspect_ratio=decrease",
            "-f", "image2pipe", "-c:v", "mjpeg", "pipe:1"}, job);
        const auto image = QImage::fromData(bytes);
        if (image.isNull()) return fail(job.isCanceled() ? "Cancelled." : "Could not sample the reference video frames.");
        frames.append(image);
    }
    result.frames = frames.size();
    job.setProgressValue(2);
    const QJsonObject schema{{"type", "object"}, {"additionalProperties", false},
        {"required", QJsonArray{"textVisible", "fontCategory", "uppercase", "blend", "animation", "layouts", "confidence", "evidence"}},
        {"properties", QJsonObject{
            {"textVisible", QJsonObject{{"type", "boolean"}}},
            {"fontCategory", enumeration({"serif", "sans", "mono", "unknown"})},
            {"uppercase", QJsonObject{{"type", "boolean"}}},
            {"blend", enumeration({"normal", "difference"})},
            {"animation", enumeration({"none", "fade", "pop", "rise"})},
            {"layouts", layoutsSchema()}, {"confidence", number(0, 1)},
            {"evidence", QJsonObject{{"type", "string"}, {"maxLength", 500}}}}}};
    const auto prompt = QString("Analyze the LYRIC TYPOGRAPHY in this reference edit, not gameplay HUD, watermarks or logos. "
        "The TOP panel is one complete video frame. The BOTTOM panel enlarges its central lettering. "
        "Use only the TOP full frame to measure text position and size; use the bottom crop to inspect letter strokes. "
        "Serif letters have feet, wedges or thin finishing strokes; inspect the crop before choosing sans. "
        "Report uppercase only if the lyric lettering is uppercase. Difference blend means the letters' fill reacts to the "
        "underlying image, including inverted or contrasting colors INSIDE letter shapes; it is not an outline. "
        "For simple solid white letters use normal. Do not invent motion from different words or camera movement. "
        "Choose none for hard word changes or when motion cannot be established from samples. "
        "Return exactly one layout for the lyric visible in this frame: x/y is the lyric center offset from image center divided by full width/height "
        "(center=0,0, positive right/down); size is approximate FONT PIXELS at 1080 output height, 24-280. "
        "Do not transcribe lyrics. If no readable lyric text, use textVisible=false and low confidence. "
        "Use confidence below 0.6 for ambiguous typography. Summarize concrete visible evidence. "
        "Return only JSON matching this schema: %1").arg(QString::fromUtf8(QJsonDocument(schema).toJson(QJsonDocument::Compact)));
    QMap<QString, int> fonts;
    QJsonArray layouts;
    QStringList evidence;
    int upper = 0, difference = 0;
    for (int index = 0; index < frames.size(); ++index) {
        if (job.isCanceled()) return fail("Cancelled.");
        job.setProgressValue(index + 2);
        const auto& frame = frames.at(index);
        const auto crop = frame.copy(frame.width() / 5, frame.height() / 4,
            frame.width() * 3 / 5, frame.height() / 2).scaledToWidth(frame.width(), Qt::SmoothTransformation);
        QImage panel(frame.width(), frame.height() + crop.height() + 48, QImage::Format_RGB32);
        panel.fill(Qt::black);
        QPainter painter(&panel);
        painter.drawImage(0, 0, frame);
        painter.drawImage(0, frame.height() + 48, crop);
        painter.end();
        const QJsonObject body{{"model", result.model}, {"stream", false}, {"think", false},
            {"keep_alive", index + 1 == frames.size() ? 0 : 120},
            {"format", schema}, {"options", QJsonObject{{"temperature", 0}, {"num_predict", 700}, {"num_ctx", 8192}}},
            {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt}, {"images", QJsonArray{encoded(panel)}}}}}};
        const auto response = request(network, port, "chat", &body, job, 90000);
        const auto observed = QJsonDocument::fromJson(response.value("message").toObject().value("content").toString().toUtf8()).object();
        result.observations.append(observed);
        const auto confidence = observed.value("confidence").toDouble();
        const auto category = observed.value("fontCategory").toString();
        if (!observed.value("textVisible").toBool() || !std::isfinite(confidence) || confidence < .6 || confidence > 1
            || !QStringList{"serif", "sans", "mono"}.contains(category)) continue;
        const auto candidates = observed.value("layouts").toArray();
        QJsonObject style{{"font", category == "serif" ? "Times New Roman" : category == "mono" ? "Consolas" : "Arial"},
            {"uppercase", observed.value("uppercase")}, {"blend", observed.value("blend")},
            {"animation", "none"}, {"layouts", candidates.isEmpty() ? QJsonArray{} : QJsonArray{candidates.first()}}};
        QString error;
        if (!validateLyricReferenceStyle(style, error)) continue;
        fonts[style.value("font").toString()]++;
        upper += style.value("uppercase").toBool();
        difference += style.value("blend") == "difference";
        layouts.append(candidates.first());
        result.confidence += confidence;
        if (evidence.size() < 2) evidence.append(observed.value("evidence").toString().left(220));
    }
    if (job.isCanceled()) return fail("Cancelled.");
    if (layouts.size() < 2)
        return fail("The local model could not confidently identify the lyric style. Try a shorter reference with larger visible text.");
    QString font;
    int votes = 0;
    for (auto it = fonts.cbegin(); it != fonts.cend(); ++it)
        if (it.value() > votes) { font = it.key(); votes = it.value(); }
    if (votes * 2 <= layouts.size()) return fail("Reference frames disagree about the font. Choose a more consistent lyric example.");
    result.confidence /= layouts.size();
    result.evidence = evidence.join(" ").left(500);
    // Sparse still frames establish appearance, not animation timing. Use hard word changes rather than inventing motion.
    result.style = {{"font", font}, {"uppercase", upper * 2 >= layouts.size()},
        {"blend", difference * 2 >= layouts.size() ? "difference" : "normal"}, {"animation", "none"}, {"layouts", layouts}};
    if (!validateLyricReferenceStyle(result.style, result.error)) result.style = {};
    job.setProgressValue(8);
    return result;
}

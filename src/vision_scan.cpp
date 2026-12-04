#include "vision_scan.h"
#include "ollama_request.h"
#include "storage_paths.h"
#include "video_export.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>
#include <iterator>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
QByteArray jpegBytes(const QImage& image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!image.isNull() && buffer.open(QIODevice::WriteOnly))
        image.save(&buffer, "JPEG", 86);
    return bytes;
}

QString referenceComparison(const QString& encoded, const QJsonArray& references)
{
    const auto video = QImage::fromData(QByteArray::fromBase64(encoded.toLatin1()));
    if (video.isNull())
        return {};
    constexpr int labelHeight = 34;
    constexpr int referenceWidth = 232;
    QImage comparison(video.width() + referenceWidth + 8, video.height() + labelHeight, QImage::Format_RGB32);
    comparison.fill(QColor("#131921"));
    {
        QPainter painter(&comparison);
        painter.setPen(Qt::white);
        QFont font = painter.font();
        font.setPixelSize(19);
        font.setWeight(QFont::DemiBold);
        painter.setFont(font);
        painter.drawText(QRect(0, 0, video.width(), labelHeight), Qt::AlignCenter, "VIDEO FRAME");
        const auto x = video.width() + 8;
        painter.drawText(QRect(x, 0, referenceWidth, labelHeight), Qt::AlignCenter, "REFERENCE ONLY");
        painter.drawImage(0, labelHeight, video);
        const auto slot = video.height() / int(references.size());
        for (qsizetype i = 0; i < references.size(); ++i) {
            const auto picture = QImage::fromData(QByteArray::fromBase64(references.at(i).toString().toLatin1()))
                .scaled(referenceWidth, slot, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            painter.drawImage(x + (referenceWidth - picture.width()) / 2,
                labelHeight + int(i) * slot + (slot - picture.height()) / 2, picture);
        }
    }
    return QString::fromLatin1(jpegBytes(comparison).toBase64());
}

QString visibleCondition(const QString& prompt)
{
    static const QRegularExpression editPrefix(
        R"(^.*?\b(?:showing|containing|featuring)\s+(.+)$)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression contrast(
        R"(\s+(?:rather than|instead of|as opposed to)\s+.+$)", QRegularExpression::CaseInsensitiveOption);
    const auto match = editPrefix.match(prompt.simplified());
    return match.hasMatch() ? match.captured(1).remove(contrast).trimmed() : prompt;
}

bool gameplayAction(const QString& text)
{
    static const QRegularExpression action(
        R"(\b(plung(?:e[sd]?|ing)|jump(?:s|ed|ing)?|dodge[sd]?|land(?:s|ed|ing)?|impacts?|hits?|combat animations?|attacks?|burst|combo)\b)",
        QRegularExpression::CaseInsensitiveOption);
    return action.match(text).hasMatch();
}
}

VisualIntent visualIntent(const QString& instruction)
{
    const auto command = instruction.simplified().toLower();
    static const QRegularExpression visual(
        R"(\b(varesa|character|scene|footage|video|frames?|visual|visible|appears?|on screen|on-screen|pink hair|pink-haired|plunges?|costume|outfit|environment|reference image)\b)");
    static const QRegularExpression keep(
        R"(\b(?:(?:keep|retain|leave)\s+only|(?:remove|delete|discard|cut|drop)\b.{0,100}\b(?:except|without|where.{0,45}(?:isn't|doesn't|is not|does not)))\b)");
    static const QRegularExpression inspect(R"(\b(analy[sz]e|inspect|watch|describe|identify|recognize|find|where|when|show|look)\b)");
    const bool action = gameplayAction(command);
    if (!visual.match(command).hasMatch() && !action)
        return VisualIntent::None;
    if (action && command.contains("beat") && inspect.match(command).hasMatch()
        && (command.contains("slow") || command.contains("ramp")))
        return VisualIntent::RampAction;
    if (keep.match(command).hasMatch())
        return VisualIntent::KeepMatches;
    if (!inspect.match(command).hasMatch())
        return VisualIntent::None;
    return action ? VisualIntent::InspectAction : VisualIntent::Inspect;
}

QJsonArray confirmedVisualKeepRanges(const EditClip& clip, const QJsonArray& observations)
{
    QJsonArray retained;
    bool present = false;
    bool absent = false;
    qint64 cursor = clip.startMs;
    for (const auto& value : observations) {
        const auto span = value.toObject();
        const auto start = span.value("startMs").toInteger(-1);
        const auto end = span.value("endMs").toInteger(-1);
        const auto state = span.value("state").toString();
        if (start != cursor || end <= start || end > clip.endMs
            || (state != "present" && state != "absent" && state != "uncertain"))
            return {};
        cursor = end;
        present |= state == "present";
        if (state == "absent" && end - start >= 150) {
            absent = true;
            continue;
        }
        const auto in = clip.timelineStartMs + qRound64(clip.localTimeForSource(start));
        const auto out = clip.timelineStartMs + qRound64(clip.localTimeForSource(end));
        if (!retained.isEmpty() && retained.last().toObject().value("endMs").toInteger() == in) {
            auto previous = retained.last().toObject();
            previous.insert("endMs", out);
            retained.replace(retained.size() - 1, previous);
        } else {
            retained.append(QJsonObject{{"startMs", in}, {"endMs", out}});
        }
    }
    return present && absent && cursor == clip.endMs ? retained : QJsonArray{};
}

VisionScan::VisionScan(QObject* parent) : QObject(parent)
{
    network.setProxy(QNetworkProxy::NoProxy);
#ifdef Q_OS_WIN
    extractor.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    connect(&extractor, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            emit failed("Could not start the frame decoder.");
    });
    connect(&extractor, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
        const auto image = extractor.readAllStandardOutput();
        if (code != 0 || exit != QProcess::NormalExit || image.isEmpty()) {
            observations.insert(current, {"uncertain", "A video frame could not be decoded."});
            QTimer::singleShot(0, this, &VisionScan::next);
        } else {
            frames.append(QString::fromLatin1(image.toBase64()));
            QTimer::singleShot(0, this, &VisionScan::extractNextFrame);
        }
    });
}

VisionScan::~VisionScan()
{
    extractor.disconnect(this);
    if (extractor.state() != QProcess::NotRunning) {
        extractor.kill();
        extractor.waitForFinished(500);
    }
}

void VisionScan::start(const EditClip& clip, const QString& prompt, const QStringList& references,
    const QString& preferredModel, int preferredPort, bool describesScene)
{
    source = clip;
    const auto intent = visualIntent(prompt);
    instruction = intent == VisualIntent::KeepMatches ? visibleCondition(prompt) : prompt;
    temporal = gameplayAction(instruction) && !describesScene;
    if (intent == VisualIntent::RampAction) {
        static const QRegularExpression editingClause(
            R"(\s+(?:and|then)\s+(?:slow|ramp|align)\b.*$)", QRegularExpression::CaseInsensitiveOption);
        instruction.remove(editingClause);
    }
    static const QRegularExpression character(
        R"(\b(varesa|character|pink[- ]haired|outfit|costume|reference image)\b)", QRegularExpression::CaseInsensitiveOption);
    characterComparison = character.match(instruction).hasMatch();
    sceneDescription = describesScene;
    if (preferredModel == "qwen2.5vl:7b" || preferredModel == "qwen2.5vl:3b")
        requestedModel = preferredModel;
    media = resolveCazyAsset(clip.path, cazyStorageConfig());
    if (VideoExport::ffmpegExecutable().isEmpty() || !QFileInfo(media).isFile() || source.endMs - source.startMs < 300) {
        emit failed("Select a readable video clip with at least 300 ms of source material.");
        return;
    }
    for (const auto& path : references) {
        const QFileInfo file(path);
        if (!file.isFile() || file.size() > 25 * 1024 * 1024)
            continue;
        QImageReader reader(path);
        const auto size = reader.size();
        if (!size.isValid())
            continue;
        reader.setAutoTransform(true);
        if (qMax(size.width(), size.height()) > 512)
            reader.setScaledSize(size.scaled(512, 512, Qt::KeepAspectRatio));
        const auto bytes = jpegBytes(reader.read());
        if (!bytes.isEmpty())
            referenceImages.append(QString::fromLatin1(bytes.toBase64()));
        if (referenceImages.size() == 2)
            break;
    }
    stride = qMax<qint64>(temporal ? 600 : 1000, (source.endMs - source.startMs + 59) / 60);
    for (qint64 time = source.startMs + qMin<qint64>(125, stride / 2); time < source.endMs - 100; time += stride)
        queue.enqueue(time);
    if (queue.isEmpty() || queue.last() != source.endMs - 100)
        queue.enqueue(source.endMs - 100);
    auto ports = cazyOllamaPorts();
    if (!requestedModel.isEmpty() && ports.removeOne(preferredPort))
        ports.prepend(preferredPort);
    discover(ports);
}

void VisionScan::discover(const QList<int>& ports)
{
    if (ports.isEmpty()) {
        emit failed("Install the local Qwen2.5-VL 7B vision model in Ollama to inspect footage.");
        return;
    }
    const int candidate = ports.first();
    emit activity("Locating the local vision model…");
    auto* reply = network.get(cazyOllamaRequest(candidate, "tags", 2500));
    connect(reply, &QNetworkReply::finished, this, [this, reply, ports, candidate] {
        const auto entries = QJsonDocument::fromJson(reply->readAll()).object().value("models").toArray();
        const bool ok = reply->error() == QNetworkReply::NoError;
        reply->deleteLater();
        if (ok)
            for (const auto& entry : entries) {
                const auto item = entry.toObject();
                const auto name = item.value("name").toString();
                const auto checksum = item.value("digest").toString();
                if ((name != "qwen2.5vl:7b" && name != "qwen2.5vl:3b")
                    || checksum.isEmpty() || !item.value("remote_host").toString().isEmpty())
                    continue;
                if (model.isEmpty() || name == requestedModel || (model != requestedModel && name.endsWith(":7b"))) {
                    model = name;
                    digest = checksum;
                }
            }
        if (model.isEmpty()) {
            discover(ports.mid(1));
            return;
        }
        port = candidate;
        const QFileInfo file(media);
        const QJsonArray fingerprint{"vision-scan-v5", file.canonicalFilePath(), file.size(),
            file.lastModified().toMSecsSinceEpoch(), model, digest, instruction, sceneDescription, referenceImages,
            temporal, temporal ? source.startMs : 0, temporal ? source.endMs : 0, characterComparison};
        const auto key = QCryptographicHash::hash(QJsonDocument(fingerprint).toJson(QJsonDocument::Compact),
            QCryptographicHash::Sha256).toHex();
        const auto directory = QDir(cazyCacheDirectory()).filePath("Vision/" + QString::fromLatin1(key));
        if (QDir().mkpath(directory))
            cache = directory;
        next();
    });
}

QString VisionScan::cachedSample() const
{
    return cache.isEmpty() ? QString{} : QDir(cache).filePath(QString::number(current) + ".json");
}

void VisionScan::next()
{
    if (queue.isEmpty() && refined < 60 && observations.size() >= 2) {
        for (auto previous = observations.cbegin(), now = std::next(previous); now != observations.cend(); ++previous, ++now) {
            if (now.key() - previous.key() > (temporal ? 240 : 350) && now->state != previous->state) {
                queue.enqueue((now.key() + previous.key()) / 2);
                ++refined;
                break;
            }
        }
    }
    if (queue.isEmpty()) {
        finish();
        return;
    }
    current = queue.dequeue();
    frames = {};
    times = {current};
    if (temporal) {
        const auto before = qMax(source.startMs, current - 220);
        const auto after = qMin(source.endMs - 30, current + 220);
        if (current - before >= 80)
            times.prepend(before);
        if (after - current >= 80)
            times.append(after);
    }
    QFile stored(cachedSample());
    if (stored.open(QIODevice::ReadOnly) && stored.size() < 4096
        && accept(QJsonDocument::fromJson(stored.readAll()).object())) {
        QTimer::singleShot(0, this, &VisionScan::next);
        return;
    }
    emit activity(QString("Inspecting %1 at %2 seconds with %3…")
        .arg(temporal ? QString("gameplay motion") : QString("frame %1").arg(observations.size() + 1))
        .arg(current / 1000.0, 0, 'f', 2).arg(model));
    extractNextFrame();
}

void VisionScan::extractNextFrame()
{
    if (frames.size() == times.size()) {
        classify();
        return;
    }
    const auto at = times.at(frames.size());
    const auto size = temporal ? 448 : characterComparison ? 768 : 512;
    extractor.start(VideoExport::ffmpegExecutable(),
        {"-nostdin", "-v", "error", "-ss", QString::number(at / 1000.0, 'f', 3), "-protocol_whitelist", "file", "-i", media,
         "-map", "0:v:0", "-frames:v", "1", "-vf", QString("scale=w=%1:h=%1:force_original_aspect_ratio=decrease").arg(size),
         "-f", "image2pipe", "-c:v", "mjpeg", "-q:v", "3", "pipe:1"});
}

bool VisionScan::accept(const QJsonObject& result)
{
    const auto state = result.value("state").toString();
    if (state != "present" && state != "absent" && state != "uncertain")
        return false;
    if (!referenceImages.isEmpty() && !temporal && state == "present" && result.value("evidencePanel") != "video")
        return false;
    qint64 event = -1;
    if (temporal) {
        const auto frame = result.value("eventFrame").toInt(-2);
        if (frame < -1 || frame >= times.size() || (state == "present" && frame < 0))
            return false;
        if (state == "present")
            event = times.at(frame);
    }
    observations.insert(current, {state, result.value("description").toString().left(240), event});
    return true;
}

void VisionScan::classify()
{
    const bool compare = !referenceImages.isEmpty() && !temporal;
    QJsonArray images;
    QString carrier;
    if (compare) {
        const auto image = referenceComparison(frames.first().toString(), referenceImages);
        if (image.isEmpty()) {
            observations.insert(current, {"uncertain", "Could not prepare the visual comparison."});
            next();
            return;
        }
        images.append(image);
        carrier = "The single comparison image has a wide LEFT panel labeled VIDEO FRAME and a narrow RIGHT panel labeled "
            "REFERENCE ONLY. Classify ONLY the LEFT panel. The RIGHT panel is the example identity and never shows what happened in the video. "
            "Return evidencePanel=video only when the matching character's actual body or face is visible on the LEFT. "
            "For a loading screen, transition card, empty arena, or different character on the LEFT, return absent and evidencePanel=none. ";
    } else {
        images = referenceImages;
        for (const auto& frame : frames)
            images.append(frame);
        if (!referenceImages.isEmpty())
            carrier = QString("The first %1 images are identity references only. Never count a reference as video evidence. ").arg(referenceImages.size());
    }
    const auto describe = sceneDescription ? QString(" Describe the visible scene and action requested by the user. Return present for a readable scene and uncertain otherwise. ")
        : QString(" Check the criterion in the single still image. Return present if it visibly matches, absent if it clearly "
        "does not match, and uncertain only if it is genuinely ambiguous or unreadable. A static screen or a game interface "
        "can count as a match. Describe the evidence briefly without inventing identities or timestamps. ");
    QString prompt = carrier;
    if (temporal) {
        QStringList timestamps;
        for (qsizetype i = 0; i < times.size(); ++i)
            timestamps.append(QString("frame %1 at %2 seconds").arg(i).arg(times.at(i) / 1000.0, 0, 'f', 3));
        prompt += "The video frames are ordered oldest to newest: " + timestamps.join(", ") + ". "
            "Compare the actor's pose, position, and contact or visible response across the frames. "
            "An existing particle flash, floating number, airborne pose, or HUD icon alone does not establish a new attack or impact. "
            "For a visible matching event, return present and set eventFrame to the zero-based video frame showing the closest visible moment. "
            "Return absent for clearly different action and uncertain for obscured motion, a cut, or insufficient evidence. "
            "For absent and uncertain use -1. Describe what changed and give concrete visible evidence. ";
    } else {
        prompt += (compare ? QString("Describe only the LEFT panel. ") : QString("The last image is the current video frame. ")) + describe;
    }
    if (characterComparison || !referenceImages.isEmpty())
        prompt += "For identity, look for the actual character in the scene. Ignore portraits, nameplates, party HUD and unrelated characters. "
            "Use visible hair, outfit and silhouette. An occluded or tiny subject is uncertain. A name alone is insufficient evidence. ";
    prompt += "Criterion: " + instruction;
    QJsonObject fields{
            {"state", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"present", "absent", "uncertain"}}}},
            {"description", QJsonObject{{"type", "string"}}}};
    QJsonArray required{"state", "description"};
    if (compare) {
        fields.insert("evidencePanel", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"video", "none"}}});
        required.append("evidencePanel");
    }
    if (temporal) {
        fields.insert("eventFrame", QJsonObject{{"type", "integer"}, {"minimum", -1}, {"maximum", times.size() - 1}});
        required.append("eventFrame");
    }
    const QJsonObject schema{{"type", "object"}, {"required", required},
        {"additionalProperties", false}, {"properties", fields}};
    const QJsonObject request{{"model", model}, {"stream", false}, {"format", schema}, {"keep_alive", "2m"},
        {"options", QJsonObject{{"temperature", 0}, {"num_ctx", temporal ? 6144 : 4096}, {"num_predict", 160}}},
        {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt}, {"images", images}}}}};
    auto* reply = network.post(cazyOllamaRequest(port, "chat", 90000), QJsonDocument(request).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const auto body = QJsonDocument::fromJson(reply->readAll()).object();
        const bool okay = reply->error() == QNetworkReply::NoError;
        const auto detail = body.value("error").toString(reply->errorString());
        reply->deleteLater();
        if (!okay) {
            emit failed("Local visual analysis failed: " + detail.left(360));
            return;
        }
        const auto content = body.value("message").toObject().value("content").toString();
        const auto result = QJsonDocument::fromJson(content.toUtf8()).object();
        if (accept(result)) {
            if (!cache.isEmpty()) {
                QSaveFile stored(cachedSample());
                if (stored.open(QIODevice::WriteOnly)) {
                    stored.write(QJsonDocument(result).toJson(QJsonDocument::Compact));
                    stored.commit();
                }
            }
        } else {
            observations.insert(current, {"uncertain", "The model did not return a usable visual label."});
        }
        next();
    });
}

void VisionScan::finish()
{
    QJsonArray intervals;
    QMap<qint64, QString> candidates;
    QStringList examples;
    QString firstUncertain;
    auto sourceStart = source.startMs;
    QString state;
    for (auto sample = observations.cbegin(); sample != observations.cend(); ++sample) {
        const auto next = std::next(sample);
        const auto boundary = next == observations.cend() ? source.endMs : (sample.key() + next.key()) / 2;
        if (sample->state != state) {
            state = sample->state;
            intervals.append(QJsonObject{{"state", state}, {"startMs", sourceStart}, {"endMs", boundary}});
        } else {
            auto interval = intervals.last().toObject();
            interval.insert("endMs", boundary);
            intervals.replace(intervals.size() - 1, interval);
        }
        if (sample->state == "present" && !sample->description.isEmpty() && examples.size() < 4)
            examples.append(sample->description);
        if (sample->eventMs >= 0)
            candidates.insert(sample->eventMs, sample->description);
        if (sample->state == "uncertain" && firstUncertain.isEmpty())
            firstUncertain = sample->description;
        sourceStart = boundary;
    }
    QJsonArray events;
    qint64 last = -1000;
    for (auto event = candidates.cbegin(); event != candidates.cend(); ++event) {
        if (event.key() - last < 350)
            continue;
        events.append(QJsonObject{{"sourceMs", event.key()}, {"evidence", event.value()}});
        last = event.key();
    }
    emit evaluated(intervals, int(observations.size()), stride,
        examples.isEmpty() ? firstUncertain : examples.join(" "), events);
}

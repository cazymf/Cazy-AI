#include "vision_scan.h"
#include "ollama_request.h"
#include "storage_paths.h"
#include "video_export.h"
#include "studio_fx.h"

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
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <iterator>
#include <algorithm>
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
        R"(\b(plung(?:e[sd]?|ing)|jump(?:s|ed|ing)?|dodge[sd]?|land(?:s|ed|ing)?|impacts?|hits?|combat|fights?|damage|attacks?|burst|combo)\b)",
        QRegularExpression::CaseInsensitiveOption);
    return action.match(text).hasMatch();
}

int visionRank(const QString& name)
{
    if (name == "qwen3-vl:8b" || name == "qwen3-vl:8b-instruct") return 4;
    if (name == "qwen2.5vl:7b") return 3;
    if (name == "qwen3-vl:4b" || name == "qwen3-vl:4b-instruct") return 2;
    if (name == "qwen2.5vl:3b") return 1;
    return 0;
}

QString localOcr()
{
    const auto managed = QDir(cazyStorageConfig().primary).filePath("Dependencies/Tesseract/tesseract.exe");
    const auto program = QDir(qEnvironmentVariable("ProgramFiles")).filePath("Tesseract-OCR/tesseract.exe");
    for (const auto& path : {managed, program})
        if (QDir::isAbsolutePath(path) && QFileInfo(path).isFile())
            return path;
    return QStandardPaths::findExecutable("tesseract");
}

QStringList partyNames(const QJsonArray& array)
{
    QStringList names;
    for (const auto& value : array)
        if (const auto name = value.toString().simplified(); !name.isEmpty() && name.size() <= 45)
            names.append(name);
    names.removeDuplicates();
    return names;
}

int sharedNames(const QStringList& a, const QStringList& b)
{
    return int(std::count_if(a.cbegin(), a.cend(), [&b](const auto& name) {
        return b.contains(name, Qt::CaseInsensitive);
    }));
}

QJsonArray partyIntervals(const EditClip& clip, const QJsonArray& readings, const QString& target)
{
    QJsonArray result;
    QStringList active;
    QStringList pending;
    qint64 cursor = clip.startMs;
    qint64 pendingAt = 0;
    qint64 lastSeen = clip.startMs;
    const auto emitInterval = [&](qint64 end, const QStringList& names) {
        if (end <= cursor)
            return;
        const auto state = target.isEmpty() ? "uncertain"
            : names.contains(target, Qt::CaseInsensitive) ? "present" : names.size() == 4 ? "absent" : "uncertain";
        result.append(QJsonObject{{"state", state}, {"startMs", cursor}, {"endMs", end},
            {"party", QJsonArray::fromStringList(names)}});
        cursor = end;
    };
    for (const auto& value : readings) {
        const auto entry = value.toObject();
        auto names = partyNames(entry.value("party").toArray());
        const auto at = entry.value("ms").toInteger(-1);
        if (names.size() < 3 || at < cursor || at >= clip.endMs)
            continue;
        if (!active.isEmpty() && sharedNames(active, names) >= 2) {
            if (names.size() > active.size() || (!target.isEmpty() && names.contains(target, Qt::CaseInsensitive)
                && !active.contains(target, Qt::CaseInsensitive)))
                active = names;
            lastSeen = at;
            pending.clear();
            continue;
        }
        if (!active.isEmpty() && names.size() < 4) {
            // A cropped HUD can omit a member. Only a complete new roster can end a confirmed party.
            continue;
        }
        if (pending.isEmpty() || at - pendingAt > 4500 || sharedNames(pending, names) < 2) {
            pending = names;
            pendingAt = at;
            continue;
        }
        if (!active.isEmpty() && pendingAt - lastSeen > 1800) {
            emitInterval(qMin(pendingAt, lastSeen + 900), active);
            emitInterval(pendingAt, {});
        } else {
            emitInterval(pendingAt, active);
        }
        active = pending.size() > names.size() ? pending : names;
        if (pending.contains(target, Qt::CaseInsensitive) && !active.contains(target, Qt::CaseInsensitive))
            active = pending;
        lastSeen = at;
        pending.clear();
    }
    emitInterval(clip.endMs, active);
    return result;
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
    const bool party = command.contains("party") || command.contains("chamber") || command.contains("rotation");
    if (party && (keep.match(command).hasMatch() || command.startsWith("keep ")))
        return VisualIntent::KeepParty;
    if (party && !action && inspect.match(command).hasMatch())
        return VisualIntent::InspectParty;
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
    evidenceWorker.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    connect(&evidenceWorker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finishEvidenceScan();
    });
    connect(&evidenceWorker, &QProcess::finished, this, [this] { finishEvidenceScan(); });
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
    evidenceWorker.disconnect(this);
    if (evidenceWorker.state() != QProcess::NotRunning) {
        evidenceWorker.kill();
        evidenceWorker.waitForFinished(500);
    }
    extractor.disconnect(this);
    if (extractor.state() != QProcess::NotRunning) {
        extractor.kill();
        extractor.waitForFinished(500);
    }
}

void VisionScan::start(const EditClip& clip, const QString& prompt, const QStringList& references,
    const QString& preferredModel, int selectedPort, bool describesScene, int quality, const QJsonArray& confirmedPartyContext)
{
    source = clip;
    const auto intent = visualIntent(prompt);
    profile = qBound(0, quality, 3);
    preferredPort = selectedPort;
    partyOnly = intent == VisualIntent::InspectParty || intent == VisualIntent::KeepParty;
    partyRequested = partyOnly || gameplayAction(prompt);
    parties = confirmedPartyContext;
    if (prompt.contains("Varesa", Qt::CaseInsensitive)) {
        partyTarget = "Varesa";
    } else {
        static const QRegularExpression namedParty(R"(\b([A-Z][\p{L}]+)(?:'s|’s)\s+party\b)");
        partyTarget = namedParty.match(prompt).captured(1);
    }
    instruction = intent == VisualIntent::KeepMatches ? visibleCondition(prompt) : prompt;
    temporal = gameplayAction(instruction) && !describesScene && !partyOnly;
    if (intent == VisualIntent::RampAction) {
        static const QRegularExpression editingClause(
            R"(\s+(?:and|then)\s+(?:slow|ramp|align)\b.*$)", QRegularExpression::CaseInsensitiveOption);
        instruction.remove(editingClause);
    }
    static const QRegularExpression character(
        R"(\b(varesa|character|pink[- ]haired|outfit|costume|reference image)\b)", QRegularExpression::CaseInsensitiveOption);
    characterComparison = character.match(instruction).hasMatch();
    sceneDescription = describesScene;
    if (visionRank(preferredModel))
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
    if (partyRequested || temporal)
        startEvidenceScan();
    else
        populateQueue();
}

void VisionScan::startEvidenceScan()
{
    const auto python = studioMotionPython();
    const auto ocr = localOcr();
    if (python.isEmpty() || (partyOnly && ocr.isEmpty())) {
        if (partyOnly)
            emit failed("Party review needs the local OpenCV runtime and English Tesseract OCR.");
        else
            populateQueue();
        return;
    }
    auto scratch = cazyTempDirectory();
    if (scratch.isEmpty())
        scratch = QDir::tempPath();
    evidenceDirectory = std::make_unique<QTemporaryDir>(QDir(scratch).filePath("cazy-evidence-XXXXXX"));
    const QJsonObject task{{"ffmpeg", VideoExport::ffmpegExecutable()}, {"ffprobe", VideoExport::ffprobeExecutable()}, {"source", media},
        {"start", source.startMs}, {"end", source.endMs}, {"profile", profile},
        {"actions", temporal}, {"ocr", ocr}};
    QFile request(evidenceDirectory->filePath("request.json"));
    const auto data = QJsonDocument(task).toJson(QJsonDocument::Compact);
    if (!evidenceDirectory->isValid() || !QFile::copy(":/copilot/scan_gameplay.py", evidenceDirectory->filePath("scan_gameplay.py"))
        || !request.open(QIODevice::WriteOnly) || request.write(data) != data.size() || !request.flush()) {
        if (partyOnly)
            emit failed("Could not prepare the local party analysis.");
        else
            populateQueue();
        return;
    }
    request.close();
    emit activity("Scanning the entire requested source range for motion and party HUD evidence…");
    evidenceWorker.setWorkingDirectory(evidenceDirectory->path());
    evidenceWorker.start(python, {"-I", "scan_gameplay.py", "request.json"});
}

void VisionScan::finishEvidenceScan()
{
    const auto data = QJsonDocument::fromJson(evidenceWorker.readAllStandardOutput()).object();
    if (!data.contains("hud")) {
        if (partyOnly) {
            emit failed("The local HUD analysis did not finish. Verify the OpenCV and Tesseract installations.");
            return;
        }
        evidenceSummary = "Motion/HUD preanalysis was unavailable. ";
        populateQueue();
        return;
    }
    const auto readings = data.value("hud").toArray();
    sourceFrameRate = qBound(1, data.value("sourceFps").toInt(120), 240);
    const auto detectedParties = partyIntervals(source, readings, partyTarget);
    if (partyOnly) {
        parties = detectedParties;
    } else {
        auto earlier = parties;
        parties = detectedParties;
        for (const auto& entry : earlier)
            parties.append(entry);
    }
    for (const auto& value : data.value("motion").toArray()) {
        const auto candidate = value.toObject();
        const auto time = candidate.value("ms").toInteger(-1);
        if (time >= source.startMs && time < source.endMs)
            motion.insert(time, candidate);
    }
    evidenceSummary = QString("Scanned %1 motion frames and obtained %2 readable HUD samples over the requested %3 seconds. ")
        .arg(data.value("motionFrames").toInt()).arg(readings.size()).arg((source.endMs - source.startMs) / 1000.0, 0, 'f', 2);
    if (partyOnly) {
        emit evaluated(parties, int(readings.size()), profile >= 2 ? 500 : 1000, evidenceSummary.trimmed(), {});
        return;
    }
    populateQueue();
}

void VisionScan::populateQueue()
{
    constexpr qint64 gaps[]{1250, 850, 550, 350};
    const auto duration = source.endMs - source.startMs;
    stride = qMax(gaps[profile], duration / (temporal && !motion.isEmpty() ? 18 : 60));
    QSet<qint64> scheduled;
    for (qint64 time = source.startMs + qMin<qint64>(125, stride / 2); time < source.endMs - 100; time += stride)
        scheduled.insert(time);
    scheduled.insert(source.endMs - 100);
    const auto motionStride = qMax<qsizetype>(1, (motion.size() + 54) / 55);
    qsizetype index = 0;
    for (auto candidate = motion.cbegin(); candidate != motion.cend(); ++candidate, ++index)
        if (index % motionStride == 0)
            scheduled.insert(candidate.key());
    auto ordered = scheduled.values();
    std::sort(ordered.begin(), ordered.end());
    for (const auto position : ordered)
        queue.enqueue(position);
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
                if (!visionRank(name) || item.value("size").toInteger() > 13LL * 1024 * 1024 * 1024
                    || checksum.isEmpty() || !item.value("remote_host").toString().isEmpty())
                    continue;
                if (model.isEmpty() || name == requestedModel || (model != requestedModel && visionRank(name) > visionRank(model))) {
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
        const QJsonArray fingerprint{"vision-scan-v8", file.canonicalFilePath(), file.size(),
            file.lastModified().toMSecsSinceEpoch(), model, digest, instruction, sceneDescription, referenceImages,
            temporal, temporal ? source.startMs : 0, temporal ? source.endMs : 0, characterComparison, profile, parties};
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
        constexpr qint64 neighborhood[]{260, 190, 105, 55};
        const auto gap = neighborhood[profile];
        const auto before = qMax(source.startMs, current - gap);
        const auto after = qMin(source.endMs - 9, current + gap);
        if (current - before >= gap / 2)
            times.prepend(before);
        if (after - current >= gap / 2)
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
    constexpr int frameSizes[]{448, 640, 896, 1280};
    const auto size = qMax(frameSizes[profile], characterComparison && profile > 0 ? 768 : 0);
    extractor.start(VideoExport::ffmpegExecutable(),
        {"-nostdin", "-v", "error", "-ss", QString::number(at / 1000.0, 'f', 3), "-protocol_whitelist", "file", "-i", media,
         "-map", "0:v:0", "-frames:v", "1", "-vf", QString("scale=w=%1:h=%1:force_original_aspect_ratio=decrease").arg(size),
         "-f", "image2pipe", "-c:v", "mjpeg", "-q:v", "3", "pipe:1"});
}

bool VisionScan::accept(const QJsonObject& result)
{
    const auto state = result.value("state").toString();
    if ((state != "present" && state != "absent" && state != "uncertain")
        || result.value("description").toString().trimmed().isEmpty())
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

void VisionScan::classify(int attempt)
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
        const auto sample = motion.value(current);
        if (!sample.isEmpty()) {
            prompt += QString("The motion scan measured flow magnitude %1, vertical movement %2, and luminance change %3. "
                "Use visible evidence to decide whether the requested action occurred. ")
                .arg(sample.value("flow").toDouble(), 0, 'f', 2).arg(sample.value("vertical").toDouble(), 0, 'f', 2)
                .arg(sample.value("flash").toDouble(), 0, 'f', 2);
            const auto numbers = sample.value("numbers").toArray();
            if (!numbers.isEmpty()) {
                QStringList readings;
                for (const auto& value : numbers) {
                    const auto number = value.toObject();
                    readings.append(QString("%1 at %2 seconds").arg(number.value("digits").toString())
                        .arg(number.value("ms").toInteger() / 1000.0, 0, 'f', 3));
                }
                prompt += "Local OCR found possible battlefield damage numbers " + readings.join(", ")
                    + ". Use as supporting evidence only. ";
            }
        }
        for (const auto& value : parties) {
            const auto span = value.toObject();
            if (current >= span.value("startMs").toInteger() && current < span.value("endMs").toInteger()) {
                const auto names = partyNames(span.value("party").toArray());
                if (!names.isEmpty()) {
                    prompt += "The last confirmed HUD party is " + names.join(", ")
                        + ". A burst, hidden HUD or close-up can occur within that same party. ";
                    break;
                }
            }
        }
    } else {
        prompt += (compare ? QString("Describe only the LEFT panel. ") : QString("The last image is the current video frame. ")) + describe;
    }
    if (characterComparison || !referenceImages.isEmpty())
        prompt += "For identity, look for the actual character in the scene. Ignore portraits, nameplates, party HUD and unrelated characters. "
            "Use visible hair, outfit and silhouette. An occluded or tiny subject is uncertain. A name alone is insufficient evidence. ";
    prompt += "Criterion: " + instruction;
    if (attempt)
        prompt += "\nReturn one complete JSON object with state and a short evidence description."
            + (temporal ? QString(" Include integer eventFrame, or -1 for absent or uncertain.") : QString{});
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
    const QJsonObject request{{"model", model}, {"stream", false}, {"format", attempt == 2 ? QJsonValue("json") : QJsonValue(schema)},
        {"keep_alive", "2m"}, {"think", false},
        {"options", QJsonObject{{"temperature", 0}, {"num_ctx", temporal ? (profile > 1 ? 12000 : 8192) : 4096},
            {"num_predict", attempt ? 420 : 240}}},
        {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt}, {"images", images}}}}};
    auto* reply = network.post(cazyOllamaRequest(port, "chat", 90000), QJsonDocument(request).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, attempt] {
        const auto body = QJsonDocument::fromJson(reply->readAll()).object();
        const bool okay = reply->error() == QNetworkReply::NoError;
        const auto detail = body.value("error").toString(reply->errorString());
        reply->deleteLater();
        if (!okay) {
            emit failed("Local visual analysis failed: " + detail.left(360));
            return;
        }
        auto content = body.value("message").toObject().value("content").toString().trimmed();
        const auto fence = QString(3, QChar(96));
        if (content.startsWith(fence) && content.endsWith(fence)) {
            const auto firstLine = content.indexOf('\n');
            if (firstLine >= 0)
                content = content.mid(firstLine + 1, content.size() - firstLine - 4).trimmed();
        }
        auto result = QJsonDocument::fromJson(content.toUtf8()).object();
        if (result.value("eventFrame").isString()) {
            bool ok = false;
            const auto event = result.value("eventFrame").toString().toInt(&ok);
            if (ok)
                result.insert("eventFrame", event);
        }
        if (accept(result)) {
            if (attempt)
                ++recoveredLabels;
            if (!cache.isEmpty()) {
                QSaveFile stored(cachedSample());
                if (stored.open(QIODevice::WriteOnly)) {
                    stored.write(QJsonDocument(result).toJson(QJsonDocument::Compact));
                    stored.commit();
                }
            }
        } else {
            if (attempt < 2) {
                emit activity(QString("Retrying an incomplete vision response at %1 seconds…").arg(current / 1000.0, 0, 'f', 3));
                classify(attempt + 1);
                return;
            }
            ++invalidLabels;
            observations.insert(current, {"uncertain", "Vision could not validate an event label after three attempts."});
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
        events.append(QJsonObject{{"sourceMs", event.key()}, {"evidence", event.value()},
            {"confidence", "likely"}, {"sourceFps", sourceFrameRate}});
        last = event.key();
    }
    if (temporal) {
        for (auto candidate = motion.cbegin(); candidate != motion.cend(); ++candidate) {
            const auto closest = candidates.lowerBound(candidate.key() - 85);
            if ((closest != candidates.cend() && closest.key() <= candidate.key() + 85)
                || !candidate.value().value("refined").toBool())
                continue;
            auto evidence = QString("Motion or brightness peak. Inspect adjacent source frames before confirming.");
            if (!candidate.value().value("numbers").toArray().isEmpty())
                evidence.prepend("Local OCR also found possible damage digits nearby. ");
            events.append(QJsonObject{{"sourceMs", candidate.key()}, {"confidence", "candidate"},
                {"sourceFps", sourceFrameRate},
                {"evidence", evidence}});
        }
    }
    const auto summary = evidenceSummary + (invalidLabels || recoveredLabels
        ? QString("Retry recovered %1 model labels. %2 labels remained unusable. ").arg(recoveredLabels).arg(invalidLabels)
        : QString{}) + (examples.isEmpty() ? firstUncertain : examples.join(" "));
    emit evaluated(intervals, int(observations.size()), stride, summary.trimmed(), events);
}

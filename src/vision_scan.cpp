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
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QNetworkReply>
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
            classify(image);
        }
    });
}

void VisionScan::start(const EditClip& clip, const QString& prompt, const QStringList& references)
{
    source = clip;
    instruction = prompt;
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
    stride = qMax<qint64>(1000, (source.endMs - source.startMs + 59) / 60);
    for (qint64 time = source.startMs + qMin<qint64>(125, stride / 2); time < source.endMs - 100; time += stride)
        queue.enqueue(time);
    if (queue.isEmpty() || queue.last() != source.endMs - 100)
        queue.enqueue(source.endMs - 100);
    discover(cazyOllamaPorts());
}

void VisionScan::discover(const QList<int>& ports)
{
    if (ports.isEmpty()) {
        emit failed("Install the local Qwen2.5-VL 7B vision model in Ollama to inspect footage.");
        return;
    }
    const int candidate = ports.first();
    emit activity("Locating the local vision modelâ€¦");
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
                if (model.isEmpty() || name.endsWith(":7b")) {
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
        const QJsonArray fingerprint{"vision-scan-v1", file.canonicalFilePath(), file.size(),
            file.lastModified().toMSecsSinceEpoch(), model, digest, instruction, referenceImages};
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
            if (now.key() - previous.key() > 350 && now->state != previous->state) {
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
    QFile stored(cachedSample());
    if (stored.open(QIODevice::ReadOnly) && stored.size() < 4096
        && accept(QJsonDocument::fromJson(stored.readAll()).object())) {
        QTimer::singleShot(0, this, &VisionScan::next);
        return;
    }
    emit activity(QString("Inspecting frame %1 at %2 seconds with %3â€¦")
        .arg(observations.size() + 1).arg(current / 1000.0, 0, 'f', 2).arg(model));
    extractor.start(VideoExport::ffmpegExecutable(),
        {"-nostdin", "-v", "error", "-ss", QString::number(current / 1000.0, 'f', 3), "-i", media,
         "-map", "0:v:0", "-frames:v", "1", "-vf", "scale=w=512:h=512:force_original_aspect_ratio=decrease",
         "-f", "image2pipe", "-c:v", "mjpeg", "-q:v", "3", "pipe:1"});
}

bool VisionScan::accept(const QJsonObject& result)
{
    const auto state = result.value("state").toString();
    if (state != "present" && state != "absent" && state != "uncertain")
        return false;
    observations.insert(current, {state, result.value("description").toString().left(240)});
    return true;
}

void VisionScan::classify(const QByteArray& jpeg)
{
    auto images = referenceImages;
    images.append(QString::fromLatin1(jpeg.toBase64()));
    const auto carrier = referenceImages.isEmpty() ? QString("The image is the current video frame.")
        : QString("The first %1 images are reference examples. Classify only the LAST image, the video frame.").arg(referenceImages.size());
    const auto prompt = carrier + " Identify whether the requested subject, action, or visual condition is visible "
        "in that frame. If you cannot identify it reliably, use uncertain. Describe visible evidence briefly; "
        "do not invent character identities, motion between frames, or timestamps. User instruction: " + instruction;
    static const QJsonObject schema{{"type", "object"}, {"required", QJsonArray{"state", "description"}},
        {"additionalProperties", false}, {"properties", QJsonObject{
            {"state", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"present", "absent", "uncertain"}}}},
            {"description", QJsonObject{{"type", "string"}}}}}};
    const QJsonObject request{{"model", model}, {"stream", false}, {"format", schema}, {"keep_alive", "2m"},
        {"options", QJsonObject{{"temperature", 0}, {"num_ctx", 4096}, {"num_predict", 120}}},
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
    QStringList examples;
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
        sourceStart = boundary;
    }
    emit evaluated(intervals, int(observations.size()), stride, examples.join(" "));
}

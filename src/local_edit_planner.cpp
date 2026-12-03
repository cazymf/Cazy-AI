#include "local_edit_planner.h"
#include "creative_tools.h"
#include "edit_project.h"

#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace {
QNetworkRequest localRequest(int port, const QString& route, int timeout)
{
    QNetworkRequest request(QUrl(QString("http://127.0.0.1:%1/api/%2").arg(port).arg(route)));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(timeout);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    return request;
}
}

LocalEditPlanner::LocalEditPlanner(QObject* parent) : QObject(parent)
{
    network.setProxy(QNetworkProxy::NoProxy);
}

void LocalEditPlanner::request(const EditProject& project, int selection, const QString& instruction)
{
    if (instruction.trimmed().isEmpty() || instruction.size() > 4000 || project.clips.isEmpty()) {
        emit failed("Enter an instruction of up to 4,000 characters for a project with clips.");
        return;
    }
    QJsonArray timeline;
    for (int index = 0; index < project.clips.size(); ++index) {
        const auto& clip = project.clips[index];
        timeline.append(QJsonObject{{"clipIndex", index}, {"track", clip.track},
            {"timelineMs", clip.timelineStartMs}, {"durationMs", clip.durationMs()},
            {"inMs", clip.startMs}, {"outMs", clip.endMs}, {"isTitle", clip.isTitle()}});
    }
    const QJsonObject context{{"selected", selection}, {"timeline", timeline},
        {"videoTracks", project.videoTracks}, {"audioTracks", project.audioTracks},
        {"registry", creativeManifest()}};
    const auto serialized = QJsonDocument(context).toJson(QJsonDocument::Compact);
    if (serialized.size() > 24'000) {
        emit failed("This timeline exceeds the current local planning context limit.");
        return;
    }
    discover({11436, 11435, 11434}, serialized, instruction);
}

void LocalEditPlanner::discover(const QList<int>& ports, const QByteArray& context, const QString& instruction)
{
    if (ports.isEmpty()) {
        emit failed("No local Ollama model was found on ports 11436, 11435, or 11434.");
        return;
    }
    const int port = ports.first();
    auto* reply = network.get(localRequest(port, "tags", 2500));
    connect(reply, &QNetworkReply::finished, this, [this, reply, ports, port, context, instruction] {
        const auto available = QJsonDocument::fromJson(reply->readAll()).object().value("models").toArray();
        const auto ok = reply->error() == QNetworkReply::NoError;
        reply->deleteLater();
        const QString preferred = "qwen2.5-coder:7b";
        QString model;
        constexpr qint64 limit = 12LL * 1024 * 1024 * 1024;
        qint64 smallest = limit;
        if (ok) {
            for (const auto& item : available) {
                const auto data = item.toObject();
                const auto name = data.value("name").toString();
                const auto size = data.value("size").toInteger();
                if (name.isEmpty() || name.contains("cloud", Qt::CaseInsensitive)
                    || !data.value("remote_host").toString().isEmpty() || size <= 0 || size > limit)
                    continue;
                if (name == preferred) {
                    model = name;
                    break;
                }
                if (size <= smallest) {
                    model = name;
                    smallest = size;
                }
            }
        }
        if (model.isEmpty()) {
            discover(ports.mid(1), context, instruction);
            return;
        }
        generate(port, model, context, instruction);
    });
}

void LocalEditPlanner::generate(int port, const QString& model, const QByteArray& context, const QString& instruction)
{
    const QJsonObject easing{{"type", "string"}, {"enum", QJsonArray{"linear", "hold", "ease-in", "ease-out", "smoothstep"}}};
    const QJsonObject keyProperties{{"timeMs", QJsonObject{{"type", "integer"}}},
        {"value", QJsonObject{{"type", "number"}}}, {"easing", easing}};
    const QJsonObject key{{"type", "object"}, {"required", QJsonArray{"timeMs", "value"}}, {"properties", keyProperties}};
    const QJsonObject actionProperties{{"tool", QJsonObject{{"type", "string"}}},
        {"clipIndex", QJsonObject{{"type", "integer"}, {"minimum", 0}}}, {"parameters", QJsonObject{{"type", "object"}}},
        {"keyframes", QJsonObject{{"type", "array"}, {"items", key}}}};
    const QJsonObject action{{"type", "object"}, {"required", QJsonArray{"tool", "clipIndex", "parameters"}},
        {"properties", actionProperties}};
    const QJsonObject format{{"type", "object"}, {"required", QJsonArray{"actions"}},
        {"properties", QJsonObject{{"actions", QJsonObject{{"type", "array"}, {"items", action}, {"maxItems", 24}}}}}};
    const auto system = QStringLiteral("Plan edits using only the supplied registry. Return an actions array. "
        "Use the current sequential clip indexes. Only perform requested edits. An empty array means no supported edit. "
        "Each action needs tool, clipIndex and parameters. Use parameter names and units from the registry. "
        "You can see timeline metadata only. Never claim to have inspected frames or audio.\n") + QString::fromUtf8(context);
    const QJsonObject body{{"model", model}, {"stream", false}, {"format", format},
        {"options", QJsonObject{{"temperature", 0}, {"num_predict", 1500}, {"num_ctx", 8192}}},
        {"messages", QJsonArray{QJsonObject{{"role", "system"}, {"content", system}},
            QJsonObject{{"role", "user"}, {"content", instruction}}}}};
    auto* reply = network.post(localRequest(port, "chat", 90000), QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, model] {
        const auto response = QJsonDocument::fromJson(reply->readAll()).object();
        const auto ok = reply->error() == QNetworkReply::NoError;
        const auto error = response.value("error").toString(reply->errorString());
        reply->deleteLater();
        if (!ok) {
            emit failed(error);
            return;
        }
        const auto content = response.value("message").toObject().value("content").toString();
        const auto result = QJsonDocument::fromJson(content.toUtf8()).object().value("actions");
        if (!result.isArray() || result.toArray().isEmpty() || result.toArray().size() > 24) {
            emit failed("The local model returned no supported action plan.");
            return;
        }
        emit planned(result.toArray(), model);
    });
}

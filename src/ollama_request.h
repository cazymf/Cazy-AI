#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QStringList>
#include <QNetworkRequest>
#include <QString>

inline QList<int> cazyOllamaPorts()
{
    return {11436, 11435, 11434};
}

inline QNetworkRequest cazyOllamaRequest(int port, const QString& route, int timeout)
{
    QNetworkRequest request(QUrl(QString("http://127.0.0.1:%1/api/%2").arg(port).arg(route)));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(timeout);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    return request;
}

// The tags endpoint may mix writers with embedding, reranking and remote
// entries. Never propose one of those to a local conversational workflow.
inline bool cazyLocalWriter(const QJsonObject& candidate)
{
    const auto name=candidate.value("name").toString().trimmed().toLower();
    const auto bytes=candidate.value("size").toInteger();
    if (name.isEmpty() || name.contains("cloud") || name.contains("://")
        || !candidate.value("remote_host").toString().isEmpty()
        || !candidate.value("remote_model").toString().isEmpty()
        || bytes<=0 || bytes>12LL*1024*1024*1024) return false;
    if (candidate.contains("capabilities"))
        return candidate.value("capabilities").toArray().contains("completion");
    const auto family=candidate.value("details").toObject().value("family").toString().toLower();
    const auto base=name.section('/',-1).section(':',0,0);
    return !family.contains("bert") && !family.contains("embed")
        && !base.contains("embed") && !base.contains("rerank") && !base.startsWith("all-minilm")
        && !base.startsWith("bge-") && !base.startsWith("mxbai-rerank");
}

inline QString cazyWriterChoice(const QJsonArray& entries,const QString& requested={})
{
    QString result;
    qint64 best=12LL*1024*1024*1024+1;
    for (const auto& entry:entries) {
        const auto candidate=entry.toObject();
        if (!cazyLocalWriter(candidate)) continue;
        const auto name=candidate.value("name").toString();
        if (!requested.isEmpty()) {
            if (requested==name) return name;
            continue;
        }
        if (name=="qwen2.5-coder:7b") return name;
        if (name.contains("ocr",Qt::CaseInsensitive)) continue;
        const auto size=candidate.value("size").toInteger();
        if (size<best) { best=size; result=name; }
    }
    return result;
}

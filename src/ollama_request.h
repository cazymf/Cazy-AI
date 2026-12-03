#pragma once

#include <QList>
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

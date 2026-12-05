#pragma once

#include <QJsonObject>
#include <QJsonArray>
#include <QPromise>

struct ReferenceStyleResult {
    QJsonObject style;
    QString model, evidence, error;
    double confidence = 0;
    int frames = 0;
    QJsonArray observations;
};

QJsonObject lyricReferenceStyleSchema();
bool validateLyricReferenceStyle(const QJsonObject& style, QString& error);
QString describeLyricReferenceStyle(const QJsonObject& style);
bool requestsReferenceLyrics(const QString& prompt);
ReferenceStyleResult analyzeLyricReference(const QString& path, const QString& requestedModel,
    int requestedPort, QPromise<ReferenceStyleResult>& job);

#pragma once

#include <QJsonArray>
#include <QNetworkAccessManager>

struct EditProject;

class LocalEditPlanner final : public QObject {
    Q_OBJECT

public:
    explicit LocalEditPlanner(QObject* parent = nullptr);
    void request(const EditProject& project, int selection, const QString& instruction);

signals:
    void planned(const QJsonArray& actions, const QString& model);
    void failed(const QString& reason);

private:
    void discover(const QList<int>& ports, const QByteArray& context, const QString& instruction);
    void generate(int port, const QString& model, const QByteArray& context, const QString& instruction);
    QNetworkAccessManager network;
};

#pragma once

#include "edit_project.h"
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QStringList>

struct EditProject;

struct CopilotContext {
    qint64 playheadMs = 0;
    qint64 rangeStartMs = -1;
    qint64 rangeEndMs = -1;
    QString model;
    int port = 0;
    QStringList attachments;
    QJsonArray conversation;
};

// Bounded model context keeps original timeline indexes even when only nearby clips fit.
QByteArray localPlanningContext(const EditProject& project, int selection, const CopilotContext& editor,
                               const QString& instruction = {});
QJsonArray directCopilotCommand(const QString& instruction, const CopilotContext& context,
                                bool* includeSelection = nullptr);

class LocalEditPlanner final : public QObject {
    Q_OBJECT

public:
    explicit LocalEditPlanner(QObject* parent = nullptr);
    void request(const EditProject& project, int selection, const QString& instruction, const CopilotContext& context = {});

signals:
    void planned(const QJsonArray& actions, const QString& model);
    void failed(const QString& reason);
    void activity(const QString& message);

private:
    void discover(const QList<int>& ports, const QByteArray& context, const QString& instruction, const QString& requestedModel);
    void generate(int port, const QString& model, const QByteArray& context, const QString& instruction,
        int retry = 0, const QString& feedback = {});
    EditProject snapshot;
    int snapshotSelection = -1;
    QNetworkAccessManager network;
};

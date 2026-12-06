#pragma once

#include "director_history.h"

#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QWidget>

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTextBrowser;

QString describeDirectorActions(const QJsonArray& actions);

class DirectorChat final : public QWidget {
    Q_OBJECT
public:
    explicit DirectorChat(QWidget* parent = nullptr);
    void showHistory(const QList<DirectorMessage>& messages);
    void setContext(const QString& context);
    void setActivity(const QString& activity);
    void setProposal(const QJsonArray& actions, const QString& summary = {});
    void setBusy(bool busy);
    void setCanRegenerate(bool enabled);
    void focusInstruction();
    void clearAttachments();
    QString selectedModel() const;
    int selectedPort() const;
    int visionQuality() const;

signals:
    void instructionSent(const QString& instruction, const QStringList& attachments);
    void applyRequested();
    void rejectRequested();
    void regenerateRequested();
    void analyzeRequested();
    void undoRequested();
    void redoRequested();
    void cancelRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void send();
    void chooseAttachments();
    void discoverModels();
    void updateControls();

    QNetworkAccessManager network;
    QComboBox* models = nullptr;
    QComboBox* visionProfile = nullptr;
    QLabel* contextLabel = nullptr;
    QLabel* activityLabel = nullptr;
    QLabel* attachmentsLabel = nullptr;
    QTextBrowser* transcript = nullptr;
    QPlainTextEdit* proposal = nullptr;
    QPlainTextEdit* composer = nullptr;
    QPushButton* sendButton = nullptr;
    QPushButton* apply = nullptr;
    QPushButton* reject = nullptr;
    QPushButton* retry = nullptr;
    QPushButton* analyze = nullptr;
    QPushButton* cancel = nullptr;
    QPushButton* clearFiles = nullptr;
    QStringList attachments;
    bool busy = false;
    bool hasProposal = false;
    bool canRegenerate = false;
    int discoveryRevision = 0;
};

#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <memory>

class QCheckBox;
class QDir;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QNetworkReply;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

class FightDirection final : public QDialog {
    Q_OBJECT
public:
    explicit FightDirection(const QString& worker, const QString& python, int fps,
                            const QString& instruction, const QString& video,
                            const QString& model, int port, QWidget* parent);
    ~FightDirection() override;
    QJsonObject proposal() const { return plan; }
    QJsonObject productionSettings() const { return cues; }
    static bool matches(const QString& instruction);
    static int verify(const QDir& scratch, const QString& worker, const QString& python);
protected:
    void reject() override;
private:
    void chooseReference(const QString& file);
    void updateFields();
    void revise();
    void start();
    void lookup();
    void generate();
    void run(QJsonObject recipe);
    void receive();
    void complete(bool success);
    void fail(const QString& reason);
    void cancel();
    void setStatus(const QString& message, bool error=false);
    QString script, interpreter, reference, requestedModel, modelName;
    int rate, preferredPort, port=0;
    bool busy=false, cancelled=false;
    QList<int> ports;
    QNetworkAccessManager local;
    QPointer<QNetworkReply> request;
    QProcess task;
    std::unique_ptr<QTemporaryDir> job;
    QJsonObject result, plan, cues;
    QWidget* inputs;
    QPlainTextEdit* prompt;
    QComboBox *mode, *style, *pace;
    QCheckBox* links;
    QSpinBox* variation;
    QDoubleSpinBox *duration, *offset;
    QPushButton *browse, *clear, *build, *apply, *closeButton;
    QLabel *summary, *source, *description, *provider;
    QTableWidget* steps;
};

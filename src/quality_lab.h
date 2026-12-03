#pragma once

#include <QDialog>
#include <QHash>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

class QLabel;
class QProgressBar;
class QPushButton;

class QualityLab final : public QDialog {
public:
    explicit QualityLab(QWidget* parent = nullptr);
    ~QualityLab() override;
    bool verifyRender(const QString& input, const QString& output);

private:
    void chooseSource();
    void chooseDestination(bool sample);
    void start(const QString& mode, const QString& destination = {}, bool sample = false);
    void readResults();
    void handleResult(const QJsonObject& response);
    QJsonObject settings() const;
    void setSettings(const QJsonObject& values);
    bool isBusy() const;

    QTemporaryDir workspace;
    QProcess worker;
    QByteArray buffer;
    QHash<QString, QWidget*> fields;
    QString source;
    QLabel* media = nullptr;
    QLabel* status = nullptr;
    QLabel* timing = nullptr;
    QTimer timingExpiry;
    QProgressBar* progress = nullptr;
    QPushButton* cancel = nullptr;
    QWidget* controls = nullptr;
};

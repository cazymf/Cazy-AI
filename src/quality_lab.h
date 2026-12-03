#pragma once

#include <QDialog>
#include <QHash>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <memory>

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
    void start(const QString& mode, const QString& destination = {}, bool sample = false, bool usePreset = false);
    void readResults();
    void handleResult(const QJsonObject& response);
    QJsonObject settings() const;
    void setSettings(const QJsonObject& values);
    bool isBusy() const;

    QTemporaryDir workspace;
    std::unique_ptr<QTemporaryDir> customScratch;
    QProcess worker;
    QByteArray buffer;
    QHash<QString, QWidget*> fields;
    QString source;
    QString lastOutput;
    bool hasRecipe = false;
    bool persist = true;
    QLabel* media = nullptr;
    QLabel* status = nullptr;
    QLabel* timing = nullptr;
    QTimer timingExpiry;
    QProgressBar* progress = nullptr;
    QPushButton* cancel = nullptr;
    QPushButton* openOutput = nullptr;
    QWidget* controls = nullptr;
};

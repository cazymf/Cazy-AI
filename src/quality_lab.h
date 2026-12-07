#pragma once

#include <QDialog>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include "render_ram_guard.h"
#include <QTemporaryDir>
#include <QTimer>
#include <QElapsedTimer>
#include <memory>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;

class QualityLab final : public QDialog {
public:
    explicit QualityLab(QWidget* parent = nullptr);
    ~QualityLab() override;
    using TimelineProvider = std::function<void(std::function<void(bool, const QString&)>)>;
    void setTimelineProvider(TimelineProvider provider, std::function<QString()> describe);
    void setEditorEffectsProvider(std::function<QJsonArray()> provider);
    void loadSource(const QString& path, double startSeconds = 0, double durationSeconds = 0);
    void loadTimelineMaster(const QString& path);
    bool busy() const { return isBusy(); }
    bool fullTimelineScope() const;
    void renderTimelineMaster(const QString& path, const QString& destination, const QJsonObject& recipe,
        std::function<void(bool, const QString&)> completion);
    bool verifyRender(const QString& input, const QString& output, const QJsonArray& effects = {},
        bool restore = false);

private:
    void loadInput(const QString& path, double startSeconds, double durationSeconds, bool edited);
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
    CazyRam::WorkerJob ramJob;
    QTimer ramWatch;
    QString ramFailure;
    QByteArray buffer;
    QHash<QString, QWidget*> fields;
    QString source;
    QString ownedTimelineMaster;
    QComboBox* timelineScope = nullptr;
    QString lastOutput;
    bool hasRecipe = false;
    bool timelineInput = false;
    bool preparingTimeline = false;
    bool preparedInput = false;
    TimelineProvider timelineProvider;
    std::function<QString()> describeTimeline;
    bool persist = true;
    std::function<QJsonArray()> editorEffects;
    QLabel* media = nullptr;
    QLabel* status = nullptr;
    QLabel* timing = nullptr;
    QTimer timingExpiry;
    QElapsedTimer renderClock;
    QElapsedTimer lastProgressClock;
    QString remainingEstimate;
    QString currentMode;
    bool renderFailed = false;
    int lastPercent = -1;
    QTimer recipeAutosave;
    QCheckBox* useTimelineTrim = nullptr;
    double timelineStart = 0;
    double timelineDuration = 0;
    QJsonObject forcedRecipe;
    std::function<void(bool, const QString&)> timelineCompletion;
    QString timelineResult;
    bool timelineSucceeded = false;
    QProgressBar* progress = nullptr;
    QPushButton* cancel = nullptr;
    QPushButton* openOutput = nullptr;
    QCheckBox* useEditorEffects = nullptr;
    QWidget* controls = nullptr;
};

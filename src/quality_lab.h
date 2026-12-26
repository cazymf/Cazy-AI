#pragma once

#include "quality_test_range.h"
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
    void setTimelineProvider(TimelineProvider provider, std::function<QString()> describe,
        std::function<QJsonObject()> expectedMaster, std::function<int()> frameRate = {});
    int timelineScope() const;
    void setTestSource(std::function<QualityTest::Source()> provider);
    QualityTest::Range renderRange(QualityTest::Range selected) const;
    void setEditorEffectsProvider(std::function<QJsonArray()> provider);
    void setSourceGuard(std::function<bool(const QString&)> guard);
    void loadSource(const QString& path, double startSeconds = 0, double durationSeconds = 0);
    void loadTimelineMaster(const QString& path);
    bool busy() const { return isBusy(); }
    bool resetToDefaults();
    bool hasTimelineProvider() const { return bool(timelineProvider); }
    struct Delivery {
        QJsonObject current, previous;
        bool operator==(const Delivery&) const = default;
    };
    Delivery deliveryState() const;
    Delivery deliveryFor(const QJsonObject& projectRecipe) const;
    void changeDelivery(const Delivery& expected, const Delivery& target);
    void renderTimelineMaster(const QString& path, const QString& destination, const QJsonObject& recipe,
        std::function<void(bool, const QString&)> completion);
    bool verifyEditorTimelineRender(const QString& output);
    bool verifyRender(const QString& input, const QString& output, const QJsonArray& effects = {},
        bool restore = false, bool clean = false);

private:
    void changeEvent(QEvent* event) override;
    void loadInput(const QString& path, double startSeconds, double durationSeconds, bool edited);
    void chooseSource();
    void chooseDestination(bool sample);
    void chooseTest();
    void finishTest(bool success);
    bool testing() const { return !testTarget.isEmpty(); }
    void start(const QString& mode, const QString& destination = {}, bool sample = false, bool usePreset = false);
    void launchWorker(const QString& python, const QString& mode, const QJsonObject& request);
    void applyTimelinePreset();
    void readResults();
    void handleResult(const QJsonObject& response);
    QJsonObject settings() const;
    QJsonObject sessionSettings() const;
    void setSettings(const QJsonObject& values);
    void reconcileMotion(bool preferFluid);
    void refreshRecipe();
    bool isBusy() const;

    QTemporaryDir workspace;
    std::unique_ptr<QTemporaryDir> customScratch;
    QProcess worker;
    CazyRam::WorkerJob ramJob;
    QTimer ramWatch;
    QString ramFailure;
    QByteArray buffer;
    QHash<QString, QWidget*> fields;
    QJsonObject defaultRecipe;
    Delivery activeDelivery, pendingBefore, pendingAfter;
    bool waitingForDelivery = false;
    QString source;
    QString lastOutput;
    bool hasRecipe = false;
    bool applyingSettings = false;
    bool timelineInput = false;
    bool preparingTimeline = false;
    bool preparedInput = false;
    TimelineProvider timelineProvider;
    std::function<bool(const QString&)> sourceGuard;
    std::function<QString()> describeTimeline;
    std::function<QJsonObject()> expectedTimelineMaster;
    std::function<int()> timelineRate;
    double sourceRate = 0;
    QJsonObject masterContract;
    QString ownedTimelineMaster;
    QComboBox* scope = nullptr;
    QCheckBox* preserveCanvas = nullptr;
    bool persist = true;
    std::function<QJsonArray()> editorEffects;
    QLabel* media = nullptr;
    QLabel* recipeTitle = nullptr;
    QHash<QString, QLabel*> recipeRows;
    QLabel* recipeHint = nullptr;
    QString frameRateIssue;
    QString appliedPreset, requestedPreset;
    QJsonObject timelinePresets;
    QWidget* sourceTrim = nullptr;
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
    std::function<QualityTest::Source()> testSource;
    QualityTest::Range testScope, testRange;
    QualityTest::Placement testPlacement = QualityTest::Placement::Recommended;
    int testSeconds = 4;
    qint64 testManualMs = 0;
    QString testTarget, lastTest;
    QElapsedTimer testClock;
    QPushButton* openTest = nullptr;
    QPushButton* retryTest = nullptr;
    QCheckBox* useEditorEffects = nullptr;
    QWidget* controls = nullptr;
};

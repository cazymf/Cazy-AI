#pragma once

#include <QDialog>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <memory>

class QComboBox;
class QLockFile;
class QSpinBox;
class QDoubleSpinBox;
class QCheckBox;
class QMediaPlayer;
class QPlainTextEdit;
class QSlider;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QToolButton;
class QProgressBar;
class QMenu;
class QTabWidget;
class QStackedWidget;
class QVideoWidget;
class FightCanvas;
class FightStrip;

class FightStudio final : public QDialog {
    Q_OBJECT
public:
    explicit FightStudio(QWidget* parent);
    ~FightStudio() override;
    void stageDirection(const QString& prompt,const QString& video);
    // With a pending update, only retire recovery once Setup actually starts.
    bool closeForExit(bool releaseDraft = true);
    void finishUpdateExit() { forgetDraft(); }
    bool rendering() const;
    bool verify(const QDir& scratch);
    void timelineError(const QString& reason);
    void placed();

signals:
    void sendToTimeline(const QString& path, qint64 length, int fps, QJsonArray contacts);

protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void closeEvent(QCloseEvent*) override;
    void reject() override;

private:
    struct Snapshot {
        QJsonObject document;
        int focus;
        int cursor;
    };
    void createLayout();
    QWidget* createBeatPanel();
    QWidget* createProductionPanel();
    QWidget* createReviewPanel();
    void updateUi();
    void updateEnablement();
    void updateBeat();
    void updateStatus(const QString& message, bool problem = false);
    void updateReview();
    void setFrame(int value, bool seekMovie = true);
    void chooseBeat(int index);
    void retime(int index, int value);
    void editBeat();
    void addBeat();
    void removeBeat();
    void changeSettings();
    void changeClock(int fps, int frames);
    void stop();
    void togglePlay();
    void setView();
    void toggleMovie(bool enabled);
    void remember();
    void history(int delta);
    void apply(const QJsonObject& value, int focus, int at, bool change = true);
    bool discardChanges(bool releaseDraft = true);
    void openPlan();
    void direct();
    bool directionQueued=false;
    QString pendingPrompt, pendingVideo;
    bool savePlan();
    bool saveAt(const QString& path, QString& error);
    bool openAt(const QString& path, QString& error);
    bool newExample(const QString& key);
    void chooseBlender();
    void selectModel(int index,const QString& path);
    void resetCast();
    void refreshCast();
    QString modelPaths[2];
    QPushButton *chooseActor[2], *clearActor[2];
    QString python() const;
    void launch(const QString& action);
    void schedule();
    bool initialize();
    void readLines();
    void finish(bool normal, QString reason);
    void cancel();
    void storeDraft();
    void forgetDraft();
    void resumeDraft(const QString& id);
    void refreshDrafts();
    std::unique_ptr<QLockFile> draftLock;
    QMenu* recoveryMenu;
    bool ready() const;
    QJsonObject plan() const { return document.value("plan").toObject(); }
    QJsonArray beats() const { return plan().value("beats").toArray(); }
    int fps() const { return plan().value("fps").toInt(30); }
    int frames() const { return plan().value("frames").toInt(1); }

    QTemporaryDir workspace;
    std::unique_ptr<QTemporaryDir> scratchDir;
    QProcess process;
    QTimer debounce, clock;
    QElapsedTimer elapsed;
    QString active, workFolder, latestFolder, videoPath, scenePath;
    QByteArray stderrTail;
    qint64 videoLength = 0;
    int revision = 0, runningRevision = -1, previewRevision = -1, outputRevision = -1;
    int cursor = 0, focus = 0, playStart = 0;
    bool loading = false, starting = false, cancelled = false;
    bool previewPending = false, movieActive = false;
    QString draftId, presetName;
    QJsonObject examples, document, saved, report, framing, response;
    QList<Snapshot> undoList, redoList;

    QMenu* newMenu;
    QTabWidget* inspector;
    QStackedWidget* monitor;
    QMediaPlayer* player;
    QVideoWidget* movie;
    FightCanvas* canvas;
    FightStrip* strip;
    QToolButton *undoButton, *redoButton, *play;
    QPushButton *open, *save, *add, *remove, *newPlan, *direction, *draw, *makeScene, *cancelButton;
    QPushButton *send, *folder, *openScene, *recover, *locate;
    QComboBox *beatIndex, *attack, *actor, *reply, *side, *shot, *perspective, *playRate;
    QComboBox *timebase, *stage, *view, *resolution, *samples, *impactStyle;
    QSlider* scrub;
    QSpinBox *timing, *duration, *hitStop;
    QDoubleSpinBox *power, *windup, *stance, *pressure, *adjust[3], *accents, *foley;
    QCheckBox *trail, *includeNotes, *performance;
    QString addonFolder;
    QLabel *status, *currentTime, *durationHint, *beatInfo, *headline, *reviewState;
    QPlainTextEdit* details;
    QProgressBar* progress;
};

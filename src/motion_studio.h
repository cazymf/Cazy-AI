#pragma once

#include <QDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

class MotionViewport;
class QComboBox;
class QCheckBox;
class QLabel;
class QLineEdit;
class QMediaPlayer;
class QPlainTextEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QTableWidget;

class MotionStudio : public QDialog {
    Q_OBJECT

public:
    static QString runtime();
    static QString blenderPath();
    explicit MotionStudio(QWidget* parent);
    ~MotionStudio() override;
    bool busy() const { return job != Job::Idle || worker.state() != QProcess::NotRunning; }
    bool verifyReplacement(const QString& video, const QString& rig, const QString& destination);
    bool verifyViewport(const QString& animatedGlb);

signals:
    void sendToTimeline(const QString& path, qint64 durationMs);

private:
    enum class Job { Idle, Setup, Capture, Prepare, Generate, Encode };
    void pickVideo();
    bool replacing() const;
    void launchBlender();
    QComboBox* mode;
    QSpinBox* padding;
    QSpinBox* foreground;
    QCheckBox* depth;
    QCheckBox* cameraTracking;
    QCheckBox* detail;
    QLabel* report;
    QLabel* firstPerformer;
    qint64 captureDuration = 0;
    void setup();
    void analyze();
    void readCapture();
    void generate();
    void launch(Job job, const QString& program, const QStringList& args);
    void finished(int code, QProcess::ExitStatus status);
    void updateControls();
    void clearReview();
    void exportFile(const QString& filename, const QString& filter, bool send = false);
    void addSwap();

    QString script(const QString& name) const;

    QTemporaryDir workspace;
    QProcess worker;
    Job job = Job::Idle;
    QString reference;
    QString capturePath;
    QString sceneDirectory;
    QString blender;
    QString output;
    QStringList models;
    QString workerLog;
    QJsonArray swaps;
    QJsonObject sceneEdits;
    QMediaPlayer* referencePlayer;
    QMediaPlayer* reviewPlayer;
    QSlider* position;
    QSpinBox* maxPoses;
    QCheckBox* makeFbx;
    MotionViewport* viewport = nullptr;
    QStackedWidget* reviewStack = nullptr;
    QPushButton* showRender = nullptr;
    QString viewportError;
    bool viewportReady = false;
    QWidget* controls;
    QTableWidget* tracks;
    QLabel* summary;
    QLabel* statusLabel;
    QPlainTextEdit* logView;
    QPushButton* cancel;
    QPushButton* saveBlend;
    QPushButton* saveFbx;
    QPushButton* analyzeButton;
    QPushButton* generateButton;
    QPushButton* openScene;
    QPushButton* exportScene;
    QPushButton* exportVideo;
    QPushButton* sendVideo;
    QLineEdit* boneMap;
    QComboBox* firstId;
    QComboBox* secondId;
};

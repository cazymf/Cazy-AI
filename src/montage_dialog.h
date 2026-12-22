#pragma once
#include <QDialog>
#include <QJsonObject>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QMediaPlayer;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSlider;
class QSpinBox;
class QTableWidget;
class QTabWidget;

class MontageDialog final : public QDialog {
    Q_OBJECT
public:
    explicit MontageDialog(QWidget* parent = nullptr);
    void seed(const QString& prompt, const QStringList& attachments);
    void progress(const QJsonObject& event);
    void completed(bool ok, const QString& message);

signals:
    void runRequested(QJsonObject request);
    void openRequested(QString path);
    void pauseRequested(bool paused);
    void cancelRequested();
    void characterRequested();

protected:
    void hideEvent(QHideEvent* event) override;

private:
    void setReference(const QString& file);
    void addMedia(const QStringList& files);
    void setBusy(bool active);
    void submit(bool rebuild);
    void loadProfile(const QString& path);
    void populate();
    bool collect();
    void seek(qint64 ms);
    void stopPlayback();
    void showOutput(const QJsonObject& entry);
    void warn(const QString& text);
    void restoreHistory();

    QWidget *controls, *editor;
    QMediaPlayer *referencePlayer, *previewPlayer;
    QLineEdit *reference, *song, *instruction;
    QComboBox *mode, *history;
    QListWidget* media;
    QSpinBox *intensity, *creativity, *iterations, *threshold;
    QCheckBox *motion, *fx, *typography, *grade, *ocr;
    QTableWidget *shots, *titles;
    QTabWidget* tabs;
    QPlainTextEdit *log, *details;
    QSlider* position;
    QLabel *time, *status;
    QProgressBar* bar;
    QPushButton *pause, *cancel, *open, *build, *analyze, *play;
    QJsonObject dna, output;
    bool busy = false;
};

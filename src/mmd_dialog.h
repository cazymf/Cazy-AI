#pragma once

#include <QDialog>
#include <QJsonObject>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QMediaPlayer;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;

class MmdDialog final : public QDialog {
    Q_OBJECT
public:
    explicit MmdDialog(QWidget* parent = nullptr);
    void progress(const QJsonObject& event);
    void completed(bool ok, const QString& message);

signals:
    void fightRequested();
    void runRequested(QJsonObject request);
    void cancelRequested();
    void qualityRequested(QString path);
    void importRequested(QString videoPath);

protected:
    void hideEvent(QHideEvent* event) override;

private:
    void submit(bool render);
    void loadPreview(const QString& path);
    void setBusy(bool busy);
    void showFiles();

    QWidget *controls;
    QLineEdit *model, *reference, *motion, *addon, *stage, *camera, *audio;
    QComboBox *source, *resolution, *fps, *reviewModel;
    QCheckBox *physics, *toon, *blur, *transparent, *feet, *expression, *captureRange;
    QSpinBox *samples;
    QDoubleSpinBox *duration, *reviewStart, *reviewLength;
    QSlider *smooth, *position;
    QMediaPlayer* player;
    QStackedWidget* monitor;
    QPushButton *play, *sceneOnly, *renderVideo, *cancel, *send, *folder, *edit, *saveMotion, *quality, *review, *openReview;
    QProgressBar* bar;
    QPlainTextEdit* log;
    QLabel* heading;
    QJsonObject output;
};

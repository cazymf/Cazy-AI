#pragma once

#include "video_export.h"
#include <QDialog>
#include <QProcess>
#include <QTimer>

class QLabel;
class QPushButton;
class QSlider;
class QComboBox;
class QSpinBox;
class QCheckBox;

class ImpactDialog final : public QDialog {
public:
    ImpactDialog(const EditClip& clip, const ProjectCanvas& canvas, qint64 localMs, QWidget* parent = nullptr);
    ~ImpactDialog() override;
    const EditClip& resultClip() const { return edited; }
    qint64 localPeak() const;

private:
    void updateControls();
    void prepare();
    void decode(const QString& file);
    void showFrame(int index);
    void updateReady();
    void fail(const QString& text);

    EditClip original, edited;
    ProjectCanvas canvas;
    QTemporaryDir scratch;
    VideoExport renderer;
    QProcess reader;
    QTimer debounce, loop;
    QByteArray pixels;
    quint64 revision = 0, active = 0;
    QSize resolution;
    int frameCount = 0, fps = 24;
    QComboBox* styles;
    QSpinBox *length, *strength;
    QCheckBox* flash;
    QSlider* position;
    QLabel *image, *message, *caption, *description;
    QPushButton *apply, *playing, *before;
    qint64 at;
};

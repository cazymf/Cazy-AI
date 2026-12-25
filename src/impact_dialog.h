#pragma once

#include "edit_clip.h"
#include <QDialog>

class RenderLoop;

class QLabel;
class QPushButton;
class QComboBox;
class QSpinBox;
class QCheckBox;

class ImpactDialog final : public QDialog {
public:
    ImpactDialog(const EditClip& clip, const ProjectCanvas& canvas, qint64 localMs, QWidget* parent = nullptr);
    const EditClip& resultClip() const { return edited; }
    qint64 localPeak() const;

private:
    void updateControls();

    EditClip original, edited;
    ProjectCanvas canvas;
    RenderLoop* preview;
    QComboBox* styles;
    QSpinBox *length, *strength;
    QCheckBox* flash;
    QLabel *message, *description;
    QPushButton *apply, *before;
    qint64 at;
};

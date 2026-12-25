#pragma once

#include "edit_project.h"
#include <QDialog>
#include <QElapsedTimer>
#include <QTimer>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSlider;
class QStackedWidget;
class QTabWidget;
class RenderLoop;
class TitleStage;

class TitleEditorDialog final : public QDialog {
public:
    TitleEditorDialog(const EditProject& project, int index, qint64 playheadMs, QWidget* parent = nullptr);
    const EditProject& editedProject() const { return resultProject; }

private:
    EditClip candidate() const;
    ClipTransform placement() const;
    void setPlacement(ClipTransform transform);
    void syncPlacement();
    void seek(qint64 localMs);
    void refresh();
    void done(int result) override;

    EditProject resultProject;
    EditClip draft;
    int target;
    qint64 cursorMs, anchorMs = 0, playbackStart = 0;
    bool usingPreset = false;
    ClipTransform replacement;
    QTimer clock;
    QElapsedTimer elapsed;
    QCheckBox *wholeTrack, *replace;
    QComboBox *animation, *anchor;
    QDoubleSpinBox *x, *y, *scale, *rotation, *opacity, *seconds;
    QLabel *message, *positionLabel;
    TitleStage* stage;
    QStackedWidget* views;
    RenderLoop* rendered;
    QSlider* ruler;
    QPushButton *play, *checkRender, *apply;
};

#pragma once

#include "edit_clip.h"
#include <QDialog>
#include <optional>

class ClipEffectCurve;
class RenderLoop;
class QCheckBox;
class CenterPad;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSlider;

class EffectStackDialog final : public QDialog {
public:
    explicit EffectStackDialog(const EditClip& clip, qint64 localPlayheadMs, QWidget* parent = nullptr,
                               ProjectCanvas view = {});
    QList<CreativeEffect> effects() const { return state.stack; }

private:
    struct State {
        QList<CreativeEffect> stack;
        int row = -1;
        int key = -1;
    };
    void done(int result) override;
    void refresh(bool rebuild = false);
    void selectEffect(int row, bool rebuild = true);
    void moveEffect(int step);
    void savePoint();
    void restore(QList<State>& from, QList<State>& to);
    void setValue(double value);
    void addKey(qint64 localMs, std::optional<double> value = {});
    void editKey(qint64 localMs, double value);
    void replaceEffect(const CreativeEffect& effect, int key);
    void editJson();
    void gesture(bool active);
    qint64 previewFocus() const;
    void updatePreview();
    void relocate(double x, double y);

    EditClip source;
    ProjectCanvas canvas;
    QList<CreativeEffect> original;
    State state;
    QList<State> undoHistory, redoHistory;
    qint64 duration, playhead;
    bool updating = false, dragging = false, grouped = false;
    QListWidget* list;
    QPushButton *addEffect, *removeEffect, *up, *down, *undo, *redo;
    QLabel *name, *hint, *valueLabel, *status;
    QSlider* slider;
    QDoubleSpinBox *value, *newTime, *keyTime;
    QComboBox *keyPicker, *easing;
    QPushButton *reset, *resetStack, *removeKey, *json;
    QWidget *valueRow, *animation;
    QWidget* origin;
    CenterPad* pad;
    QDoubleSpinBox *centerX, *centerY;
    QCheckBox* enabled;
    QPushButton *watch, *compare;
    qint64 previewStart = -1, previewCursor = -1;
    QList<CreativeEffect> previewStack;
    RenderLoop* preview;
    ClipEffectCurve* curve;
};

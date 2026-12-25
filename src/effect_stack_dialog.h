#pragma once

#include "edit_clip.h"
#include <QDialog>
#include <optional>

class ClipEffectCurve;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSlider;

class EffectStackDialog final : public QDialog {
public:
    explicit EffectStackDialog(const EditClip& clip, qint64 localPlayheadMs, QWidget* parent = nullptr);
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
    QPushButton *reset, *removeKey, *json;
    QWidget *valueRow, *animation;
    ClipEffectCurve* curve;
};

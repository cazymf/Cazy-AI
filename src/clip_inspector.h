#pragma once

#include "edit_clip.h"

#include <QHash>
#include <QWidget>

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QToolButton;

class ClipInspector final : public QWidget {
    Q_OBJECT

public:
    explicit ClipInspector(QWidget* parent = nullptr);

    void setClip(const EditClip& clip, qint64 sourceDurationMs);
    void setSourceDuration(qint64 sourceDurationMs);
    void setLocalPlayhead(qint64 timeMs);
    void setTrackingAvailable(bool available);
    bool canEditSpeedRamp();
    bool hasDraft() const { return dirty; }
    bool editing(const EditClip& clip) const { return hasClip && original == clip; }
    bool readDraft(EditClip& edited, bool feedback) const;
    void showDraftError(const QString& message) const;
    void clear();

signals:
    void draftChanged(bool pending);
    // A complete visual draft is ready, including a return to the original.
    // Unlike draftChanged, this also fires while a drag remains pending.
    void previewChanged();
    void settingsApplied(const EditClip& settings);
    void speedRampRequested();
    void trackRequested();

private:
    class RampOverview;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void elideHeading();
    struct TransformFields {
        QDoubleSpinBox* x = nullptr;
        QDoubleSpinBox* y = nullptr;
        QDoubleSpinBox* scale = nullptr;
        QDoubleSpinBox* rotation = nullptr;
        QDoubleSpinBox* opacity = nullptr;

        ClipTransform value() const;
        void setValue(const ClipTransform& transform);
        bool resetField(QDoubleSpinBox* field);

    private:
        ClipTransform valuesFromControls() const;
        ClipTransform stored;
        ClipTransform displayed;
    };

    void buildClipTab();
    void buildAudioTab();
    void buildVisualTab();
    void buildMotionTab();
    void refreshClipMode();
    void refreshTimingSummary();
    void refreshPlayhead();
    void refreshKeyframes(int index);
    void selectKeyframe(int index);
    void saveKeyframe();
    void addKeyframe();
    void removeKeyframe();
    void apply();
    QPushButton* resetButton(int parts, const QString& name, const QString& caption, const QString& help,
                             bool compact = false);
    void refreshResets();
    void resetSettings(int parts);
    void resetField(QDoubleSpinBox* field);
    const QList<VelocityKey>& speedKeys() const;
    void refreshDraft();
    void setDirty(bool pending);
    bool collectSettings(EditClip& edited, bool feedback) const;
    void loadNumber(QDoubleSpinBox* field, double value, double units = 100.);
    double number(const QDoubleSpinBox* field) const;
    qint64 editedDuration() const;
    static TransformFields buildTransformFields(QFormLayout* layout);

    struct DisplayValue {
        double original = 0;
        double shown = 0;
        double units = 1;
    };
    QHash<const QDoubleSpinBox*, DisplayValue> loadedNumbers;
    QHash<int, QPushButton*> resetButtons;
    EditClip original;
    EditClip lastPreview;
    QList<TransformKeyframe> keyframes;
    qint64 sourceDuration = 0;
    qint64 localPlayhead = -1;
    int activeKeyframe = -1;
    bool hasClip = false;
    bool loading = false;
    bool dirty = false;
    bool timingReset = false;
    bool trackingAvailable = false;

    QLabel* heading = nullptr;
    QLabel* durationLabel = nullptr;
    QLabel* timingSummary = nullptr;
    QLabel* status = nullptr;
    QLabel* keyframePosition = nullptr;
    QWidget* emptyState = nullptr;
    QWidget* editor = nullptr;
    QTabWidget* tabs = nullptr;
    QPushButton* applyButton = nullptr;
    QPushButton* revertButton = nullptr;
    QPushButton* speedRampButton = nullptr;
    RampOverview* rampOverview = nullptr;
    QPushButton* addKeyframeButton = nullptr;
    QPushButton* removeKeyframeButton = nullptr;
    QPushButton* trackButton = nullptr;
    QWidget* keyframeNavigation = nullptr;
    QToolButton* previousKey = nullptr;
    QToolButton* nextKey = nullptr;
    QFormLayout* timing = nullptr;
    QWidget* titleControls = nullptr;
    QWidget* maskControls = nullptr;
    QWidget* baseTransformControls = nullptr;
    QWidget* keyframeControls = nullptr;

    QDoubleSpinBox* sourceIn = nullptr;
    QDoubleSpinBox* sourceOut = nullptr;
    QDoubleSpinBox* speed = nullptr;
    QLineEdit* title = nullptr;
    QLineEdit* titleColor = nullptr;
    QSpinBox* titleSize = nullptr;
    QDoubleSpinBox* volume = nullptr;
    QDoubleSpinBox* pan = nullptr;
    QDoubleSpinBox* audioFadeIn = nullptr;
    QDoubleSpinBox* audioFadeOut = nullptr;
    QDoubleSpinBox* fadeIn = nullptr;
    QDoubleSpinBox* fadeOut = nullptr;
    QDoubleSpinBox* brightness = nullptr;
    QDoubleSpinBox* contrast = nullptr;
    QDoubleSpinBox* saturation = nullptr;
    QDoubleSpinBox* cropLeft = nullptr;
    QDoubleSpinBox* cropTop = nullptr;
    QDoubleSpinBox* cropRight = nullptr;
    QDoubleSpinBox* cropBottom = nullptr;
    QDoubleSpinBox* maskWidth = nullptr;
    QDoubleSpinBox* maskHeight = nullptr;
    QDoubleSpinBox* maskFeather = nullptr;
    QSpinBox* motionBlur = nullptr;
    QComboBox* look = nullptr;
    QComboBox* effect = nullptr;
    QComboBox* blend = nullptr;
    QComboBox* mask = nullptr;
    QComboBox* keyframeList = nullptr;
    TransformFields placement;
    TransformFields keyPlacement;
};

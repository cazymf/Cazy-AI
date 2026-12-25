#pragma once

#include "impact_sync.h"
#include "music_analysis.h"
#include <QDialog>
#include <QFutureWatcher>

class RenderLoop;
class ImpactStrip;

class QLabel;
class QPushButton;
class QComboBox;
class QSpinBox;
class QDoubleSpinBox;
class QCheckBox;

class ImpactDialog final : public QDialog {
public:
    ImpactDialog(const EditProject& project, int index, qint64 localMs, QWidget* parent = nullptr);
    ~ImpactDialog() override;
    const EditClip& resultClip() const { return edited; }
    EditProject resultProject() const;
    qint64 localPeak() const;
    void selectRhythm(const QString& style, RhythmSource rhythm, int every, bool light);

private:
    void updateControls();
    void analyzeSource();
    void refreshPreview();
    void showTiming();

    EditProject draft;
    const int target;
    EditClip original, edited;
    RenderLoop* preview;
    QComboBox *styles, *placement, *sources;
    QSpinBox *length, *strength, *step, *phase, *gap;
    QDoubleSpinBox *originX, *originY;
    QPushButton* pickCenter;
    QCheckBox* flash;
    QLabel *message, *description, *counter;
    QPushButton *apply, *before, *analyze;
    QWidget* rhythm;
    ImpactStrip* strip;
    ImpactSchedule schedule;
    QFutureWatcher<MusicAnalysisResult> analysis;
    QString analysisError;
    int measuring = -1;
    qint64 initial, at;
};

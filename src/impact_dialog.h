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
    ImpactDialog(const EditProject& project, int index, qint64 localMs, QWidget* parent = nullptr,
                 const QSet<int>& selection = {});
    ~ImpactDialog() override;
    const EditClip& resultClip() const { return edited; }
    EditProject resultProject() const;
    qint64 localPeak() const;
    int previewIndex() const { return inspecting; }
    bool grouped() const;
    void selectRhythm(const QString& style, RhythmSource rhythm, int every, bool light, bool group = false);

private:
    void updateControls();
    void analyzeSource();
    void listSources();
    void inspectClip(int index, qint64 nearMs);
    void refreshPreview();
    void showTiming();

    EditProject draft;
    const int target;
    int inspecting;
    QSet<int> visuals;
    QCheckBox* across;
    QComboBox* inspect;
    ImpactBatch batch;
    QMap<int, EditClip> changes;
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

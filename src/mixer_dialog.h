#pragma once

#include "edit_project.h"
#include "sequence_preview.h"

#include <QAudioBufferOutput>
#include <QDialog>
#include <QMediaPlayer>
#include <functional>
#include <memory>

class QAudioOutput;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QProgressBar;
class QPushButton;

// A mixer draft has its own short audio preview. No monitor source is
// replaced and no project edit is made until the caller accepts the draft.
class MixerDialog final : public QDialog {
    Q_OBJECT
public:
    MixerDialog(const EditProject& project, std::function<bool()> isCurrent,
                std::function<qint64()> pauseAndReadPlayhead, QAudioOutput* speakers,
                QWidget* parent = nullptr);
    EditProject draft() const;
    void updateMeters(bool live, float monitorPeak, const QHash<int, float>& trackPeaks);
signals:
    void monitorRequested();
    void auditionReady(const QString& file, qint64 startMs, qint64 lengthMs);
private:
    void change();
    void loadLevels(bool defaults);
    void audition();
    void stopAudition(const QString& message);
    void updateTransport();
    void play();
    bool busy() const;

    const EditProject initial;
    const std::function<bool()> current;
    const std::function<qint64()> pause;
    QAudioOutput* const output;
    QDoubleSpinBox* master = nullptr;
    QHash<int, QDoubleSpinBox*> tracks;
    QHash<int, QComboBox*> effects;
    QHash<int, QProgressBar*> meters;
    QProgressBar* mixed = nullptr;
    QLabel* status = nullptr;
    QPushButton* hear = nullptr;
    QPushButton* revert = nullptr;
    QPushButton* apply = nullptr;
    bool useDefaults = false;
    bool loading = false;
    bool discarded = false;
    float peak = 0;

    // Keep the cache alive until both the consumer and the writer close.
    std::unique_ptr<QTemporaryDir> cache;
    QString file;
    EditProject rendered;
    PreviewSources origins;
    PreviewFileStamp movie;
    qint64 start = 0;
    qint64 length = 0;
    VideoExport job;
    QMediaPlayer player;
    QAudioBufferOutput samples; // detach while the player is still alive
};

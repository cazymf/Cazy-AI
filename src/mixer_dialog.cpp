#include "mixer_dialog.h"

#include "audio_peak.h"
#include "editor_number_field.h"
#include "editor_viewport.h"
#include "settings_defaults.h"
#include "storage_paths.h"

#include <QAudioDevice>
#include <QAudioOutput>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>

namespace {
double percent(double level) { return qRound(level * 1000.) / 10.; }

// The shared exporter understands negative tracks as audio-only. Preserve
// their ordering, use a distinct bus per original track, and test the link
// before remapping so a detached video's sound is never played twice.
QList<EditClip> soundClips(const EditProject& project, ExportSettings& options)
{
    QList<EditClip> result;
    for (auto clip : project.clips) {
        if (clip.isTitle() || !clip.builtInAudioEnabled() || clip.volume <= 0) continue;
        const auto track = clip.track;
        const auto gain = project.trackVolumes.value(track, 1.);
        if (gain <= 0) continue;
        clip.track -= project.videoTracks;
        options.trackVolumes.insert(clip.track, gain);
        if (project.trackAudioEffects.contains(track))
            options.trackAudioEffects.insert(clip.track, project.trackAudioEffects.value(track));
        // Preserve source clocks, splits, fades, keyframes, pan and velocity.
        // No video provider is required for the private audio bus.
        clip.motionInterpolation = clip.rifeInterpolation = false;
        clip.velocityShutter = 0;
        clip.creativeEffects.clear();
        clip.transitionStyle.clear();
        result.append(std::move(clip));
    }
    return result;
}
}

MixerDialog::MixerDialog(const EditProject& project, std::function<bool()> isCurrent,
                         std::function<qint64()> pauseAndReadPlayhead, QAudioOutput* speakers,
                         QWidget* parent)
    : QDialog(parent), initial(project), current(std::move(isCurrent)),
      pause(std::move(pauseAndReadPlayhead)), output(speakers)
{
    setWindowTitle(tr("Audio mixer"));
    EditorViewport view(this, {580, qMin(620, 191 + 43 * (initial.audioTracks + initial.videoTracks))});
    auto* grid = new QGridLayout;
    view.body->setSpacing(0);
    view.body->addLayout(grid);
    grid->setColumnStretch(2, 2);
    grid->setColumnStretch(3, 1);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(4);
    const QStringList columns{tr("Channel"), tr("Volume"), tr("Effect"), tr("Peak")};
    for (int i = 0; i < columns.size(); ++i) {
        auto* label = new QLabel(columns.at(i));
        label->setObjectName("eyebrow");
        grid->addWidget(label, 0, i);
    }
    auto channel = [&](int row, const QString& name, const QString& id, QProgressBar*& meter) {
        auto* label = new QLabel(name);
        grid->addWidget(label, row, 0);
        auto* field = new EditorNumberField<QDoubleSpinBox>;
        field->setRange(0., 200.);
        field->setDecimals(1);
        field->setSingleStep(1.);
        field->setSuffix("%");
        field->setAccessibleName(name + tr(" volume"));
        field->setObjectName(id);
        label->setBuddy(field);
        grid->addWidget(field, row, 1);
        meter = new QProgressBar;
        meter->setObjectName(id + "Peak");
        meter->setRange(0, 100);
        meter->setValue(0);
        meter->setEnabled(false);
        meter->setMinimumWidth(80);
        meter->setAccessibleName(name + tr(" peak"));
        meter->setToolTip(row == 1 ? tr("Mixed output during an audition or rendered playback.")
                                   : tr("Individual levels during live timeline playback."));
        grid->addWidget(meter, row, 3);
        connect(field, &QDoubleSpinBox::valueChanged, this, &MixerDialog::change);
        return field;
    };
    master = channel(1, tr("Master"), "mixMaster", mixed);
    int row = 2;
    for (int track = initial.videoTracks - 1; track >= -initial.audioTracks; --track, ++row) {
        const auto name = track >= 0 ? tr("Video %1").arg(track + 1) : tr("Audio %1").arg(-track);
        tracks.insert(track, channel(row, name, QString("mixTrack%1").arg(track), meters[track]));
        auto* effect = new QComboBox;
        effect->setObjectName(QString("mixEffect%1").arg(track));
        effect->setAccessibleName(name + tr(" effect"));
        effect->addItems({tr("None"), tr("Bass boost"), tr("Voice clarity"), tr("Low-pass"), tr("Compressor")});
        effects.insert(track, effect);
        grid->addWidget(effect, row, 2);
        connect(effect, &QComboBox::currentIndexChanged, this, &MixerDialog::change);
    }
    view.body->addStretch();
    auto* transport = new QHBoxLayout;
    hear = new QPushButton(tr("Hear draft mix"));
    hear->setObjectName("hearMix");
    hear->setToolTip(tr("Pause the monitor and hear up to four seconds at the timeline playhead. Includes pending levels and effects."));
    auto* monitor = new QPushButton(tr("Play / pause monitor"));
    monitor->setObjectName("playMonitor");
    monitor->setToolTip(tr("Play the main monitor with its current settings. Mixer changes are applied on OK."));
    revert = new QPushButton(tr("Revert edits"));
    revert->setObjectName("revertMix");
    for (auto* button : {hear, monitor, revert}) {
        button->setAutoDefault(false);
        transport->addWidget(button);
    }
    view.frame->addLayout(transport);
    status = new QLabel;
    status->setObjectName("mixStatus");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    view.frame->addWidget(status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    apply = buttons->button(QDialogButtonBox::Ok);
    apply->setObjectName("applyMix");
    buttons->button(QDialogButtonBox::Cancel)->setObjectName("cancelMix");
    EditorDefaults::add(buttons, [this] { loadLevels(true); });
    view.frame->addWidget(buttons);
    connect(revert, &QPushButton::clicked, this, [this] { loadLevels(false); });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(this, &QDialog::finished, this, [this] { stopAudition({}); });
    connect(hear, &QPushButton::clicked, this, &MixerDialog::audition);
    connect(monitor, &QPushButton::clicked, this, [this] {
        if (!current()) { stopAudition(tr("The timeline changed. Reopen the mixer.")); return; }
        stopAudition(tr("Monitor playback uses the applied mix. Hear draft mix includes pending changes."));
        emit monitorRequested();
    });
    connect(&job, &VideoExport::finished, this, [this](bool ok, const QString& detail) {
        if (discarded) { updateTransport(); return; }
        if (!ok || !origins.unchanged()) {
            file.clear();
            stopAudition(ok ? tr("A source changed while mixing. Preview again.")
                            : tr("Could not preview this mix. %1").arg(detail));
            return;
        }
        movie = PreviewFileStamp::read(QFileInfo(file));
        play();
    });
    player.setAudioBufferOutput(&samples);
    if (output) player.setAudioOutput(output);
    connect(&samples, &QAudioBufferOutput::audioBufferReceived, this, [this](const QAudioBuffer& buffer) {
        if (!player.source().isEmpty()) peak = qMax(peak, audioPeak(buffer));
    });
    connect(&player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString& message) {
        if (!player.source().isEmpty()) stopAudition(tr("Could not play this mix. %1").arg(message));
    });
    connect(&player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus state) {
        if (state == QMediaPlayer::EndOfMedia) stopAudition(tr("Preview complete. OK applies these faders and effects."));
    });
    loadLevels(false);
}

EditProject MixerDialog::draft() const
{
    auto result = initial;
    // Keep imported fractional levels bit-for-bit unless the corresponding
    // control changed. A reset deliberately restores unity, even at 99.99%.
    if (useDefaults || master->value() != percent(initial.masterVolume))
        result.masterVolume = master->value() / 100.;
    for (auto it = tracks.cbegin(); it != tracks.cend(); ++it) {
        const int track = it.key();
        if (useDefaults || it.value()->value() != percent(initial.trackVolumes.value(track, 1.)))
            result.setTrackGain(track, it.value()->value() / 100.);
        const auto effect = TrackAudioEffect(effects.value(track)->currentIndex());
        if (effect == TrackAudioEffect::None) result.trackAudioEffects.remove(track);
        else result.trackAudioEffects.insert(track, effect);
    }
    return result;
}

void MixerDialog::loadLevels(bool defaults)
{
    loading = true;
    useDefaults = defaults;
    master->setValue(defaults ? 100. : percent(initial.masterVolume));
    for (auto it = tracks.cbegin(); it != tracks.cend(); ++it) {
        it.value()->setValue(defaults ? 100. : percent(initial.trackVolumes.value(it.key(), 1.)));
        effects.value(it.key())->setCurrentIndex(defaults ? 0 : int(initial.trackAudioEffects.value(it.key())));
    }
    loading = false;
    change();
}

void MixerDialog::change()
{
    if (loading) return;
    const bool dirty = draft() != initial;
    apply->setEnabled(dirty);
    revert->setEnabled(dirty);
    stopAudition(dirty ? tr("Preview up to 4 s at the playhead. OK applies all changes.")
                       : tr("Preview up to 4 s at the playhead. Track peaks show live playback."));
}

bool MixerDialog::busy() const { return job.isRunning() || !player.source().isEmpty(); }

void MixerDialog::updateTransport()
{
    hear->setEnabled(!initial.clips.isEmpty() && !(discarded && job.isRunning()));
    hear->setText(job.isRunning() ? tr("Cancel preview")
                  : busy() ? tr("Stop preview") : tr("Hear draft mix"));
}

void MixerDialog::stopAudition(const QString& message)
{
    discarded = true;
    if (job.isRunning()) {
        file.clear();
        job.cancel();
    }
    if (!player.source().isEmpty()) {
        player.stop();
        player.setSource({});
    }
    peak = 0;
    status->setToolTip(message.size() > 200 ? message : QString());
    status->setText(message.size() > 200 ? message.left(199) + QChar(0x2026) : message);
    updateTransport();
}

void MixerDialog::audition()
{
    if (busy()) { stopAudition(tr("Draft preview stopped.")); return; }
    if (!current()) { stopAudition(tr("The timeline changed. Reopen the mixer.")); return; }
    if (output && output->device().isNull()) {
        stopAudition(tr("No audio output device is available."));
        return;
    }
    const auto pending = draft();
    if (pending.masterVolume <= 0) { stopAudition(tr("Master output is muted.")); return; }
    const auto at = pause();
    const auto duration = pending.durationMs();
    const auto from = qBound<qint64>(0, at, qMax<qint64>(0, duration - 500));
    const auto end = qMin(from + 4000, duration);
    if (pending == rendered && !file.isEmpty() && from == start && movie.intact() && origins.unchanged()) {
        play();
        return;
    }
    ExportSettings options{192, 108, initial.canvas.fps, 24, false};
    options.canvas = {192, 108, initial.canvas.fps};
    options.masterVolume = pending.masterVolume;
    options.preview = true;
    auto clips = soundClips(pending, options);
    qint64 last = 0;
    for (const auto& clip : std::as_const(clips))
        if (clip.timelineStartMs < end) last = qMax(last, clip.timelineEndMs());
    if (last <= from) {
        stopAudition(tr("No unmuted clips in this range. Move the timeline playhead or raise a fader."));
        return;
    }
    const auto scratch = cazyTempDirectory();
    cache = std::make_unique<QTemporaryDir>((scratch.isEmpty() ? QDir::temp() : QDir(scratch))
                                           .filePath(".CazyAI-mix-XXXXXX"));
    if (!cache->isValid()) { stopAudition(tr("Could not create a private preview folder.")); return; }
    file = cache->filePath("mix.mp4");
    start = options.rangeStartMs = from;
    length = options.rangeDurationMs = qMin(last, end) - from;
    rendered = pending;
    origins = PreviewSources::capture(clips, {}, start, start + length, options.fps);
    discarded = false;
    status->setToolTip({});
    status->setText(tr("Preparing %1 s of the draft mix…").arg(length / 1000., 0, 'f', 2));
    job.start(clips, file, options);
    updateTransport();
}

void MixerDialog::play()
{
    if (!current()) { stopAudition(tr("The timeline changed. Reopen the mixer.")); return; }
    discarded = false;
    status->setToolTip({});
    status->setText(tr("Draft mix from %1 s to %2 s. Editing a fader stops the preview.")
                        .arg(start / 1000., 0, 'f', 2).arg((start + length) / 1000., 0, 'f', 2));
    player.setSource(QUrl::fromLocalFile(file));
    if (discarded) return;
    player.play();
    updateTransport();
    if (!discarded) emit auditionReady(file, start, length);
}

void MixerDialog::updateMeters(bool live, float monitorPeak, const QHash<int, float>& trackPeaks)
{
    if (busy() && !discarded && !current()) stopAudition(tr("The timeline changed. Reopen the mixer."));
    const bool tracksActive = live && !busy();
    mixed->setEnabled(!tracksActive);
    mixed->setValue(tracksActive ? 0 : qBound(0, qRound(100 * (busy() ? peak : monitorPeak)), 100));
    peak = 0;
    for (auto it = meters.cbegin(); it != meters.cend(); ++it) {
        it.value()->setEnabled(tracksActive);
        it.value()->setValue(tracksActive ? qBound(0, qRound(trackPeaks.value(it.key()) * 100), 100) : 0);
    }
}

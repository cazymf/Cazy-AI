#include "impact_dialog.h"
#include "editor_number_field.h"
#include "effect_center_dialog.h"
#include "editor_viewport.h"
#include "impact_fx.h"
#include "render_loop.h"

#include <QtConcurrentRun>
#include <QCheckBox>
#include <QFileInfo>
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <tuple>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

// A slider with nonuniform tick positions. Arrow keys step between real
// markers and mouse selection seeks the closest accent on the clip clock.
class ImpactStrip final : public QSlider {
public:
    ImpactStrip() : QSlider(Qt::Horizontal)
    {
        setObjectName("impactStrip");
        setAccessibleName("Choose an accent to preview");
        setToolTip("Click a mark or use the arrow keys to preview a hit");
        setMinimumHeight(34);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
    }

    void updatePeaks(const QList<qint64>& peaks, qint64 duration, qint64 nearTime)
    {
        const QSignalBlocker block(this);
        times = peaks;
        length = qMax<qint64>(1, duration);
        setRange(0, qMax(0, int(times.size()) - 1));
        setEnabled(!times.isEmpty());
        seek(nearTime);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto line = rect().adjusted(1, 1, -1, -1);
        p.setBrush(QColor("#101216"));
        p.setPen(QColor(hasFocus() ? "#57E3BF" : "#343C49"));
        p.drawRoundedRect(line, 5, 5);
        const auto x = [&](qint64 t) { return 8 + qRound((width() - 16) * double(t) / length); };
        for (const auto time : std::as_const(times))
            p.fillRect(x(time) - 1, 9, 2, height() - 18, QColor("#8BB4E6"));
        if (times.isEmpty()) return;
        const int active = x(times.at(value()));
        p.fillRect(active - 2, 5, 4, height() - 10, QColor("#FF796E"));
        p.setBrush(QColor("#FF796E"));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPoint(active, height()/2), 5, 5);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
            seek(qRound64((event->position().x() - 8) * length / qMax(1, width() - 16)));
        else event->ignore();
    }

private:
    void seek(qint64 t)
    {
        if (times.isEmpty()) return;
        const auto it = std::lower_bound(times.cbegin(), times.cend(), t);
        const auto nearest = it != times.cbegin() && (it == times.cend() || t - *(it-1) <= *it - t) ? it-1 : it;
        setValue(int(nearest - times.cbegin()));
    }
    QList<qint64> times;
    qint64 length = 1;
};

ImpactDialog::ImpactDialog(const EditProject& project, int index, qint64 localMs, QWidget* parent,
                           const QSet<int>& selection)
    : QDialog(parent), draft(project), target(index), inspecting(index), original(project.clips.at(index)), edited(original),
      initial(localMs >= 0 && localMs < original.durationMs() ? localMs : original.durationMs() / 2),
      at(initial)
{
    setWindowTitle("Impact designer");
    EditorViewport surface(this, {786, 724});
    auto* body = surface.body;
    auto* header = new QHBoxLayout;
    styles = new QComboBox(this);
    styles->setObjectName("impactStyle");
    styles->setAccessibleName("Impact style");
    for (const auto& style : impactStyles())
        styles->addItem(style.name + (style.hasCenter ? "  ·  GPU" : ""), style.id);
    header->addWidget(styles, 1);
    before = new QPushButton("Show original", this);
    before->setCheckable(true);
    before->setAutoDefault(false);
    before->setObjectName("impactCompare");
    header->addWidget(before);
    body->addLayout(header);
    placement = new QComboBox(this);
    placement->setObjectName("impactPlacement");
    placement->setAccessibleName("Place impact");
    for (int i = 0; i <= int(RhythmSource::Highlights); ++i) placement->addItem(rhythmLabel(RhythmSource(i)));
    placement->setToolTip("Use beats from audio or markers already on the timeline. A hit uses a Contact marker.");
    header->insertWidget(1, placement);
    description = new QLabel(this);
    description->setWordWrap(true);
    body->addWidget(description);
    preview = new RenderLoop("impact", this);
    body->addWidget(preview, 1);
    auto* fields = new QFormLayout;
    auto* amount = new QHBoxLayout;
    auto* slider = new QSlider(Qt::Horizontal, this);
    slider->setRange(1, 200);
    slider->setValue(100);
    slider->setAccessibleName("Impact strength");
    strength = new EditorNumberField<QSpinBox>(this);
    strength->setObjectName("impactStrength");
    strength->setRange(1, 200);
    strength->setValue(100);
    strength->setSuffix("%");
    amount->addWidget(slider, 1);
    amount->addWidget(strength);
    fields->addRow("Strength", amount);
    length = new EditorNumberField<QSpinBox>(this);
    length->setObjectName("impactDuration");
    length->setRange(120, 3000);
    length->setSingleStep(30);
    length->setSuffix(" ms");
    length->setKeyboardTracking(false);
    auto* options = new QHBoxLayout;
    options->addWidget(length);
    flash = new QCheckBox("Light hit", this);
    flash->setChecked(true);
    flash->setObjectName("impactFlash");
    options->addWidget(flash);
    options->addStretch();
    fields->addRow("Duration", options);
    body->addLayout(fields);

    auto* origin = new QWidget;
    auto* axes = new QHBoxLayout(origin);
    axes->setContentsMargins(0,0,0,0);
    const auto coordinate = [axes](const char* name, const QString& label) {
        auto* spin = new EditorNumberField<QDoubleSpinBox>;
        spin->setObjectName(name);
        spin->setAccessibleName("Effect center " + label);
        spin->setRange(0,100);
        spin->setSuffix("%");
        spin->setValue(50);
        spin->setKeyboardTracking(false);
        axes->addWidget(new QLabel(label));
        axes->addWidget(spin,1);
        return spin;
    };
    pickCenter = new QPushButton("Pick center…");
    pickCenter->setAutoDefault(false);
    pickCenter->setObjectName("impactPickCenter");
    pickCenter->setToolTip("Set the center directly on the cropped image at this hit.");
    axes->addWidget(pickCenter);
    originX = coordinate("impactCenterX","X");
    originY = coordinate("impactCenterY","Y");
    auto* recenter = new QPushButton("Recenter");
    recenter->setAutoDefault(false);
    recenter->setObjectName("impactRecenter");
    axes->addWidget(recenter);
    origin->setToolTip("Position within the effect input before clip transforms. X runs left to right and Y runs top to bottom.");
    body->addWidget(origin);

    rhythm = new QWidget;
    auto* pattern = new QVBoxLayout(rhythm);
    pattern->setContentsMargins(0, 0, 0, 0);
    visuals.insert(index);
    for (int id : selection) {
        if (id < 0 || id >= project.clips.size()) continue;
        const auto& c = project.clips.at(id);
        if (c.track >= 0 && !c.isTitle()) visuals.insert(id);
    }
    auto* scope = new QWidget;
    auto* groupRow = new QHBoxLayout(scope);
    groupRow->setContentsMargins(0,0,0,0);
    across = new QCheckBox(tr("All selected clips (%1)").arg(visuals.size()));
    across->setObjectName("impactAcrossClips");
    across->setToolTip(tr("Keep one rhythm through cuts. A cue on stacked clips affects each selected picture. "
                          "Gaps, titles and audio clips do not count."));
    inspect = new QComboBox;
    inspect->setObjectName("impactInspectClip");
    inspect->setAccessibleName(tr("Preview affected clip"));
    inspect->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    inspect->setMinimumContentsLength(7);
    groupRow->addWidget(across);
    groupRow->addWidget(inspect, 1);
    scope->setVisible(visuals.size() > 1);
    pattern->addWidget(scope);
    auto* soundtrack = new QWidget;
    auto* sourceRow = new QHBoxLayout(soundtrack);
    sourceRow->setContentsMargins(0,0,0,0);
    sources = new QComboBox;
    sources->setObjectName("impactSource");
    sources->setAccessibleName("Rhythm source");
    sources->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    sources->setMinimumContentsLength(9);
    listSources();
    analyze = new QPushButton("Analyze");
    analyze->setObjectName("impactAnalyze");
    analyze->setAutoDefault(false);
    sourceRow->addWidget(new QLabel("Soundtrack"));
    sourceRow->addWidget(sources, 1);
    sourceRow->addWidget(analyze);
    pattern->addWidget(soundtrack);
    const auto number = [](const char* name, const QString& label, int low, int high, int value) {
        auto* n = new EditorNumberField<QSpinBox>;
        n->setObjectName(name);
        n->setAccessibleName(label);
        n->setRange(low, high);
        n->setValue(value);
        n->setKeyboardTracking(false);
        return n;
    };
    step = number("impactEvery", "Accent every Nth marker", 1, 16, 1);
    phase = number("impactPhase", "First marker to use", 1, 1, 1);
    gap = number("impactGap", "Minimum time between accents", 20, 5000, 150);
    gap->setSuffix(" ms");
    gap->setSingleStep(25);
    auto* cadence = new QHBoxLayout;
    cadence->addWidget(new QLabel("Every"));
    cadence->addWidget(step);
    cadence->addWidget(new QLabel("Start on"));
    cadence->addWidget(phase);
    cadence->addWidget(new QLabel("Min gap"));
    cadence->addWidget(gap);
    pattern->addLayout(cadence);
    auto* marks = new QHBoxLayout;
    strip = new ImpactStrip;
    counter = new QLabel;
    counter->setObjectName("impactCounter");
    marks->addWidget(strip, 1);
    marks->addWidget(counter);
    pattern->addLayout(marks);
    body->addWidget(rhythm);
    rhythm->hide();
    message = new QLabel(this);
    message->setObjectName("impactStatus");
    message->setWordWrap(true);
    message->setTextFormat(Qt::PlainText);
    body->addWidget(message);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, this);
    auto* defaults = buttons->addButton(tr("Reset to defaults"), QDialogButtonBox::ResetRole);
    defaults->setObjectName("impactResetDefaults");
    defaults->setAutoDefault(false);
    defaults->setToolTip(tr("Reset strength, duration, center and spacing for this style. "
                            "Keep the placement mode, soundtrack and its markers."));
    apply = buttons->button(QDialogButtonBox::Apply);
    apply->setText("Add impact");
    apply->setObjectName("applyImpact");
    apply->setProperty("primary", true);
    surface.frame->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(apply, &QPushButton::clicked, this, &QDialog::accept);
    connect(slider, &QSlider::valueChanged, strength, &QSpinBox::setValue);
    connect(strength, &QSpinBox::valueChanged, slider, &QSlider::setValue);
    connect(strength, &QSpinBox::valueChanged, this, &ImpactDialog::updateControls);
    connect(length, &QSpinBox::valueChanged, this, &ImpactDialog::updateControls);
    connect(flash, &QCheckBox::toggled, this, &ImpactDialog::updateControls);
    connect(originX, &QDoubleSpinBox::valueChanged, this, &ImpactDialog::updateControls);
    connect(originY, &QDoubleSpinBox::valueChanged, this, &ImpactDialog::updateControls);
    connect(pickCenter, &QPushButton::clicked, this, [this] {
        if (schedule.localPeaks.isEmpty()) return;
        preview->reset("Picking the effect center…");
        EffectCenterDialog picker(original, int(original.creativeEffects.size()), at, draft.canvas,
                                  {originX->value() / 100., originY->value() / 100.}, this);
        if (picker.exec() == QDialog::Accepted) {
            const auto point = picker.center();
            const QSignalBlocker lockX(originX), lockY(originY);
            originX->setValue(100. * point.x());
            originY->setValue(100. * point.y());
        }
        updateControls();
    });
    connect(recenter,&QPushButton::clicked,this,[this] {
        const QSignalBlocker lockX(originX), lockY(originY);
        originX->setValue(50);
        originY->setValue(50);
        updateControls();
    });
    connect(before, &QPushButton::toggled, this, &ImpactDialog::updateControls);
    connect(placement, &QComboBox::currentIndexChanged, this, [this, soundtrack](int mode) {
        analysisError.clear();
        rhythm->setVisible(mode > 0);
        soundtrack->setVisible(!markerClock(RhythmSource(mode)));
        // Exposure pulses are opt-in when repeating on either clock.
        if (mode) { const QSignalBlocker block(flash); flash->setChecked(false); }
        else at = initial;
        if (across->isChecked()) listSources();
        updateControls();
    });
    connect(across, &QCheckBox::toggled, this, [this] {
        analysisError.clear();
        listSources();
        updateControls();
    });
    connect(inspect, &QComboBox::currentIndexChanged, this, [this](int n) {
        if (n < 0) return;
        const auto i = inspect->itemData(n).toInt();
        if (changes.contains(i)) inspectClip(i, 0);
    });
    connect(sources, &QComboBox::currentIndexChanged, this, [this] {
        analysisError.clear();
        updateControls();
    });
    connect(step, &QSpinBox::valueChanged, this, [this](int count) {
        const QSignalBlocker block(phase);
        phase->setRange(1, count);
        updateControls();
    });
    for (auto* spin : {phase, gap})
        connect(spin, &QSpinBox::valueChanged, this, &ImpactDialog::updateControls);
    connect(strip, &QSlider::valueChanged, this, [this](int i) {
        if (i < 0 || i >= schedule.localPeaks.size() || !placement->currentIndex()) return;
        at = schedule.localPeaks.at(i);
        showTiming();
        refreshPreview();
    });
    connect(analyze, &QPushButton::clicked, this, &ImpactDialog::analyzeSource);
    connect(&analysis, &QFutureWatcher<MusicAnalysisResult>::finished, this, [this] {
        const int source = measuring;
        measuring = -1;
        if (source >= 0 && !analysis.isCanceled() && analysis.future().resultCount()) {
            const auto result = analysis.result();
            analysisError = result.error;
            if (analysisError.isEmpty()) {
                draft.clips[source].music = result.music;
            }
        }
        updateControls();
    });
    auto selectStyle = [this,origin] {
        const auto& style = impactStyles().at(styles->currentIndex());
        const QSignalBlocker block(length);
        length->setValue(style.durationMs);
        origin->setVisible(style.hasCenter);
        description->setText(style.description + (style.hasCenter ? ". Requires an OpenCL GPU." : "."));
        strength->setToolTip(style.id == "impact.wave"
            ? "Adjust recoil and color fringe. Duration controls how fast the ring expands."
            : "Adjust the strength of the effect layers.");
        flash->setVisible(style.id != "impact.recoil" && style.id != "impact.dream");
        updateControls();
    };
    connect(styles, &QComboBox::currentIndexChanged, this, selectStyle);
    connect(defaults, &QPushButton::clicked, this, [this, slider] {
        const QSignalBlocker lockStrength(strength), lockSlider(slider), lockLength(length), lockLight(flash);
        const QSignalBlocker lockX(originX), lockY(originY), lockCompare(before);
        const QSignalBlocker lockStep(step), lockPhase(phase), lockGap(gap);
        strength->setValue(100);
        slider->setValue(strength->value());
        length->setValue(impactStyles().at(styles->currentIndex()).durationMs);
        originX->setValue(50);
        originY->setValue(50);
        step->setValue(1);
        phase->setRange(1, 1);
        gap->setValue(150);
        if (across->isChecked()) {
            const QSignalBlocker lockAcross(across);
            across->setChecked(false);
            listSources();
        }
        // Never enable repeating flashes when resetting a rhythm pattern.
        flash->setChecked(placement->currentIndex() == 0);
        before->setChecked(false);
        updateControls();
    });
    selectStyle();
}

ImpactDialog::~ImpactDialog()
{
    if (measuring >= 0) analysis.cancel();
}

void ImpactDialog::selectRhythm(const QString& style, RhythmSource clock, int every, bool light, bool group)
{
    if (group && visuals.size() > 1) across->setChecked(true);
    styles->setCurrentIndex(qMax(0, styles->findData(style)));
    placement->setCurrentIndex(int(clock));
    step->setValue(every);
    flash->setChecked(light);
    if (!markerClock(clock) && sources->currentIndex() >= 0
        && draft.clips.at(sources->currentData().toInt()).music == ClipMusic{})
        analyzeSource();
}

void ImpactDialog::analyzeSource()
{
    if (measuring >= 0) {
        analysis.cancel();
        analyze->setEnabled(false);
        message->setText("Canceling audio analysis…");
        return;
    }
    if (markerClock(RhythmSource(placement->currentIndex())) || sources->currentIndex() < 0) return;
    measuring = sources->currentData().toInt();
    analysisError.clear();
    updateControls();
    analysis.setFuture(QtConcurrent::run([clip = draft.clips.at(measuring)](QPromise<MusicAnalysisResult>& job) {
        job.addResult(analyzeMusic(clip, job));
    }));
}

bool ImpactDialog::grouped() const
{
    return placement->currentIndex() > 0 && visuals.size() > 1 && across->isChecked();
}

void ImpactDialog::listSources()
{
    const QSignalBlocker lock(sources);
    const auto previous = sources->currentData();
    sources->clear();
    for (int i : impactSources(draft, grouped() ? visuals : QSet<int>{target})) {
        const auto& c = draft.clips.at(i);
        const auto name = QString("%1%2  ·  %3 s  ·  %4").arg(c.track < 0 ? "A" : "V")
            .arg(c.track < 0 ? -c.track : c.track + 1).arg(c.timelineStartMs / 1000., 0, 'f', 2)
            .arg(QFileInfo(c.path).fileName());
        sources->addItem(name, i);
        sources->setItemData(sources->count()-1, name, Qt::ToolTipRole);
    }
    if (previous.isValid() && sources->findData(previous) >= 0)
        sources->setCurrentIndex(sources->findData(previous));
}

EditProject ImpactDialog::resultProject() const
{
    auto result = draft;
    for (auto it = changes.cbegin(); it != changes.cend(); ++it)
        result.clips[it.key()] = it.value();
    return result;
}

qint64 ImpactDialog::localPeak() const { return at; }

void ImpactDialog::updateControls()
{
    const auto previous = inspecting;
    inspecting = target;
    original = draft.clips.at(target);
    edited = original;
    schedule = {};
    changes.clear();
    batch = {};
    const QSignalBlocker block(inspect);
    inspect->clear();
    inspect->setVisible(grouped());
    const bool busy = measuring >= 0;
    const bool synced = placement->currentIndex() > 0;
    const int index = sources->currentIndex() < 0 ? -1 : sources->currentData().toInt();
    placement->setEnabled(!busy);
    across->setEnabled(!busy);
    sources->setEnabled(!busy && index >= 0);
    analyze->setEnabled(index >= 0);
    analyze->setText(busy ? "Stop analysis" :
        index >= 0 && draft.clips.at(index).music != ClipMusic{} ? "Analyze again" : "Analyze");
    apply->setEnabled(false);
    apply->setText(synced ? "Add accents" : "Add impact");
    before->setText(before->isChecked() ? "Show effect" : "Show original");
    const RhythmTiming timing{RhythmSource(placement->currentIndex()), step->value(), phase->value()-1, gap->value()};
    QString error;
    if (busy) error = "Analyzing the selected audio locally…";
    else if (!synced) batch.peaks.insert(target, QList<qint64>{initial});
    else if (!markerClock(timing.clock) && index < 0)
        error = "Add a soundtrack that overlaps the selection to sync impacts.";
    else if (!markerClock(timing.clock) && !analysisError.isEmpty()) error = analysisError;
    else impactSchedule(draft, grouped() ? visuals : QSet<int>{target}, index, timing, batch, error);
    if (error.isEmpty()) {
        for (auto it = batch.peaks.cbegin(); it != batch.peaks.cend(); ++it) {
            auto c = draft.clips.at(it.key());
            if (!applyImpactSeries(c, styles->currentData().toString(), it.value(),
                                   length->value(), strength->value(), flash->isChecked(), error,
                                   QPointF(originX->value()/100., originY->value()/100.))) {
                if (grouped()) error = QString("V%1 at %2 s. %3 Nothing applied.")
                    .arg(c.track+1).arg(c.timelineStartMs/1000., 0, 'f', 3).arg(error);
                changes.clear();
                break;
            }
            changes.insert(it.key(), std::move(c));
        }
    }
    pickCenter->setEnabled(!changes.isEmpty());
    if (!error.isEmpty()) {
        strip->updatePeaks({}, original.durationMs(), 0);
        counter->clear();
        preview->reset(busy ? "Analyzing audio…" : "Preview unavailable");
        message->setText(error.left(240));
        message->setToolTip(error);
        return;
    }
    message->setToolTip({});
    int focus = target;
    if (grouped()) {
        auto ids = changes.keys();
        std::sort(ids.begin(), ids.end(), [&](int a, int b) {
            const auto& x = draft.clips.at(a);
            const auto& y = draft.clips.at(b);
            return std::tie(x.timelineStartMs, x.track, a) < std::tie(y.timelineStartMs, y.track, b);
        });
        for (int i : std::as_const(ids)) {
            const auto& c = draft.clips.at(i);
            const auto label = QString("V%1  %2 s  %3").arg(c.track+1)
                .arg(c.timelineStartMs / 1000., 0, 'f', 3).arg(QFileInfo(c.path).fileName());
            inspect->addItem(label, i);
            inspect->setItemData(inspect->count()-1, label, Qt::ToolTipRole);
        }
        focus = changes.contains(previous) ? previous : ids.first();
        inspect->setCurrentIndex(inspect->findData(focus));
        apply->setText(ids.size() == 1 ? tr("Apply to 1 clip") : tr("Apply to %1 clips").arg(ids.size()));
    }
    inspectClip(focus, previous == focus ? at : focus == target ? initial : 0);
}

void ImpactDialog::inspectClip(int index, qint64 nearMs)
{
    inspecting = index;
    original = draft.clips.at(index);
    edited = changes.value(index);
    schedule = {batch.peaks.value(index), batch.markers, batch.merged};
    strip->updatePeaks(schedule.localPeaks, original.durationMs(), nearMs);
    at = schedule.localPeaks.at(strip->value());
    apply->setEnabled(!before->isChecked());
    showTiming();
    refreshPreview();
}

void ImpactDialog::showTiming()
{
    const bool synced = placement->currentIndex() > 0;
    counter->setText(QString("%1 / %2").arg(strip->value()+1).arg(schedule.localPeaks.size()));
    QString line = QString("Peak at %1 s on the timeline. Silent clip preview. %2 editable layers.")
        .arg((at + original.timelineStartMs) / 1000., 0, 'f', 3)
        .arg(edited.creativeEffects.size() - original.creativeEffects.size());
    if (synced) {
        if (grouped())
            line += QString(" %1 of %2 cues across %3 of %4 clips.")
                .arg(batch.used).arg(batch.markers).arg(changes.size()).arg(visuals.size());
        else
            line += QString(" %1 of %2 markers used.").arg(schedule.localPeaks.size()).arg(schedule.markers);
        if (schedule.merged) line += QString(" %1 skipped for spacing.").arg(schedule.merged);
    }
    message->setText(line);
}

void ImpactDialog::refreshPreview()
{
    auto clip = before->isChecked() ? original : edited;
    clip.volume = 0;
    clip.track = 0;
    // Preserve the clip's global phase across trimmed previews.
    clip.transitionStyle.clear();
    clip.transitionMs = clip.transitionOffsetMs = 0;
    const auto lead = qMax(330, qRound(.42 * length->value()));
    const auto start = qMax<qint64>(0, at - lead);
    preview->request({clip}, draft.canvas, clip.timelineStartMs + start,
        qMin<qint64>(clip.durationMs() - start, at - start + length->value() + 200));
}

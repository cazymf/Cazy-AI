#include "gain_dialog.h"

#include "audio_envelope.h"
#include "audio_waveform.h"
#include "edit_project.h"
#include "editor_number_field.h"
#include "editor_viewport.h"
#include "settings_defaults.h"
#include "storage_paths.h"

#include <QDoubleSpinBox>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QtConcurrentRun>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>

namespace {
using Key = EditClip::AudioGainKey;
QString seconds(double ms) { return QString::number(ms / 1000., 'f', 3) + " s"; }

class GainPlot final : public QWidget {
public:
    GainPlot(EditClip& edit, qint64 localMs, QWidget* parent)
        : QWidget(parent), clip(edit), keys(edit.audioGainKeys),
          length(edit.localTimeForSource(edit.endMs)), span(length), cursor(source(localMs))
    {
        setObjectName("gainPlot");
        setAccessibleName(tr("Clip volume automation in playback time"));
        setMinimumSize(350, 190);
        setFocusPolicy(Qt::StrongFocus);
        setToolTip(tr("Click to add a point. Shift-click positions the cursor. Drag a point or use arrow keys."));
        debounce.setSingleShot(true);
        connect(&debounce, &QTimer::timeout, this, [this] { requestPeaks(); });
        active = indexOf(cursor);
        queuePeaks();
    }
    ~GainPlot() override { if (cancel) cancel->store(true); }
    EditClip& clip;
    QList<Key>& keys;
    const double length;
    double first = 0., span;
    qint64 cursor;
    int active = -1;
    QString notice, waveStatus;
    std::function<void()> changed;
    bool canUndo() const { return !past.isEmpty(); }
    bool canRedo() const { return !future.isEmpty(); }
    bool canZoomIn() const { return span > 50.; }
    bool canZoomOut() const { return span < length; }
    void zoom(double factor)
    {
        span = qBound(qMin(50., length), span * factor, length);
        first = qBound(0., local(cursor) - span / 2., length - span);
        queuePeaks();
        refresh();
    }
    void undo() { restore(past, future); }
    void redo() { restore(future, past); }
    void select(qint64 time)
    {
        cursor = qBound(clip.startMs, time, clip.endMs);
        active = indexOf(cursor);
        followCursor();
        refresh();
    }
    void deselect()
    {
        active = -1;
        refresh();
    }
    void replace(QList<Key> next, qint64 time)
    {
        if (keys != next) save();
        keys = std::move(next);
        select(time);
    }
    void insert(const AudioEnvelope::Change& change)
    {
        EditClip copy = clip;
        QString reason;
        if (!AudioEnvelope::insert(copy, change, reason)) { refresh(reason); return; }
        replace(std::move(copy.audioGainKeys), source(change.atMs));
    }
    void add(qint64 time, double level)
    {
        if (const int i = indexOf(time); i >= 0) { select(time); return; }
        if (keys.size() == EditClip::maxAudioGainKeys) {
            refresh(tr("This clip already has 32 points. Remove a point first."));
            return;
        }
        save();
        auto it = std::lower_bound(keys.begin(), keys.end(), time, [](const Key& key, qint64 t) {
            return key.sourceMs < t;
        });
        keys.insert(it, {time, qBound(0., level, 2.)});
        select(time);
    }
    void remove()
    {
        if (active < 0) return;
        save();
        keys.removeAt(active);
        select(cursor);
    }
    void movePoint(qint64 time, double level, bool drag = false)
    {
        if (active < 0) { select(time); return; }
        const auto low = active ? qMax(clip.startMs, keys.at(active - 1).sourceMs + 1) : clip.startMs;
        const auto high = active + 1 < keys.size()
            ? qMin(clip.endMs, keys.at(active + 1).sourceMs - 1) : clip.endMs;
        const Key next{qBound(low, time, high), qBound(0., level, 2.)};
        if (next != keys.at(active)) {
            if (!drag || !savedDrag) save();
            savedDrag = drag;
            keys[active] = next;
            cursor = next.sourceMs;
            followCursor();
        }
        refresh(next.sourceMs == time ? QString{} : tr("Keep the point between its neighbors."));
    }
    double local(qint64 sourceMs) const { return clip.localTimeForSource(sourceMs); }
    qint64 source(double time) const
    {
        return qBound(clip.startMs, qRound64(clip.sourceForLocalTime(time)), clip.endMs);
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor("#101318"));
        const auto box = plot();
        const QColor ink("#ABB3BF"), mint("#57E3BF"), grid("#2D333C");
        for (int i = 0; i <= 4; ++i) {
            const double y = yFor(i / 2.);
            p.setPen(grid);
            p.drawLine(QPointF(box.left(), y), QPointF(box.right(), y));
            p.setPen(i == 2 ? mint : ink);
            p.drawText(QRectF(0, y - 11, box.left() - 8, 22), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(i * 50) + "%");
        }
        const int ticks = qBound(2, int(box.width() / 108.), 8);
        for (int i = 0; i <= ticks; ++i) {
            const auto time = first + span * i / ticks;
            const auto x = xFor(time);
            p.setPen(grid);
            p.drawLine(QPointF(x, box.top()), QPointF(x, box.bottom()));
            p.setPen(ink);
            p.drawText(QRectF(qBound(0., x - 49., width() - 99.), box.bottom() + 4, 98, 22),
                       Qt::AlignCenter, seconds(time));
        }
        p.save();
        p.setClipRect(box.adjusted(-7, -7, 7, 7));
        if (!peaks.isEmpty()) {
            p.setPen(QPen(QColor(100, 147, 192, 145), 1.2));
            const auto mid = box.center().y();
            for (int i = 0; i < peaks.size(); ++i) {
                const auto time = waveFrom + (waveTo - waveFrom) * (i + .5) / peaks.size();
                const double x = xFor(clip.localTimeForSource(time));
                const double amplitude = peaks.at(i) * box.height() * .47;
                if (amplitude > .4) p.drawLine(QPointF(x, mid - amplitude), QPointF(x, mid + amplitude));
            }
        }
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath curve;
        curve.moveTo(box.left(), yFor(AudioEnvelope::gainAt(clip, first)));
        for (const auto& key : keys) {
            const auto time = local(key.sourceMs);
            if (time > first && time < first + span) curve.lineTo(xFor(time), yFor(key.gain));
        }
        curve.lineTo(box.right(), yFor(AudioEnvelope::gainAt(clip, first + span)));
        p.setPen(QPen(mint, 2.2));
        p.drawPath(curve);
        p.setPen(QPen(QColor("#FF8B77"), 1.5, Qt::DashLine));
        const auto x = xFor(local(cursor));
        p.drawLine(QPointF(x, box.top()), QPointF(x, box.bottom()));
        for (int i = 0; i < keys.size(); ++i) {
            const double t = local(keys.at(i).sourceMs);
            if (t < first || t > first + span) continue;
            p.setPen(QPen(QColor("#101318"), 2));
            p.setBrush(i == active ? mint : QColor("#F1F3F7"));
            const double radius = i == active ? 6. : 4.5;
            p.drawEllipse(QPointF(xFor(t), yFor(keys.at(i).gain)), radius, radius);
        }
        p.restore();
        if (hasFocus()) { p.setPen(mint); p.setBrush(Qt::NoBrush); p.drawRect(rect().adjusted(0, 0, -1, -1)); }
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton) return;
        dragging = savedDrag = false;
        const auto p = event->position();
        if (event->modifiers().testFlag(Qt::ShiftModifier)) {
            if (plot().contains(p)) select(timeFor(p));
            return;
        }
        int nearest = -1;
        double distance = 9.;
        for (int i = 0; i < keys.size(); ++i) {
            const auto t = local(keys.at(i).sourceMs);
            if (t < first || t > first + span) continue;
            const auto d = QLineF(p, QPointF(xFor(t), yFor(keys.at(i).gain))).length();
            if (d < distance) { nearest = i; distance = d; }
        }
        if (nearest >= 0) select(keys.at(nearest).sourceMs);
        else if (plot().contains(p)) {
            const int old = int(keys.size());
            add(timeFor(p), gainFor(p));
            savedDrag = keys.size() > old;
            if (!savedDrag) return;
        } else return;
        dragging = true;
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (dragging && event->buttons().testFlag(Qt::LeftButton))
            movePoint(timeFor(event->position()), gainFor(event->position()), true);
    }
    void mouseReleaseEvent(QMouseEvent*) override { dragging = savedDrag = false; }
    void keyPressEvent(QKeyEvent* event) override
    {
        const auto step = event->modifiers().testFlag(Qt::ShiftModifier) ? 10 : 1;
        const auto gain = AudioEnvelope::gainAt(clip, local(cursor));
        switch (event->key()) {
        case Qt::Key_Delete: remove(); return;
        case Qt::Key_Left: movePoint(cursor - step, gain); return;
        case Qt::Key_Right: movePoint(cursor + step, gain); return;
        case Qt::Key_Up: if (active >= 0) movePoint(cursor, gain + step * .01); return;
        case Qt::Key_Down: if (active >= 0) movePoint(cursor, gain - step * .01); return;
        default: QWidget::keyPressEvent(event);
        }
    }
private:
    struct State { QList<Key> keys; qint64 cursor; };
    QList<State> past, future;
    bool dragging = false, savedDrag = false;
    QTimer debounce;
    QList<float> peaks;
    qint64 waveFrom = 0, waveTo = 0;
    std::shared_ptr<std::atomic_bool> cancel;
    QRectF plot() const { return QRectF(54, 14, width() - 78, height() - 44); }
    double xFor(double ms) const { return plot().left() + (ms - first) * plot().width() / span; }
    double yFor(double gain) const { return plot().bottom() - gain * plot().height() / 2.; }
    qint64 timeFor(QPointF p) const
    {
        return source(first + span * qBound(0., (p.x() - plot().left()) / plot().width(), 1.));
    }
    double gainFor(QPointF p) const { return std::round(200. * (plot().bottom() - p.y()) / plot().height()) / 100.; }
    int indexOf(qint64 time) const
    {
        for (int i = 0; i < keys.size(); ++i)
            if (keys.at(i).sourceMs == time) return i;
        return -1;
    }
    void save()
    {
        past.append({keys, cursor});
        if (past.size() > 80) past.removeFirst();
        future.clear();
    }
    void restore(QList<State>& from, QList<State>& to)
    {
        if (from.isEmpty()) return;
        to.append({keys, cursor});
        const auto state = from.takeLast();
        keys = state.keys;
        select(state.cursor);
    }
    void refresh(QString warning = {})
    {
        notice = std::move(warning);
        update();
        if (changed) changed();
    }
    void followCursor()
    {
        if (local(cursor) < first || local(cursor) > first + span) zoom(1.);
    }
    void queuePeaks()
    {
        if (cancel) cancel->store(true);
        peaks.clear();
        waveStatus = tr("Reading waveform…");
        debounce.start(80);
    }
    void requestPeaks()
    {
        waveFrom = source(first);
        waveTo = source(first + span);
        cancel = std::make_shared<std::atomic_bool>(false);
        const auto job = cancel;
        auto* watcher = new QFutureWatcher<QList<float>>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, job] {
            watcher->deleteLater();
            if (job->load() || job != cancel) return;
            peaks = watcher->result();
            waveStatus = peaks.isEmpty() ? tr("Waveform unavailable") : tr("Source peaks");
            refresh(notice);
        });
        watcher->setFuture(QtConcurrent::run([job, sourcePath = clip.path, config = cazyStorageConfig(),
                                               start = waveFrom, end = waveTo] {
            if (job->load()) return QList<float>{};
            return readAudioWaveform(resolveCazyAsset(sourcePath, config), start, end, 1024,
                                     [job] { return job->load(); });
        }));
    }
};

// Retain exact source-time entry, including points currently outside a trim.
void editSourcePoints(GainPlot* graph)
{
    QDialog dialog(graph);
    dialog.setObjectName("gainSourcePoints");
    dialog.setWindowTitle(QObject::tr("All gain points"));
    EditorViewport::fit(&dialog, {500, 390});
    auto* body = new QVBoxLayout(&dialog);
    auto* hint = new QLabel(QObject::tr("Times include the source trim. Points outside the visible clip are kept."), &dialog);
    hint->setWordWrap(true);
    body->addWidget(hint);
    auto* table = new QTableWidget(0, 2, &dialog);
    table->setHorizontalHeaderLabels({QObject::tr("Source time (ms)"), QObject::tr("Gain (%)")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    body->addWidget(table);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto* add = buttons->addButton(QObject::tr("Add point"), QDialogButtonBox::ActionRole);
    auto* remove = buttons->addButton(QObject::tr("Remove"), QDialogButtonBox::ActionRole);
    body->addWidget(buttons);
    const auto append = [=](Key key) {
        const int i = table->rowCount();
        table->insertRow(i);
        table->setItem(i, 0, new QTableWidgetItem(QString::number(key.sourceMs)));
        auto* level = new QTableWidgetItem(QString::number(key.gain * 100., 'g', 16));
        level->setData(Qt::UserRole, key.gain);
        table->setItem(i, 1, level);
        add->setEnabled(table->rowCount() < EditClip::maxAudioGainKeys);
    };
    for (const auto& key : graph->keys) append(key);
    QObject::connect(add, &QPushButton::clicked, &dialog, [=] {
        QSet<qint64> used;
        for (int i = 0; i < table->rowCount(); ++i) used.insert(table->item(i, 0)->text().toLongLong());
        auto time = graph->cursor;
        if (used.contains(time)) {
            if (!used.contains(graph->clip.startMs)) time = graph->clip.startMs;
            else if (!used.contains(graph->clip.endMs)) time = graph->clip.endMs;
            else {
                auto sorted = used.values();
                std::sort(sorted.begin(), sorted.end());
                qint64 gap = 1;
                for (int j = 1; j < sorted.size(); ++j) {
                    const auto a = sorted.at(j - 1), b = sorted.at(j);
                    if (a >= graph->clip.startMs && b <= graph->clip.endMs && b - a > gap) {
                        gap = b - a;
                        time = a + gap / 2;
                    }
                }
            }
        }
        if (used.contains(time)) { hint->setText(QObject::tr("All visible source times are occupied.")); return; }
        append({time, AudioEnvelope::gainAt(graph->clip, graph->local(time))});
        table->setCurrentCell(table->rowCount() - 1, 0);
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [=] {
        if (table->currentRow() >= 0) table->removeRow(table->currentRow());
        add->setEnabled(table->rowCount() < EditClip::maxAudioGainKeys);
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QList<Key> next;
        QSet<qint64> used;
        auto limit = graph->clip.sourceDurationMs > 0 ? graph->clip.sourceDurationMs : EditProject::maxMediaMs;
        if (!graph->keys.isEmpty()) limit = qMax(limit, graph->keys.last().sourceMs);
        for (int i = 0; i < table->rowCount(); ++i) {
            bool timeOk = false, gainOk = false;
            const auto t = table->item(i, 0)->text().toLongLong(&timeOk);
            auto* cell = table->item(i, 1);
            const auto gain = cell->text().toDouble(&gainOk);
            if (!timeOk || t < 0 || t > limit || used.contains(t)
                || !gainOk || !std::isfinite(gain) || gain < 0. || gain > 200.) {
                hint->setText(QObject::tr("Choose unique source times from 0 to %1 ms and gain from 0 to 200%.").arg(limit));
                table->setCurrentCell(i, timeOk && t >= 0 && t <= limit && !used.contains(t) ? 1 : 0);
                return;
            }
            used.insert(t);
            const auto old = cell->data(Qt::UserRole).toDouble();
            next.append({t, cell->text() == QString::number(old * 100., 'g', 16) ? old : gain / 100.});
        }
        std::sort(next.begin(), next.end(), [](const auto& a, const auto& b) { return a.sourceMs < b.sourceMs; });
        graph->replace(std::move(next), graph->cursor);
        dialog.accept();
    });
    dialog.exec();
}
}

void GainDialog::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    const auto direction = event->size().width() < 736 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    for (auto* row : std::as_const(responsiveRows)) row->setDirection(direction);
}

GainDialog::GainDialog(const EditClip& clip, qint64 playheadMs, bool muted, QWidget* parent)
    : QDialog(parent), draft(clip)
{
    setObjectName("gainEditor");
    setWindowTitle(tr("Clip gain envelope"));
    EditorViewport viewport(this, {815, 575});
    viewport.body->setSpacing(10);
    const bool inside = playheadMs >= clip.timelineStartMs && playheadMs < clip.timelineEndMs();
    const auto local = inside ? playheadMs - clip.timelineStartMs : clip.durationMs() / 2;
    auto* plot = new GainPlot(draft, local, this);
    const auto button = [this](QBoxLayout* row, const QString& text, const char* name) {
        auto* action = new QPushButton(text, this);
        action->setObjectName(name);
        action->setAutoDefault(false);
        row->addWidget(action);
        return action;
    };
    const auto responsive = [this, &viewport] {
        auto* row = new QBoxLayout(width() < 736 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        responsiveRows.append(row);
        viewport.body->addLayout(row);
        return row;
    };
    auto* top = new QHBoxLayout;
    auto* title = new QLabel(tr("Clip gain"), this);
    title->setProperty("role", "section");
    auto font = title->font();
    font.setPointSizeF(qMax(13., font.pointSizeF() + 3));
    title->setFont(font);
    top->addWidget(title);
    auto* count = new QLabel(this);
    count->setProperty("role", "muted");
    top->addWidget(count);
    top->addStretch();
    auto* undo = button(top, tr("Undo"), "undoGain");
    auto* redo = button(top, tr("Redo"), "redoGain");
    auto* all = button(top, tr("All points…"), "allGainPoints");
    viewport.body->addLayout(top);
    viewport.body->addWidget(plot, 1);
    auto* scale = responsive();
    auto* status = new QLabel(this);
    status->setObjectName("gainStatus");
    status->setProperty("role", "muted");
    status->setWordWrap(true);
    status->setMinimumWidth(334);
    scale->addWidget(status);
    auto* controls = new QHBoxLayout;
    controls->addStretch();
    auto* home = button(controls, inside ? tr("Playhead") : tr("Midpoint"), "gainHome");
    auto* closer = button(controls, tr("Zoom in"), "gainZoomIn");
    auto* farther = button(controls, tr("Zoom out"), "gainZoomOut");
    auto* fit = button(controls, tr("Fit"), "gainFit");
    scale->addLayout(controls);
    auto* point = responsive();
    auto* row = new QHBoxLayout;
    auto* source = new EditorNumberField<QSpinBox>(this);
    source->setObjectName("gainSource");
    source->setRange(int(clip.startMs), int(clip.endMs));
    source->setSuffix(tr(" ms"));
    source->setKeyboardTracking(false);
    source->setAccessibleName(tr("Source time in milliseconds"));
    auto* level = new EditorNumberField<QDoubleSpinBox>(this);
    level->setObjectName("gainLevel");
    level->setRange(0., 200.);
    level->setSuffix("%");
    level->setKeyboardTracking(false);
    level->setAccessibleName(tr("Selected point gain"));
    row->addWidget(new QLabel(tr("Source"), this));
    row->addWidget(source);
    row->addSpacing(8);
    row->addWidget(new QLabel(tr("Gain"), this));
    row->addWidget(level);
    point->addLayout(row);
    auto* actions = new QHBoxLayout;
    auto* add = button(actions, tr("Add point"), "gainAdd");
    auto* remove = button(actions, tr("Remove"), "gainRemove");
    actions->addStretch();
    auto* clearFocus = button(actions, tr("Move cursor"), "gainDeselect");
    clearFocus->setToolTip(tr("Release this point so you can type a new source time without moving it."));
    point->addLayout(actions);
    auto* description = new QLabel(tr("Volume dip or boost at the cursor"), this);
    description->setProperty("role", "section");
    viewport.body->addWidget(description);
    auto* change = responsive();
    auto* startFields = new QGridLayout;
    auto* endFields = new QGridLayout;
    change->addLayout(startFields);
    change->addLayout(endFields);
    const auto field = [&](int column, const QString& label, const char* name, int value, bool percent = false) {
        auto* f = new EditorNumberField<QSpinBox>(this);
        f->setObjectName(name);
        f->setAccessibleName(label);
        f->setRange(percent ? 0 : 1, percent ? 200 : 60000);
        f->setSingleStep(percent ? 5 : 10);
        f->setValue(value);
        f->setSuffix(percent ? "%" : tr(" ms"));
        auto* group = column < 2 ? startFields : endFields;
        group->addWidget(new QLabel(label, this), 0, column % 2);
        group->addWidget(f, 1, column % 2);
        return f;
    };
    auto* target = field(0, tr("Target gain"), "gainTarget", 25, true);
    target->setToolTip(tr("Use 0% for silence, below 100% to duck, or above 100% to boost."));
    auto* lead = field(1, tr("Lead in"), "gainLead", 60);
    auto* hold = field(2, tr("Hold"), "gainHold", 180);
    auto* release = field(3, tr("Return"), "gainRelease", 200);
    auto* shape = new QPushButton(tr("Insert change"), this);
    shape->setObjectName("gainInsert");
    shape->setAutoDefault(false);
    shape->setToolTip(tr("Replace only the points inside this window. Timings follow playback speed and stop at the trim."));
    change->addWidget(shape, 0, Qt::AlignBottom);
    auto* help = new QLabel(this);
    help->setWordWrap(true);
    help->setObjectName("gainHelp");
    help->setMinimumHeight(help->fontMetrics().lineSpacing() * 2 + 4);
    viewport.body->addWidget(help);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* defaults = EditorDefaults::add(buttons, [plot] { plot->replace({}, plot->cursor); });
    defaults->setToolTip(tr("Clear all gain points, including those outside the current trim. Mixer levels stay unchanged."));
    auto* apply = buttons->addButton(tr("Apply gain"), QDialogButtonBox::AcceptRole);
    apply->setObjectName("applyGain");
    apply->setProperty("primary", true);
    viewport.frame->addWidget(buttons);
    const auto start = plot->cursor;
    plot->changed = [=, this] {
        const QSignalBlocker a(source), b(level);
        const auto time = plot->local(plot->cursor);
        status->setText(tr("Clip %1    ·    Timeline %2    ·    %3")
                        .arg(seconds(time), seconds(clip.timelineStartMs + time), plot->waveStatus));
        count->setText(tr("%1 / 32 points").arg(plot->keys.size()));
        source->setValue(int(plot->cursor));
        level->setValue(AudioEnvelope::gainAt(draft, time) * 100.);
        level->setEnabled(plot->active >= 0);
        add->setEnabled(plot->active < 0 && plot->keys.size() < EditClip::maxAudioGainKeys);
        remove->setEnabled(plot->active >= 0);
        clearFocus->setEnabled(plot->active >= 0);
        undo->setEnabled(plot->canUndo());
        redo->setEnabled(plot->canRedo());
        closer->setEnabled(plot->canZoomIn());
        farther->setEnabled(plot->canZoomOut());
        fit->setEnabled(plot->canZoomOut());
        defaults->setEnabled(!plot->keys.isEmpty());
        apply->setEnabled(plot->keys != clip.audioGainKeys);
        shape->setEnabled(time < plot->length);
        help->setText(!plot->notice.isEmpty() ? plot->notice
            : muted ? tr("This signal is muted. The envelope will be saved without changing your mixer level.")
            : !shape->isEnabled() ? tr("Place the cursor before the end of the clip to insert a change.")
            : tr("Click to add a point. Drag to edit. Shift-click to move the cursor.\nThe hold starts at the cursor. Lead in and Return ease the level on each side."));
    };
    connect(home, &QPushButton::clicked, plot, [=] { plot->select(start); });
    connect(closer, &QPushButton::clicked, plot, [=] { plot->zoom(.5); });
    connect(farther, &QPushButton::clicked, plot, [=] { plot->zoom(2.); });
    connect(fit, &QPushButton::clicked, plot, [=] { plot->zoom(plot->length / plot->span); });
    connect(undo, &QPushButton::clicked, plot, &GainPlot::undo);
    connect(redo, &QPushButton::clicked, plot, &GainPlot::redo);
    connect(new QShortcut(QKeySequence::Undo, this), &QShortcut::activated, plot, &GainPlot::undo);
    connect(new QShortcut(QKeySequence::Redo, this), &QShortcut::activated, plot, &GainPlot::redo);
    connect(add, &QPushButton::clicked, plot, [=] {
        plot->add(plot->cursor, AudioEnvelope::gainAt(plot->clip, plot->local(plot->cursor)));
    });
    connect(remove, &QPushButton::clicked, plot, &GainPlot::remove);
    connect(clearFocus, &QPushButton::clicked, plot, &GainPlot::deselect);
    connect(source, &QSpinBox::valueChanged, plot, [=](int time) {
        plot->movePoint(time, AudioEnvelope::gainAt(plot->clip, plot->local(plot->cursor)));
    });
    connect(level, &QDoubleSpinBox::valueChanged, plot, [=](double gain) {
        plot->movePoint(plot->cursor, gain / 100.);
    });
    connect(all, &QPushButton::clicked, plot, [plot] { editSourcePoints(plot); });
    connect(shape, &QPushButton::clicked, plot, [=] {
        plot->insert({plot->local(plot->cursor), lead->value(), hold->value(),
                      release->value(), target->value() / 100.});
    });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    plot->changed();
}

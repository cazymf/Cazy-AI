#include "marker_dialog.h"
#include "highlight_edit.h"
#include "editor_style.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
QDoubleSpinBox* seconds(const QString& id, qint64 ms, qint64 maximum)
{
    auto* spin = new QDoubleSpinBox;
    spin->setObjectName(id);
    spin->setDecimals(3);
    spin->setRange(0., maximum / 1000.);
    spin->setValue(ms / 1000.);
    spin->setSingleStep(.1);
    spin->setSuffix(QObject::tr(" s"));
    spin->setKeyboardTracking(false);
    return spin;
}

QIcon swatch(int kind)
{
    QPixmap pixmap(10,10);
    pixmap.fill(QColor::fromRgb(TimelineMarker::colors[kind]));
    return QIcon(pixmap);
}
}

MarkerDialog::MarkerDialog(const EditProject& project, qint64 cursor, qint64 rangeStart, qint64 rangeEnd, QWidget* parent)
    : QDialog(parent), snapshot(project), entries(project.markers)
{
    setWindowTitle(tr("Markers and highlights"));
    setObjectName("markerDialog");
    resize(668, 520);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(8);
    setMinimumHeight(452);
    auto* tip = new QLabel(tr("<b>M</b> marks a moment. <b>I</b> and <b>O</b> set a range. <b>Ctrl+M</b> keeps it."));
    tip->setProperty("role","muted");
    tip->setWordWrap(true);
    layout->addWidget(tip);

    auto* top = new QHBoxLayout;
    const auto button = [this](QHBoxLayout* bar, const char* id, const QString& text) {
        auto* b = new QPushButton(text, this);
        b->setObjectName(id);
        b->setAutoDefault(false);
        bar->addWidget(b);
        return b;
    };
    auto* here = button(top, "markerHere", tr("At playhead"));
    here->setIcon(EditorStyle::icon(EditorStyle::Symbol::Marker));
    auto* range = button(top, "markerRange", tr("Marked range"));
    top->addStretch();
    auto* all = button(top, "markerAll", tr("Check all"));
    auto* none = button(top, "markerNone", tr("None"));
    layout->addLayout(top);

    table = new QTreeWidget;
    table->setObjectName("markerList");
    table->setRootIsDecorated(false);
    table->setUniformRowHeights(true);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setHeaderLabels({tr("Keep / Name"), tr("Type"), tr("Start"), tr("End")});
    table->header()->setStretchLastSection(false);
    table->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c : {1,2,3}) table->header()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    table->setAlternatingRowColors(true);
    table->setMinimumHeight(96);
    table->setStyleSheet("QTreeWidget#markerList::item { padding: 4px 6px; }"
        "QTreeWidget#markerList::indicator { width: 14px; height: 14px; border-radius: 3px;"
        "border: 1px solid #707e91; background: #151920; }"
        "QTreeWidget#markerList::indicator:checked { background: #187961; border-color: #6ee9c7;"
        "image: url(:/branding/check.xpm); }");
    layout->addWidget(table, 1);
    auto* row = new QHBoxLayout;
    edit = button(row, "markerEdit", tr("Edit…"));
    remove = button(row, "markerRemove", tr("Remove"));
    row->addStretch();
    jump = button(row, "markerJump", tr("Go to marker"));
    layout->addLayout(row);

    auto* section = new QLabel(tr("Rough cut"));
    section->setProperty("role","section");
    layout->addWidget(section);
    auto* help = new QLabel(tr("Keep checked sections on all tracks. Overlaps merge. Before and After apply to points only."));
    help->setProperty("role","muted");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto* handles = new QHBoxLayout;
    lead = seconds("markerLead", 2000, EditProject::maxTimelineMs);
    tail = seconds("markerTail", 1500, EditProject::maxTimelineMs);
    for (auto pair : {qMakePair(tr("Before"), lead), qMakePair(tr("After"), tail)}) {
        auto* caption = new QLabel(pair.first);
        caption->setBuddy(pair.second);
        handles->addWidget(caption);
        handles->addWidget(pair.second, 1);
        connect(pair.second, &QDoubleSpinBox::valueChanged, this, &MarkerDialog::describe);
    }
    layout->addLayout(handles);
    summary = new QLabel;
    summary->setObjectName("markerSummary");
    summary->setProperty("role","accent");
    summary->setTextFormat(Qt::PlainText);
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto* foot = new QHBoxLayout;
    build = button(foot, "markerBuild", tr("Build rough cut"));
    build->setProperty("primary",true);
    build->setToolTip(tr("Replace the timeline with the checked sections as one undoable edit. Original media stays untouched."));
    foot->addStretch();
    auto* keep = button(foot, "markerApply", tr("Apply markers"));
    auto* cancel = button(foot, "markerCancel", tr("Cancel"));
    keep->setDefault(true);
    layout->addLayout(foot);
    for (const auto& cue : std::as_const(entries))
        if (cue.kind == TimelineMarker::Highlight || cue.range()) enabled.insert(cue.at);

    range->setEnabled(rangeStart >= 0 && rangeEnd > rangeStart && rangeEnd <= project.durationMs());
    here->setEnabled(cursor >= 0 && cursor <= project.durationMs() && project.durationMs() > 0);
    connect(here, &QPushButton::clicked, this, [this, cursor] { editMarker(cursor); });
    connect(range, &QPushButton::clicked, this, [this, rangeStart, rangeEnd] { editMarker(rangeStart, rangeEnd); });
    connect(edit, &QPushButton::clicked, this, [this] { if (target() >= 0) editMarker(target()); });
    connect(remove, &QPushButton::clicked, this, [this] {
        const auto at = target();
        if (at < 0) return;
        const auto i = TimelineMarker::find(entries, at);
        entries.removeAt(i);
        enabled.remove(at);
        rebuild(at);
    });
    connect(all, &QPushButton::clicked, this, [this] {
        for (const auto& cue : std::as_const(entries)) enabled.insert(cue.at);
        rebuild(target());
    });
    connect(none, &QPushButton::clicked, this, [this] { enabled.clear(); rebuild(target()); });
    connect(jump, &QPushButton::clicked, this, [this] { done(Locate); });
    connect(keep, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(build, &QPushButton::clicked, this, [this] {
        lead->interpretText();
        tail->interpretText();
        auto source = snapshot;
        source.markers = entries;
        QString error;
        if (!Highlights::assemble(source, checked(), leadMs(), tailMs(), assembly, error)) {
            summary->setText(error);
            return;
        }
        done(Assemble);
    });
    connect(table, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        if (item) editMarker(item->data(0, Qt::UserRole).toLongLong());
    });
    connect(table, &QTreeWidget::currentItemChanged, this, &MarkerDialog::describe);
    connect(table, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* rowItem, int column) {
        if (column) return;
        const auto at = rowItem->data(0, Qt::UserRole).toLongLong();
        if (rowItem->checkState(0) == Qt::Checked) enabled.insert(at);
        else enabled.remove(at);
        describe();
    });
    rebuild(cursor);
}

void MarkerDialog::rebuild(qint64 selected)
{
    const QSignalBlocker freeze(table);
    table->clear();
    const auto duration = snapshot.durationMs();
    for (const auto& event : std::as_const(entries)) {
        auto* item = new QTreeWidgetItem(table);
        item->setData(0, Qt::UserRole, event.at);
        item->setText(0, event.label.isEmpty() ? tr("Marker %1").arg(table->topLevelItemCount()) : event.label);
        item->setToolTip(0, event.title().toHtmlEscaped());
        item->setCheckState(0, enabled.contains(event.at) ? Qt::Checked : Qt::Unchecked);
        item->setText(1, QString::fromLatin1(TimelineMarker::names[event.kind]));
        item->setIcon(1, swatch(event.kind));
        item->setText(2, TimelineMarker::clock(event.at));
        if (event.range()) item->setText(3, TimelineMarker::clock(event.end));
        if (event.at > duration || event.end > duration)
            item->setForeground(2, QColor(0xff926d));
    }
    if (!entries.isEmpty()) {
        const auto i = qMin(entries.size()-1, TimelineMarker::find(entries, selected));
        table->setCurrentItem(table->topLevelItem(int(i)));
    }
    describe();
}

qint64 MarkerDialog::target() const
{
    const auto* item = table->currentItem();
    return item ? item->data(0, Qt::UserRole).toLongLong() : -1;
}

QList<TimelineMarker> MarkerDialog::checked() const
{
    QList<TimelineMarker> out;
    for (const auto& event : entries)
        if (enabled.contains(event.at)) out.append(event);
    return out;
}

int MarkerDialog::leadMs() const { return qRound(lead->value()*1000.); }
int MarkerDialog::tailMs() const { return qRound(tail->value()*1000.); }

void MarkerDialog::describe()
{
    edit->setEnabled(target() >= 0);
    remove->setEnabled(target() >= 0);
    jump->setEnabled(target() >= 0 && !snapshot.clips.isEmpty() && target() <= snapshot.durationMs());
    QString error;
    const auto plan = Highlights::plan(snapshot, checked(), leadMs(), tailMs(), error);
    build->setEnabled(!plan.spans.isEmpty());
    const EditFrameGrid grid{snapshot.canvas.fps};
    if (entries.isEmpty()) summary->setText(tr("No markers yet. Choose At playhead to add one."));
    else if (!error.isEmpty()) summary->setText(error);
    else summary->setText(tr("%1 checked  ·  %2 sections  ·  %3  ·  Undo restores your full timeline")
        .arg(enabled.size()).arg(plan.spans.size()).arg(TimelineMarker::clock(grid.time(plan.frames()))));
}

void MarkerDialog::editMarker(qint64 at, qint64 end)
{
    const auto index = TimelineMarker::find(entries, at);
    const bool existing = index < entries.size() && entries.at(index).at == at;
    TimelineMarker cue = existing ? entries.at(index) : TimelineMarker{at, -1, {}};
    if (end > at) cue.end = end;
    QDialog dialog(this);
    dialog.setWindowTitle(existing ? tr("Edit marker") : tr("New marker"));
    dialog.resize(380, 240);
    auto* form = new QFormLayout(&dialog);
    auto* name = new QLineEdit(cue.label);
    name->setMaxLength(TimelineMarker::nameLimit);
    name->setObjectName("markerName");
    name->setPlaceholderText(tr("Optional note"));
    auto* kind = new QComboBox;
    kind->setObjectName("markerKind");
    for (int i = 0; i < TimelineMarker::Count; ++i)
        kind->addItem(swatch(i), QString::fromLatin1(TimelineMarker::names[i]));
    kind->setCurrentIndex(int(cue.kind));
    auto* start = seconds("markerStart", cue.at, EditProject::maxTimelineMs);
    auto* until = seconds("markerEnd", cue.range() ? cue.end : qMin(snapshot.durationMs(), cue.at + 1000),
                          EditProject::maxTimelineMs);
    auto* span = new QCheckBox(tr("Use end"));
    span->setObjectName("markerHasEnd");
    span->setChecked(cue.range());
    until->setEnabled(span->isChecked());
    connect(span, &QCheckBox::toggled, until, &QWidget::setEnabled);
    form->addRow(tr("Name"), name);
    form->addRow(tr("Type"), kind);
    form->addRow(tr("Start"), start);
    form->addRow(span, until);
    auto* error = new QLabel;
    error->setWordWrap(true);
    form->addRow(error);
    auto* actions = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(actions);
    connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(actions, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto ms = [](QDoubleSpinBox* field) { field->interpretText(); return qRound64(field->value()*1000.); };
        const EditFrameGrid grid{snapshot.canvas.fps};
        const auto snap = [&](qint64 t) { return qBound(0LL, grid.time(grid.index(t)), snapshot.durationMs()); };
        TimelineMarker changed{snap(ms(start)), span->isChecked() ? snap(ms(until)) : -1,
                               name->text().trimmed(), TimelineMarker::Kind(kind->currentIndex())};
        if (ms(start) > snapshot.durationMs() || (span->isChecked() && ms(until) > snapshot.durationMs())) {
            error->setText(tr("Use a time inside the current timeline.")); return;
        }
        if (span->isChecked() && !grid.containsFrame(changed.at, changed.end)) {
            error->setText(tr("Leave at least one project frame in the range.")); return;
        }
        auto updated = entries;
        if (existing) updated.removeAt(index);
        const auto pos = TimelineMarker::find(updated, changed.at);
        if (pos < updated.size() && updated.at(pos).at == changed.at) {
            error->setText(tr("A marker already exists at that frame.")); return;
        }
        updated.insert(pos, changed);
        if (!TimelineMarker::valid(updated, EditProject::maxTimelineMs)) {
            error->setText(tr("Check the name or the 4,096 marker limit.")); return;
        }
        const bool choose = existing ? enabled.remove(at) : changed.range() || changed.kind == TimelineMarker::Highlight;
        if (choose) enabled.insert(changed.at);
        entries = std::move(updated);
        cue = changed;
        dialog.accept();
    });
    if (dialog.exec() == QDialog::Accepted) rebuild(cue.at);
}
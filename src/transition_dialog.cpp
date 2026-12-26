#include "transition_dialog.h"
#include "editor_number_field.h"
#include "editor_viewport.h"
#include "catalog_search.h"
#include "creative_tools.h"
#include "render_loop.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {
enum Role { Id = Qt::UserRole, IndexText, Category, Favorite };
QString clipName(const EditClip& clip)
{
    return clip.isTitle() ? clip.title.simplified().left(40) : QFileInfo(clip.path).fileName();
}

bool manualFades(const EditProject& project, int incoming, int previous)
{
    for (int i : linkedClipGroup(project, incoming)) {
        const auto& c = project.clips.at(i);
        if ((c.track >= 0 && (c.fadeInMs || c.videoInFade.spanMs))
            || (!c.audioInFade.fromTransition && (c.audioFadeInMs || c.audioInFade.spanMs))) return true;
    }
    for (int i : linkedClipGroup(project, previous)) {
        const auto& c = project.clips.at(i);
        if ((c.track >= 0 && (c.fadeOutMs || c.videoOutFade.spanMs))
            || (!c.audioOutFade.fromTransition && (c.audioFadeOutMs || c.audioOutFade.spanMs))) return true;
    }
    return false;
}
}

TransitionDialog::TransitionDialog(const EditProject& project, int incoming, const QStringList& favorites,
                                   QWidget* parent)
    : QDialog(parent), base(project), index(incoming), previous(precedingClip(project, incoming)), target(incoming)
{
    setWindowTitle(tr("Transition editor"));
    EditorViewport surface(this, {870, 578});
    auto* body = surface.body;
    if (previous < 0 || project.clips.at(index).track < 0) {
        body->addWidget(new QLabel(tr("Choose the second of two clips on the same video track.")));
        auto* close = new QPushButton(tr("Close"));
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
        body->addWidget(close);
        return;
    }
    const auto& original = base.clips.at(index);
    const bool hasStyle = intactTransition(base, index);
    const auto maximum = int(maximumTransition(project, incoming));
    const int fps = qMax(1, base.canvas.fps);
    editable = maximum >= 100;
    auto* columns = new QHBoxLayout;
    auto* library = new QVBoxLayout;
    query = new QLineEdit;
    query->setObjectName("transitionQuery");
    query->setClearButtonEnabled(true);
    query->setPlaceholderText(tr("Find a transition"));
    query->setAccessibleName(tr("Search transitions"));
    library->addWidget(query);
    group = new QComboBox;
    group->setObjectName("transitionGroup");
    group->addItems({"All transitions", "Favorites"});
    for (const auto& id : libraryTransitions()) {
        const auto category = transitionCategory(id);
        if (group->findText(category) < 0) group->addItem(category);
    }
    library->addWidget(group);
    styles = new QListWidget;
    styles->setObjectName("transitionList");
    styles->setUniformItemSizes(true);
    styles->setMinimumWidth(180);
    styles->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    styles->setTextElideMode(Qt::ElideRight);
    styles->setAlternatingRowColors(false);
    library->addWidget(styles, 1);
    matchCount = new QLabel;
    library->addWidget(matchCount);
    columns->addLayout(library, 3);
    auto* inspector = new QVBoxLayout;
    detail = new QLabel;
    detail->setTextFormat(Qt::PlainText);
    detail->setWordWrap(true);
    auto font = detail->font();
    font.setBold(true);
    detail->setFont(font);
    inspector->addWidget(detail);
    auto* names = new QLabel;
    names->setTextFormat(Qt::PlainText);
    names->setText(clipName(base.clips.at(previous)).left(34) + "   →   " + clipName(original).left(34));
    names->setToolTip(clipName(base.clips.at(previous)) + " → " + clipName(original));
    names->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    inspector->addWidget(names);
    preview = new RenderLoop("transition", this);
    inspector->addWidget(preview, 1);
    auto* timing = new QHBoxLayout;
    duration = new EditorNumberField<QSpinBox>;
    duration->setObjectName("transitionDuration");
    duration->setRange(100, qMax(100, maximum));
    const int defaultMs = qBound(100, 400, duration->maximum());
    duration->setValue(int(hasStyle ? original.transitionMs : defaultMs));
    duration->setKeyboardTracking(false);
    duration->setSuffix(" ms");
    duration->setSingleStep(25);
    duration->setAccessibleName("Transition in milliseconds");
    frames = new EditorNumberField<QSpinBox>;
    frames->setObjectName("transitionFrames");
    frames->setRange(qMax(1, qRound(100 * fps / 1000.)), qMax(1, qRound(maximum * fps / 1000.)));
    frames->setValue(qRound(duration->value() * fps / 1000.));
    frames->setKeyboardTracking(false);
    frames->setSuffix(" frames");
    frames->setAccessibleName("Transition in project frames");
    timing->addWidget(new QLabel(tr("Duration")));
    timing->addWidget(duration, 1);
    timing->addWidget(frames, 1);
    timing->addWidget(new QLabel(tr("at %1 fps").arg(fps)));
    inspector->addLayout(timing);
    audio = new QCheckBox(tr("Crossfade audio with the video"));
    audio->setObjectName("transitionAudio");
    audio->setChecked(!hasStyle || hasAutomaticCrossfade(project, index));
    audio->setToolTip(tr("Also applies to linked audio. The preview loop is silent."));
    inspector->addWidget(audio);
    replace = new QCheckBox(tr("Replace existing fades on both sides of this cut"));
    replace->setObjectName("transitionReplace");
    replace->setVisible(manualFades(base, index, previous));
    replace->setToolTip(tr("Clear outgoing video and audio fades on the first shot and incoming fades on the second. "
                           "Keep unchecked to preserve custom fades from the inspector or an older project."));
    inspector->addWidget(replace);
    summary = new QLabel;
    summary->setTextFormat(Qt::PlainText);
    summary->setWordWrap(true);
    summary->setMinimumHeight(summary->fontMetrics().height() * 2 + 4);
    summary->setObjectName("transitionSummary");
    inspector->addWidget(summary);
    columns->addLayout(inspector, 7);
    body->addLayout(columns, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* defaults = buttons->addButton(tr("Reset to defaults"), QDialogButtonBox::ResetRole);
    defaults->setObjectName("transitionResetDefaults");
    defaults->setAutoDefault(false);
    defaults->setEnabled(editable);
    defaults->setToolTip(tr("Restore %1 ms and automatic audio crossfade. Keep the chosen transition "
                            "and any manual fades.").arg(defaultMs));
    cut = buttons->addButton(tr("Straight cut"), QDialogButtonBox::ActionRole);
    cut->setObjectName("transitionCut");
    cut->setCheckable(true);
    cut->setAutoDefault(false);
    cut->setVisible(hasStyle);
    cut->setToolTip(tr("Remove the transition and close its overlap. Linked audio and following shots move with the edit."));
    apply = buttons->addButton(tr("Apply transition"), QDialogButtonBox::AcceptRole);
    apply->setObjectName("applyTransition");
    apply->setProperty("primary", true);
    apply->setDefault(true);
    surface.frame->addWidget(buttons);
    const auto current = hasStyle ? original.transitionStyle : QStringLiteral("fade");
    for (const auto& style : libraryTransitions()) {
        const auto category = group->findText(transitionCategory(style));
        const auto label = transitionLabel(style);
        auto* item = new QListWidgetItem(label, styles);
        item->setSizeHint(QSize(0, styles->fontMetrics().height() + 10));
        item->setToolTip(group->itemText(category) + " · " + style);
        item->setData(Id, style);
        item->setData(IndexText, catalogKeywords({CatalogKind::Transition, style, label, group->itemText(category)}));
        item->setData(Category, category);
        item->setData(Favorite, favorites.contains(style));
        if (style == current) styles->setCurrentItem(item);
    }
    connect(buttons, &QDialogButtonBox::accepted, this, [this] { if (apply->isEnabled()) accept(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(query, &QLineEdit::textChanged, this, &TransitionDialog::filter);
    connect(group, &QComboBox::currentIndexChanged, this, &TransitionDialog::filter);
    connect(styles, &QListWidget::currentItemChanged, this, [this] {
        const QSignalBlocker guard(cut);
        cut->setChecked(false);
        refresh();
    });
    connect(styles, &QListWidget::itemClicked, this, [this] { if (cut->isChecked()) cut->setChecked(false); });
    connect(duration, &QSpinBox::valueChanged, this, [this, fps](int ms) {
        const QSignalBlocker guard(frames);
        frames->setValue(qRound(ms * fps / 1000.));
        refresh();
    });
    connect(frames, &QSpinBox::valueChanged, this, [this, fps](int count) {
        duration->setValue(qRound(count * 1000. / fps));
    });
    for (auto* option : {audio, replace})
        connect(option, &QCheckBox::toggled, this, &TransitionDialog::refresh);
    connect(cut, &QPushButton::toggled, this, &TransitionDialog::refresh);
    connect(defaults, &QPushButton::clicked, this, [this, defaultMs, fps] {
        const QSignalBlocker lockTime(duration), lockFrames(frames), lockCut(cut);
        const QSignalBlocker lockAudio(audio), lockFades(replace), lockQuery(query), lockGroup(group);
        cut->setChecked(false);
        duration->setValue(defaultMs);
        frames->setValue(qRound(defaultMs * fps / 1000.));
        audio->setChecked(true);
        replace->setChecked(false);
        query->clear();
        group->setCurrentIndex(0);
        filter();
    });
    if (!editable && hasStyle) cut->setChecked(true);
    filter();
    query->setFocus();
}

bool TransitionDialog::straightCut() const { return cut && cut->isChecked(); }

void TransitionDialog::filter()
{
    const auto text = query->text().trimmed();
    const auto filter = group->currentIndex();
    QListWidgetItem* best = nullptr;
    int shown = 0;
    {
        const QSignalBlocker guard(styles);
        for (int i = 0; i < styles->count(); ++i) {
            auto* row = styles->item(i);
            const bool matches = (!filter || (filter == 1 ? row->data(Favorite).toBool()
                : row->data(Category).toInt() == filter))
                && matchesCatalogQuery(row->data(IndexText).toString(), text);
            row->setHidden(!matches);
            if (!matches) continue;
            ++shown;
            if (!best || row == styles->currentItem()) best = row;
        }
        styles->setCurrentItem(best);
        if (best) styles->scrollToItem(best);
    }
    matchCount->setText(shown ? tr("%1 available").arg(shown) : tr("No matches"));
    refresh();
}

void TransitionDialog::refresh()
{
    const auto* selected = styles->currentItem();
    const bool remove = straightCut();
    const bool adjust = !remove && editable && selected;
    apply->setEnabled(false);
    duration->setEnabled(adjust);
    frames->setEnabled(adjust);
    audio->setEnabled(adjust);
    apply->setText(remove ? tr("Remove transition") : tr("Apply transition"));
    if (!remove && !adjust) {
        detail->setText(tr("Choose a transition"));
        summary->setText(!editable ? tr("Both clips need at least 200 ms.") : tr("Try a different name or category."));
        preview->reset("No transition selected");
        return;
    }
    detail->setText(remove ? tr("Straight cut") : selected->text() + "  ·  "
        + group->itemText(selected->data(Category).toInt()));
    const auto style = remove ? QString() : selected->data(Id).toString();
    const int length = remove ? 0 : duration->value();
    target = index;
    edited = base;
    QString error;
    if (!editTransition(edited, target, index, {style, length, audio->isChecked(), replace->isChecked()}, error)) {
        summary->setText(error);
        preview->reset("Cannot place this transition");
        return;
    }
    const int prior = precedingClip(edited, target);
    if (prior < 0) { summary->setText(tr("Missing preceding shot.")); preview->reset({}); return; }
    auto a = edited.clips.at(prior);
    auto b = edited.clips.at(target);
    const auto move = b.timelineStartMs - base.clips.at(index).timelineStartMs;
    const auto lead = qBound(120, length / 2, 400);
    const auto start = qMax(a.timelineStartMs, b.timelineStartMs - lead);
    const auto end = qMin(b.timelineEndMs(), a.timelineEndMs() + lead);
    a.transitionStyle.clear();
    a.transitionMs = a.transitionOffsetMs = 0;
    a.track = b.track = 0;
    preview->request({a, b}, base.canvas, start, end - start, RenderLoop::Timing::TimelineRange);
    QString text = tr("Silent two-clip preview. ");
    if (move) text += tr("This clip, linked audio and later clips on the track move %1 ms %2.")
        .arg(qAbs(move)).arg(move < 0 ? tr("earlier") : tr("later"));
    else text += tr("Timing stays the same.");
    if (!replace->isHidden() && !replace->isChecked()) text += tr(" Manual fades are kept.");
    summary->setText(text);
    apply->setEnabled(true);
}

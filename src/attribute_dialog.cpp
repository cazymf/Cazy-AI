#include "attribute_dialog.h"

#include "creative_tools.h"
#include "editor_viewport.h"
#include "render_loop.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QGridLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <algorithm>
#include <utility>

namespace {
QString describe(const EditClip& shot)
{
    return QString("V%1   ·   %2 s   ·   %3").arg(shot.track + 1).arg(shot.timelineStartMs / 1000., 0, 'f', 3)
        .arg(QFileInfo(shot.path).fileName());
}

QComboBox* shots(const char* name, const QString& label)
{
    auto* result = new QComboBox;
    result->setObjectName(name);
    result->setAccessibleName(label);
    result->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    result->setMinimumContentsLength(12);
    return result;
}

QLabel* notice()
{
    auto* result = new QLabel;
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    return result;
}
}

AttributeDialog::AttributeDialog(const EditProject& project, const QList<EditClip>& clipboard,
                                 const QList<int>& selected, QWidget* parent)
    : QDialog(parent), base(project), edited(project)
{
    setWindowTitle("Paste attributes");
    EditorViewport view(this, {940, 665});
    auto* columns = new QHBoxLayout;
    columns->setSpacing(18);
    view.body->addLayout(columns, 1);
    auto* choices = new QVBoxLayout;
    auto* review = new QVBoxLayout;
    columns->addLayout(choices, 4);
    columns->addLayout(review, 6);

    choices->addWidget(new QLabel("Copy from"));
    from = shots("attributesSource", "Copied video");
    for (const auto& source : clipboard) {
        if (source.track < 0 || source.path.isEmpty()) continue;
        sources.append(source);
        from->addItem(describe(source));
        from->setItemData(from->count() - 1, describe(source), Qt::ToolTipRole);
    }
    choices->addWidget(from);
    const auto section = [](const QString& title, const char* id) {
        auto* box = new QCheckBox(title);
        box->setObjectName(id);
        return box;
    };
    auto* properties = new QGridLayout;
    properties->addWidget(color = section("Color and look", "pasteColor"), 0, 0);
    properties->addWidget(crop = section("Crop", "pasteCrop"), 0, 1);
    properties->addWidget(transform = section("Transform and keys", "pasteTransform"), 1, 0);
    properties->addWidget(mask = section("Blend and mask", "pasteMask"), 1, 1);
    properties->addWidget(inspector = section("Inspector effect", "pasteInspector"), 2, 0);
    properties->addWidget(blur = section("Motion blur", "pasteBlur"), 2, 1);
    choices->addLayout(properties);
    transform->setToolTip("Includes position, scale, rotation, opacity and transform curves.");
    color->setToolTip("Brightness, contrast, saturation and clip look.");
    blur->setToolTip("Transform motion blur only. Source speed, interpolation and Vector Motion stay unchanged.");
    auto* heading = new QHBoxLayout;
    heading->addWidget(new QLabel("Effect layers"), 1);
    for (const bool all : {true, false}) {
        auto* button = new QPushButton(all ? "All" : "None");
        button->setObjectName(all ? "pasteAll" : "pasteNone");
        button->setAutoDefault(false);
        heading->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, all] {
            const QSignalBlocker block(layers);
            for (int i = 0; i < layers->count(); ++i)
                layers->item(i)->setCheckState(all ? Qt::Checked : Qt::Unchecked);
            updatePreview();
        });
    }
    choices->addLayout(heading);
    layers = new QListWidget;
    layers->setObjectName("pasteLayers");
    layers->setAccessibleName("Choose layers to copy");
    layers->setTextElideMode(Qt::ElideRight);
    layers->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layers->setMinimumHeight(85);
    choices->addWidget(layers, 1);
    mode = new QComboBox;
    mode->addItems({"Add to existing stack", "Replace entire stack"});
    mode->setObjectName("pasteMode");
    mode->setAccessibleName("Effect stack operation");
    choices->addWidget(mode);
    timing = new QComboBox;
    timing->setObjectName("pasteTiming");
    timing->setAccessibleName("Keyframe timing");
    timing->addItems({"Stretch to fit each shot", "Keep original key spacing"});
    choices->addWidget(timing);

    QSet<int> seen;
    for (const int i : selected) {
        if (i < 0 || i >= base.clips.size() || seen.contains(i)) continue;
        const auto& clip = base.clips.at(i);
        if (clip.track < 0 || clip.path.isEmpty()) continue;
        seen.insert(i);
        targets.append(i);
    }
    std::stable_sort(targets.begin(), targets.end(), [&](int a, int b) {
        return base.clips.at(a).timelineStartMs < base.clips.at(b).timelineStartMs;
    });
    scope = notice();
    scope->setObjectName("pasteScope");
    review->addWidget(scope);
    auto* row = new QHBoxLayout;
    to = shots("attributesTarget", "Destination to preview");
    row->addWidget(to, 1);
    before = new QPushButton("Show original");
    before->setObjectName("pasteCompare");
    before->setCheckable(true);
    before->setAutoDefault(false);
    row->addWidget(before);
    review->addLayout(row);
    preview = new RenderLoop("attributes");
    review->addWidget(preview, 1);
    skip = section("Skip the original shot in my selection", "pasteSkipSource");
    skip->setChecked(true);
    review->addWidget(skip);
    auto* protectedFields = notice();
    protectedFields->setText("Silent preview. Timing, transitions, titles and sound stay unchanged.");
    review->addWidget(protectedFields);
    summary = notice();
    summary->setObjectName("pasteSummary");
    summary->setMinimumHeight(summary->fontMetrics().height() * 2 + 4);
    view.frame->addWidget(summary);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* defaults = buttons->addButton(tr("Reset to defaults"), QDialogButtonBox::ResetRole);
    defaults->setObjectName("pasteResetDefaults");
    defaults->setAutoDefault(false);
    defaults->setEnabled(!sources.isEmpty());
    defaults->setToolTip(tr("Use the selected source's changed attributes and all its effect layers. "
                            "Add to the existing stack, fit timing to each shot and skip the original."));
    confirm = buttons->addButton("Paste attributes", QDialogButtonBox::AcceptRole);
    confirm->setProperty("primary", true);
    confirm->setObjectName("pasteApply");
    view.frame->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, &AttributeDialog::apply);
    connect(defaults, &QPushButton::clicked, this, [this] {
        const QSignalBlocker lockMode(mode), lockTiming(timing), lockSkip(skip), lockCompare(before);
        mode->setCurrentIndex(0);
        timing->setCurrentIndex(0);
        skip->setChecked(true);
        before->setChecked(false);
        loadSource();
    });
    connect(from, &QComboBox::currentIndexChanged, this, &AttributeDialog::loadSource);
    connect(skip, &QCheckBox::toggled, this, &AttributeDialog::destinations);
    for (auto* box : {color, crop, transform, mask, inspector, blur})
        connect(box, &QCheckBox::toggled, this, &AttributeDialog::updatePreview);
    for (auto* box : {mode, timing, to})
        connect(box, &QComboBox::currentIndexChanged, this, &AttributeDialog::updatePreview);
    connect(before, &QPushButton::toggled, this, &AttributeDialog::updatePreview);
    connect(layers, &QListWidget::itemChanged, this, &AttributeDialog::updatePreview);
    loadSource();
}

void AttributeDialog::loadSource()
{
    if (from->currentIndex() < 0) { destinations(); return; }
    const auto& shot = sources.at(from->currentIndex());
    from->setToolTip(describe(shot));
    const QSignalBlocker a(color), b(crop), c(transform), d(mask), e(inspector), f(blur), g(layers);
    color->setChecked(shot.brightness != 0 || shot.contrast != 1 || shot.saturation != 1 || shot.look != ClipLook::Normal);
    crop->setChecked(shot.cropLeft || shot.cropTop || shot.cropBottom || shot.cropRight);
    transform->setChecked(shot.transform != ClipTransform{} || !shot.keyframes.isEmpty());
    mask->setChecked(shot.blend != BlendMode::Normal || shot.mask != MaskShape::None);
    inspector->setChecked(shot.effect != ClipEffect::None);
    blur->setChecked(shot.motionBlurFrames != 1);
    layers->clear();
    for (const auto& effect : shot.creativeEffects) {
        auto label = effect.id;
        for (const auto& tool : creativeTools())
            if (effect.id == tool.id) { label = QString::fromUtf8(tool.description); break; }
        if (!effect.keys.isEmpty()) label += QString("  ·  %1 keys").arg(effect.keys.size());
        if (!effect.enabled) label += "  ·  Off";
        auto* item = new QListWidgetItem("  " + label, layers);
        item->setToolTip(label);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
    }
    destinations();
}

void AttributeDialog::destinations()
{
    const auto prior = to->currentIndex() < 0 ? -1 : to->currentData().toInt();
    const QSignalBlocker block(to);
    to->clear();
    active.clear();
    bool matching = false;
    if (from->currentIndex() >= 0) {
        const auto& source = sources.at(from->currentIndex());
        for (int index : std::as_const(targets)) {
            const auto& clip = base.clips.at(index);
            if (sameTimelineSource(clip, source)) {
                matching = true;
                if (skip->isChecked()) continue;
            }
            active.append(index);
            to->addItem(describe(clip), index);
            to->setItemData(to->count() - 1, describe(clip), Qt::ToolTipRole);
        }
    }
    skip->setVisible(matching);
    if (const auto row = to->findData(prior); row >= 0) to->setCurrentIndex(row);
    scope->setText(active.size() == 1 ? "Preview  ·  1 destination" : QString("Preview  ·  %1 destinations").arg(active.size()));
    updatePreview();
}

AttributePaste AttributeDialog::options() const
{
    AttributePaste settings;
    settings.color = color->isChecked();
    settings.crop = crop->isChecked();
    settings.transform = transform->isChecked();
    settings.blendMask = mask->isChecked();
    settings.inspectorEffect = inspector->isChecked();
    settings.motionBlur = blur->isChecked();
    settings.fit = timing->currentIndex() == 0;
    settings.replace = mode->currentIndex() == 1;
    for (int i = 0; i < layers->count(); ++i)
        if (layers->item(i)->checkState() == Qt::Checked) settings.layers.insert(i);
    return settings;
}

void AttributeDialog::updatePreview()
{
    const auto settings = options();
    const bool stack = !settings.layers.isEmpty();
    mode->setEnabled(stack);
    timing->setEnabled(stack || settings.transform);
    const bool valid = from->currentIndex() >= 0 && to->currentIndex() >= 0;
    before->setEnabled(valid);
    before->setText(before->isChecked() ? "Show result" : "Show original");
    confirm->setEnabled(false);
    if (!valid || settings.empty()) {
        preview->reset("No preview");
        summary->setText(!valid ? "Choose a copied source and at least one destination video."
                                : "Select attributes or effect layers to paste.");
        return;
    }
    const auto& source = sources.at(from->currentIndex());
    const auto& original = base.clips.at(to->currentData().toInt());
    from->setToolTip(describe(source));
    to->setToolTip(describe(original));
    QString error;
    auto clip = original;
    if (!pasteClipAttributes(source, clip, settings, error)) {
        summary->setText(error);
        preview->reset("Cannot apply this selection");
        return;
    }
    QString note;
    if (stack) note = settings.replace ? QString("Replace all effect layers. ")
                     : settings.layers.size() == 1 ? QString("Add 1 layer. ")
                     : QString("Add %1 layers. ").arg(settings.layers.size());
    if (timing->isEnabled())
        note += settings.fit ? "Key timing fits each clip. " : "Shorter clips show only keys within their trim. ";
    summary->setText(note + "Undo restores the entire selection.");
    confirm->setText(active.size() == 1 ? "Paste to 1 clip" : QString("Paste to %1 clips").arg(active.size()));
    confirm->setEnabled(!before->isChecked());
    // Keep the same preview window on both sides of a comparison. A late
    // impact on a long shot should be visible immediately on selecting it.
    const auto span = qMin<qint64>(clip.durationMs(), 1800);
    qint64 focus = clip.durationMs() + 1;
    if (settings.transform)
        for (const auto& key : std::as_const(clip.keyframes))
            if (key.timeMs > 0) { focus = key.timeMs; break; }
    if (stack) {
        const auto start = settings.replace ? 0 : original.creativeEffects.size();
        for (auto i = start; i < clip.creativeEffects.size(); ++i) {
            const auto& layer = clip.creativeEffects.at(i);
            if (!layer.enabled) continue;
            for (const auto& key : layer.keys) {
                const auto local = key.timeMs - layer.keyOffsetMs;
                if (local > 0 && key.value != layer.keys.first().value) { focus = qMin(focus, local); break; }
            }
        }
    }
    const auto offset = focus > clip.durationMs() ? 0 : qBound<qint64>(0, focus - span / 3, clip.durationMs() - span);
    if (before->isChecked()) clip = original;
    clip.track = 0;
    clip.transitionStyle.clear();
    clip.transitionMs = clip.transitionOffsetMs = 0;
    preview->request({clip}, base.canvas, clip.timelineStartMs + offset, span);
}

void AttributeDialog::apply()
{
    if (!confirm->isEnabled()) return;
    auto result = base;
    QString error;
    if (!pasteSelectedAttributes(result, sources.at(from->currentIndex()), active, options(), changes, error)) {
        summary->setText(error);
        return;
    }
    edited = std::move(result);
    accept();
}

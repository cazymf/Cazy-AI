#include "clip_inspector.h"
#include "edit_project.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {
constexpr qint64 millisecondsPerSecond = 1000;
constexpr int maximumKeyframes = 256;
enum InspectorTab { ClipTab, AudioTab, VisualTab, MotionTab };

QFormLayout* form(QWidget* parent)
{
    auto* layout = new QFormLayout(parent);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    layout->setVerticalSpacing(7);
    return layout;
}

QVBoxLayout* scrollTab(QTabWidget* tabs, const QString& name)
{
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* content = new QWidget;
    scroll->setWidget(content);
    tabs->addTab(scroll, name);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(4, 8, 4, 8);
    layout->setSpacing(9);
    return layout;
}

QFormLayout* section(QVBoxLayout* layout, const QString& title)
{
    auto* group = new QGroupBox(title);
    layout->addWidget(group);
    return form(group);
}

QDoubleSpinBox* decimal(double minimum, double maximum, double step, int decimals, const QString& suffix = {})
{
    auto* result = new QDoubleSpinBox;
    result->setDecimals(decimals);
    result->setRange(minimum, maximum);
    result->setSingleStep(step);
    result->setSuffix(suffix);
    // A Save shortcut can arrive before focus leaves the numeric editor.
    result->setKeyboardTracking(true);
    result->setAccelerated(true);
    return result;
}

QDoubleSpinBox* timeField(qint64 maximum = EditProject::maxMediaMs)
{
    return decimal(0, maximum / double(millisecondsPerSecond), .1, 3, " s");
}

QDoubleSpinBox* percent(double minimum = 0, double maximum = 100)
{
    return decimal(minimum, maximum, 1.0, 1, "%");
}

QComboBox* choices(const QStringList& labels)
{
    auto* result = new QComboBox;
    result->addItems(labels);
    return result;
}

qint64 milliseconds(const QDoubleSpinBox* field)
{
    return qRound64(field->value() * millisecondsPerSecond);
}

void setMilliseconds(QDoubleSpinBox* field, qint64 time)
{
    field->setValue(time / double(millisecondsPerSecond));
}

QString timestamp(qint64 time)
{
    const auto hours = time / 3'600'000;
    auto label = QStringLiteral("%1:%2.%3")
        .arg(time / 60'000 % 60, 2, 10, QLatin1Char('0'))
        .arg(time / millisecondsPerSecond % 60, 2, 10, QLatin1Char('0'))
        .arg(time % millisecondsPerSecond, 3, 10, QLatin1Char('0'));
    if (hours > 0)
        label.prepend(QStringLiteral("%1:").arg(hours));
    return label;
}

ClipTransform transformAt(const QList<TransformKeyframe>& keys, qint64 time, const ClipTransform& base)
{
    if (keys.isEmpty())
        return base;
    const auto upper = std::lower_bound(keys.cbegin(), keys.cend(), time,
        [](const TransformKeyframe& key, qint64 point) { return key.timeMs < point; });
    if (upper == keys.cbegin())
        return upper->transform;
    if (upper == keys.cend())
        return keys.constLast().transform;

    const auto lower = upper - 1;
    const double fraction = lower->ease.value((time - lower->timeMs) / double(upper->timeMs - lower->timeMs));
    const auto interpolate = [fraction](double a, double b) { return a + (b - a) * fraction; };
    const auto a = lower->transform;
    const auto b = upper->transform;
    return {
        interpolate(a.x, b.x), interpolate(a.y, b.y), interpolate(a.scale, b.scale),
        interpolate(a.rotation, b.rotation), interpolate(a.opacity, b.opacity)
    };
}
}

ClipInspector::ClipInspector(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    heading = new QLabel;
    heading->setWordWrap(true);
    heading->setTextFormat(Qt::PlainText);
    heading->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(heading);

    tabs = new QTabWidget;
    tabs->setDocumentMode(true);
    layout->addWidget(tabs, 1);
    buildClipTab();
    buildAudioTab();
    buildVisualTab();
    buildMotionTab();

    status = new QLabel;
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    status->setStyleSheet("color:#f4bd95;");
    layout->addWidget(status);

    applyButton = new QPushButton(tr("Apply clip settings"));
    applyButton->setObjectName("applyClipSettings");
    applyButton->setProperty("primary", true);
    revertButton = new QPushButton(tr("Revert"));
    revertButton->setObjectName("revertClipSettings");
    revertButton->setToolTip(tr("Discard unapplied changes to this clip."));
    auto* actions = new QHBoxLayout;
    actions->addWidget(revertButton);
    actions->addWidget(applyButton, 1);
    layout->addLayout(actions);
    connect(applyButton, &QPushButton::clicked, this, &ClipInspector::apply);
    connect(revertButton, &QPushButton::clicked, this, [this] {
        if (hasClip) setClip(original, sourceDuration);
    });
    for (auto* field : findChildren<QDoubleSpinBox*>())
        connect(field, &QDoubleSpinBox::valueChanged, this, &ClipInspector::refreshDraft);
    for (auto* field : findChildren<QSpinBox*>())
        connect(field, &QSpinBox::valueChanged, this, &ClipInspector::refreshDraft);
    for (auto* field : findChildren<QAbstractSpinBox*>()) {
        if (auto* editor = field->findChild<QLineEdit*>())
            connect(editor, &QLineEdit::textEdited, this, &ClipInspector::refreshDraft);
        connect(field, &QAbstractSpinBox::editingFinished, this, &ClipInspector::refreshDraft);
    }
    for (auto* field : findChildren<QComboBox*>())
        if (field != keyframeList)
            connect(field, &QComboBox::currentIndexChanged, this, &ClipInspector::refreshDraft);
    for (auto* field : {title, titleColor})
        connect(field, &QLineEdit::textChanged, this, &ClipInspector::refreshDraft);
    connect(sourceIn, &QDoubleSpinBox::valueChanged, this, &ClipInspector::refreshPlayhead);
    connect(sourceOut, &QDoubleSpinBox::valueChanged, this, &ClipInspector::refreshPlayhead);
    connect(speed, &QDoubleSpinBox::valueChanged, this, &ClipInspector::refreshPlayhead);
    clear();
}

void ClipInspector::buildClipTab()
{
    auto* layout = scrollTab(tabs, tr("Clip"));
    auto* timing = section(layout, tr("Timing"));
    sourceIn = timeField();
    sourceIn->setObjectName("sourceIn");
    sourceOut = timeField();
    sourceOut->setObjectName("sourceOut");
    speed = decimal(.10, 4, .05, 2, "×");
    speed->setObjectName("clipSpeed");
    timing->addRow(tr("Source in"), sourceIn);
    timing->addRow(tr("Source out"), sourceOut);
    timing->addRow(tr("Speed"), speed);
    speedRampButton = new QPushButton(tr("Speed ramp…"));
    speedRampButton->setObjectName("clipSpeedRamp");
    speedRampButton->setToolTip(tr("Change speed over time and set frame interpolation."));
    timing->addRow(speedRampButton);
    connect(speedRampButton, &QPushButton::clicked, this, [this] {
        if (canEditSpeedRamp()) emit speedRampRequested();
    });

    auto* group = new QGroupBox(tr("Title"));
    titleControls = group;
    layout->addWidget(group);
    auto* details = form(group);
    title = new QLineEdit;
    title->setMaxLength(4096);
    title->setObjectName("titleText");
    auto* colorRow = new QWidget;
    auto* colorLayout = new QHBoxLayout(colorRow);
    colorLayout->setContentsMargins(0, 0, 0, 0);
    titleColor = new QLineEdit;
    titleColor->setAccessibleName(tr("Title color"));
    titleColor->setObjectName("titleColor");
    titleColor->setMaxLength(7);
    titleColor->setPlaceholderText("#RRGGBB");
    auto* chooseColor = new QPushButton(tr("Pick…"));
    chooseColor->setAccessibleName(tr("Pick title color"));
    colorLayout->addWidget(titleColor, 1);
    colorLayout->addWidget(chooseColor);
    connect(chooseColor, &QPushButton::clicked, this, [this] {
        const QColor old(titleColor->text());
        const auto chosen = QColorDialog::getColor(old.isValid() ? old : Qt::white, this, tr("Title color"));
        if (chosen.isValid())
            titleColor->setText(chosen.name());
    });
    titleSize = new QSpinBox;
    titleSize->setRange(8, 300);
    titleSize->setSuffix(" px");
    titleSize->setKeyboardTracking(true);
    details->addRow(tr("Text"), title);
    details->addRow(tr("Color"), colorRow);
    details->addRow(tr("Size"), titleSize);
    layout->addStretch();
}

void ClipInspector::buildAudioTab()
{
    auto* layout = scrollTab(tabs, tr("Audio"));
    auto* mix = section(layout, tr("Mix"));
    volume = percent(0, 200);
    pan = percent(-100, 100);
    pan->setToolTip(tr("−100% is left, 0% is center, and +100% is right."));
    audioFadeIn = timeField(EditProject::maxTimelineMs);
    audioFadeOut = timeField(EditProject::maxTimelineMs);
    mix->addRow(tr("Volume"), volume);
    mix->addRow(tr("Pan"), pan);
    mix->addRow(tr("Fade in"), audioFadeIn);
    mix->addRow(tr("Fade out"), audioFadeOut);
    layout->addStretch();
}

void ClipInspector::buildVisualTab()
{
    auto* layout = scrollTab(tabs, tr("Visual"));
    auto* composite = section(layout, tr("Compositing"));
    blend = choices({tr("Normal"), tr("Multiply"), tr("Screen"), tr("Add"), tr("Difference")});
    mask = choices({tr("None"), tr("Rectangle"), tr("Ellipse")});
    fadeIn = timeField(EditProject::maxTimelineMs);
    fadeOut = timeField(EditProject::maxTimelineMs);
    composite->addRow(tr("Blend mode"), blend);
    composite->addRow(tr("Fade in"), fadeIn);
    composite->addRow(tr("Fade out"), fadeOut);
    composite->addRow(tr("Mask"), mask);
    maskControls = new QWidget;
    auto* maskForm = form(maskControls);
    maskForm->setContentsMargins(0, 0, 0, 0);
    maskWidth = percent(1, 100);
    maskHeight = percent(1, 100);
    maskFeather = percent();
    maskForm->addRow(tr("Width"), maskWidth);
    maskForm->addRow(tr("Height"), maskHeight);
    maskForm->addRow(tr("Feather"), maskFeather);
    composite->addRow(maskControls);
    connect(mask, &QComboBox::currentIndexChanged, this, [this](int index) {
        maskControls->setVisible(index != static_cast<int>(MaskShape::None));
    });

    auto* crop = section(layout, tr("Crop"));
    cropLeft = percent(0, 95);
    cropTop = percent(0, 95);
    cropRight = percent(0, 95);
    cropBottom = percent(0, 95);
    crop->addRow(tr("Left"), cropLeft);
    crop->addRow(tr("Top"), cropTop);
    crop->addRow(tr("Right"), cropRight);
    crop->addRow(tr("Bottom"), cropBottom);

    auto* color = section(layout, tr("Color"));
    look = choices({tr("Original"), tr("Monochrome"), tr("Warm")});
    brightness = percent(-100, 100);
    contrast = percent(0, 300);
    saturation = percent(0, 300);
    color->addRow(tr("Look"), look);
    color->addRow(tr("Brightness"), brightness);
    color->addRow(tr("Contrast"), contrast);
    color->addRow(tr("Saturation"), saturation);

    auto* effects = section(layout, tr("Effects"));
    effect = choices({tr("None"), tr("Vignette"), tr("Sharpen"), tr("Edge glow")});
    motionBlur = new QSpinBox;
    motionBlur->setRange(1, 8);
    motionBlur->setSpecialValueText(tr("Off"));
    motionBlur->setSuffix(tr(" frames"));
    effects->addRow(tr("Effect"), effect);
    effects->addRow(tr("Motion blur"), motionBlur);
    layout->addStretch();
}

void ClipInspector::buildMotionTab()
{
    auto* layout = scrollTab(tabs, tr("Motion"));
    auto* baseForm = section(layout, tr("Base transform"));
    baseTransformControls = baseForm->parentWidget();
    baseTransformControls->setToolTip(tr("Used when this clip has no transform keyframes."));
    placement = buildTransformFields(baseForm);
    placement.scale->setObjectName("clipScale");

    auto* animation = section(layout, tr("Transform keyframes"));
    keyframePosition = new QLabel;
    addKeyframeButton = new QPushButton(tr("Add at playhead"));
    addKeyframeButton->setObjectName("addTransformKeyframe");
    keyframeList = choices({});
    keyframeList->setObjectName("transformKeyframes");
    keyframeList->setAccessibleName(tr("Transform keyframes"));
    removeKeyframeButton = new QPushButton(tr("Remove selected"));
    animation->addRow(keyframePosition);
    animation->addRow(addKeyframeButton);
    animation->addRow(keyframeList);
    animation->addRow(removeKeyframeButton);
    keyframeControls = new QWidget;
    auto* keyFields = form(keyframeControls);
    keyFields->setContentsMargins(0, 0, 0, 0);
    keyPlacement = buildTransformFields(keyFields);
    animation->addRow(keyframeControls);
    trackButton = new QPushButton(tr("Track motion…"));
    animation->addRow(trackButton);
    layout->addStretch();

    connect(keyframeList, &QComboBox::currentIndexChanged, this, &ClipInspector::selectKeyframe);
    connect(addKeyframeButton, &QPushButton::clicked, this, &ClipInspector::addKeyframe);
    connect(removeKeyframeButton, &QPushButton::clicked, this, &ClipInspector::removeKeyframe);
    connect(trackButton, &QPushButton::clicked, this, &ClipInspector::trackRequested);
}

ClipInspector::TransformFields ClipInspector::buildTransformFields(QFormLayout* layout)
{
    TransformFields fields;
    fields.x = percent(-200, 200);
    fields.y = percent(-200, 200);
    fields.scale = percent(5, 400);
    fields.rotation = decimal(-360, 360, 1, 1, "°");
    fields.opacity = percent();
    const auto positionHint = tr("Offset from the center, as a percentage of the canvas.");
    fields.x->setToolTip(positionHint);
    fields.y->setToolTip(positionHint);
    layout->addRow(tr("Position X"), fields.x);
    layout->addRow(tr("Position Y"), fields.y);
    layout->addRow(tr("Scale"), fields.scale);
    layout->addRow(tr("Rotation"), fields.rotation);
    layout->addRow(tr("Opacity"), fields.opacity);
    return fields;
}

ClipTransform ClipInspector::TransformFields::value() const
{
    const auto next = valuesFromControls();
    // Keep the original precision for untouched values, including tracked motion.
    return {
        next.x == displayed.x ? stored.x : next.x,
        next.y == displayed.y ? stored.y : next.y,
        next.scale == displayed.scale ? stored.scale : next.scale,
        next.rotation == displayed.rotation ? stored.rotation : next.rotation,
        next.opacity == displayed.opacity ? stored.opacity : next.opacity
    };
}

ClipTransform ClipInspector::TransformFields::valuesFromControls() const
{
    return {x->value() / 100, y->value() / 100, scale->value() / 100, rotation->value(), opacity->value() / 100};
}

void ClipInspector::TransformFields::setValue(const ClipTransform& transform)
{
    x->setValue(transform.x * 100);
    y->setValue(transform.y * 100);
    scale->setValue(transform.scale * 100);
    rotation->setValue(transform.rotation);
    opacity->setValue(transform.opacity * 100);
    displayed = valuesFromControls();
    stored = transform;
}

void ClipInspector::loadNumber(QDoubleSpinBox* field, double value, double units)
{
    field->setValue(value * units);
    loadedNumbers.insert(field, {value, field->value(), units});
}

double ClipInspector::number(const QDoubleSpinBox* field) const
{
    // Display rounding must not retime a clip or change its mix when another
    // setting is applied. For example, 24 / 59.94 FPS displays as 0.40×.
    const auto initial = loadedNumbers.value(field);
    return initial.shown == field->value() ? initial.original : field->value() / initial.units;
}

void ClipInspector::setClip(const EditClip& clip, qint64 sourceDurationMs)
{
    const QScopedValueRollback<bool> guard(loading, true);
    hasClip = true;
    original = clip;
    keyframes = clip.keyframes;
    setSourceDuration(sourceDurationMs > 0 ? sourceDurationMs : clip.sourceDurationMs);
    setMilliseconds(sourceIn, clip.startMs);
    setMilliseconds(sourceOut, clip.endMs);
    loadNumber(speed, clip.speed, 1.);
    speed->setEnabled(clip.velocity.isEmpty());
    speed->setToolTip(clip.velocity.isEmpty() ? tr("For gradual changes, use Speed ramp.")
        : tr("This clip uses a speed ramp. Choose Edit → Speed ramp / Velocity curve…"));
    speedRampButton->setText(clip.velocity.isEmpty() ? tr("Speed ramp…") : tr("Edit speed ramp…"));
    title->setText(clip.title);
    titleColor->setText(clip.titleColor);
    titleSize->setValue(clip.titleSize);

    loadNumber(volume, clip.volume);
    loadNumber(pan, clip.pan);
    setMilliseconds(audioFadeIn, clip.audioFadeInMs);
    setMilliseconds(audioFadeOut, clip.audioFadeOutMs);
    look->setCurrentIndex(static_cast<int>(clip.look));
    effect->setCurrentIndex(static_cast<int>(clip.effect));
    blend->setCurrentIndex(static_cast<int>(clip.blend));
    mask->setCurrentIndex(static_cast<int>(clip.mask));
    maskControls->setVisible(clip.mask != MaskShape::None);
    setMilliseconds(fadeIn, clip.fadeInMs);
    setMilliseconds(fadeOut, clip.fadeOutMs);
    loadNumber(cropLeft, clip.cropLeft);
    loadNumber(cropTop, clip.cropTop);
    loadNumber(cropRight, clip.cropRight);
    loadNumber(cropBottom, clip.cropBottom);
    loadNumber(maskWidth, clip.maskWidth);
    loadNumber(maskHeight, clip.maskHeight);
    loadNumber(maskFeather, clip.maskFeather);
    loadNumber(brightness, clip.brightness);
    loadNumber(contrast, clip.contrast);
    loadNumber(saturation, clip.saturation);
    motionBlur->setValue(clip.motionBlurFrames);
    placement.setValue(clip.transform);
    refreshKeyframes(keyframes.isEmpty() ? -1 : 0);
    refreshClipMode();
    status->hide();
    setDirty(false);
}

void ClipInspector::setSourceDuration(qint64 sourceDurationMs)
{
    sourceDuration = qMax<qint64>(0, sourceDurationMs);
    const auto help = sourceDuration > 0 ? tr("Source duration: %1").arg(timestamp(sourceDuration)) : QString{};
    sourceIn->setToolTip(help);
    sourceOut->setToolTip(help);
}

void ClipInspector::setLocalPlayhead(qint64 timeMs)
{
    localPlayhead = timeMs;
    refreshPlayhead();
}

void ClipInspector::setTrackingAvailable(bool available)
{
    trackingAvailable = available;
    refreshClipMode();
}

void ClipInspector::clear()
{
    hasClip = false;
    original = {};
    keyframes.clear();
    activeKeyframe = -1;
    localPlayhead = -1;
    sourceDuration = 0;
    refreshClipMode();
    status->hide();
    setDirty(false);
}

void ClipInspector::refreshClipMode()
{
    const bool titleClip = hasClip && original.path.isEmpty();
    const bool audioOnly = hasClip && original.track < 0;
    if (!hasClip)
        heading->setText(tr("Select a timeline clip"));
    else if (titleClip)
        heading->setText(original.title.trimmed().left(100));
    else
        heading->setText(QFileInfo(original.path).fileName());
    tabs->setEnabled(hasClip);
    applyButton->setEnabled(hasClip);
    tabs->setTabVisible(AudioTab, !titleClip);
    tabs->setTabVisible(VisualTab, !audioOnly);
    tabs->setTabVisible(MotionTab, !audioOnly);
    titleControls->setVisible(titleClip);
    sourceIn->setEnabled(!titleClip);
    speedRampButton->setVisible(hasClip && !titleClip);
    trackButton->setVisible(hasClip && trackingAvailable && !audioOnly && !titleClip);
    refreshPlayhead();
}

qint64 ClipInspector::editedDuration() const
{
    const auto start = milliseconds(sourceIn), end = milliseconds(sourceOut);
    if (original.velocity.isEmpty())
        return qRound64((end - start) / number(speed));
    // Use the pending source trim, including partial segments of the ramp.
    return qRound64(velocityPosition(original.velocity, original.speed, end)
        - velocityPosition(original.velocity, original.speed, start));
}

void ClipInspector::refreshPlayhead()
{
    const bool insideClip = hasClip && localPlayhead >= 0 && localPlayhead < editedDuration();
    keyframePosition->setText(insideClip ? tr("At %1 within clip").arg(timestamp(localPlayhead))
        : tr("Move the playhead into this clip"));
    addKeyframeButton->setEnabled(insideClip && keyframes.size() < maximumKeyframes);
}

void ClipInspector::refreshKeyframes(int index)
{
    const QSignalBlocker blocker(keyframeList);
    keyframeList->clear();
    for (const auto& key : keyframes)
        keyframeList->addItem(timestamp(key.timeMs));
    keyframeList->setCurrentIndex(index);
    baseTransformControls->setVisible(keyframes.isEmpty());
    activeKeyframe = -1;
    selectKeyframe(index);
    refreshPlayhead();
}

void ClipInspector::selectKeyframe(int index)
{
    const QScopedValueRollback<bool> guard(loading, true);
    saveKeyframe();
    activeKeyframe = index;
    const bool valid = index >= 0 && index < keyframes.size();
    keyframeControls->setVisible(valid);
    removeKeyframeButton->setEnabled(valid);
    if (valid)
        keyPlacement.setValue(keyframes[index].transform);
}

void ClipInspector::saveKeyframe()
{
    if (activeKeyframe >= 0 && activeKeyframe < keyframes.size())
        keyframes[activeKeyframe].transform = keyPlacement.value();
}

void ClipInspector::addKeyframe()
{
    saveKeyframe();
    const auto existing = std::lower_bound(keyframes.cbegin(), keyframes.cend(), localPlayhead,
        [](const TransformKeyframe& key, qint64 point) { return key.timeMs < point; });
    const auto index = int(existing - keyframes.cbegin());
    if (existing != keyframes.cend() && existing->timeMs == localPlayhead) {
        keyframeList->setCurrentIndex(index);
        return;
    }
    const auto transform = transformAt(keyframes, localPlayhead, placement.value());
    TransformKeyframe inserted{localPlayhead, transform};
    if (index > 0 && index < keyframes.size() && keyframes.at(index - 1).ease != TransformEase{}) {
        // Split the outgoing curve so adding an unchanged key keeps the
        // existing path, just as trimming an animated clip does.
        auto& left = keyframes[index - 1];
        const auto fraction = (localPlayhead - left.timeMs) / double(keyframes.at(index).timeMs - left.timeMs);
        inserted.ease = left.ease.portion(fraction, 1.);
        left.ease = left.ease.portion(0., fraction);
    }
    keyframes.insert(index, inserted);
    refreshKeyframes(index);
    refreshDraft();
}

void ClipInspector::removeKeyframe()
{
    if (activeKeyframe < 0 || activeKeyframe >= keyframes.size())
        return;
    const auto removed = activeKeyframe;
    keyframes.removeAt(removed);
    refreshKeyframes(qMin(removed, int(keyframes.size()) - 1));
    refreshDraft();
}

void ClipInspector::setDirty(bool pending)
{
    revertButton->setEnabled(pending);
    if (dirty == pending) return;
    dirty = pending;
    emit draftChanged(dirty);
}

void ClipInspector::refreshDraft()
{
    if (loading || !hasClip) return;
    EditClip edited;
    setDirty(!collectSettings(edited, false) || edited != original);
    if (dirty)
        showDraftError(tr("Pending edits apply when you play, save, export or switch clips."));
    else
        status->hide();
}

void ClipInspector::showDraftError(const QString& message) const
{
    status->setText(message);
    status->show();
}

bool ClipInspector::readDraft(EditClip& edited, bool feedback) const
{
    if (!collectSettings(edited, feedback)) return false;
    // Older generated titles may retain the old title duration as source
    // metadata. Unlike file-backed clips, title text has no physical limit.
    edited.sourceDurationMs = edited.isTitle() && edited.endMs > sourceDuration ? 0 : sourceDuration;
    return true;
}

void ClipInspector::apply()
{
    EditClip edited;
    if (readDraft(edited, true)) emit settingsApplied(edited);
}

bool ClipInspector::canEditSpeedRamp()
{
    EditClip edited;
    if (!hasClip || original.isTitle() || !collectSettings(edited, true)) return false;
    if (edited == original) return true;
    status->setText(tr("Apply clip settings before editing the speed ramp. Your changes are still here."));
    status->show();
    return false;
}

bool ClipInspector::collectSettings(EditClip& edited, bool feedback) const
{
    if (!hasClip) return false;
    const auto showError = [this, feedback](const QString& message, InspectorTab tab) {
        if (!feedback) return;
        tabs->setCurrentIndex(tab);
        showDraftError(message);
    };
    const auto* active = qobject_cast<QAbstractSpinBox*>(focusWidget());
    if (active && active->hasFocus() && !active->hasAcceptableInput()) {
        if (feedback) showDraftError(tr("Finish the number before applying your changes."));
        return false;
    }
    edited = original;
    edited.startMs = milliseconds(sourceIn);
    edited.endMs = milliseconds(sourceOut);
    edited.speed = number(speed);
    const auto duration = edited.durationMs();
    const bool titleClip = edited.path.isEmpty();
    if (duration < 1 || (!titleClip && sourceDuration > 0 && edited.endMs > sourceDuration)) {
        showError(tr("Choose an out point after the in point and within the source duration."), ClipTab);
        return false;
    }
    if (titleClip) {
        static const QRegularExpression colorFormat("^#[0-9a-fA-F]{6}$");
        if (title->text() != original.title) edited.title = title->text().trimmed();
        edited.titleColor = titleColor->text().trimmed();
        edited.titleSize = titleSize->value();
        if (edited.title.isEmpty() || !colorFormat.match(edited.titleColor).hasMatch()) {
            showError(tr("Enter title text and pick a color."), ClipTab);
            return false;
        }
    }

    edited.volume = number(volume);
    edited.pan = number(pan);
    edited.audioFadeInMs = milliseconds(audioFadeIn);
    edited.audioFadeOutMs = milliseconds(audioFadeOut);
    const auto editedFadeExceedsClip = [duration](qint64 value, qint64 previous) {
        return value != previous && value > duration;
    };
    if (!titleClip && (editedFadeExceedsClip(edited.audioFadeInMs, original.audioFadeInMs)
                       || editedFadeExceedsClip(edited.audioFadeOutMs, original.audioFadeOutMs))) {
        showError(tr("Audio fades must fit within the edited clip."), AudioTab);
        return false;
    }

    if (edited.track >= 0) {
        edited.look = static_cast<ClipLook>(look->currentIndex());
        edited.effect = static_cast<ClipEffect>(effect->currentIndex());
        edited.blend = static_cast<BlendMode>(blend->currentIndex());
        edited.mask = static_cast<MaskShape>(mask->currentIndex());
        edited.fadeInMs = milliseconds(fadeIn);
        edited.fadeOutMs = milliseconds(fadeOut);
        edited.cropLeft = number(cropLeft);
        edited.cropTop = number(cropTop);
        edited.cropRight = number(cropRight);
        edited.cropBottom = number(cropBottom);
        edited.maskWidth = number(maskWidth);
        edited.maskHeight = number(maskHeight);
        edited.maskFeather = number(maskFeather);
        edited.brightness = number(brightness);
        edited.contrast = number(contrast);
        edited.saturation = number(saturation);
        edited.motionBlurFrames = motionBlur->value();
        if (qMax(edited.cropLeft + edited.cropRight, edited.cropTop + edited.cropBottom) > .95 + 1e-12) {
            showError(tr("Opposite crop edges must leave at least 5% of the picture."), VisualTab);
            return false;
        }
        if (editedFadeExceedsClip(edited.fadeInMs, original.fadeInMs)
            || editedFadeExceedsClip(edited.fadeOutMs, original.fadeOutMs)) {
            showError(tr("Video fades must fit within the edited clip."), VisualTab);
            return false;
        }
        // Reading a draft (including recovery) must not alter the user's edits.
        edited.keyframes = keyframes;
        if (activeKeyframe >= 0 && activeKeyframe < edited.keyframes.size())
            edited.keyframes[activeKeyframe].transform = keyPlacement.value();
        // The editor trims untouched tracks and maps existing transform times
        // to their source frames on speed changes. New keys must already fit.
        const bool trimmed = edited.startMs != original.startMs || edited.endMs != original.endMs;
        const bool remapExisting = !titleClip && (trimmed ? edited.keyframes == original.keyframes
            : original.velocity.isEmpty() && edited.speed != original.speed
                && std::equal(edited.keyframes.cbegin(), edited.keyframes.cend(), original.keyframes.cbegin(), original.keyframes.cend(),
                    [](const auto& a, const auto& b) { return a.timeMs == b.timeMs; }));
        if (!remapExisting && !edited.keyframes.isEmpty() && edited.keyframes.constLast().timeMs > duration) {
            showError(tr("Remove keyframes past the new clip end, or extend the clip."), MotionTab);
            return false;
        }
        edited.transform = placement.value();
    }
    return true;
}

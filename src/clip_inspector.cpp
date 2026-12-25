#include "clip_inspector.h"
#include "editor_number_field.h"
#include "edit_project.h"
#include "media_types.h"

#include <QAbstractButton>
#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
constexpr qint64 millisecondsPerSecond = 1000;
constexpr int maximumKeyframes = 256;
enum InspectorTab { ClipTab, AudioTab, VisualTab, MotionTab };
enum ResetPart {
    Timing = 1, TitleAppearance = 2, Mix = 4, AudioFades = 8, Composite = 16,
    Crop = 32, Color = 64, Effects = 128, Motion = 256, SelectedKey = 512,
    Clip = Timing | TitleAppearance, Audio = Mix | AudioFades, Visual = Composite | Crop | Color | Effects,
    All = Clip | Audio | Visual | Motion
};

QFormLayout* form(QWidget* parent)
{
    auto* layout = new QFormLayout(parent);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    layout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    layout->setHorizontalSpacing(9);
    layout->setVerticalSpacing(6);
    return layout;
}

QVBoxLayout* scrollTab(QTabWidget* tabs, const QString& name)
{
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* content = new QWidget;
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(10, 11, 10, 12);
    layout->setSpacing(16);
    scroll->setWidget(content);
    tabs->addTab(scroll, name);
    return layout;
}

QFormLayout* section(QVBoxLayout* layout, const QString& title, QPushButton* reset = nullptr)
{
    auto* group = new QWidget;
    layout->addWidget(group);
    auto* fields = form(group);
    auto* heading = new QLabel(title);
    heading->setProperty("role", "section");
    if (reset) {
        auto* header = new QHBoxLayout;
        header->addWidget(heading, 1);
        header->addWidget(reset);
        fields->addRow(header);
    } else fields->addRow(heading);
    return fields;
}

QDoubleSpinBox* decimal(double minimum, double maximum, double step, int decimals, const QString& suffix = {})
{
    auto* result = new EditorNumberField<QDoubleSpinBox>;
    result->setDecimals(decimals);
    result->setRange(minimum, maximum);
    result->setSingleStep(step);
    result->setSuffix(suffix);
    result->setAlignment(Qt::AlignRight);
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

// A short horizontal drag adjusts the value without opening another dialog.
// Always write through the spin box so draft tracking and validation agree.
class ValueLabel final : public QLabel {
public:
    ValueLabel(const QString& name, QDoubleSpinBox* input) : QLabel(name), field(input)
    {
        setBuddy(input);
        setCursor(Qt::SizeHorCursor);
        setToolTip(tr("Drag left or right to adjust. Hold Shift for finer steps."));
    }

protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (!field->isEnabled() || event->button() != Qt::LeftButton) return;
        lastX = event->globalPosition().x();
        movement = 0;
        initial = field->value();
        dragging = false;
        field->setFocus(Qt::MouseFocusReason);
        field->selectAll();
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!field->isEnabled() || !(event->buttons() & Qt::LeftButton)) return;
        const auto distance = event->globalPosition().x() - lastX;
        if (!dragging && qAbs(distance) < QApplication::startDragDistance()) return;
        dragging = true;
        lastX = event->globalPosition().x();
        movement += distance * (event->modifiers() & Qt::ShiftModifier ? .1 : 1.);
        field->setValue(initial + movement * field->singleStep() / 3.);
        event->accept();
    }

private:
    QDoubleSpinBox* field;
    double lastX = 0;
    double movement = 0;
    double initial = 0;
    bool dragging = false;
};

void numericRow(QFormLayout* layout, const QString& name, QDoubleSpinBox* input, bool slider = false)
{
    auto* label = new ValueLabel(name, input);
    input->setAccessibleName(name);
    if (!slider) {
        layout->addRow(label, input);
        return;
    }
    // The slider is an alternate input for the existing precise value.
    // Programmatic updates must never round a stored transform or gain.
    auto* track = new QSlider(Qt::Horizontal);
    track->setAccessibleName(name);
    track->setFocusPolicy(Qt::NoFocus);
    track->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    track->setMinimumWidth(34);
    track->setRange(qRound(input->minimum() * 10), qRound(input->maximum() * 10));
    track->setValue(qRound(input->value() * 10));
    track->setSingleStep(10);
    track->setPageStep(100);
    QObject::connect(input, &QDoubleSpinBox::valueChanged, track, [track](double value) {
        const QSignalBlocker block(track);
        track->setValue(qRound(value * 10));
    });
    QObject::connect(track, &QSlider::valueChanged, input, [input](int ticks) { input->setValue(ticks / 10.); });
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    input->setMinimumWidth(108);
    row->addWidget(track, 1);
    row->addWidget(input);
    layout->addRow(label, row);
}

QComboBox* choices(const QStringList& labels)
{
    auto* result = new QComboBox;
    result->addItems(labels);
    result->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    result->setMinimumContentsLength(4);
    result->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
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

// Read the current trim directly. Source time is horizontal and normal speed
// divides slow motion from fast motion, just as in the full curve editor.
class ClipInspector::RampOverview final : public QAbstractButton {
public:
    explicit RampOverview(const ClipInspector& owner) : panel(owner)
    {
        setObjectName("clipSpeedOverview");
        setAccessibleName(tr("Open speed curve"));
        setToolTip(tr("Speed by source time. Click to edit the curve."));
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus); // The adjacent button is the same keyboard action.
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override { return {160, 82}; }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const auto& keys = panel.speedKeys();
        const auto first = milliseconds(panel.sourceIn), last = milliseconds(panel.sourceOut);
        const auto inset = fontMetrics().horizontalAdvance("400%") + 10;
        const QRectF plot = QRectF(rect()).adjusted(inset, 12, -8, -12);
        if (keys.isEmpty() || last <= first || plot.width() < 1) return;
        const auto x = [&](double t) { return plot.left() + plot.width() * (t - first) / (last - first); };
        const auto y = [&](double v) { return plot.center().y() - plot.height() * .5 * (v - 1.) / (v > 1. ? 3. : .9); };
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor mint("#57E3BF");
        p.setBrush(QColor("#111419"));
        p.setPen(underMouse() ? mint : QColor("#363C48"));
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 5, 5);
        for (double rate : {4., 1., .1}) {
            p.setPen(QColor("#363C48"));
            p.drawLine(QPointF(plot.left(), y(rate)), QPointF(plot.right(), y(rate)));
            p.setPen(rate == 1. ? mint : QColor("#ABB3BF"));
            p.drawText(QRectF(1, y(rate) - 10, inset - 6, 20), Qt::AlignVCenter | Qt::AlignRight,
                       QString::number(qRound(rate * 100)) + "%");
        }
        // A trim can start or end between two keys. Clip those segments
        // analytically, including the bend at the graph's 100% scale change.
        QPainterPath path;
        auto a = keys.first();
        if (a.sourceMs > first) a.sourceMs = first;
        for (qsizetype i = 0; i <= keys.size(); ++i) {
            const auto b = i < keys.size() ? keys.at(i) : VelocityKey{last, keys.last().rate};
            const auto lo = qMax(first, a.sourceMs), hi = qMin(last, b.sourceMs);
            if (lo < hi) {
                const auto at = [&](qint64 t) {
                    return std::lerp(a.rate, b.rate, double(t - a.sourceMs) / (b.sourceMs - a.sourceMs));
                };
                const auto v0 = at(lo), v1 = at(hi);
                if (path.isEmpty()) path.moveTo(x(lo), y(v0));
                if ((v0 - 1) * (v1 - 1) < 0)
                    path.lineTo(std::lerp(x(lo), x(hi), (1 - v0) / (v1 - v0)), y(1.));
                path.lineTo(x(hi), y(v1));
            }
            if (b.sourceMs >= last) break;
            a = b;
        }
        auto fill = path;
        fill.lineTo(plot.bottomRight());
        fill.lineTo(plot.bottomLeft());
        p.fillPath(fill, QColor(87, 227, 191, 28));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(mint, 2));
        p.drawPath(path);
        if (panel.localPlayhead >= 0 && panel.localPlayhead < panel.editedDuration()) {
            const auto pos = x(velocitySource(keys, 1., velocityPosition(keys, 1., first) + panel.localPlayhead));
            p.setPen(QPen(QColor("#FF796E"), 1.5));
            p.drawLine(QPointF(pos, plot.top()), QPointF(pos, plot.bottom()));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#F1F3F7"));
        for (const auto& key : keys)
            if (key.sourceMs >= first && key.sourceMs <= last)
                p.drawEllipse(QPointF(x(key.sourceMs), y(key.rate)), 2.7, 2.7);
    }

private:
    const ClipInspector& panel;
};

ClipInspector::ClipInspector(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    emptyState = new QWidget;
    auto* emptyLayout = new QVBoxLayout(emptyState);
    emptyLayout->setContentsMargins(20, 18, 20, 18);
    emptyLayout->addStretch();
    auto* emptyTitle = new QLabel(tr("Select a clip"));
    emptyTitle->setAlignment(Qt::AlignCenter);
    emptyTitle->setProperty("role", "section");
    auto* emptyHint = new QLabel(tr("Choose a clip in the timeline to adjust timing, sound and motion."));
    emptyHint->setAlignment(Qt::AlignCenter);
    emptyHint->setWordWrap(true);
    emptyHint->setProperty("role", "muted");
    emptyLayout->addWidget(emptyTitle);
    emptyLayout->addWidget(emptyHint);
    emptyLayout->addStretch();
    layout->addWidget(emptyState, 1);

    editor = new QWidget;
    auto* body = new QVBoxLayout(editor);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(6);
    layout->addWidget(editor, 1);
    auto* header = new QHBoxLayout;
    header->setContentsMargins(10, 8, 10, 0);
    header->setSpacing(10);
    heading = new QLabel;
    heading->setObjectName("inspectorClipName");
    heading->setProperty("role", "section");
    heading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    heading->setTextFormat(Qt::PlainText);
    heading->setTextInteractionFlags(Qt::TextSelectableByMouse);
    heading->installEventFilter(this);
    durationLabel = new QLabel;
    durationLabel->setObjectName("inspectorDuration");
    durationLabel->setProperty("role", "muted");
    durationLabel->setAccessibleName(tr("Timeline duration"));
    durationLabel->setToolTip(tr("Timeline length after trimming and speed changes."));
    header->addWidget(heading, 1);
    header->addWidget(durationLabel);
    body->addLayout(header);

    tabs = new QTabWidget;
    tabs->setObjectName("inspectorTabs");
    tabs->setDocumentMode(true);
    tabs->tabBar()->setExpanding(true);
    tabs->tabBar()->setDrawBase(false);
    body->addWidget(tabs, 1);
    buildClipTab();
    buildAudioTab();
    buildVisualTab();
    buildMotionTab();

    status = new QLabel;
    status->setObjectName("inspectorFeedback");
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    status->setProperty("role", "muted");
    status->setContentsMargins(10, 0, 10, 0);
    body->addWidget(status);

    body->addWidget(resetButton(All, "resetAllClipSettings", tr("Reset all clip settings…"),
        tr("Restore the inspector defaults. Keep media, text, trims, timeline position and links."), true));
    applyButton = new QPushButton(tr("Apply changes"));
    applyButton->setObjectName("applyClipSettings");
    applyButton->setProperty("primary", true);
    applyButton->setToolTip(tr("Apply changes to this clip (Ctrl+Enter)."));
    revertButton = new QPushButton(tr("Revert"));
    revertButton->setObjectName("revertClipSettings");
    revertButton->setToolTip(tr("Discard unapplied changes to this clip."));
    auto* actions = new QHBoxLayout;
    actions->setContentsMargins(10, 0, 10, 9);
    actions->setSpacing(8);
    actions->addWidget(revertButton);
    actions->addWidget(applyButton, 1);
    body->addLayout(actions);
    for (auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto* shortcut = new QShortcut(QKeySequence(Qt::CTRL | key), editor);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, applyButton, &QPushButton::click);
    }
    connect(applyButton, &QPushButton::clicked, this, &ClipInspector::apply);
    connect(revertButton, &QPushButton::clicked, this, [this] {
        if (!hasClip) return;
        setClip(original, sourceDuration);
        emit previewChanged();
    });
    for (auto* field : findChildren<QDoubleSpinBox*>())
        connect(field, &QDoubleSpinBox::valueChanged, this, &ClipInspector::refreshDraft);
    for (auto* field : findChildren<QSpinBox*>())
        connect(field, &QSpinBox::valueChanged, this, &ClipInspector::refreshDraft);
    for (auto* field : findChildren<QAbstractSpinBox*>()) {
        if (auto* line = field->findChild<QLineEdit*>())
            connect(line, &QLineEdit::textEdited, this, &ClipInspector::refreshDraft);
        connect(field, &QAbstractSpinBox::editingFinished, this, &ClipInspector::refreshDraft);
    }
    for (auto* field : findChildren<QComboBox*>())
        if (field != keyframeList)
            connect(field, &QComboBox::currentIndexChanged, this, &ClipInspector::refreshDraft);
    for (auto* field : {title, titleColor})
        connect(field, &QLineEdit::textChanged, this, &ClipInspector::refreshDraft);
    for (auto* field : tabs->findChildren<QWidget*>()) {
        if (auto* label = qobject_cast<QLabel*>(field); label && qobject_cast<QDoubleSpinBox*>(label->buddy())) {
            const bool trim = label->buddy() == sourceIn || label->buddy() == sourceOut;
            label->setToolTip(label->toolTip() + (trim ? tr(" Double-click to restore the saved trim.")
                                                       : tr(" Double-click to reset this value.")));
            label->installEventFilter(this);
        }
        if (qobject_cast<QAbstractSpinBox*>(field) || qobject_cast<QComboBox*>(field)
            || qobject_cast<QSlider*>(field)) {
            if (!qobject_cast<QSlider*>(field)) field->setFocusPolicy(Qt::StrongFocus);
            field->installEventFilter(this);
        }
    }
    connect(sourceIn, &QDoubleSpinBox::valueChanged, this, &ClipInspector::refreshPlayhead);
    connect(sourceOut, &QDoubleSpinBox::valueChanged, this, &ClipInspector::refreshPlayhead);
    connect(sourceIn, &QDoubleSpinBox::valueChanged, this, &ClipInspector::refreshTimingSummary);
    connect(sourceOut, &QDoubleSpinBox::valueChanged, this, &ClipInspector::refreshTimingSummary);
    connect(speed, &QDoubleSpinBox::valueChanged, this, &ClipInspector::refreshPlayhead);
    clear();
}

void ClipInspector::elideHeading()
{
    const auto text = heading->accessibleName();
    heading->setText(heading->fontMetrics().elidedText(text,
        original.isTitle() ? Qt::ElideRight : Qt::ElideMiddle, heading->contentsRect().width()));
}

bool ClipInspector::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == heading) {
        if (event->type() == QEvent::Resize || event->type() == QEvent::FontChange) elideHeading();
    } else if (hasClip && !loading && event->type() == QEvent::MouseButtonDblClick
               && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        auto* label = qobject_cast<QLabel*>(watched);
        auto* field = label ? qobject_cast<QDoubleSpinBox*>(label->buddy()) : nullptr;
        if (field && field->isEnabled()) {
            resetField(field);
            return true;
        }
    } else if (event->type() == QEvent::Wheel) {
        // Scrolling a long inspector should not change every field beneath
        // the pointer. Explicitly focused numeric editors still accept wheels.
        auto* field = qobject_cast<QWidget*>(watched);
        if (field && !field->hasFocus()) {
            event->ignore();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ClipInspector::buildClipTab()
{
    auto* layout = scrollTab(tabs, tr("Clip"));
    layout->addWidget(resetButton(Clip, "resetClip", tr("Reset Clip"),
        tr("Return to 1× speed and native frames. Restore title size and color. Keep text and source in/out.")));
    timing = section(layout, tr("Timing"), resetButton(Timing, "resetTiming", tr("Reset"),
        tr("Reset timing to 1×. Keep the source in and out points."), true));
    sourceIn = timeField();
    sourceIn->setObjectName("sourceIn");
    sourceOut = timeField();
    sourceOut->setObjectName("sourceOut");
    speed = decimal(.10, 4, .05, 2, "×");
    speed->setObjectName("clipSpeed");
    numericRow(timing, tr("Source in"), sourceIn);
    numericRow(timing, tr("Source out"), sourceOut);
    numericRow(timing, tr("Speed"), speed);
    rampOverview = new RampOverview(*this);
    timing->addRow(rampOverview);
    speedRampButton = new QPushButton;
    speedRampButton->setObjectName("clipSpeedRamp");
    timing->addRow(speedRampButton);
    timingSummary = new QLabel;
    timingSummary->setObjectName("clipTimingSummary");
    timingSummary->setProperty("role", "muted");
    timingSummary->setWordWrap(true);
    // Keep the variable-height summary outside the form. A wrapped QLabel
    // can otherwise take height from the curve on the first tab switch.
    layout->addWidget(timingSummary);
    connect(rampOverview, &QAbstractButton::clicked, speedRampButton, &QPushButton::click);
    connect(speedRampButton, &QPushButton::clicked, this, [this] {
        if (canEditSpeedRamp()) emit speedRampRequested();
    });

    auto* details = section(layout, tr("Title"), resetButton(TitleAppearance, "resetTitleAppearance", tr("Reset"),
        tr("Restore the default title size and color. Keep text and custom styling."), true));
    titleControls = details->parentWidget();
    title = new QLineEdit;
    title->setMaxLength(4096);
    title->setObjectName("titleText");
    title->setPlaceholderText(tr("Title text"));
    auto* colorRow = new QWidget;
    auto* colorLayout = new QHBoxLayout(colorRow);
    colorLayout->setContentsMargins(0, 0, 0, 0);
    titleColor = new QLineEdit;
    titleColor->setAccessibleName(tr("Title color"));
    titleColor->setObjectName("titleColor");
    titleColor->setMaxLength(7);
    titleColor->setPlaceholderText("#RRGGBB");
    auto* chooseColor = new QPushButton(tr("Pick…"));
    chooseColor->setObjectName("pickTitleColor");
    chooseColor->setAccessibleName(tr("Pick title color"));
    colorLayout->addWidget(titleColor, 1);
    colorLayout->addWidget(chooseColor);
    connect(titleColor, &QLineEdit::textChanged, chooseColor, [chooseColor](const QString& text) {
        const QColor color(text);
        if (!color.isValid()) {
            chooseColor->setIcon({});
            return;
        }
        QPixmap swatch(28, 28);
        swatch.fill(Qt::transparent);
        swatch.setDevicePixelRatio(2);
        QPainter p(&swatch);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QColor(255, 255, 255, 100));
        p.setBrush(color);
        p.drawRoundedRect(QRectF(.5, .5, 13, 13), 3, 3);
        p.end();
        chooseColor->setIcon(QIcon(swatch));
    });
    connect(chooseColor, &QPushButton::clicked, this, [this] {
        const QColor old(titleColor->text());
        const auto chosen = QColorDialog::getColor(old.isValid() ? old : Qt::white, this, tr("Title color"));
        if (chosen.isValid())
            titleColor->setText(chosen.name());
    });
    titleSize = new EditorNumberField<QSpinBox>;
    titleSize->setObjectName("titleSize");
    titleSize->setAlignment(Qt::AlignRight);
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
    layout->addWidget(resetButton(Audio, "resetAudio", tr("Reset Audio"),
        tr("Restore volume, pan and manual fades. Keep gain automation and automatic crossfades.")));
    auto* mix = section(layout, tr("Clip mix"), resetButton(Mix, "resetMix", tr("Reset"),
        tr("Reset volume to 100% and pan to center."), true));
    volume = percent(0, 200);
    volume->setObjectName("clipVolume");
    pan = percent(-100, 100);
    pan->setObjectName("clipPan");
    pan->setToolTip(tr("−100% is left, 0% is center, and +100% is right."));
    audioFadeIn = timeField(EditProject::maxTimelineMs);
    audioFadeOut = timeField(EditProject::maxTimelineMs);
    numericRow(mix, tr("Volume"), volume, true);
    numericRow(mix, tr("Pan"), pan, true);
    auto* fades = section(layout, tr("Audio fades"), resetButton(AudioFades, "resetAudioFades", tr("Reset"),
        tr("Clear manual audio fades. Keep automatic transition crossfades."), true));
    numericRow(fades, tr("Fade in"), audioFadeIn);
    numericRow(fades, tr("Fade out"), audioFadeOut);
    layout->addStretch();
}

void ClipInspector::buildVisualTab()
{
    auto* layout = scrollTab(tabs, tr("Visual"));
    layout->addWidget(resetButton(Visual, "resetVisual", tr("Reset Visual"),
        tr("Reset compositing, crop, color and basic effects. Keep the separate Video FX stack.")));
    auto* composite = section(layout, tr("Compositing"), resetButton(Composite, "resetCompositing", tr("Reset"),
        tr("Reset blend, video fades and mask."), true));
    blend = choices({tr("Normal"), tr("Multiply"), tr("Screen"), tr("Add"), tr("Difference")});
    mask = choices({tr("None"), tr("Rectangle"), tr("Ellipse")});
    fadeIn = timeField(EditProject::maxTimelineMs);
    fadeOut = timeField(EditProject::maxTimelineMs);
    composite->addRow(tr("Blend mode"), blend);
    numericRow(composite, tr("Fade in"), fadeIn);
    numericRow(composite, tr("Fade out"), fadeOut);
    mask->setObjectName("clipMask");
    composite->addRow(tr("Mask"), mask);
    maskControls = new QWidget;
    auto* maskForm = form(maskControls);
    maskForm->setContentsMargins(0, 0, 0, 0);
    maskWidth = percent(1, 100);
    maskHeight = percent(1, 100);
    maskFeather = percent();
    numericRow(maskForm, tr("Width"), maskWidth, true);
    numericRow(maskForm, tr("Height"), maskHeight, true);
    numericRow(maskForm, tr("Feather"), maskFeather, true);
    composite->addRow(maskControls);
    connect(mask, &QComboBox::currentIndexChanged, this, [this](int index) {
        maskControls->setVisible(index != static_cast<int>(MaskShape::None));
    });

    auto* crop = section(layout, tr("Crop"), resetButton(Crop, "resetCrop", tr("Reset"),
        tr("Reset all four crop edges."), true));
    cropLeft = percent(0, 95);
    cropTop = percent(0, 95);
    cropRight = percent(0, 95);
    cropBottom = percent(0, 95);
    numericRow(crop, tr("Left"), cropLeft);
    numericRow(crop, tr("Right"), cropRight);
    numericRow(crop, tr("Top"), cropTop);
    numericRow(crop, tr("Bottom"), cropBottom);

    auto* color = section(layout, tr("Color"), resetButton(Color, "resetColor", tr("Reset"),
        tr("Reset look, brightness, contrast and saturation."), true));
    look = choices({tr("Original"), tr("Monochrome"), tr("Warm")});
    brightness = percent(-100, 100);
    contrast = percent(0, 300);
    saturation = percent(0, 300);
    color->addRow(tr("Look"), look);
    numericRow(color, tr("Brightness"), brightness, true);
    numericRow(color, tr("Contrast"), contrast, true);
    numericRow(color, tr("Saturation"), saturation, true);

    auto* effects = section(layout, tr("Effects"), resetButton(Effects, "resetEffects", tr("Reset"),
        tr("Turn off the basic effect and motion blur."), true));
    effect = choices({tr("None"), tr("Vignette"), tr("Sharpen"), tr("Edge glow")});
    motionBlur = new EditorNumberField<QSpinBox>;
    motionBlur->setAlignment(Qt::AlignRight);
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
    layout->addWidget(resetButton(Motion, "resetMotion", tr("Reset Motion"),
        tr("Center the picture at 100% scale, 0° rotation and 100% opacity. Confirm before removing keys.")));
    auto* baseForm = section(layout, tr("Transform"));
    baseTransformControls = baseForm->parentWidget();
    baseTransformControls->setToolTip(tr("Used when this clip has no transform keyframes."));
    placement = buildTransformFields(baseForm);
    placement.scale->setObjectName("clipScale");

    auto* animation = section(layout, tr("Keyframes"), resetButton(SelectedKey, "resetCurrentKey", tr("Reset key"),
        tr("Reset the selected transform key. Keep its time, easing and every other key."), true));
    keyframePosition = new QLabel;
    keyframePosition->setObjectName("transformPlayhead");
    keyframePosition->setProperty("role", "muted");
    keyframePosition->setWordWrap(true);
    addKeyframeButton = new QPushButton(tr("Add at playhead"));
    addKeyframeButton->setObjectName("addTransformKeyframe");
    addKeyframeButton->setToolTip(tr("Add a transform keyframe at the playhead, or select the one already there."));
    keyframeNavigation = new QWidget;
    auto* navigation = new QHBoxLayout(keyframeNavigation);
    navigation->setContentsMargins(0, 0, 0, 0);
    navigation->setSpacing(5);
    const auto arrow = [](Qt::ArrowType direction, const QString& name) {
        auto* button = new QToolButton;
        button->setArrowType(direction);
        button->setToolTip(name);
        button->setAccessibleName(name);
        button->setAutoRepeat(true);
        button->setFixedWidth(32);
        button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        return button;
    };
    previousKey = arrow(Qt::LeftArrow, tr("Select previous keyframe"));
    nextKey = arrow(Qt::RightArrow, tr("Select next keyframe"));
    previousKey->setObjectName("previousTransformKey");
    nextKey->setObjectName("nextTransformKey");
    keyframeList = choices({});
    keyframeList->setObjectName("transformKeyframes");
    keyframeList->setAccessibleName(tr("Transform keyframes"));
    navigation->addWidget(previousKey);
    navigation->addWidget(keyframeList, 1);
    navigation->addWidget(nextKey);
    removeKeyframeButton = new QPushButton(tr("Remove key"));
    removeKeyframeButton->setObjectName("removeTransformKey");
    removeKeyframeButton->setToolTip(tr("Remove the selected transform keyframe."));
    animation->addRow(keyframePosition);
    auto* actions = new QHBoxLayout;
    actions->setSpacing(6);
    actions->addWidget(addKeyframeButton, 1);
    actions->addWidget(removeKeyframeButton);
    animation->addRow(actions);
    animation->addRow(keyframeNavigation);
    keyframeControls = new QWidget;
    auto* keyFields = form(keyframeControls);
    keyFields->setContentsMargins(0, 0, 0, 0);
    keyPlacement = buildTransformFields(keyFields);
    keyPlacement.scale->setObjectName("keyframeScale");
    animation->addRow(keyframeControls);
    trackButton = new QPushButton(tr("Track motion…"));
    animation->addRow(trackButton);
    layout->addStretch();

    connect(keyframeList, &QComboBox::currentIndexChanged, this, &ClipInspector::selectKeyframe);
    connect(previousKey, &QToolButton::clicked, this, [this] {
        if (activeKeyframe > 0) keyframeList->setCurrentIndex(activeKeyframe - 1);
    });
    connect(nextKey, &QToolButton::clicked, this, [this] {
        if (activeKeyframe + 1 < keyframes.size()) keyframeList->setCurrentIndex(activeKeyframe + 1);
    });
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
    numericRow(layout, tr("Position X"), fields.x);
    numericRow(layout, tr("Position Y"), fields.y);
    numericRow(layout, tr("Scale"), fields.scale, true);
    numericRow(layout, tr("Rotation"), fields.rotation);
    numericRow(layout, tr("Opacity"), fields.opacity, true);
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

bool ClipInspector::TransformFields::resetField(QDoubleSpinBox* field)
{
    // A tracked value may look like the default after display rounding.
    // Rebase this field only, preserving the precision of the other four.
    if (field == x) stored.x = displayed.x = 0.;
    else if (field == y) stored.y = displayed.y = 0.;
    else if (field == scale) stored.scale = displayed.scale = 1.;
    else if (field == rotation) stored.rotation = displayed.rotation = 0.;
    else if (field == opacity) stored.opacity = displayed.opacity = 1.;
    else return false;
    field->setValue(field == scale || field == opacity ? 100. : 0.);
    return true;
}

void ClipInspector::resetField(QDoubleSpinBox* field)
{
    {
        const QScopedValueRollback<bool> guard(loading, true);
        if (field == sourceIn) setMilliseconds(field, original.startMs);
        else if (field == sourceOut) setMilliseconds(field, original.endMs);
        else if (field == speed) loadNumber(field, 1., 1.);
        else if (field == audioFadeIn && original.audioInFade.fromTransition)
            setMilliseconds(field, original.audioFadeInMs);
        else if (field == audioFadeOut && original.audioOutFade.fromTransition)
            setMilliseconds(field, original.audioFadeOutMs);
        else if (loadedNumbers.contains(field)) {
            const bool unity = field == volume || field == contrast || field == saturation
                || field == maskWidth || field == maskHeight;
            loadNumber(field, unity ? 1. : 0.);
        } else if (!placement.resetField(field) && !keyPlacement.resetField(field)) {
            setMilliseconds(field, 0);
        }
    }
    if (field == sourceIn || field == sourceOut || field == speed) refreshPlayhead();
    refreshDraft();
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

QPushButton* ClipInspector::resetButton(int parts, const QString& name, const QString& caption,
                                       const QString& help, bool compact)
{
    auto* button = new QPushButton(caption);
    button->setObjectName(name);
    button->setToolTip(help);
    button->setAccessibleName(compact && parts != All ? help : caption);
    button->setAutoDefault(false);
    button->setFlat(compact);
    connect(button, &QPushButton::clicked, this, [this, parts] { resetSettings(parts); });
    resetButtons.insert(parts, button);
    return button;
}

const QList<VelocityKey>& ClipInspector::speedKeys() const
{
    static const QList<VelocityKey> empty;
    return timingReset ? empty : original.velocity;
}

void ClipInspector::refreshResets()
{
    int changed = 0;
    const bool picture = hasClip && original.track >= 0;
    const bool sound = hasClip && !original.isTitle() && !isStillImage(original.path);
    if (hasClip) {
        if (number(speed) != 1. || (!timingReset && (!original.velocity.isEmpty()
            || original.motionInterpolation || original.rifeInterpolation || original.velocityShutter)))
            changed |= Timing;
        if (original.isTitle() && (titleSize->value() != EditClip{}.titleSize
            || titleColor->text() != EditClip{}.titleColor)) changed |= TitleAppearance;
    }
    if (sound) {
        if (number(volume) != 1. || number(pan) != 0.) changed |= Mix;
        if (milliseconds(audioFadeIn) != (original.audioInFade.fromTransition ? original.audioFadeInMs : 0)
            || milliseconds(audioFadeOut) != (original.audioOutFade.fromTransition ? original.audioFadeOutMs : 0))
            changed |= AudioFades;
    }
    if (picture) {
        if (blend->currentIndex() || mask->currentIndex() || milliseconds(fadeIn) || milliseconds(fadeOut)
            || number(maskWidth) != 1. || number(maskHeight) != 1. || number(maskFeather)) changed |= Composite;
        if (number(cropLeft) || number(cropRight) || number(cropTop) || number(cropBottom)) changed |= Crop;
        if (look->currentIndex() || number(brightness) || number(contrast) != 1. || number(saturation) != 1.)
            changed |= Color;
        if (effect->currentIndex() || motionBlur->value() != 1) changed |= Effects;
        if (placement.value() != ClipTransform{} || !keyframes.isEmpty()) changed |= Motion;
        if (activeKeyframe >= 0 && keyPlacement.value() != ClipTransform{}) changed |= SelectedKey;
    }
    resetButtons.value(Timing)->setVisible(hasClip && original.isTitle());
    resetButtons.value(SelectedKey)->setVisible(picture && activeKeyframe >= 0);
    for (auto it = resetButtons.cbegin(); it != resetButtons.cend(); ++it)
        it.value()->setEnabled((it.key() & changed) != 0);
}

void ClipInspector::resetSettings(int parts)
{
    if (!hasClip || !resetButtons.value(parts)->isEnabled()) return;
    const bool picture = original.track >= 0;
    const bool sound = !original.isTitle() && !isStillImage(original.path);
    const bool clearMotion = (parts & Motion) && picture;
    const bool clearRamp = (parts & Timing) && !speedKeys().isEmpty();
    const bool clearKeys = clearMotion && !keyframes.isEmpty();
    if (parts == All || clearRamp || clearKeys) {
        const auto before = original;
        QStringList details;
        if (clearRamp)
            details << tr("Remove the speed curve (%1 points).").arg(speedKeys().size());
        if ((parts & Timing) && (clearRamp || number(speed) != 1.))
            details << tr("Return to 1× speed. The duration and linked timing can change.");
        if (clearKeys)
            details << tr("Remove all %1 transform keys and restore the default position, size, rotation and opacity.")
                .arg(keyframes.size());
        if (parts == All)
            details << tr("Restore the inspector defaults. Keep source trims, text, timeline position, links, "
                          "transitions, gain automation and the separate Video FX stack.");
        details << tr("Use Revert before applying, or Undo after applying.");
        QMessageBox box(QMessageBox::Question, tr("Reset settings"),
            parts == All ? tr("Reset all clip settings?") : clearKeys ? tr("Reset motion?") : tr("Reset timing?"),
            QMessageBox::Cancel, this);
        box.setObjectName("confirmInspectorReset");
        box.setInformativeText(details.join('\n'));
        auto* reset = box.addButton(tr("Reset"), QMessageBox::AcceptRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != reset || !hasClip || original != before) return;
    }
    // Batch a reset into a single complete draft. Reset the exact values too,
    // even when a rounded field already displays the default number.
    {
        const QScopedValueRollback<bool> guard(loading, true);
        const EditClip defaults;
        if (parts & Timing) {
            timingReset = true;
            loadNumber(speed, defaults.speed, 1.);
            speed->setEnabled(true);
            speed->setToolTip(tr("For gradual changes, use Speed ramp."));
        }
        if ((parts & TitleAppearance) && original.isTitle()) {
            titleColor->setText(defaults.titleColor);
            titleSize->setValue(defaults.titleSize);
        }
        if ((parts & Mix) && sound) {
            loadNumber(volume, defaults.volume);
            loadNumber(pan, defaults.pan);
        }
        if ((parts & AudioFades) && sound) {
            setMilliseconds(audioFadeIn, original.audioInFade.fromTransition ? original.audioFadeInMs : 0);
            setMilliseconds(audioFadeOut, original.audioOutFade.fromTransition ? original.audioFadeOutMs : 0);
        }
        if ((parts & Composite) && picture) {
            blend->setCurrentIndex(int(defaults.blend));
            mask->setCurrentIndex(int(defaults.mask));
            loadNumber(maskWidth, defaults.maskWidth);
            loadNumber(maskHeight, defaults.maskHeight);
            loadNumber(maskFeather, defaults.maskFeather);
            setMilliseconds(fadeIn, defaults.fadeInMs);
            setMilliseconds(fadeOut, defaults.fadeOutMs);
        }
        if ((parts & Crop) && picture) {
            for (auto* edge : {cropLeft, cropRight, cropTop, cropBottom}) loadNumber(edge, 0.);
        }
        if ((parts & Color) && picture) {
            look->setCurrentIndex(int(defaults.look));
            loadNumber(brightness, defaults.brightness);
            loadNumber(contrast, defaults.contrast);
            loadNumber(saturation, defaults.saturation);
        }
        if ((parts & Effects) && picture) {
            effect->setCurrentIndex(int(defaults.effect));
            motionBlur->setValue(defaults.motionBlurFrames);
        }
        if (clearMotion) {
            keyframes.clear();
            placement.setValue(defaults.transform);
            refreshKeyframes(-1);
        } else if (parts == SelectedKey && activeKeyframe >= 0) {
            keyPlacement.setValue(defaults.transform);
            saveKeyframe();
        }
        refreshClipMode();
    }
    refreshDraft();
}

void ClipInspector::setClip(const EditClip& clip, qint64 sourceDurationMs)
{
    const QScopedValueRollback<bool> guard(loading, true);
    hasClip = true;
    original = clip;
    lastPreview = clip;
    timingReset = false;
    keyframes = clip.keyframes;
    setSourceDuration(sourceDurationMs > 0 ? sourceDurationMs : clip.sourceDurationMs);
    setMilliseconds(sourceIn, clip.startMs);
    setMilliseconds(sourceOut, clip.endMs);
    loadNumber(speed, clip.speed, 1.);
    speed->setEnabled(clip.velocity.isEmpty());
    speed->setToolTip(clip.velocity.isEmpty() ? tr("For gradual changes, use Speed ramp.")
        : tr("This clip uses a speed ramp. Choose Edit → Speed ramp / Velocity curve…"));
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
    refreshResets();
}

void ClipInspector::setSourceDuration(qint64 sourceDurationMs)
{
    sourceDuration = qMax<qint64>(0, sourceDurationMs);
    const auto help = sourceDuration > 0 ? tr("Source length  %1").arg(timestamp(sourceDuration)) : QString{};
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
    lastPreview = {};
    timingReset = false;
    keyframes.clear();
    activeKeyframe = -1;
    localPlayhead = -1;
    sourceDuration = 0;
    refreshClipMode();
    status->hide();
    setDirty(false);
    refreshResets();
}

void ClipInspector::refreshClipMode()
{
    const bool titleClip = hasClip && original.path.isEmpty();
    const bool audioOnly = hasClip && original.track < 0;
    const bool still = hasClip && !audioOnly && isStillImage(original.path);
    const auto name = titleClip ? original.title.trimmed() : QFileInfo(original.path).fileName();
    heading->setAccessibleName(name);
    heading->setToolTip(QStringLiteral("<qt>%1</qt>").arg(name.toHtmlEscaped()));
    elideHeading();
    emptyState->setVisible(!hasClip);
    editor->setVisible(hasClip);
    tabs->setEnabled(hasClip);
    applyButton->setEnabled(hasClip);
    tabs->setTabVisible(AudioTab, !titleClip && !still);
    tabs->setTabVisible(VisualTab, !audioOnly);
    tabs->setTabVisible(MotionTab, !audioOnly);
    titleControls->setVisible(titleClip);
    sourceIn->setEnabled(!titleClip);
    timing->setRowVisible(sourceIn, !titleClip);
    speedRampButton->setVisible(hasClip && !titleClip && !still);
    timingSummary->setVisible(hasClip && !titleClip && !still);
    const bool ramp = !speedKeys().isEmpty();
    timing->setRowVisible(speed, !ramp);
    speedRampButton->setText(audioOnly ? (ramp ? tr("Edit speed ramp…") : tr("Speed ramp…"))
                                       : tr("Speed ramp and interpolation…"));
    speedRampButton->setToolTip(audioOnly ? tr("Change clip speed over time.")
        : tr("Edit the speed curve, choose Optical Flow or RIFE and adjust motion blur."));
    trackButton->setVisible(hasClip && trackingAvailable && !audioOnly && !titleClip);
    refreshTimingSummary();
    refreshPlayhead();
}

void ClipInspector::refreshTimingSummary()
{
    QStringList summary;
    const auto first = milliseconds(sourceIn), last = milliseconds(sourceOut);
    const auto& keys = speedKeys();
    rampOverview->setVisible(!keys.isEmpty() && first < last && !speedRampButton->isHidden());
    if (!keys.isEmpty()) {
        const auto shown = std::count_if(keys.cbegin(), keys.cend(), [=](const auto& point) {
            return first <= point.sourceMs && point.sourceMs <= last;
        });
        summary << (shown == keys.size() ? tr("%1 speed points").arg(shown)
                                         : tr("%1 of %2 points in range").arg(shown).arg(keys.size()));
    }
    if (original.track >= 0) {
        summary << (!timingReset && original.rifeInterpolation ? tr("RIFE GPU")
                  : !timingReset && original.motionInterpolation ? tr("Optical Flow") : tr("Native frames"));
        if (!timingReset && original.velocityShutter) summary << tr("%1° shutter").arg(original.velocityShutter);
    }
    if (summary.isEmpty()) summary << tr("Constant speed");
    timingSummary->setText(summary.join(tr("  ·  ")));
}

qint64 ClipInspector::editedDuration() const
{
    const auto start = milliseconds(sourceIn), end = milliseconds(sourceOut);
    if (speedKeys().isEmpty())
        return qRound64((end - start) / number(speed));
    // Use the pending source trim, including partial segments of the ramp.
    return qRound64(velocityPosition(original.velocity, original.speed, end)
        - velocityPosition(original.velocity, original.speed, start));
}

void ClipInspector::refreshPlayhead()
{
    const auto duration = hasClip ? editedDuration() : 0;
    if (!speedKeys().isEmpty()) rampOverview->update();
    durationLabel->setText(duration > 0 ? timestamp(duration) : QStringLiteral("—"));
    const bool insideClip = localPlayhead >= 0 && localPlayhead < duration;
    keyframePosition->setText(insideClip ? tr("Playhead  %1").arg(timestamp(localPlayhead))
                                         : tr("Move the playhead into this clip."));
    const bool existing = insideClip && std::any_of(keyframes.cbegin(), keyframes.cend(),
        [this](const auto& key) { return key.timeMs == localPlayhead; });
    addKeyframeButton->setText(existing ? tr("Select key") : tr("Add at playhead"));
    addKeyframeButton->setEnabled(insideClip && (existing || keyframes.size() < maximumKeyframes));
}

void ClipInspector::refreshKeyframes(int index)
{
    const QSignalBlocker blocker(keyframeList);
    keyframeList->clear();
    int n = 0;
    for (const auto& key : keyframes)
        keyframeList->addItem(tr("%1   ·   %2").arg(++n).arg(timestamp(key.timeMs)));
    keyframeList->setCurrentIndex(index);
    baseTransformControls->setVisible(keyframes.isEmpty());
    keyframeNavigation->setVisible(!keyframes.isEmpty());
    removeKeyframeButton->setVisible(!keyframes.isEmpty());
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
    previousKey->setEnabled(valid && index > 0);
    nextKey->setEnabled(valid && index + 1 < keyframes.size());
    keyframeControls->setVisible(valid);
    removeKeyframeButton->setEnabled(valid);
    if (valid)
        keyPlacement.setValue(keyframes[index].transform);
    refreshResets();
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
    insertTransformKey(keyframes, index, {localPlayhead, transform});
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
    const bool valid = collectSettings(edited, false);
    setDirty(!valid || edited != original);
    refreshResets();
    if (dirty) {
        if (!status->styleSheet().isEmpty()) status->setStyleSheet({});
        status->setText(tr("Changes pending"));
        status->setToolTip(tr("Changes also apply when you play, save, export or select another clip."));
        status->show();
    } else
        status->hide();
    if (!valid) return;
    // Neither audio gain edits nor the focus changes that finish a numeric
    // edit need a new video request. Duration and linked timing changes do.
    lastPreview.volume = edited.volume;
    lastPreview.pan = edited.pan;
    lastPreview.audioFadeInMs = edited.audioFadeInMs;
    lastPreview.audioFadeOutMs = edited.audioFadeOutMs;
    if (lastPreview != edited) {
        lastPreview = edited;
        emit previewChanged();
    }
}

void ClipInspector::showDraftError(const QString& message) const
{
    status->setStyleSheet("color:#FFC38B;");
    status->setText(message);
    status->setToolTip({});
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
    showDraftError(tr("Apply or revert your changes before editing the speed ramp."));
    return false;
}

bool ClipInspector::collectSettings(EditClip& edited, bool feedback) const
{
    if (!hasClip) return false;
    const auto showError = [this, feedback](const QString& message, InspectorTab tab, QWidget* field) {
        if (!feedback) return;
        tabs->setCurrentIndex(tab);
        field->setFocus(Qt::OtherFocusReason);
        if (auto* scroll = qobject_cast<QScrollArea*>(tabs->currentWidget()))
            scroll->ensureWidgetVisible(field, 8, 82);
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
    if (timingReset) {
        edited.velocity.clear();
        edited.motionInterpolation = edited.rifeInterpolation = false;
        edited.velocityShutter = 0;
    }
    const auto duration = edited.durationMs();
    const bool titleClip = edited.path.isEmpty();
    if (duration < 1 || (!titleClip && sourceDuration > 0 && edited.endMs > sourceDuration)) {
        showError(tr("Choose an out point after the in point and within the source duration."), ClipTab, sourceOut);
        return false;
    }
    if (titleClip) {
        static const QRegularExpression colorFormat("^#[0-9a-fA-F]{6}$");
        if (title->text() != original.title) edited.title = title->text().trimmed();
        edited.titleColor = titleColor->text().trimmed();
        edited.titleSize = titleSize->value();
        if (edited.title.isEmpty() || !colorFormat.match(edited.titleColor).hasMatch()) {
            showError(tr("Enter title text and pick a color."), ClipTab, edited.title.isEmpty() ? title : titleColor);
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
        showError(tr("Audio fades must fit within the edited clip."), AudioTab,
                  editedFadeExceedsClip(edited.audioFadeInMs, original.audioFadeInMs) ? audioFadeIn : audioFadeOut);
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
            showError(tr("Opposite crop edges must leave at least 5% of the picture."), VisualTab,
                      edited.cropLeft + edited.cropRight > .95 + 1e-12 ? cropRight : cropBottom);
            return false;
        }
        if (editedFadeExceedsClip(edited.fadeInMs, original.fadeInMs)
            || editedFadeExceedsClip(edited.fadeOutMs, original.fadeOutMs)) {
            showError(tr("Video fades must fit within the edited clip."), VisualTab,
                      editedFadeExceedsClip(edited.fadeInMs, original.fadeInMs) ? fadeIn : fadeOut);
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
            : (edited.speed != original.speed || edited.velocity != original.velocity)
                && std::equal(edited.keyframes.cbegin(), edited.keyframes.cend(), original.keyframes.cbegin(), original.keyframes.cend(),
                    [](const auto& a, const auto& b) { return a.timeMs == b.timeMs; }));
        if (!remapExisting && !edited.keyframes.isEmpty() && edited.keyframes.constLast().timeMs > duration) {
            showError(tr("Remove keyframes past the new clip end, or extend the clip."), MotionTab, keyframeList);
            return false;
        }
        edited.transform = placement.value();
    }
    return true;
}

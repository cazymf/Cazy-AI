#include "effect_stack_dialog.h"
#include "effect_center_dialog.h"
#include "editor_number_field.h"
#include "editor_viewport.h"
#include "radial_fx.h"
#include "render_loop.h"
#include "creative_tools.h"
#include "edit_project.h"

#include <QComboBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QShortcut>
#include <QSlider>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>
#include <utility>

namespace {
const CreativeTool* toolFor(const QString& id)
{
    for (const auto& tool : creativeTools())
        if (tool.id == id) return &tool;
    return nullptr;
}

double boundedValue(const CreativeTool& tool, double v)
{
    v = qBound(tool.minimum, v, tool.maximum);
    return tool.integral ? qRound(v) : v;
}

QString seconds(qint64 ms)
{
    return QString::number(ms / 1000., 'f', 3) + " s";
}

QString effectLabel(int row, const CreativeEffect& effect)
{
    const auto* tool = toolFor(effect.id);
    auto text = QString::number(row + 1) + (effect.enabled ? "    " : "    Off   ")
        + (tool ? QString::fromUtf8(tool->description) : effect.id);
    if (!effect.keys.isEmpty())
        text += effect.keys.size() == 1 ? "  ·  1 key" : QString("  ·  %1 keys").arg(effect.keys.size());
    return text;
}

QString easeName(const QString& id)
{
    if (id == "smoothstep") return "Smooth";
    auto name = id;
    name.replace('-', ' ');
    if (!name.isEmpty()) name[0] = name[0].toUpper();
    return name;
}

QLabel* heading(const QString& text)
{
    auto* label = new QLabel(text);
    label->setProperty("role", "section");
    return label;
}

// The renderer samples stored time = local clip time + keyOffsetMs. Trimming
// can leave keys outside the clip. Preserve them and rebase only when a new
// position would overflow the stored time domain.
bool placeKey(CreativeEffect& effect, int index, qint64 localMs)
{
    const auto limit = EditProject::maxTimelineMs;
    effect.keys[index].timeMs = localMs + effect.keyOffsetMs;
    const auto shift = qMax<qint64>(0, -effect.keys.first().timeMs)
        - qMax<qint64>(0, effect.keys.last().timeMs - limit);
    if (shift) {
        for (auto& key : effect.keys) key.timeMs += shift;
        effect.keyOffsetMs += shift;
    }
    return validCreativeEffect(effect);
}
}

class ClipEffectCurve final : public QWidget {
public:
    ClipEffectCurve(qint64 length, qint64 head) : duration(length), playhead(head)
    {
        setObjectName("fxCurve");
        setMinimumSize(290, 126);
        setMouseTracking(true);
        setAccessibleName("Effect value over clip time");
        setAccessibleDescription("Click to place the time marker. Double-click to add a key. Drag a diamond to move it.");
    }
    std::function<void(qint64)> positionChanged;
    std::function<void(int)> selected;
    std::function<void(qint64, double)> inserted, moved;
    std::function<void(bool)> gesture;
    std::function<void(const QString&)> readout;
    CreativeEffect effect;
    const CreativeTool* tool = nullptr;
    int current = -1;
    qint64 cursorMs = 0;
private:
    qint64 duration, playhead;
    bool moving = false;
    QPointF dragOffset;
    QRectF plot() const
    {
        const int left = fontMetrics().horizontalAdvance("-0.000") + 12;
        return QRectF(rect()).adjusted(left, 15, -14, -fontMetrics().height() - 12);
    }
    double x(qint64 time) const { return plot().left() + time * plot().width() / duration; }
    double y(double v) const
    {
        return plot().bottom() - (v - tool->minimum) * plot().height() / (tool->maximum - tool->minimum);
    }
    qint64 timeAt(double px) const
    {
        return qBound<qint64>(0, qRound64((px - plot().left()) * duration / plot().width()), duration);
    }
    double valueAt(double py) const
    {
        return boundedValue(*tool, tool->minimum + (plot().bottom() - py)
            * (tool->maximum - tool->minimum) / plot().height());
    }
    bool visibleKey(int index) const
    {
        const auto t = effect.keys[index].timeMs - effect.keyOffsetMs;
        return t >= 0 && t <= duration;
    }
    QPointF point(int index) const
    {
        return {x(effect.keys[index].timeMs - effect.keyOffsetMs), y(effect.keys[index].value)};
    }
    int hit(QPointF pos) const
    {
        int nearest = -1;
        double distance = 10;
        for (int i = 0; i < effect.keys.size(); ++i) {
            if (!visibleKey(i)) continue;
            const auto d = QLineF(pos, point(i)).length();
            if (d < distance) { nearest = i; distance = d; }
        }
        return nearest;
    }
    void inspect(QPointF at)
    {
        const int key = moving ? current : hit(at);
        if (key < 0 && !plot().contains(at)) return readout({});
        const auto t = key < 0 ? timeAt(at.x()) : effect.keys.at(key).timeMs - effect.keyOffsetMs;
        const auto value = creativeValueAt(effect, t);
        auto text = seconds(t) + "  ·  " + QString::fromUtf8(tool->parameter) + " " + QString::number(value, 'g', 6);
        if (key >= 0) {
            text += QString("  ·  Key %1").arg(key + 1);
            if (key > 0) text += "  ·  " + easeName(effect.keys.at(key).easing) + " from previous key";
        }
        readout(text);
    }
    void leaveEvent(QEvent*) override { readout({}); }
    void paintEvent(QPaintEvent*) override
    {
        if (!tool || tool->maximum <= tool->minimum) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        auto colors = palette();
        const auto accent = colors.color(QPalette::Link);
        auto grid = colors.color(QPalette::Text);
        grid.setAlpha(42);
        p.setPen(grid);
        p.setBrush(colors.base());
        p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 7, 7);
        const auto area = plot();
        const auto h = fontMetrics().height();
        for (int i = 0; i <= 4; ++i) {
            const auto px = area.left() + area.width() * i / 4;
            const auto py = area.bottom() - area.height() * i / 4;
            p.setPen(grid);
            p.drawLine(QPointF(px, area.top()), QPointF(px, area.bottom()));
            p.drawLine(QPointF(area.left(), py), QPointF(area.right(), py));
            if (i % 2 == 0) {
                p.setPen(colors.placeholderText().color());
                const auto v = tool->minimum + (tool->maximum - tool->minimum) * i / 4;
                p.drawText(QRectF(2, py - h / 2., area.left() - 12, h), Qt::AlignRight | Qt::AlignVCenter,
                    QString::number(v, 'g', 4));
            }
        }
        auto labels = QRectF(area.left(), area.bottom() + 6, area.width(), h);
        p.drawText(labels, Qt::AlignLeft, "0 s");
        p.drawText(labels, Qt::AlignRight, seconds(duration));
        if (area.width() > 300)
            p.drawText(labels, Qt::AlignHCenter, seconds(duration / 2));
        // A short pulse on a long clip can fit between two display pixels.
        // Include every visible knot and draw held edges as true steps.
        QList<qint64> times, jumps;
        times.reserve(qCeil(area.width()) + 2 * effect.keys.size() + 1);
        for (int i = 1; i < area.width(); ++i) times.append(timeAt(area.left() + i));
        for (const auto& key : effect.keys) {
            const auto t = key.timeMs - effect.keyOffsetMs;
            if (t < 0 || t > duration) continue;
            if (t > 0 && key.easing == "hold") jumps.append(t);
            times.append(t);
        }
        times.append(duration);
        std::sort(times.begin(), times.end());
        QPainterPath path;
        path.moveTo(x(0), y(creativeValueAt(effect, 0)));
        times.erase(std::unique(times.begin(), times.end()), times.end());
        for (const auto t : std::as_const(times)) {
            if (std::binary_search(jumps.cbegin(), jumps.cend(), t))
                path.lineTo(x(t), y(creativeValueAt(effect, t - 1)));
            path.lineTo(x(t), y(creativeValueAt(effect, t)));
        }
        p.setPen(QPen(accent, 2));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        const auto marker = [&](qint64 t, QPen pen) {
            if (t < 0 || t > duration) return;
            p.setPen(pen);
            p.drawLine(QPointF(x(t), area.top()), QPointF(x(t), area.bottom()));
        };
        marker(playhead, QPen(colors.text().color(), 1, Qt::DashLine));
        marker(cursorMs, QPen(accent, 1));
        const auto diamond = [&](int i) {
            if (!visibleKey(i)) return;
            const auto center = point(i);
            const double r = current == i ? 6.5 : 5.;
            p.setPen(QPen(accent, 1.6));
            p.setBrush(current == i ? QBrush(accent) : colors.base());
            p.drawPolygon(QPolygonF{center + QPointF(-r, 0), center + QPointF(0, r),
                center + QPointF(r, 0), center + QPointF(0, -r)});
        };
        for (int i = 0; i < effect.keys.size(); ++i)
            if (i != current) diamond(i);
        if (current >= 0 && current < effect.keys.size()) diamond(current);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (!tool || e->button() != Qt::LeftButton) return;
        const int row = hit(e->position());
        if (row >= 0) {
            dragOffset = point(row) - e->position();
            moving = true;
            gesture(true);
            selected(row);
        } else if (plot().contains(e->position())) {
            positionChanged(timeAt(e->position().x()));
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!tool) return;
        if (moving && e->buttons().testFlag(Qt::LeftButton)) {
            const auto pos = e->position() + dragOffset;
            moved(timeAt(pos.x()), valueAt(pos.y()));
        } else {
            setCursor(hit(e->position()) >= 0 ? Qt::SizeAllCursor : Qt::CrossCursor);
        }
        inspect(e->position());
    }
    void mouseReleaseEvent(QMouseEvent*) override
    {
        if (moving) gesture(false);
        moving = false;
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (tool && e->button() == Qt::LeftButton && plot().contains(e->position()) && hit(e->position()) < 0)
            inserted(timeAt(e->position().x()), valueAt(e->position().y()));
    }
};

class CenterPad final : public QWidget {
public:
    std::function<void(bool)> gesture;
    std::function<void(double, double)> point;
    QPointF center{.5, .5};
    CenterPad()
    {
        setObjectName("fxCenterPad");
        setFixedSize(80, 46);
        setCursor(Qt::CrossCursor);
        setToolTip("Drag to set the effect center in the input image. Double-click to recenter.");
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor("#101724"));
        p.setPen(QColor("#445673"));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        p.drawLine(width()/2, 1, width()/2, height()-2);
        p.drawLine(1, height()/2, width()-2, height()/2);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(QColor("#65e5d3"));
        p.setPen(QColor("#122037"));
        p.drawEllipse(QPointF(4 + center.x()*(width()-8), 4 + center.y()*(height()-8)), 4., 4.);
    }
    void locate(QMouseEvent* e)
    {
        const auto local = e->position() - QPointF(4, 4);
        point(qBound(0., local.x()/(width()-8), 1.), qBound(0., local.y()/(height()-8), 1.));
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) { gesture(true); locate(e); }
    }
    void mouseMoveEvent(QMouseEvent* e) override { if (e->buttons() & Qt::LeftButton) locate(e); }
    void mouseReleaseEvent(QMouseEvent* e) override { if (e->button() == Qt::LeftButton) gesture(false); }
    void mouseDoubleClickEvent(QMouseEvent* e) override { if (e->button() == Qt::LeftButton) point(.5, .5); }
};

EffectStackDialog::EffectStackDialog(const EditClip& clip, qint64 localPlayheadMs, QWidget* parent, ProjectCanvas view)
    : QDialog(parent), source(clip), canvas(view), original(clip.creativeEffects), state{original},
      duration(qMax<qint64>(1, clip.durationMs())), playhead(localPlayheadMs)
{
    setWindowTitle("Clip effects");
    setSizeGripEnabled(true);
    EditorViewport surface(this, {975, 664});
    auto* layout = surface.body;
    const bool compact = height() < 550;
    surface.frame->setContentsMargins(compact ? QMargins(10, 10, 10, 8) : QMargins(16, 16, 16, 14));
    layout->setSpacing(6);
    auto* body = new QHBoxLayout;
    body->setSpacing(18);
    layout->addLayout(body, 1);
    auto* left = new QVBoxLayout;
    auto* right = new QVBoxLayout;
    left->setSpacing(compact ? 6 : 8);
    right->setSpacing(compact ? 5 : 7);
    body->addLayout(left, 4);
    body->addLayout(right, 6);
    const auto button = [](const char* text, const char* id) {
        auto* b = new QPushButton(text);
        b->setObjectName(id);
        b->setAutoDefault(false);
        return b;
    };
    auto* controls = new QHBoxLayout;
    controls->addWidget(heading("Effect stack"), 1);
    controls->addWidget(watch = button("Preview", "fxPreview"));
    controls->addWidget(compare = button("Before", "fxBefore"));
    watch->setCheckable(true);
    compare->setCheckable(true);
    watch->setToolTip("Loop this clip silently around the selected key or playhead");
    compare->setToolTip("Watch this clip without the effect stack");
    compare->setEnabled(false);
    left->addLayout(controls);
    preview = new RenderLoop("stack");
    preview->setVisible(false);
    left->addWidget(preview, 2);
    list = new QListWidget;
    list->setObjectName("fxStack");
    list->setAccessibleName("Effects on this clip");
    list->setTextElideMode(Qt::ElideRight);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setMinimumHeight(84);
    // The list's preferred height must not force the entire dialog to
    // scroll when the silent loop is opened on a short display.
    list->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    list->setAlternatingRowColors(true);
    left->addWidget(list, 1);
    auto* order = new QHBoxLayout;
    order->addWidget(up = button("Move up", "fxUp"));
    order->addWidget(down = button("Move down", "fxDown"));
    order->addWidget(removeEffect = button("Remove", "fxRemove"));
    left->addLayout(order);
    auto* insert = new QHBoxLayout;
    auto* browse = new QComboBox;
    browse->setObjectName("fxBrowse");
    browse->setAccessibleName("Effect to add");
    browse->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    browse->setMinimumContentsLength(11);
    for (const auto& tool : creativeTools()) browse->addItem(tool.description, tool.id);
    insert->addWidget(browse, 1);
    insert->addWidget(addEffect = button("Add", "fxAdd"));
    left->addLayout(insert);
    resetStack = button("Reset stack to defaults", "fxResetDefaults");
    resetStack->setToolTip("Restore the default strength and center of each effect and enable it. "
                           "Keep every layer, its order and all keyframes. Undo restores this draft.");
    left->addWidget(resetStack);

    name = heading({});
    name->setWordWrap(true);
    auto* nameRow = new QHBoxLayout;
    nameRow->addWidget(name, 1);
    enabled = new QCheckBox("Enabled");
    enabled->setObjectName("fxEnabled");
    enabled->setToolTip("Turn this layer on or off without deleting any of its settings");
    nameRow->addWidget(enabled);
    right->addLayout(nameRow);
    hint = new QLabel;
    hint->setProperty("role", "muted");
    hint->setWordWrap(true);
    right->addWidget(hint);
    valueRow = new QWidget;
    auto* amount = new QHBoxLayout(valueRow);
    amount->setContentsMargins(0, 0, 0, 0);
    amount->addWidget(valueLabel = new QLabel);
    slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, 1000);
    slider->setObjectName("fxSlider");
    amount->addWidget(slider, 1);
    value = new EditorNumberField<QDoubleSpinBox>;
    value->setObjectName("fxValue");
    value->setKeyboardTracking(false);
    amount->addWidget(value);
    amount->addWidget(reset = button("Reset value", "fxReset"));
    reset->setToolTip("Reset this value to the effect default.");
    right->addWidget(valueRow);
    origin = new QWidget;
    auto* centerRow = new QHBoxLayout(origin);
    centerRow->setContentsMargins(0, 0, 0, 0);
    auto* pick = button("Pick center…", "fxPickCenter");
    pick->setToolTip("Choose a point on the cropped input at the selected key or playhead, before transforms.");
    centerRow->addWidget(pick);
    centerRow->addWidget(pad = new CenterPad);
    const auto coordinate = [&](const QString& axis) {
        auto* field = new EditorNumberField<QDoubleSpinBox>;
        field->setObjectName("fxCenter" + axis);
        field->setAccessibleName("Effect center " + axis);
        field->setDecimals(2);
        field->setRange(0, 100);
        field->setKeyboardTracking(false);
        field->setPrefix(axis + "  ");
        field->setSuffix("%");
        centerRow->addWidget(field);
        return field;
    };
    centerX = coordinate("X");
    centerY = coordinate("Y");
    auto* recenter = button("Recenter", "fxRecenter");
    centerRow->addWidget(recenter);
    right->addWidget(origin);

    animation = new QWidget;
    auto* panel = new QVBoxLayout(animation);
    panel->setContentsMargins(0, 4, 0, 0);
    panel->setSpacing(compact ? 5 : 6);
    curve = new ClipEffectCurve(duration, playhead);
    panel->addWidget(curve, 1);
    const auto timeField = [this](const char* id, const char* title) {
        auto* field = new EditorNumberField<QDoubleSpinBox>;
        field->setObjectName(id);
        field->setAccessibleName(title);
        field->setDecimals(3);
        field->setRange(0, duration / 1000.);
        field->setSingleStep(.01);
        field->setSuffix(" s");
        field->setKeyboardTracking(false);
        return field;
    };
    auto* placement = new QHBoxLayout;
    placement->addWidget(new QLabel("New key at"));
    placement->addWidget(newTime = timeField("fxNewTime", "New key time in the clip"), 1);
    newTime->setToolTip("Choose where to add a new key. This does not move existing keys.");
    auto* add = button("Add key", "fxAddKey");
    placement->addWidget(add);
    auto* atHead = button("Add at playhead", "fxAtHead");
    const bool inside = playhead >= 0 && playhead < duration;
    atHead->setEnabled(inside);
    atHead->setToolTip(inside ? "Add a key at " + seconds(playhead) + " in this clip."
                              : "Move the playhead inside this clip before opening the editor.");
    if (inside) newTime->setValue(playhead / 1000.);
    placement->addWidget(atHead);
    panel->addLayout(placement);

    auto* keys = new QGridLayout;
    keyPicker = new QComboBox;
    keyPicker->setObjectName("fxKeys");
    keyPicker->setAccessibleName("Selected keyframe");
    keyPicker->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    keyPicker->setMinimumContentsLength(8);
    keyPicker->setPlaceholderText("No keys");
    keyTime = timeField("fxKeyTime", "Selected key time in the clip");
    keyTime->setToolTip("Move this key without crossing its neighbors.");
    easing = new QComboBox;
    easing->setObjectName("fxEasing");
    easing->setAccessibleName("Easing into the selected key");
    for (const auto& id : creativeEasings()) easing->addItem(easeName(id), id);
    keys->addWidget(new QLabel("Selected key"), 0, 0);
    keys->addWidget(new QLabel("Key time"), 0, 1);
    keys->addWidget(new QLabel("Ease into key"), 0, 2);
    keys->addWidget(keyPicker, 1, 0);
    keys->addWidget(keyTime, 1, 1);
    keys->addWidget(easing, 1, 2);
    keys->addWidget(removeKey = button("Delete key", "fxRemoveKey"), 1, 3);
    keys->setColumnStretch(0, 1);
    panel->addLayout(keys);
    const QString instructions = "Drag a diamond to move it. Double-click the graph to add a key.";
    auto* tip = new QLabel(instructions);
    tip->setObjectName("fxCurveReadout");
    tip->setProperty("role", "muted");
    tip->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    curve->readout = [tip, instructions](const QString& text) {
        tip->setText(text.isEmpty() ? instructions : text);
    };
    panel->addWidget(tip);
    right->addWidget(animation, 1);
    right->addStretch(0);
    status = new QLabel;
    status->setObjectName("fxStatus");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setMinimumHeight(status->fontMetrics().height());
    layout->addWidget(status);
    auto* footer = new QHBoxLayout;
    footer->addWidget(undo = button("Undo", "fxUndo"));
    footer->addWidget(redo = button("Redo", "fxRedo"));
    footer->addWidget(json = button("Keyframes JSON…", "fxJson"));
    footer->addStretch(1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText("Apply effects");
    buttons->button(QDialogButtonBox::Ok)->setProperty("primary", true);
    footer->addWidget(buttons);
    surface.frame->addLayout(footer);

    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        if (!std::all_of(state.stack.cbegin(), state.stack.cend(), validCreativeEffect)) {
            status->setText("Remove or correct unsupported effects before applying the stack.");
            return;
        }
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(watch, &QPushButton::toggled, this, [this](bool on) {
        preview->setVisible(on);
        compare->setEnabled(on);
        if (on) updatePreview();
        else {
            previewStart = previewCursor = -1;
            previewStack.clear();
            preview->reset({});
        }
    });
    connect(compare, &QPushButton::toggled, this, &EffectStackDialog::updatePreview);
    connect(enabled, &QCheckBox::toggled, this, [this](bool active) {
        if (updating || state.row < 0) return;
        auto effect = state.stack.at(state.row);
        effect.enabled = active;
        replaceEffect(effect, state.key);
    });
    pad->gesture = [this](bool active) { gesture(active); };
    pad->point = [this](double x, double y) { relocate(x, y); };
    connect(pick, &QPushButton::clicked, this, [this] {
        if (state.row < 0) return;
        auto clip = source;
        clip.creativeEffects = state.stack;
        const auto& fx = clip.creativeEffects.at(state.row);
        EffectCenterDialog picker(clip, state.row, previewFocus(), canvas, {fx.centerX, fx.centerY}, this);
        if (picker.exec() == QDialog::Accepted) relocate(picker.center().x(), picker.center().y());
    });
    connect(recenter, &QPushButton::clicked, this, [this] { relocate(.5, .5); });
    connect(centerX, &QDoubleSpinBox::valueChanged, this, [this](double x) {
        if (!updating && state.row >= 0) relocate(x / 100, state.stack.at(state.row).centerY);
    });
    connect(centerY, &QDoubleSpinBox::valueChanged, this, [this](double y) {
        if (!updating && state.row >= 0) relocate(state.stack.at(state.row).centerX, y / 100);
    });
    connect(list, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!updating) selectEffect(row, false);
    });
    connect(up, &QPushButton::clicked, this, [this] { moveEffect(-1); });
    connect(down, &QPushButton::clicked, this, [this] { moveEffect(1); });
    connect(removeEffect, &QPushButton::clicked, this, [this] {
        savePoint();
        state.stack.removeAt(state.row);
        selectEffect(qMin(state.row, int(state.stack.size()) - 1));
    });
    connect(addEffect, &QPushButton::clicked, this, [this, browse] {
        const auto& tool = creativeTools().at(browse->currentIndex());
        savePoint();
        state.stack.append(CreativeEffect{tool.id, tool.defaultValue});
        selectEffect(int(state.stack.size()) - 1);
    });
    connect(undo, &QPushButton::clicked, this, [this] { restore(undoHistory, redoHistory); });
    connect(redo, &QPushButton::clicked, this, [this] { restore(redoHistory, undoHistory); });
    new QShortcut(QKeySequence::Undo, this, [this] { undo->click(); });
    new QShortcut(QKeySequence::Redo, this, [this] { redo->click(); });
    connect(value, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (!updating) setValue(v);
    });
    connect(slider, &QSlider::sliderPressed, this, [this] { gesture(true); });
    connect(slider, &QSlider::sliderReleased, this, [this] { gesture(false); });
    connect(slider, &QSlider::valueChanged, this, [this](int v) {
        if (!updating && curve->tool) {
            const auto& t = *curve->tool;
            setValue(t.minimum + (t.maximum - t.minimum) * v / slider->maximum());
        }
    });
    connect(reset, &QPushButton::clicked, this, [this] {
        if (curve->tool) setValue(curve->tool->defaultValue);
    });
    connect(resetStack, &QPushButton::clicked, this, [this] {
        auto stack = state.stack;
        bool keyed = false;
        for (auto& effect : stack) {
            const auto* tool = toolFor(effect.id);
            if (!tool) continue;
            // A trim's clock offset also drives unkeyed camera shake. Keep it
            // alongside the complete curve, including keys outside the trim.
            effect.value = tool->defaultValue;
            effect.centerX = effect.centerY = .5;
            effect.enabled = true;
            keyed |= !effect.keys.isEmpty();
        }
        if (stack != state.stack) {
            savePoint();
            state.stack = std::move(stack);
            refresh(true);
        }
        if (keyed && status->text().isEmpty())
            status->setText("Animation kept. Reset value changes just the selected key.");
    });
    curve->gesture = [this](bool active) { gesture(active); };
    curve->positionChanged = [this](qint64 ms) { newTime->setValue(ms / 1000.); };
    curve->inserted = [this](qint64 ms, double v) { addKey(ms, v); };
    curve->moved = [this](qint64 ms, double v) { editKey(ms, v); };
    curve->selected = [this](int k) { keyPicker->setCurrentIndex(k); };
    connect(newTime, &QDoubleSpinBox::valueChanged, this, [this](double s) {
        curve->cursorMs = qRound64(s * 1000.);
        curve->update();
    });
    connect(add, &QPushButton::clicked, this, [this] { addKey(qRound64(newTime->value() * 1000.)); });
    connect(atHead, &QPushButton::clicked, this, [this] { addKey(playhead); });
    connect(keyPicker, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (!updating && index >= 0) { state.key = index; refresh(); }
    });
    connect(keyTime, &QDoubleSpinBox::valueChanged, this, [this](double s) {
        if (!updating && state.key >= 0)
            editKey(qRound64(s * 1000.), state.stack.at(state.row).keys.at(state.key).value);
    });
    connect(easing, &QComboBox::currentIndexChanged, this, [this] {
        if (updating || state.key <= 0) return;
        auto effect = state.stack.at(state.row);
        effect.keys[state.key].easing = easing->currentData().toString();
        replaceEffect(effect, state.key);
    });
    connect(removeKey, &QPushButton::clicked, this, [this] {
        auto effect = state.stack.at(state.row);
        effect.keys.removeAt(state.key);
        if (effect.keys.isEmpty() && effect.id != "camera.shake") effect.keyOffsetMs = 0;
        replaceEffect(effect, qMin(state.key, int(effect.keys.size()) - 1));
    });
    connect(json, &QPushButton::clicked, this, &EffectStackDialog::editJson);
    selectEffect(original.isEmpty() ? -1 : 0);
}

void EffectStackDialog::done(int result)
{
    watch->setChecked(false);
    if (result != Accepted) {
        state.stack = original;
        undoHistory.clear();
        redoHistory.clear();
        selectEffect(original.isEmpty() ? -1 : 0);
    }
    QDialog::done(result);
}

void EffectStackDialog::refresh(bool rebuild)
{
    QScopedValueRollback<bool> block(updating, true);
    if (rebuild) {
        list->clear();
        for (const auto& effect : std::as_const(state.stack))
            list->addItem(effectLabel(list->count(), effect));
        list->setCurrentRow(state.row);
    }
    const int row = state.row;
    const bool has = row >= 0 && row < state.stack.size();
    if (has && !rebuild) list->item(row)->setText(effectLabel(row, state.stack.at(row)));
    undo->setEnabled(!undoHistory.isEmpty());
    redo->setEnabled(!redoHistory.isEmpty());
    addEffect->setEnabled(state.stack.size() < 32);
    resetStack->setEnabled(std::any_of(state.stack.cbegin(), state.stack.cend(), [](const auto& effect) {
        const auto* tool = toolFor(effect.id);
        return tool && (!effect.enabled || effect.value != tool->defaultValue
                        || effect.centerX != .5 || effect.centerY != .5);
    }));
    removeEffect->setEnabled(has);
    up->setEnabled(row > 0);
    down->setEnabled(has && row + 1 < state.stack.size());
    status->setText(state.stack.size() == 32 ? "The clip has reached its limit of 32 effects." : QString{});

    curve->tool = has ? toolFor(state.stack.at(row).id) : nullptr;
    const auto* tool = curve->tool;
    const bool parameter = tool && *tool->parameter;
    const bool animated = parameter && creativeCanAnimate(tool->id);
    enabled->setEnabled(has);
    enabled->setChecked(has && state.stack.at(row).enabled);
    const bool radial = has && isRadialEffect(state.stack.at(row));
    origin->setVisible(radial);
    if (radial) {
        const auto& pass = state.stack.at(row);
        pad->center = QPointF(pass.centerX, pass.centerY);
        pad->update();
        centerX->setValue(pass.centerX * 100);
        centerY->setValue(pass.centerY * 100);
    }
    updatePreview();
    valueRow->setVisible(parameter);
    animation->setVisible(animated);
    json->setVisible(animated);
    if (!tool) {
        name->setText(has ? "Unknown effect" : "No effects selected");
        hint->setText(has ? "This effect cannot be edited here." : "Choose an effect on the left and click Add.");
        return;
    }
    name->setText(tool->description);
    const auto& fx = state.stack.at(row);
    if (!parameter) {
        hint->setText("This effect has no adjustable parameters. Move it to change the order or remove it.");
        return;
    }
    const auto& keys = fx.keys;
    const int k = state.key;
    const bool keyed = !keys.isEmpty();
    const auto v = keyed ? keys.at(k).value : fx.value;
    QString label = QString::fromUtf8(tool->parameter);
    label[0] = label[0].toUpper();
    valueLabel->setText(label);
    slider->setAccessibleName(label);
    value->setAccessibleName(label);
    value->setDecimals(tool->integral ? 0 : 4);
    value->setRange(tool->minimum, tool->maximum);
    value->setSingleStep(tool->integral ? 1. : (tool->maximum - tool->minimum) / 100.);
    value->setValue(v);
    slider->setMaximum(tool->integral ? qRound(tool->maximum - tool->minimum) : 1000);
    slider->setValue(qRound((v - tool->minimum) * slider->maximum() / (tool->maximum - tool->minimum)));
    if (!animated) {
        hint->setText("This value applies to the entire clip.");
        return;
    }
    const auto localTime = [&](int index) { return keys.at(index).timeMs - fx.keyOffsetMs; };
    const int outside = int(std::count_if(keys.cbegin(), keys.cend(), [&](const auto& key) {
        const auto time = key.timeMs - fx.keyOffsetMs;
        return time < 0 || time > duration;
    }));
    if (outside) {
        const bool selectedOutside = localTime(k) < 0 || localTime(k) > duration;
        status->setText(selectedOutside
            ? "The selected key is outside this trim. Its value may influence the visible curve."
            : QString("%1 of %2 keys outside this trim. Their timing is preserved.").arg(outside).arg(keys.size()));
    }
    hint->setText(keyed ? QString("Editing key %1 of %2  ·  Clip length %3").arg(k + 1).arg(keys.size()).arg(seconds(duration))
                        : "This value applies to the whole clip until you add keyframes.");
    if (radial) hint->setText("OpenCL GPU  ·  " + hint->text());
    curve->effect = fx;
    curve->current = k;
    curve->cursorMs = qRound64(newTime->value() * 1000.);
    curve->update();
    if (keyPicker->count() != keys.size()) keyPicker->clear();
    for (int i = 0; i < keys.size(); ++i) {
        const auto ms = localTime(i);
        auto text = QString("%1  ·  %2").arg(i + 1).arg(seconds(ms));
        if (ms < 0 || ms > duration) text += "  (outside trim)";
        if (i >= keyPicker->count()) keyPicker->addItem(text);
        else if (keyPicker->itemText(i) != text) keyPicker->setItemText(i, text);
    }
    keyPicker->setCurrentIndex(k);
    keyPicker->setEnabled(keyed);
    keyTime->setEnabled(keyed);
    removeKey->setEnabled(keyed);
    easing->setEnabled(k > 0);
    easing->setToolTip(k > 0 ? "Interpolation from the previous key into this key."
                             : "The first key has no preceding segment.");
    easing->setCurrentIndex(keyed ? easing->findData(keys.at(k).easing) : -1);
    if (keyed) {
        const auto t = localTime(k);
        auto lo = qMin<qint64>(0, t);
        auto hi = qMax(duration, t);
        if (k > 0) lo = qMax(lo, localTime(k - 1) + 1);
        if (k + 1 < keys.size()) hi = qMin(hi, localTime(k + 1) - 1);
        keyTime->setRange(lo / 1000., hi / 1000.);
        keyTime->setValue(t / 1000.);
    } else {
        keyTime->setRange(0, duration / 1000.);
        keyTime->setValue(0);
    }
}

qint64 EffectStackDialog::previewFocus() const
{
    auto focus = playhead >= 0 && playhead < duration ? playhead : duration / 2;
    if (state.row >= 0 && state.key >= 0) {
        const auto& fx = state.stack.at(state.row);
        focus = qBound<qint64>(0, fx.keys.at(state.key).timeMs - fx.keyOffsetMs, duration);
    }
    return focus;
}

void EffectStackDialog::updatePreview()
{
    if (!watch->isChecked() || dragging) return;
    const auto focus = previewFocus();
    const auto length = qMin<qint64>(duration, 1400);
    const auto start = qBound<qint64>(0, focus - length/2, duration - length);
    const auto layers = compare->isChecked() ? QList<CreativeEffect>{} : state.stack;
    const bool follow = state.key >= 0 && focus != previewCursor;
    previewCursor = state.key >= 0 ? focus : -1;
    if (start == previewStart && layers == previewStack) {
        if (follow) preview->focusWhilePaused(source.timelineStartMs + focus);
        return;
    }
    previewStart = start;
    previewStack = layers;
    auto clip = source;
    clip.track = 0;
    clip.transitionStyle.clear();
    clip.transitionMs = clip.transitionOffsetMs = 0;
    clip.creativeEffects = layers;
    preview->request({clip}, canvas, clip.timelineStartMs + start, length);
    if (follow) preview->focusWhilePaused(clip.timelineStartMs + focus);
}

void EffectStackDialog::relocate(double x, double y)
{
    if (updating || state.row < 0) return;
    auto effect = state.stack.at(state.row);
    if (!isRadialEffect(effect)) return;
    effect.centerX = x;
    effect.centerY = y;
    replaceEffect(effect, state.key);
}

void EffectStackDialog::selectEffect(int row, bool rebuild)
{
    state.row = row;
    state.key = -1;
    if (row >= 0) {
        const auto& fx = state.stack.at(row);
        const auto cursor = qRound64(newTime->value() * 1000.) + fx.keyOffsetMs;
        const auto score = [&](int i) {
            const auto time = fx.keys.at(i).timeMs;
            const auto local = time - fx.keyOffsetMs;
            return std::pair{local < 0 || local > duration, qAbs(time - cursor)};
        };
        for (int i = 0; i < fx.keys.size(); ++i)
            if (state.key < 0 || score(i) < score(state.key))
                state.key = i;
    }
    refresh(rebuild);
}

void EffectStackDialog::moveEffect(int step)
{
    savePoint();
    state.stack.move(state.row, state.row + step);
    state.row += step;
    refresh(true);
}

void EffectStackDialog::savePoint()
{
    if (dragging && grouped) return;
    undoHistory.append(state);
    if (undoHistory.size() > 64) undoHistory.removeFirst();
    redoHistory.clear();
    grouped = dragging;
}

void EffectStackDialog::gesture(bool active)
{
    dragging = active;
    grouped = false;
    if (!dragging) updatePreview();
}

void EffectStackDialog::restore(QList<State>& from, QList<State>& to)
{
    if (from.isEmpty()) return;
    to.append(state);
    state = from.takeLast();
    refresh(true);
}

void EffectStackDialog::replaceEffect(const CreativeEffect& effect, int key)
{
    if (!validCreativeEffect(effect)) {
        refresh();
        status->setText("That edit would put a key outside the supported time or value range.");
        return;
    }
    if (effect != state.stack.at(state.row)) {
        savePoint();
        state.stack[state.row] = effect;
    }
    state.key = key;
    refresh();
}

void EffectStackDialog::setValue(double v)
{
    auto effect = state.stack.at(state.row);
    v = boundedValue(*curve->tool, v);
    if (state.key < 0) effect.value = v;
    else effect.keys[state.key].value = v;
    replaceEffect(effect, state.key);
}

void EffectStackDialog::addKey(qint64 ms, std::optional<double> desired)
{
    auto effect = state.stack.at(state.row);
    const auto stored = ms + effect.keyOffsetMs;
    const auto it = std::lower_bound(effect.keys.cbegin(), effect.keys.cend(), stored,
        [](const auto& key, qint64 t) { return key.timeMs < t; });
    const int index = int(it - effect.keys.cbegin());
    newTime->setValue(ms / 1000.);
    if (it != effect.keys.cend() && it->timeMs == stored) {
        state.key = index;
        refresh();
        status->setText("Selected the existing key at this time. Change its value above.");
        return;
    }
    if (effect.keys.size() >= 128) {
        status->setText("Each effect supports up to 128 keys. Delete a key before adding another.");
        return;
    }
    const auto v = boundedValue(*curve->tool, desired.value_or(creativeValueAt(effect, ms)));
    effect.keys.insert(index, CreativeEffect::Key{stored, v});
    if (!placeKey(effect, index, ms)) {
        status->setText("This key would exceed the supported time span. The other keys have been preserved.");
        return;
    }
    replaceEffect(effect, index);
}

void EffectStackDialog::editKey(qint64 localMs, double v)
{
    if (state.key < 0) return;
    auto effect = state.stack.at(state.row);
    localMs = qBound(qRound64(keyTime->minimum() * 1000.), localMs, qRound64(keyTime->maximum() * 1000.));
    effect.keys[state.key].value = boundedValue(*curve->tool, v);
    if (!placeKey(effect, state.key, localMs)) {
        refresh();
        status->setText("This key would exceed the supported time span.");
        return;
    }
    replaceEffect(effect, state.key);
}

void EffectStackDialog::editJson()
{
    auto effect = state.stack.at(state.row);
    QDialog editor(this);
    editor.setObjectName("fxJsonEditor");
    editor.setAttribute(Qt::WA_DontShowOnScreen, testAttribute(Qt::WA_DontShowOnScreen));
    editor.setWindowTitle("Effect keyframes");
    editor.resize(520, 410);
    auto* layout = new QVBoxLayout(&editor);
    auto* help = new QLabel(QString("Enter timeMs, value and optional easing for each key. "
        "Stored times include the clip trim offset of %1 ms. An empty array removes all keys. "
        "Values range from %2 to %3. Available easing names are %4.")
        .arg(effect.keyOffsetMs).arg(curve->tool->minimum).arg(curve->tool->maximum)
        .arg(creativeEasings().join(", ")));
    help->setWordWrap(true);
    layout->addWidget(help);
    QJsonArray points;
    for (const auto& key : std::as_const(effect.keys))
        points.append(QJsonObject{{"timeMs", key.timeMs}, {"value", key.value}, {"easing", key.easing}});
    auto* input = new QPlainTextEdit(QString::fromUtf8(QJsonDocument(points).toJson()));
    input->setObjectName("fxJsonText");
    input->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    layout->addWidget(input, 1);
    auto* notice = new QLabel;
    notice->setWordWrap(true);
    layout->addWidget(notice);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &editor, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &editor, [&] {
        const auto bytes = input->toPlainText().toUtf8();
        if (bytes.size() > 128 * 1024) {
            notice->setText("Use at most 128 KB of keyframe data.");
            return;
        }
        QJsonParseError error;
        const auto parsed = QJsonDocument::fromJson(bytes, &error);
        if (!parsed.isArray() || parsed.array().size() > 128) {
            notice->setText(error.error == QJsonParseError::NoError
                ? "Enter a JSON array of up to 128 keys."
                : QString("Invalid JSON at byte %1. %2").arg(error.offset).arg(error.errorString()));
            return;
        }
        auto candidate = effect;
        candidate.keys.clear();
        for (const auto& point : parsed.array()) {
            const auto obj = point.toObject();
            if (!obj.value("timeMs").isDouble() || !obj.value("value").isDouble()
                || (obj.contains("easing") && !obj.value("easing").isString())
                || obj.size() != (obj.contains("easing") ? 3 : 2)) {
                notice->setText("Each key needs numeric timeMs and value fields. Only easing is optional.");
                return;
            }
            candidate.keys.append(CreativeEffect::Key{obj.value("timeMs").toInteger(-1),
                obj.value("value").toDouble(), obj.value("easing").toString("linear")});
        }
        if (candidate.keys.isEmpty() && candidate.id != "camera.shake") candidate.keyOffsetMs = 0;
        if (!validCreativeEffect(candidate)) {
            notice->setText("Check that times are increasing whole milliseconds, values fit this effect and easing names are valid.");
            return;
        }
        effect = candidate;
        editor.accept();
    });
    if (editor.exec() == Accepted)
        replaceEffect(effect, effect.keys.isEmpty() ? -1 : qBound(0, state.key, int(effect.keys.size()) - 1));
}

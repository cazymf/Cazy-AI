#include "speed_ramp.h"
#include "editor_number_field.h"
#include "editor_viewport.h"

#include "retime.h"
#include "studio_fx.h"
#include "video_export.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
QString seconds(qint64 ms)
{
    return QString::number(ms / 1000., 'f', 3) + " s";
}

double rateAt(const QList<VelocityKey>& keys, double fallback, qint64 ms)
{
    if (keys.isEmpty()) return fallback;
    if (ms <= keys.first().sourceMs) return keys.first().rate;
    for (qsizetype i = 1; i < keys.size(); ++i) {
        const auto& a = keys.at(i - 1);
        const auto& b = keys.at(i);
        if (ms <= b.sourceMs)
            return std::lerp(a.rate, b.rate, double(ms - a.sourceMs) / (b.sourceMs - a.sourceMs));
    }
    return keys.last().rate;
}

// The horizontal axis is source time. The vertical scale gives a full
// half of the plot to slow motion. Drawing and pointer edits share it.
class SpeedGraph final : public QWidget {
public:
    SpeedGraph(const EditClip& clip, qint64 point, int fps, QWidget* parent)
        : QWidget(parent), first(clip.startMs), last(clip.endMs), cursor(point), normal(clip.speed),
          step(qMax(1, qRound(1000. / fps))), keys(clip.velocity)
    {
        setObjectName("speedGraph");
        setMinimumSize(290, 170);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(tr("Speed keys by source time"));
        setToolTip(tr("Click to add a point. Drag to change time and speed. Arrow keys move a point. Delete removes it."));
        // Controls describe the cursor time. Binding them to a nearby key
        // instead would move that key on the first speed-only edit.
        const int candidate = nearest(cursor);
        if (candidate >= 0 && keys.at(candidate).sourceMs == cursor) active = candidate;
    }

    const qint64 first, last;
    qint64 cursor;
    const double normal;
    const int step;
    QList<VelocityKey> keys;
    int active = -1;
    struct Settings {
        bool interpolate = false;
        bool rife = false;
        int shutter = 0;
        bool ripple = false;
        bool operator==(const Settings&) const = default;
    };
    Settings settings;
    std::function<void()> changed;
    std::function<void(const QString&)> notice;

    void setSettings(Settings next)
    {
        if (settings == next) return;
        saveStep();
        settings = next;
        refresh();
    }

    void undo() { restore(history, future); }
    void redo() { restore(future, history); }
    bool canUndo() const { return !history.isEmpty(); }
    bool canRedo() const { return !future.isEmpty(); }

    int nearest(qint64 x) const
    {
        int best = -1;
        for (int i = 0; i < keys.size(); ++i)
            if (best < 0 || qAbs(x - keys[i].sourceMs) < qAbs(x - keys[best].sourceMs)) best = i;
        return best;
    }

    void replace(QList<VelocityKey> next, int focus)
    {
        if (!validVelocityKeys(next)) {
            notice(tr("Use 2 to 24 ordered points with speeds from 10% to 400%."));
            return;
        }
        if (next != keys) saveStep();
        keys = std::move(next);
        select(focus);
    }

    void select(int index)
    {
        active = index >= 0 && index < keys.size() ? index : -1;
        if (active >= 0) cursor = qBound(first, keys.at(active).sourceMs, last);
        refresh();
    }

    void add(qint64 time, double rate)
    {
        time = qBound(first, time, last);
        if (keys.isEmpty()) {
            QList<VelocityKey> next{{first, normal}, {last, normal}};
            const int index = time == first ? 0 : 1;
            if (time == first || time == last) next[index].rate = rate;
            else next.insert(1, {time, rate});
            replace(next, index);
            return;
        }
        const auto i = nearest(time);
        if (i >= 0 && keys.at(i).sourceMs == time) {
            select(i);
            return;
        }
        if (keys.size() >= 24) {
            notice(tr("This clip has 24 speed points. Remove a point to add another."));
            return;
        }
        auto next = keys;
        int index = 0;
        while (index < next.size() && next.at(index).sourceMs < time) ++index;
        next.insert(index, {time, rate});
        replace(next, index);
    }

    void removeActive()
    {
        if (!visibleSelection()) return;
        if (keys.size() <= 2) {
            notice(tr("A curve needs two points. Use Reset curve to return to constant speed."));
            return;
        }
        auto next = keys;
        next.removeAt(active);
        replace(next, qMin(active, int(next.size()) - 1));
    }

    qint64 minimumTime() const { return active > 0 ? qMax(first, keys.at(active - 1).sourceMs + 1) : first; }
    qint64 maximumTime() const {
        return active + 1 < keys.size() ? qMin(last, keys.at(active + 1).sourceMs - 1) : last;
    }
    bool visibleSelection() const {
        return active >= 0 && keys.at(active).sourceMs >= first && keys.at(active).sourceMs <= last;
    }

    void movePoint(qint64 time, double rate)
    {
        if (!visibleSelection()) return;
        const VelocityKey point{qBound(minimumTime(), time, maximumTime()), qBound(.1, rate, 4.)};
        if (point == keys.at(active)) return;
        if (!dragging || !savedDrag) saveStep();
        savedDrag = true;
        keys[active] = point;
        cursor = point.sourceMs;
        refresh();
    }

    // A held low-speed plateau and sampled ease on both sides. Relative
    // handle spacing adapts to the available source on each side of impact.
    void burst(qint64 at, double rate, bool exitOnly)
    {
        const auto span = last - first;
        const auto halfHold = qMin<qint64>(100, span / 10);
        const auto shoulder = qMin<qint64>(220, span / 4);
        const auto center = qBound(first + halfHold, at, last - halfHold);
        const auto left = exitOnly ? first : center - halfHold;
        const auto right = qMin(center + halfHold, last - (exitOnly ? shoulder : 0));
        const auto down = qMax(first, left - shoulder);
        const auto up = qMin(last, right + shoulder);
        QList<VelocityKey> next;
        const auto append = [&](qint64 ms, double value) {
            if (!next.isEmpty() && next.last().sourceMs == ms) next.last().rate = value;
            else next.append({ms, value});
        };
        const auto slope = [&](qint64 a, double aRate, qint64 b, double bRate) {
            for (int i = 1; i <= 4; ++i) {
                const double u = i / 4.;
                append(a + qRound64((b - a) * u), std::lerp(aRate, bRate, u * u * (3. - 2. * u)));
            }
        };
        append(first, left == first ? rate : 1.);
        if (down < left) {
            append(down, 1.);
            slope(down, 1., left, rate);
        }
        append(left, rate);
        append(right, rate);
        if (right < up) slope(right, rate, up, 1.);
        append(last, right == last ? rate : 1.);
        replace(next, int(std::find_if(next.cbegin(), next.cend(),
            [right](const auto& p) { return p.sourceMs == right; }) - next.cbegin()));
    }

protected:
    QRectF plot() const { return QRectF(rect()).adjusted(53, 20, -24, -31); }
    double xFor(qint64 time) const {
        return plot().left() + plot().width() * (time - first) / double(last - first);
    }
    double yFor(double speed) const {
        return plot().center().y() - plot().height() * .5 * (speed - 1.) / (speed > 1. ? 3. : .9);
    }
    qint64 atX(double x) const {
        return first + qRound64(qBound(0., (x - plot().left()) / plot().width(), 1.) * (last - first));
    }
    double atY(double y) const {
        const auto v = 2. * (plot().center().y() - y) / plot().height();
        const auto rate = qBound(.1, qRound((1. + v * (v > 0. ? 3. : .9)) * 100) / 100., 4.);
        return qAbs(rate - 1.) < .025 ? 1. : rate;
    }
    int hit(QPointF pos) const {
        int best = -1;
        double distance = 11.;
        for (int i = 0; i < keys.size(); ++i) {
            const auto& p = keys.at(i);
            if (p.sourceMs < first || p.sourceMs > last) continue;
            const auto d = QLineF(pos, {xFor(p.sourceMs), yFor(p.rate)}).length();
            if (d < distance) { distance = d; best = i; }
        }
        return best;
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto box = plot();
        const QColor surface("#101216"), ink("#A4AAB6"), grid("#2B303A"), mint("#57E3BF");
        p.fillRect(rect(), surface);
        for (double rate : {.1, .5, 1., 2., 3., 4.}) {
            const auto y = yFor(rate);
            p.setPen(rate == 1 ? QColor("#47505E") : grid);
            p.drawLine(QPointF(box.left(), y), QPointF(box.right(), y));
            p.setPen(rate == 1 ? mint : ink);
            p.drawText(QRectF(1, y - 11, box.left() - 8, 22), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(qRound(rate * 100)) + "%");
        }
        const int ticks = qBound(1, int(box.width() / 110.), 6);
        for (int i = 0; i <= ticks; ++i) {
            const auto time = first + qRound64((last - first) * i / double(ticks));
            const auto x = xFor(time);
            p.setPen(grid);
            p.drawLine(QPointF(x, box.top()), QPointF(x, box.bottom()));
            p.setPen(ink);
            p.drawText(QRectF(qBound(0., x - 45., width() - 92.), box.bottom()+4, 91, 22),
                       Qt::AlignCenter, seconds(time));
        }
        QPainterPath path;
        path.moveTo(box.left(), yFor(rateAt(keys, normal, first)));
        qint64 lastTime = first;
        double lastRate = rateAt(keys, normal, first);
        const auto segment = [&](qint64 time, double rate) {
            if ((lastRate - 1) * (rate - 1) < 0)
                path.lineTo(std::lerp(xFor(lastTime), xFor(time), (1. - lastRate) / (rate - lastRate)), yFor(1.));
            path.lineTo(xFor(time), yFor(rate));
            lastRate = rate;
            lastTime = time;
        };
        for (const auto& key : keys)
            if (key.sourceMs > first && key.sourceMs < last) segment(key.sourceMs, key.rate);
        segment(last, rateAt(keys, normal, last));
        auto fill = path;
        fill.lineTo(box.right(), box.bottom());
        fill.lineTo(box.left(), box.bottom());
        p.fillPath(fill, QColor(87, 227, 191, 28));
        p.setPen(QPen(mint, 2.3));
        p.drawPath(path);
        p.setPen(QPen(QColor("#FF796E"), 1.5, Qt::DashLine));
        p.drawLine(QPointF(xFor(cursor), box.top()), QPointF(xFor(cursor), box.bottom()));
        for (int i = 0; i < keys.size(); ++i) {
            const auto& key = keys.at(i);
            if (key.sourceMs < first || key.sourceMs > last) continue;
            const QPointF pos(xFor(key.sourceMs), yFor(key.rate));
            const double r = i == active ? 6. : 4.5;
            p.setPen(QPen(i == active ? QColor("#092C25") : surface, 2));
            p.setBrush(i == active ? mint : QColor("#F1F3F7"));
            p.drawEllipse(pos, r, r);
        }
        if (hasFocus()) { p.setBrush(Qt::NoBrush); p.setPen(mint); p.drawRect(rect().adjusted(0, 0, -1, -1)); }
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton) return;
        const auto pos = event->position();
        int i = hit(pos);
        dragging = false;
        if (i >= 0) select(i);
        else if (plot().contains(pos)) {
            const auto time = atX(pos.x());
            if (event->modifiers().testFlag(Qt::ShiftModifier)) {
                cursor = time;
                select(-1);
                return;
            }
            if (keys.size() == 24) { notice(tr("Remove a point before adding more.")); return; }
            add(time, atY(pos.y()));
        } else return;
        dragging = true;
        savedDrag = i < 0;
    }
    void mouseReleaseEvent(QMouseEvent*) override { dragging = false; }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (dragging && (event->buttons() & Qt::LeftButton))
            movePoint(atX(event->position().x()), atY(event->position().y()));
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) { removeActive(); return; }
        if (visibleSelection()) {
            const auto key = keys.at(active);
            const bool fine = e->modifiers().testFlag(Qt::ShiftModifier);
            switch (e->key()) {
            case Qt::Key_Left: movePoint(key.sourceMs - (fine ? 1 : step), key.rate); return;
            case Qt::Key_Right: movePoint(key.sourceMs + (fine ? 1 : step), key.rate); return;
            case Qt::Key_Up: movePoint(key.sourceMs, key.rate + (fine ? .01 : .05)); return;
            case Qt::Key_Down: movePoint(key.sourceMs, key.rate - (fine ? .01 : .05)); return;
            }
        }
        QWidget::keyPressEvent(e);
    }
private:
    struct State { QList<VelocityKey> keys; int active; qint64 cursor; Settings settings; };
    QList<State> history, future;
    bool dragging = false, savedDrag = false;
    State state() const { return {keys, active, cursor, settings}; }
    void saveStep() {
        if (history.size() >= 128) history.removeFirst();
        history.append(state());
        future.clear();
    }
    void restore(QList<State>& from, QList<State>& to) {
        if (from.isEmpty()) return;
        to.append(state());
        auto old = from.takeLast();
        keys = std::move(old.keys);
        active = old.active;
        cursor = old.cursor;
        settings = old.settings;
        refresh();
    }
    void refresh() { changed(); update(); }
};

// Keep decoding out of paintEvent and collapse drag events into one request.
// A late frame from a previous key must never be labeled with the new time.
class SourceFrame final : public QLabel {
public:
    explicit SourceFrame(const QString& file, QWidget* parent) : QLabel(parent), path(file)
    {
        setObjectName("rampSource");
        setAlignment(Qt::AlignCenter);
        setFixedSize(208, 132);
        setStyleSheet("background:#101216;color:#A4AAB6;border-radius:6px;");
        setWordWrap(true);
        timer.setSingleShot(true);
        timeout.setSingleShot(true);
        connect(&timer, &QTimer::timeout, this, [this] { decode(); });
        connect(&timeout, &QTimer::timeout, this, [this] { process.kill(); });
#ifdef Q_OS_WIN
        process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) {
            a->flags |= CREATE_NO_WINDOW;
        });
#endif
        connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            timeout.stop();
            const auto image = QPixmap::fromImage(QImage::fromData(process.readAllStandardOutput(), "PNG"));
            process.readAllStandardError();
            if (requested != decoding) { timer.start(1); return; }
            if (status == QProcess::NormalExit && !code && !image.isNull()) setPixmap(image);
            else setText(tr("Source frame unavailable"));
        });
        connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                timeout.stop();
                setText(tr("Preview needs FFmpeg"));
            }
        });
    }
    ~SourceFrame() override {
        process.disconnect(this);
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1500);
        }
    }
    void showTime(qint64 ms) {
        if (requested == ms) return;
        requested = ms;
        setText(tr("Loading frame…"));
        timer.start(110);
    }
private:
    void decode()
    {
        if (process.state() != QProcess::NotRunning) return;
        if (!QFileInfo(path).isFile()) { setText(tr("Source unavailable")); return; }
        decoding = requested;
        timeout.start(8000);
        // A normal accurate seek drops the frame covering a between-frame
        // timestamp. Seek slightly early (even coarse MP4 clocks can round
        // up), then compare the original timestamps to the cursor. Rounding
        // up at zero selects the last frame at or before it. Pad the EOF
        // boundary and stop after one sample, before scaling or encoding.
        const auto seek = qMax(0LL, decoding - 500);
        const auto filter = QStringLiteral("settb=AVTB,setpts=PTS-%1,tpad=stop_mode=clone:stop=1,"
            "fps=1:start_time=0:round=up,trim=end_frame=1,"
            "scale=208:132:force_original_aspect_ratio=decrease:reset_sar=1").arg(decoding * 1000);
        process.start(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-threads", "2",
            "-protocol_whitelist", "file", "-filter_threads", "1", "-copyts", "-start_at_zero",
            "-noaccurate_seek", "-ss", QString::number(seek / 1000., 'f', 3), "-i", path,
            "-frames:v", "1", "-an", "-sn", "-vf", filter, "-fps_mode", "passthrough",
            "-threads:v", "1", "-f", "image2pipe", "-vcodec", "png", "pipe:1"});
    }
    QString path;
    QTimer timer, timeout;
    QProcess process;
    qint64 requested = -1, decoding = -1;
};

void editAsText(SpeedGraph* graph, qint64 mediaEnd)
{
    QDialog dialog(graph);
    dialog.setWindowTitle(QObject::tr("Edit source points"));
    auto* box = new QVBoxLayout(&dialog);
    auto* instructions = new QLabel(QObject::tr("One source time in seconds and one speed multiplier per line. "
        "Use 2–24 ordered points or clear the list to reset."), &dialog);
    instructions->setWordWrap(true);
    box->addWidget(instructions);
    auto* text = new QPlainTextEdit(&dialog);
    QStringList lines;
    for (const auto& key : graph->keys)
        lines << QString("%1 %2").arg(key.sourceMs / 1000., 0, 'f', 3).arg(key.rate, 0, 'g', 15);
    text->setPlainText(lines.join('\n'));
    text->setPlaceholderText(QString("%1 0.2\n%2 1.0").arg(graph->first / 1000.).arg(graph->last / 1000.));
    box->addWidget(text);
    auto* warning = new QLabel(&dialog);
    warning->setWordWrap(true);
    box->addWidget(warning);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    box->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QList<VelocityKey> keys;
        for (auto line : text->toPlainText().split('\n')) {
            line = line.trimmed();
            if (line.isEmpty()) continue;
            const auto pair = line.split(QRegularExpression("[\\s,]+"), Qt::SkipEmptyParts);
            bool ok = false;
            const auto time = pair.value(0).toDouble(&ok);
            if (!ok || pair.size() != 2 || !std::isfinite(time) || time < 0 || time * 1000. > mediaEnd + .001) {
                warning->setText(QObject::tr("Enter a time inside the source and a speed multiplier on each line."));
                return;
            }
            keys.append({qRound64(time * 1000.), pair.at(1).toDouble()});
        }
        if (!validVelocityKeys(keys)) {
            warning->setText(QObject::tr("Use 2–24 points in order and speeds from 0.1× to 4×. Times must be at least 1 ms apart."));
            return;
        }
        graph->replace(keys, 0);
        dialog.accept();
    });
    dialog.resize(440, 370);
    dialog.exec();
}
}

SpeedRampDialog::SpeedRampDialog(const EditProject& project, int index, qint64 playheadMs,
                                 bool video, QWidget* parent)
    : QDialog(parent), initial(project), edited(project)
{
    setWindowTitle(tr("Speed ramp / Velocity curve"));
    const auto clip = initial.clips.at(index);
    const auto group = linkedClipGroup(initial, index);
    int visual = -1;
    for (const auto i : group) if (initial.clips.at(i).track >= 0 && video) visual = i;
    const auto playTime = playheadMs >= clip.timelineStartMs && playheadMs < clip.timelineEndMs()
        ? qRound64(clip.sourceForLocalTime(playheadMs - clip.timelineStartMs)) : (clip.startMs + clip.endMs) / 2;
    const auto fps = qMax(1, initial.canvas.fps);
    EditorViewport surface(this, {860, 590});
    auto* outer = surface.body;
    outer->setSpacing(9);
    auto* top = new QHBoxLayout;
    auto* title = new QLabel(tr("Speed ramp"), this);
    auto font = title->font();
    font.setBold(true);
    font.setPointSizeF(qMax(13., font.pointSizeF() + 3));
    title->setFont(font);
    top->addWidget(title);
    auto* summary = new QLabel(this);
    summary->setObjectName("rampDuration");
    summary->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    top->addWidget(summary, 1);
    outer->addLayout(top);
    const auto button = [this](QHBoxLayout* layout, QString text, const char* name) {
        auto* result = new QPushButton(text, this);
        result->setObjectName(name);
        result->setAutoDefault(false);
        layout->addWidget(result);
        return result;
    };
    auto* graph = new SpeedGraph(clip, playTime, fps, this);
    auto* tools = new QHBoxLayout;
    auto* burst = button(tools, tr("20% burst"), "burst20");
    auto* exit = button(tools, tr("20% → 100%"), "return100");
    auto* rush = button(tools, tr("Speed rush"), "rush");
    tools->addStretch();
    auto* undo = button(tools, tr("Undo"), "rampUndo");
    auto* redo = button(tools, tr("Redo"), "rampRedo");
    auto* reset = button(tools, tr("Reset curve"), "rampReset");
    outer->addLayout(tools);
    burst->setToolTip(tr("Ease into 20% around the cursor, hold briefly, then return to normal."));
    exit->setToolTip(tr("Start at 20% and accelerate back to normal at the cursor."));
    rush->setToolTip(tr("Ramp to 250% at the cursor and return to normal."));
    reset->setToolTip(tr("Remove the curve and restore the clip's constant speed of %1%.").arg(clip.speed * 100));
    auto* center = new QHBoxLayout;
    center->addWidget(graph, 1);
    auto* panel = new QVBoxLayout;
    auto* frame = visual >= 0 ? new SourceFrame(clip.path, this) : nullptr;
    if (frame) panel->addWidget(frame, 0, Qt::AlignCenter);
    auto* cursorTime = new QLabel(this);
    cursorTime->setAlignment(Qt::AlignCenter);
    cursorTime->setMinimumWidth(156);
    panel->addWidget(cursorTime);
    auto* add = new QPushButton(tr("Key at playhead"), this);
    add->setObjectName("rampKeyHere");
    add->setToolTip(tr("Add or select a point at the original timeline playhead. Outside the clip this uses the midpoint."));
    add->setAutoDefault(false);
    panel->addWidget(add);
    panel->addStretch();
    center->addLayout(panel);
    outer->addLayout(center, 1);
    auto* guide = new QLabel(tr("Click to add a point. Drag to change speed. Shift-click to place the cursor for a preset."), this);
    guide->setWordWrap(true);
    outer->addWidget(guide);
    auto* point = new QHBoxLayout;
    point->addWidget(new QLabel(tr("Source"), this));
    auto* time = new EditorNumberField<QDoubleSpinBox>(this);
    time->setObjectName("rampTime");
    time->setSuffix(tr(" s"));
    time->setDecimals(3);
    time->setSingleStep(1. / fps);
    time->setKeyboardTracking(false);
    point->addWidget(time);
    point->addWidget(new QLabel(tr("Speed"), this));
    auto* rate = new EditorNumberField<QDoubleSpinBox>(this);
    rate->setObjectName("rampRate");
    rate->setRange(10., 400.);
    rate->setDecimals(2);
    rate->setSuffix("%");
    rate->setSingleStep(5.);
    rate->setKeyboardTracking(false);
    const auto editHint = tr("Select a point on the graph or add a key at the playhead.");
    time->setToolTip(editHint);
    rate->setToolTip(editHint);
    point->addWidget(rate);
    auto* remove = button(point, tr("Remove point"), "rampRemove");
    point->addStretch();
    auto* raw = button(point, tr("Edit as text…"), "rampText");
    outer->addLayout(point);
    auto* interpolation = new QCheckBox(tr("Generate frames"), this);
    interpolation->setObjectName("rampInterpolation");
    auto* method = new QComboBox(this);
    method->setObjectName("rampMethod");
    const bool rifeReady = visual >= 0 && !studioRifeExecutable().isEmpty() && !studioMotionPython().isEmpty();
    method->addItems({tr("Optical flow"), rifeReady ? tr("RIFE AI · GPU") : tr("RIFE AI · Setup needed")});
    method->setToolTip(tr("Reconstruct between source frames before applying titles and effects. RIFE needs the local Quality Lab and Vector Motion runtimes."));
    auto* shutter = new EditorNumberField<QSpinBox>(this);
    shutter->setObjectName("rampShutter");
    shutter->setKeyboardTracking(false);
    shutter->setRange(0, 360);
    shutter->setSuffix("°");
    shutter->setSpecialValueText(tr("Off"));
    shutter->setSingleStep(15);
    if (visual >= 0) {
        const auto& picture = initial.clips.at(visual);
        graph->settings = {picture.motionInterpolation, picture.rifeInterpolation, picture.velocityShutter, false};
        auto* motion = new QHBoxLayout;
        motion->addWidget(interpolation);
        motion->addWidget(method);
        motion->addStretch();
        motion->addWidget(new QLabel(tr("Vector blur"), this));
        motion->addWidget(shutter);
        outer->addLayout(motion);
    } else { interpolation->hide(); method->hide(); shutter->hide(); }
    auto* ripple = new QCheckBox(tr("Ripple following clips on this track and their linked audio"), this);
    ripple->setObjectName("rampRipple");
    outer->addWidget(ripple);
    auto* message = new QLabel(this);
    message->setObjectName("rampNotice");
    message->setTextFormat(Qt::PlainText);
    message->setWordWrap(true);
    outer->addWidget(message);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, this);
    auto* defaults = buttons->addButton(tr("Reset to defaults"), QDialogButtonBox::ResetRole);
    defaults->setObjectName("rampResetDefaults");
    defaults->setAutoDefault(false);
    defaults->setToolTip(visual >= 0
        ? tr("Turn off generated frames, vector blur and ripple. Keep speed points. Use Reset curve to remove them.")
        : tr("Turn off ripple. Keep speed points. Use Reset curve to remove them."));
    auto* apply = buttons->button(QDialogButtonBox::Apply);
    apply->setObjectName("applyRamp");
    apply->setProperty("primary", true);
    apply->setText(tr("Apply ramp"));
    surface.frame->addWidget(buttons);
    graph->notice = [message](const QString& text) { message->setText(text); };
    graph->changed = [=, this] {
        const QSignalBlocker timeBlock(time), speedBlock(rate);
        const QSignalBlocker flowBlock(interpolation), methodBlock(method), shutterBlock(shutter), rippleBlock(ripple);
        const auto settings = graph->settings;
        interpolation->setChecked(settings.interpolate);
        method->setCurrentIndex(settings.rife ? 1 : 0);
        method->setEnabled(settings.interpolate);
        shutter->setValue(settings.shutter);
        ripple->setChecked(settings.ripple);
        defaults->setEnabled(settings != SpeedGraph::Settings{});
        const bool selected = graph->visibleSelection();
        time->setEnabled(selected);
        rate->setEnabled(selected);
        remove->setEnabled(selected && graph->keys.size() > 2);
        undo->setEnabled(graph->canUndo());
        redo->setEnabled(graph->canRedo());
        reset->setEnabled(!graph->keys.isEmpty());
        time->setRange((selected ? graph->minimumTime() : graph->first) / 1000.,
                       (selected ? graph->maximumTime() : graph->last) / 1000.);
        time->setValue(graph->cursor / 1000.);
        const auto value = rateAt(graph->keys, graph->normal, graph->cursor);
        rate->setValue(value * 100.);
        auto timing = clip;
        timing.velocity = graph->keys;
        const auto elapsed = qRound64(timing.localTimeForSource(graph->cursor));
        summary->setText(tr("%1 → %2    ·    %3 / 24 points").arg(seconds(clip.durationMs()),
            seconds(timing.durationMs())).arg(graph->keys.size()));
        cursorTime->setText(tr("Source  %1\nClip  %2    ·    %3%").arg(seconds(graph->cursor),
            seconds(elapsed)).arg(value * 100., 0, 'f', 1));
        if (frame) frame->showTime(qMin(graph->cursor, clip.endMs - 1));
        QString reason;
        edited = initial;
        if (graph->keys != clip.velocity && !retimeClip(edited, index, clip.speed, graph->keys, clip.timelineStartMs,
                ripple->isChecked() ? FollowMode::RippleTrack : FollowMode::RequireSpace, reason)) {
            message->setText(reason);
            apply->setEnabled(false);
            return;
        }
        if (visual >= 0) {
            edited.clips[visual].motionInterpolation = interpolation->isChecked();
            edited.clips[visual].rifeInterpolation = interpolation->isChecked() && method->currentIndex() == 1;
            edited.clips[visual].velocityShutter = shutter->value();
            if (edited.clips.at(visual).rifeInterpolation && !rifeReady && !initial.clips.at(visual).rifeInterpolation) {
                message->setText(tr("Install RIFE v4.6 in Quality Lab and the Vector Motion runtime, or choose Optical flow."));
                apply->setEnabled(false);
                return;
            }
        }
        int moved = 0;
        for (qsizetype i = 0; i < initial.clips.size(); ++i)
            if (initial.clips.at(i).timelineStartMs != edited.clips.at(i).timelineStartMs) ++moved;
        message->setText(moved ? tr("%1 following events will move. Other tracks stay in place except linked audio.").arg(moved)
            : tr("Source times include the trim. The graph changes speed between points."));
        apply->setEnabled(edited != initial);
    };
    connect(time, &QDoubleSpinBox::valueChanged, graph, [graph](double value) {
        if (graph->visibleSelection()) graph->movePoint(qRound64(value * 1000.), graph->keys.at(graph->active).rate);
    });
    connect(rate, &QDoubleSpinBox::valueChanged, graph, [graph](double value) {
        graph->movePoint(graph->cursor, value / 100.);
    });
    connect(add, &QPushButton::clicked, graph, [graph, playTime] {
        graph->add(playTime, rateAt(graph->keys, graph->normal, playTime));
    });
    connect(remove, &QPushButton::clicked, graph, &SpeedGraph::removeActive);
    connect(reset, &QPushButton::clicked, graph, [graph] { graph->replace({}, -1); });
    connect(raw, &QPushButton::clicked, graph, [graph, clip] { editAsText(graph, qMax(clip.endMs, clip.sourceDurationMs)); });
    connect(burst, &QPushButton::clicked, graph, [graph] { graph->burst(graph->cursor, .2, false); });
    connect(exit, &QPushButton::clicked, graph, [graph] { graph->burst(graph->cursor, .2, true); });
    connect(rush, &QPushButton::clicked, graph, [graph] { graph->burst(graph->cursor, 2.5, false); });
    connect(undo, &QPushButton::clicked, graph, &SpeedGraph::undo);
    connect(redo, &QPushButton::clicked, graph, &SpeedGraph::redo);
    connect(new QShortcut(QKeySequence::Undo, this), &QShortcut::activated, graph, &SpeedGraph::undo);
    connect(new QShortcut(QKeySequence::Redo, this), &QShortcut::activated, graph, &SpeedGraph::redo);
    // History includes processing settings so Reset to defaults is one undoable
    // action, independent of the explicitly destructive curve reset.
    const auto updateSettings = [graph, interpolation, method, shutter, ripple] {
        graph->setSettings({interpolation->isChecked(), method->currentIndex() == 1,
                            shutter->value(), ripple->isChecked()});
    };
    connect(ripple, &QCheckBox::toggled, graph, updateSettings);
    connect(method, &QComboBox::currentIndexChanged, graph, updateSettings);
    connect(interpolation, &QCheckBox::toggled, graph, updateSettings);
    connect(shutter, &QSpinBox::valueChanged, graph, updateSettings);
    connect(defaults, &QPushButton::clicked, graph, [graph] { graph->setSettings({}); });
    connect(apply, &QPushButton::clicked, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    graph->changed();
}

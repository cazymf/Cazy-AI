#include "effect_center_dialog.h"
#include "editor_viewport.h"
#include "video_export.h"

#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>
#include <functional>

class EffectInputView final : public QWidget {
public:
    explicit EffectInputView(QPointF initial) : origin(initial)
    {
        setObjectName("fxInputView");
        setAccessibleName("Effect center in cropped input");
        setMinimumSize(160, 110);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setFocusPolicy(Qt::StrongFocus);
        setToolTip("Click or drag on the image. Arrow keys move one preview pixel. Shift moves ten.");
        QPixmap tile(20, 20);
        tile.fill(QColor("#303640"));
        QPainter p(&tile);
        p.fillRect(0, 0, 10, 10, QColor("#464D58"));
        p.fillRect(10, 10, 10, 10, QColor("#464D58"));
        p.end();
        transparency = QBrush(tile);
    }

    std::function<void(QPointF)> changed;
    QPointF origin;
    QImage frame;
    QString message = "Preparing effect input...";

    void moveCenter(QPointF point)
    {
        origin = {qBound(0., point.x(), 1.), qBound(0., point.y(), 1.)};
        changed(origin);
        update();
    }

private:
    bool dragging = false;
    QBrush transparency;

    QRectF imageRect() const
    {
        auto size = QSizeF(frame.size()).scaled(QSizeF(width() - 16, height() - 16), Qt::KeepAspectRatio);
        return {(width() - size.width()) / 2, (height() - size.height()) / 2, size.width(), size.height()};
    }

    void place(QPointF p)
    {
        const auto area = imageRect();
        moveCenter({(p.x() - area.left()) / area.width(), (p.y() - area.top()) / area.height()});
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        if (frame.isNull() || e->button() != Qt::LeftButton || !imageRect().contains(e->position())) return;
        dragging = true;
        place(e->position());
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (dragging && e->buttons().testFlag(Qt::LeftButton)) place(e->position());
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton || !dragging) return;
        dragging = false;
        place(e->position());
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (frame.isNull()) return QWidget::keyPressEvent(e);
        const double step = e->modifiers().testFlag(Qt::ShiftModifier) ? 10 : 1;
        switch (e->key()) {
        case Qt::Key_Left:  return moveCenter(origin - QPointF(step / frame.width(), 0));
        case Qt::Key_Right: return moveCenter(origin + QPointF(step / frame.width(), 0));
        case Qt::Key_Up:    return moveCenter(origin - QPointF(0, step / frame.height()));
        case Qt::Key_Down:  return moveCenter(origin + QPointF(0, step / frame.height()));
        case Qt::Key_Home:  return moveCenter({.5, .5});
        default: QWidget::keyPressEvent(e);
        }
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().base());
        if (frame.isNull()) {
            p.setPen(palette().text().color());
            p.drawText(rect().adjusted(12, 8, -12, -8), Qt::AlignCenter | Qt::TextWordWrap, message);
            return;
        }
        const auto area = imageRect();
        p.save();
        p.setClipRect(area);
        p.fillRect(area, transparency);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(area, frame);
        p.restore();
        const auto at = area.topLeft() + QPointF(origin.x() * area.width(), origin.y() * area.height());
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(at);
        const auto cross = [&](QColor color, double width) {
            p.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap));
            p.drawEllipse(QPointF(), 6, 6);
            p.drawLine(-15, 0, -4, 0); p.drawLine(4, 0, 15, 0);
            p.drawLine(0, -15, 0, -4); p.drawLine(0, 4, 0, 15);
        };
        cross(QColor(0, 0, 0, 210), 4);
        cross(palette().link().color(), 1.7);
    }
};

EffectCenterDialog::EffectCenterDialog(const EditClip& clip, int beforeLayer, qint64 localMs,
                                       const ProjectCanvas& canvas, QPointF center, QWidget* parent)
    : QDialog(parent), view(new EffectInputView(center)), renderer(new VideoExport(this))
{
    setObjectName("fxInputDialog");
    setAttribute(Qt::WA_DontShowOnScreen, parent && parent->testAttribute(Qt::WA_DontShowOnScreen));
    setWindowTitle("Pick effect center");
    setSizeGripEnabled(true);
    EditorViewport::fit(this, {840, 608});
    auto* layout = new QVBoxLayout(this);
    auto* title = new QLabel(QString("Effect input near %1 s  ·  Before transforms and camera moves")
        .arg(localMs / 1000., 0, 'f', 3));
    title->setProperty("role", "section");
    title->setWordWrap(true);
    layout->addWidget(title);
    layout->addWidget(view, 1);
    auto* help = new QLabel("Click or drag on the cropped image. X and Y run from 0 to 100% from the top left. "
                            "This center applies to the entire effect.");
    help->setProperty("role", "muted");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto* row = new QHBoxLayout;
    auto* coordinates = new QLabel;
    coordinates->setObjectName("fxInputCoordinates");
    row->addWidget(coordinates, 1);
    auto* reset = new QPushButton("Recenter");
    reset->setAutoDefault(false);
    reset->setEnabled(false);
    row->addWidget(reset);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* apply = buttons->button(QDialogButtonBox::Ok);
    apply->setText("Set center");
    apply->setProperty("primary", true);
    apply->setEnabled(false);
    row->addWidget(buttons);
    layout->addLayout(row);
    view->changed = [coordinates](QPointF c) {
        coordinates->setText(QString("X  %1%     Y  %2%").arg(c.x() * 100, 0, 'f', 2).arg(c.y() * 100, 0, 'f', 2));
    };
    view->moveCenter(center);
    connect(reset, &QPushButton::clicked, this, [this] { view->moveCenter({.5, .5}); });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(renderer, &VideoExport::finished, this, [this, apply, reset](bool ok, const QString& detail) {
        view->frame = renderer->effectInput();
        if (ok && !view->frame.isNull()) {
            apply->setEnabled(true);
            reset->setEnabled(true);
            view->setCursor(Qt::CrossCursor);
            view->setFocus();
        } else {
            const auto reason = detail.section('\n', 0, 0);
            view->message = "Could not prepare the effect input.\n"
                + (reason.contains("RIFE") || reason.contains("OpenCL") ? reason.left(150)
                   : QString("Check the source and earlier effects. You can still edit X and Y directly."));
        }
        view->update();
    });
    if (clip.rifeInterpolation || clip.motionInterpolation || clip.velocityShutter)
        view->message = "Reconstructing the selected frame. Cancel to return to editing.";
    renderer->startEffectInput(clip, beforeLayer, localMs, canvas);
}

QPointF EffectCenterDialog::center() const { return view->origin; }

void EffectCenterDialog::done(int result)
{
    if (result == Accepted && view->frame.isNull()) return;
    if (renderer->isRunning()) renderer->cancel();
    QDialog::done(result);
}

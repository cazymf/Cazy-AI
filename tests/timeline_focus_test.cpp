#include "timeline_view.h"

#include <QApplication>
#include <QMouseEvent>
#include <QScrollBar>

int verifyTimelineFocus()
{
    // Two overlapping lanes on V1 in a short dock, as in Signature Cuts.
    QList<EditClip> clips;
    for (int i = 0; i < 7; ++i) {
        EditClip clip;
        clip.title = QStringLiteral("Event %1").arg(i);
        clip.timelineStartMs = i * 1600;
        clip.endMs = 2400;
        clips.append(clip);
    }
    TimelineView view;
    view.setAttribute(Qt::WA_DontShowOnScreen);
    view.setTrackCounts(2, 2);
    view.setFrameRate(60);
    auto* vertical = view.verticalScrollBar();
    auto* horizontal = view.horizontalScrollBar();
    auto* viewport = view.viewport();
    const int height = 120 + horizontal->sizeHint().height();
    view.resize(1106, height);
    view.setClips(clips);
    view.show();
    QApplication::processEvents();
    view.setZoomPercent(0);
    auto visible = [&](int index) {
        const auto rect = view.viewportClipRect(index);
        return rect.top() >= 29 && rect.bottom() <= viewport->height()
            && rect.right() > 144 && rect.left() < viewport->width();
    };
    auto focus = [&](int index) {
        view.setSelectedTrack(0);
        view.setSelectedClip(index);
    };
    QObject::connect(&view, &TimelineView::clipSelected, &view, focus);
    focus(1);
    if (!visible(1))
        return qWarning("Timeline hid the selected overlap"), 1;
    view.keyboardNavigation(Qt::Key_BracketRight, Qt::NoModifier);
    if (!visible(2))
        return qWarning("Timeline hid the next event"), 1;
    view.keyboardNavigation(Qt::Key_BracketLeft, Qt::NoModifier);
    if (!visible(1))
        return qWarning("Timeline hid the preceding overlap"), 1;
    view.resize(1106, height + 120);
    vertical->setValue(0);
    view.resize(1106, height);
    if (!visible(1))
        return qWarning("Shrinking the dock hid the selected overlap"), 1;

    view.setZoomPercent(100);
    horizontal->setValue(0);
    focus(6);
    if (!visible(6))
        return qWarning("New selection outside horizontal viewport"), 1;
    horizontal->setValue(horizontal->maximum());
    vertical->setValue(vertical->maximum());
    const int x = horizontal->value(), y = vertical->value();
    view.setClips(clips);
    view.setSelectedClip(6);
    view.setSelectedTrack(0);
    view.setPlayhead(0);
    if (horizontal->value() != x || vertical->value() != y)
        return qWarning("Unchanged refresh discarded manual scroll"), 1;
    view.setPlayhead(550);
    if (vertical->value() != y)
        return qWarning("Playback moved the vertical scroll"), 1;

    view.setZoomPercent(0);
    focus(0);
    vertical->setValue(67);
    const int before = vertical->value();
    const auto p = view.viewportClipRect(1).center();
    auto mouse = [&](QEvent::Type type, QPointF point, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent event(type, point, viewport->mapToGlobal(point), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    };
    mouse(QEvent::MouseButtonPress, p, Qt::LeftButton, Qt::LeftButton);
    mouse(QEvent::MouseMove, p + QPointF(34, 0), Qt::NoButton, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, p + QPointF(34, 0), Qt::LeftButton, Qt::NoButton);
    if (vertical->value() != before)
        return qWarning("Dragging a visible event scrolled its lane away"), 1;
    return 0;
}

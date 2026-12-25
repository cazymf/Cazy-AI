#pragma once

#include <QDialog>
#include <QScreen>
#include <QScrollArea>
#include <QVBoxLayout>

// Keep Apply and Cancel available on displays with a short logical height.
// Only the editing surface scrolls when controls cannot shrink any further.
struct EditorViewport {
    QVBoxLayout* frame;
    QVBoxLayout* body;

    // Tables, tab pages and Quality Lab already scroll their own content.
    // Apply the same work-area margins without nesting another scroll area.
    static void fit(QDialog* dialog, QSize preferred)
    {
        const auto available = dialog->parentWidget() ? dialog->parentWidget()->screen() : dialog->screen();
        if (available) preferred = preferred.boundedTo(available->availableGeometry().size() - QSize(38, 66));
        dialog->resize(preferred.expandedTo({300, 210}));
    }

    EditorViewport(QDialog* dialog, QSize preferred)
    {
        fit(dialog, preferred);
        frame = new QVBoxLayout(dialog);
        auto* scroll = new QScrollArea(dialog);
        scroll->setObjectName("editorViewport");
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setMinimumSize(qMin(420, dialog->width() - 34), qMin(210, dialog->height() - 95));
        auto* page = new QWidget;
        body = new QVBoxLayout(page);
        body->setContentsMargins(0, 0, 0, 0);
        body->setSizeConstraint(QLayout::SetMinAndMaxSize);
        scroll->setWidget(page);
        frame->addWidget(scroll, 1);
    }
};

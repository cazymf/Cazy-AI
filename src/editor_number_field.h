#pragma once

#include <QKeyEvent>

// A spin box commits its text on Return, then leaves the event unhandled
// for a dialog's default button. Finish editing without closing the tool.
template<class SpinBox>
class EditorNumberField final : public SpinBox
{
public:
    using SpinBox::SpinBox;

protected:
    void keyPressEvent(QKeyEvent* event) override
    {
        const bool commit = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
        SpinBox::keyPressEvent(event);
        if (commit)
            event->accept();
    }
};

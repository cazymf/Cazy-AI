#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>

namespace StudioDefaults {
// Capture only the named processing options, after their initial setup.
// The dialogs also own asset pickers, editable shot lists and track tables.
// A recursive reset would silently change decisions about those assets.
inline auto initial(QComboBox* option)
{
    return [option, index = option->currentIndex()] { option->setCurrentIndex(index); };
}

inline auto initial(QCheckBox* option)
{
    return [option, enabled = option->isChecked()] { option->setChecked(enabled); };
}

template<class Field>
auto initial(Field* option)
{
    return [option, value = option->value()] { option->setValue(value); };
}

template<class... Fields>
QPushButton* button(const QString& name, const QString& description, Fields*... fields)
{
    auto* action = new QPushButton("Reset to defaults");
    action->setObjectName(name);
    action->setAutoDefault(false);
    action->setToolTip(description);
    // Each Studio disables the entire options panel while processing.
    // Reset selectors first, before fields that a selector can also change.
    QObject::connect(action, &QPushButton::clicked, action, [action, ...restore = initial(fields)] {
        if (action->isEnabled()) (restore(), ...);
    });
    return action;
}
}

#pragma once
#include <QObject>
#include <QSet>
#include <QDialogButtonBox>
#include <QPushButton>
#include <utility>

namespace EditorDefaults {
enum class Group { Preview, Import, Keyboard, Layout, Quality, Director, Resources, Updates };

// Project content, stored paths, presets and history are deliberately outside
// this list. Settings pages can stage their own defaults before the user applies.
QSet<Group> choose(QWidget* parent);

template<class Callback>
QPushButton* add(QDialogButtonBox* box, Callback&& callback)
{
    auto* button = box->button(QDialogButtonBox::RestoreDefaults);
    if (!button) button = box->addButton(QDialogButtonBox::RestoreDefaults);
    button->setText(QObject::tr("Reset to defaults"));
    button->setObjectName("restoreDefaults");
    button->setAutoDefault(false);
    QObject::connect(button, &QPushButton::clicked, box, std::forward<Callback>(callback));
    return button;
}
}

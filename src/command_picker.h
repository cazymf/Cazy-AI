#pragma once

#include <QHash>
#include <QString>

class QAction;
class QMenuBar;
class QWidget;

// Returns an existing menu action only after explicit user activation.
// Resolving it first lets the picker release focus before any tool opens.
QAction* chooseEditorCommand(QWidget* parent, QMenuBar* menus, const QHash<QAction*, QString>& bindings);

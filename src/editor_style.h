#pragma once

#include <QIcon>
#include <QTabWidget>
#include <functional>

class QApplication;
class QLabel;
class QPushButton;
class QToolButton;
class QWidget;

namespace EditorStyle {
enum class Symbol {
    Brand, Media, Effects, Transition, Text, Generate, Preset, Audio, Templates,
    Open, Import, Save, Export, Undo, Redo, Search, Star, Grid, Add, Remove,
    Previous, Play, Pause, Stop, Next, Transform, Canvas, Settings, Volume,
    Tracks, Split, Duplicate, Ripple, Snap, Fit, Color, Clock, More, Close,
    Cut, Video, Image, Folder, Focus, Check, Chevron, Keyboard, Magic, Marker
};
void apply(QApplication& app);
QIcon icon(Symbol id, bool primary = false);
void decorate(QPushButton* button, Symbol id, const QString& help, bool compact = false);
QToolButton* tool(QWidget* parent, Symbol id, const QString& help);
QWidget* divider(QWidget* parent);
QWidget* brand(QWidget* parent);
QLabel* caption(const QString& name, QWidget* parent);
void watchWidth(QWidget* widget, std::function<void(int)> changed);
QTabWidget* resourceBrowser(QWidget* parent = nullptr);
}

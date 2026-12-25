#pragma once

#include "retime.h"
#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QLineEdit;
class QPushButton;
class QSpinBox;
class RenderLoop;

class TransitionDialog final : public QDialog {
public:
    TransitionDialog(const EditProject& project, int incoming, const QStringList& favorites,
                     QWidget* parent = nullptr);
    const EditProject& editedProject() const { return edited; }
    int resultIndex() const { return target; }
    bool straightCut() const;
private:
    void filter();
    void refresh();

    EditProject base, edited;
    int index, previous, target;
    QLineEdit* query;
    QComboBox* group;
    QListWidget* styles;
    QLabel *detail, *summary, *matchCount;
    RenderLoop* preview;
    QSpinBox *duration, *frames;
    QCheckBox *audio, *replace;
    QPushButton *cut = nullptr, *apply = nullptr;
    bool editable = false;
};

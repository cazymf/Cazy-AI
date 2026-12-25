#pragma once

#include "paste_attributes.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class RenderLoop;

class AttributeDialog final : public QDialog {
public:
    AttributeDialog(const EditProject& project, const QList<EditClip>& clipboard,
                    const QList<int>& selected, QWidget* parent = nullptr);
    const EditProject& resultProject() const { return edited; }
    int changeCount() const { return changes; }

private:
    AttributePaste options() const;
    void loadSource();
    void destinations();
    void updatePreview();
    void apply();

    EditProject base, edited;
    QList<EditClip> sources;
    QList<int> targets, active;
    int changes = 0;
    QComboBox *from, *to, *timing, *mode;
    QCheckBox *color, *transform, *crop, *mask, *inspector, *blur, *skip;
    QListWidget* layers;
    QPushButton *before, *confirm;
    QLabel *summary, *scope;
    RenderLoop* preview;
};

#pragma once
#include "edit_project.h"

#include <QDialog>

// Edits a private snapshot. The caller applies one undoable change on acceptance.
class SpeedRampDialog final : public QDialog {
public:
    SpeedRampDialog(const EditProject& project, int index, qint64 playheadMs,
                    bool video, QWidget* parent = nullptr);
    EditProject resultProject() const { return edited; }
private:
    EditProject initial;
    EditProject edited;
};

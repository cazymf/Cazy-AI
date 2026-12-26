#pragma once
#include "edit_project.h"

#include <QDialog>
#include <optional>

// Uncommitted values handed off by the constant-speed dialog.
struct SpeedDraft {
    double speed;
    int method, shutter;
    bool ripple;
};

// Edits a private snapshot. The caller applies one undoable change on acceptance.
class SpeedRampDialog final : public QDialog {
public:
    SpeedRampDialog(const EditProject& project, int index, qint64 playheadMs,
                    bool video, QWidget* parent = nullptr, std::optional<SpeedDraft> draft = {});
    EditProject resultProject() const { return edited; }
private:
    EditProject initial;
    EditProject edited;
};

class FrameInterpolationDialog final : public QDialog {
public:
    FrameInterpolationDialog(const EditProject& project, const QList<int>& selected,
                             QWidget* parent = nullptr);
    EditProject resultProject() const { return edited; }
private:
    EditProject initial;
    EditProject edited;
};

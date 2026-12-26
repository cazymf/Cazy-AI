#pragma once

#include "edit_project.h"
#include <QDialog>
#include <QSet>

class QDoubleSpinBox;
class QTreeWidget;
class QLabel;
class QPushButton;

class MarkerDialog final : public QDialog {
public:
    enum Decision { Store = Accepted, Locate = 2, Assemble = 3 };
    MarkerDialog(const EditProject& project, qint64 cursor, qint64 rangeStart, qint64 rangeEnd, QWidget* parent);
    QList<TimelineMarker> markers() const { return entries; }
    QList<TimelineMarker> checked() const;
    EditProject takeAssembly() { return std::move(assembly); }
    qint64 target() const;
    int leadMs() const;
    int tailMs() const;
private:
    void rebuild(qint64 selected);
    void describe();
    void editMarker(qint64 at, qint64 end = -1);
    EditProject snapshot, assembly;
    QList<TimelineMarker> entries;
    QSet<qint64> enabled;
    QTreeWidget* table;
    QLabel* summary;
    QDoubleSpinBox *lead, *tail;
    QPushButton *edit, *remove, *jump, *build;
};

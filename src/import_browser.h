#pragma once
#include <QListWidget>
#include <QStringList>

class QComboBox;
class QLineEdit;
class QBoxLayout;
struct EditProject;

class ProjectMedia final : public QListWidget {
public:
    explicit ProjectMedia(QBoxLayout* layout);
    void sync(const EditProject& project, bool reset);
    void clearFilters();
    void invalidateThumbnails();
protected:
    void paintEvent(QPaintEvent* event) override;
private:
    void filter();
    QLineEdit* search = nullptr;
    QComboBox* type = nullptr;
    QStringList files;
    QHash<QString,int> usage;
    int matches = 0;
};

int browseImports(QWidget* parent, const QStringList& paths, int selected);

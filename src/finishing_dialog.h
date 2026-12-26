#pragma once

#include "finishing_preset.h"
#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;

class FinishingDialog final : public QDialog {
public:
    FinishingDialog(QWidget* parent, const EditProject& project, const QSet<int>& selection,
                    int focus, const QJsonObject& delivery);
    QJsonObject selectedPreset() const;
    QSet<int> targets() const;
    bool forgetDelivery() const { return detach; }

private:
    void reload(const QString& saved = {});
    void showPreset();
    void summarize();
    void saveAs();
    void importPreset();
    void exportPreset();
    void deletePreset();

    QJsonObject current, embedded;
    QSet<int> selected, all, tracks;
    QString sourceName;
    int firstNamed = 0;
    bool detach = false;
    QComboBox* presets;
    QComboBox* scope;
    QCheckBox* grade;
    QCheckBox* mix;
    QCheckBox* delivery;
    QLabel* gradeText;
    QLabel* mixText;
    QLabel* deliveryText;
    QLabel* message;
    QCheckBox* expand;
    QLabel* details;
    QPushButton* apply;
    QPushButton* save;
    QAction* exportFile;
    QAction* remove;
};

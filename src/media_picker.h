#pragma once

#include <QStringList>

class QWidget;

// Local media only. File modes, filter selection and path validation stay with QFileDialog.
QStringList pickMediaFiles(QWidget* parent, const QString& title, const QString& initial,
                           const QString& filters, bool multiple);

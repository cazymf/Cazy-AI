#pragma once

#include <QDesktopServices>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QUrl>

// Only call for a successfully delivered user-facing video, not cache files.
inline void showRenderComplete(QWidget* parent, const QString& title, const QString& output)
{
    const QFileInfo file(output);
    if (!file.isFile()) {
        QMessageBox::warning(parent, title, "The reported output file could not be found:\n" + output);
        return;
    }
    QMessageBox dialog(QMessageBox::Information, title, "Your video has finished rendering.\n\n" + file.absoluteFilePath(),
        QMessageBox::NoButton, parent);
    dialog.setTextFormat(Qt::PlainText);
    auto* folder = dialog.addButton("Open output folder", QMessageBox::ActionRole);
    auto* video = dialog.addButton("Play video", QMessageBox::ActionRole);
    auto* close = dialog.addButton(QMessageBox::Close);
    dialog.setDefaultButton(close);
    dialog.exec();
    const auto chosen = dialog.clickedButton();
    if (chosen != folder && chosen != video) return;
    const auto target = chosen == folder ? file.absolutePath() : file.absoluteFilePath();
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(target)))
        QMessageBox::warning(parent, title, "Could not open:\n" + target);
}

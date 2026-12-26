#include "settings_defaults.h"
#include "editor_viewport.h"
#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>

QSet<EditorDefaults::Group> EditorDefaults::choose(QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setObjectName("appDefaults");
    dialog.setWindowTitle(QObject::tr("Reset to defaults"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* heading = new QLabel(QObject::tr("Choose which app settings to reset"), &dialog);
    auto font = heading->font();
    font.setBold(true);
    heading->setFont(font);
    heading->setWordWrap(true);
    layout->addWidget(heading);
    auto* note = new QLabel(QObject::tr("Your timeline, media, folders, favorites and saved presets stay as they are. "
        "Use Reset in the clip inspector to change selected clips."), &dialog);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* all = new QCheckBox(QObject::tr("All app settings"), &dialog);
    all->setObjectName("resetAllPreferences");
    all->setChecked(true);
    layout->addWidget(all);
    auto* scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* list = new QWidget(scroll);
    auto* groups = new QVBoxLayout(list);
    groups->setContentsMargins(14, 3, 2, 3);
    groups->setSpacing(9);
    QHash<Group, QCheckBox*> choices;
    auto append = [&](Group group, const char* id, const QString& label) {
        auto* item = new QCheckBox(label, list);
        item->setObjectName(id);
        item->setChecked(true);
        groups->addWidget(item);
        choices.insert(group, item);
    };
    append(Group::Preview, "resetPreview", QObject::tr("Preview quality, frame rate and caching"));
    append(Group::Import, "resetImport", QObject::tr("Import thumbnail size and sorting"));
    append(Group::Keyboard, "resetKeyboard", QObject::tr("Keyboard shortcuts"));
    append(Group::Layout, "resetLayout", QObject::tr("Workspace panels and layout"));
    append(Group::Quality, "resetQuality", QObject::tr("Quality Lab settings"));
    append(Group::Director, "resetDirector", QObject::tr("AI Director model, port, vision and automatic ramps"));
    append(Group::Resources, "resetResources", QObject::tr("Processor selection, render RAM limit and storage rules"));
    append(Group::Updates, "resetUpdates", QObject::tr("Update channel"));
    groups->addStretch();
    scroll->setWidget(list);
    layout->addWidget(scroll, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    auto* apply = buttons->addButton(QObject::tr("Reset selected"), QDialogButtonBox::AcceptRole);
    apply->setObjectName("confirmAppDefaults");
    apply->setAutoDefault(false);
    buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
    layout->addWidget(buttons);
    const auto refresh = [&] {
        int checked = 0;
        for (const auto* item : std::as_const(choices)) checked += int(item->isChecked());
        all->setChecked(checked == choices.size());
        apply->setEnabled(checked != 0);
        apply->setText(checked == choices.size() ? QObject::tr("Reset all settings") : QObject::tr("Reset selected"));
    };
    QObject::connect(all, &QCheckBox::clicked, &dialog, [&](bool enabled) {
        for (auto* item : std::as_const(choices)) item->setChecked(enabled);
        refresh();
    });
    for (auto* item : std::as_const(choices))
        QObject::connect(item, &QCheckBox::clicked, &dialog, refresh);
    refresh();
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    EditorViewport::fit(&dialog, {qMax(490, list->sizeHint().width() + 65), list->sizeHint().height() + 198});
    QSet<Group> result;
    if (dialog.exec() == QDialog::Accepted)
        for (auto it = choices.cbegin(); it != choices.cend(); ++it)
            if (it.value()->isChecked()) result.insert(it.key());
    return result;
}

#include "finishing_dialog.h"
#include "editor_viewport.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <algorithm>

namespace {
QLabel* caption(const QString& text)
{
    auto* label = new QLabel(text);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    auto size = label->sizePolicy();
    size.setHorizontalPolicy(QSizePolicy::Ignored);
    size.setHeightForWidth(true);
    label->setSizePolicy(size);
    return label;
}

QString percent(const QJsonValue& value)
{
    return QString::number(value.toDouble() * 100, 'f', 0) + "%";
}

QString describeGrade(const QJsonObject& color)
{
    if (color.isEmpty()) return {};
    const QStringList looks{"Normal", "Monochrome", "Warm"};
    return QString("%1  ·  Brightness %2  ·  Contrast %3  ·  Saturation %4")
        .arg(looks.value(color.value("look").toInt()), percent(color.value("brightness")),
            percent(color.value("contrast")), percent(color.value("saturation")));
}

QString describeMix(const QJsonObject& audio, const QSet<int>& tracks)
{
    if (audio.isEmpty()) return {};
    int matching = 0, muted = 0, effects = 0;
    const auto list = audio.value("tracks").toArray();
    for (const auto& row : list) {
        const auto track = row.toObject();
        if (!tracks.contains(track.value("index").toInt())) continue;
        ++matching;
        if (track.value("gain").toDouble() == 0.) ++muted;
        if (track.value("effect").toInt()) ++effects;
    }
    return QString("Master %1  ·  %2 of %3 tracks match  ·  %4 muted  ·  %5 with FX")
        .arg(percent(audio.value("master"))).arg(matching).arg(list.size()).arg(muted).arg(effects);
}

QString exactSettings(const QJsonObject& preset, const QSet<int>& tracks)
{
    QStringList lines;
    const auto mix = preset.value("mix").toObject();
    const QStringList effects{"No FX", "Bass boost", "Voice clarity", "Low pass", "Compressor"};
    for (const auto& entry : mix.value("tracks").toArray()) {
        const auto row = entry.toObject();
        const auto index = row.value("index").toInt();
        const auto track = index < 0 ? "A" + QString::number(-index) : "V" + QString::number(index + 1);
        if (!tracks.contains(index)) {
            lines << track + "  ·  No matching track, skipped";
            continue;
        }
        const auto restore = row.contains("restore") ? "  ·  Unmutes to " + percent(row.value("restore")) : QString{};
        lines << QString("%1  ·  %2  ·  %3%4").arg(track, percent(row.value("gain")),
            effects.value(row.value("effect").toInt()), restore);
    }
    const auto output = preset.value("delivery").toObject();
    if (!output.isEmpty()) {
        lines << QString("Denoise %1  ·  Sharpen %2  ·  Contrast %3%  ·  Saturation %4%")
            .arg(output.value("denoise").toInt()).arg(output.value("sharpen").toInt())
            .arg(output.value("contrast").toInt()).arg(output.value("saturation").toInt());
        lines << QString("Motion blur %1  ·  AI sampling %2")
            .arg(output.value("motion_blur").toInt()).arg(output.value("ai_speed").toString());
        if (output.value("motion_blur_mode").toString().startsWith("Cazy Fluid Motion"))
            lines << QString("Shutter %1°  ·  %2 GPU  ·  Scene guard %3")
                .arg(output.value("fluid_shutter").toInt()).arg(output.value("fluid_gpu_quality").toString(),
                    output.value("fluid_scene_guard").toString());
    }
    return lines.join('\n');
}

QString describeDelivery(const QJsonObject& output)
{
    if (output.isEmpty()) return {};
    const auto fps = output.value("fps").toInt();
    const auto size = output.value("preserveCanvas").toBool() ? "Edited canvas"
        : output.value("resolution").toString() + "  /  " + output.value("fit").toString();
    return QString("%1  ·  %2  ·  %3  ·  %4\n%5  ·  %6  ·  %7  ·  %8")
        .arg(output.value("preset").toString(), size, fps ? QString::number(fps) + " fps" : "Source fps",
             output.value("quality").toString(), output.value("encoder").toString(),
             output.value("frame_method").toString(), output.value("motion_blur_mode").toString(),
             output.value("upscale").toString());
}
}

FinishingDialog::FinishingDialog(QWidget* parent, const EditProject& project, const QSet<int>& selection,
                                 int focus, const QJsonObject& output)
    : QDialog(parent), embedded(project.finishingRecipe),
      selected(Finishing::videos(project, selection, false)), all(Finishing::videos(project, {}, true))
{
    setWindowTitle("Finishing presets");
    setObjectName("finishingDialog");
    for (int track = -project.audioTracks; track < project.videoTracks; ++track) tracks.insert(track);
    if (!selected.contains(focus)) focus = selected.isEmpty() ? -1 : *std::min_element(selected.begin(), selected.end());
    current = Finishing::capture(project, focus, output);
    sourceName = "Current settings";
    if (focus >= 0) {
        const auto& clip = project.clips.at(focus);
        sourceName += QString("  ·  V%1  ·  %2").arg(clip.track + 1).arg(QFileInfo(clip.path).fileName());
    }
    EditorViewport viewport(this, {675, 465});
    auto* body = viewport.body;
    body->setSpacing(10);
    auto* bar = new QHBoxLayout;
    presets = new QComboBox;
    presets->setObjectName("finishingPicker");
    presets->setAccessibleName("Finishing preset");
    presets->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    presets->setMinimumContentsLength(6);
    bar->addWidget(presets, 1);
    save = new QPushButton("Save as…");
    save->setObjectName("finishingSave");
    save->setToolTip("Save only the checked sections under a new preset name.");
    save->setAutoDefault(false);
    bar->addWidget(save);
    auto* more = new QPushButton("Manage");
    more->setObjectName("finishingManage");
    more->setAutoDefault(false);
    auto* menu = new QMenu(more);
    menu->addAction("Import preset…", this, &FinishingDialog::importPreset);
    exportFile = menu->addAction("Export checked sections…", this, &FinishingDialog::exportPreset);
    if (!embedded.isEmpty()) {
        menu->addSeparator();
        auto* forget = menu->addAction("Unlink project delivery", this, [this] {
            detach = true;
            accept();
        });
        forget->setObjectName("finishingUnlink");
    }
    menu->addSeparator();
    remove = menu->addAction("Delete saved preset…", this, &FinishingDialog::deletePreset);
    more->setMenu(menu);
    bar->addWidget(more);
    body->addLayout(bar);
    body->addWidget(caption("Choose what to save or apply. Color affects videos. Mix and delivery affect the project."));

    auto section = [&](const QString& title, const char* id, QLabel*& text) {
        auto* toggle = new QCheckBox(title);
        toggle->setObjectName(id);
        auto font = toggle->font();
        font.setBold(true);
        toggle->setFont(font);
        body->addWidget(toggle);
        text = caption({});
        text->setContentsMargins(25, 0, 3, 0);
        body->addWidget(text);
        connect(toggle, &QCheckBox::toggled, this, &FinishingDialog::summarize);
        return toggle;
    };
    grade = section("Look and color", "finishingGrade", gradeText);
    scope = new QComboBox;
    scope->setObjectName("finishingScope");
    scope->setAccessibleName("Apply color to");
    scope->addItems({QString("Selected videos (%1)").arg(selected.size()),
                     QString("All videos (%1)").arg(all.size())});
    auto* target = new QHBoxLayout;
    target->addSpacing(25);
    target->addWidget(scope);
    target->addStretch();
    body->addLayout(target);
    mix = section("Master and track mix", "finishingMix", mixText);
    delivery = section("Quality Lab delivery", "finishingDelivery", deliveryText);
    expand = new QCheckBox("Show track and delivery details");
    expand->setObjectName("finishingDetails");
    body->addWidget(expand);
    details = caption({});
    details->setObjectName("finishingExact");
    details->setContentsMargins(25, 0, 3, 0);
    body->addWidget(details);
    connect(expand, &QCheckBox::toggled, this, [this](bool checked) {
        summarize();
        if (!checked) return;
        QTimer::singleShot(0, this, [this] {
            auto* scroll = findChild<QScrollArea*>("editorViewport");
            if (!scroll || !details->isVisible()) return;
            if (details->height() + 36 <= scroll->viewport()->height())
                scroll->ensureWidgetVisible(details, 0, 12);
            else scroll->ensureWidgetVisible(expand, 0, 45);
        });
    });
    body->addWidget(caption("Trims, animation, clip gain and clip effects stay intact. Paths, custom models and the export range stay local."));
    body->addStretch();

    message = caption({});
    message->setObjectName("finishingSummary");
    viewport.frame->addWidget(message);
    auto* actions = new QDialogButtonBox(QDialogButtonBox::Cancel);
    apply = actions->addButton("Apply", QDialogButtonBox::AcceptRole);
    apply->setObjectName("finishingApply");
    apply->setDefault(true);
    viewport.frame->addWidget(actions);
    connect(actions, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(actions, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(presets, &QComboBox::currentIndexChanged, this, &FinishingDialog::showPreset);
    connect(scope, &QComboBox::currentIndexChanged, this, &FinishingDialog::summarize);
    connect(save, &QPushButton::clicked, this, &FinishingDialog::saveAs);
    reload();
}

QJsonObject FinishingDialog::selectedPreset() const
{
    auto result = presets->currentData().toJsonObject();
    if (!grade->isChecked()) result.remove("grade");
    if (!mix->isChecked()) result.remove("mix");
    if (!delivery->isChecked()) result.remove("delivery");
    return result;
}

QSet<int> FinishingDialog::targets() const
{
    return grade->isChecked() ? (scope->currentIndex() ? all : selected) : QSet<int>{};
}

void FinishingDialog::reload(const QString& saved)
{
    const QSignalBlocker blocker(presets);
    presets->clear();
    presets->addItem(sourceName, current);
    presets->setItemData(0, sourceName, Qt::ToolTipRole);
    if (!embedded.isEmpty())
        presets->addItem("Project delivery · " + embedded.value("name").toString(), embedded);
    firstNamed = presets->count();
    int unreadable = 0;
    for (const auto& preset : Finishing::library(unreadable)) {
        const auto name = preset.value("name").toString();
        presets->addItem(name, preset);
        if (name == saved) presets->setCurrentIndex(presets->count() - 1);
    }
    showPreset();
    if (unreadable) message->setText(QString("Skipped %1 unreadable saved preset(s).").arg(unreadable));
}

void FinishingDialog::showPreset()
{
    const auto preset = presets->currentData().toJsonObject();
    const auto set = [&](QCheckBox* toggle, QLabel* label, const QString& description, const QString& missing) {
        const QSignalBlocker guard(toggle);
        toggle->setEnabled(!description.isEmpty());
        toggle->setChecked(!description.isEmpty());
        label->setText(description.isEmpty() ? missing : description);
    };
    set(grade, gradeText, describeGrade(preset.value("grade").toObject()),
        presets->currentIndex() ? "Color was not included." : "Select a video first to save its color settings.");
    set(mix, mixText, describeMix(preset.value("mix").toObject(), tracks), "Mix was not included.");
    set(delivery, deliveryText, describeDelivery(preset.value("delivery").toObject()), "Delivery was not included.");
    remove->setEnabled(presets->currentIndex() >= firstNamed);
    summarize();
}

void FinishingDialog::summarize()
{
    scope->setEnabled(grade->isChecked());
    gradeText->setEnabled(grade->isChecked());
    mixText->setEnabled(mix->isChecked());
    deliveryText->setEnabled(delivery->isChecked());
    expand->setEnabled(mix->isChecked() || delivery->isChecked());
    const bool expanded = expand->isChecked() && expand->isEnabled();
    details->setVisible(expanded);
    if (expanded) details->setText(exactSettings(selectedPreset(), tracks));
    const auto count = targets().size();
    const bool any = grade->isChecked() || mix->isChecked() || delivery->isChecked();
    const bool ready = any && (!grade->isChecked() || count);
    save->setEnabled(any);
    exportFile->setEnabled(any);
    apply->setEnabled(ready);
    if (!any) message->setText("Choose at least one section.");
    else if (!ready) message->setText("Choose All videos or clear Look and color.");
    else {
        QStringList parts;
        if (grade->isChecked()) parts += count == 1 ? "1 video" : QString("%1 videos").arg(count);
        if (mix->isChecked()) parts += "project mix";
        if (delivery->isChecked()) parts += "project delivery";
        message->setText("Apply to " + parts.join("  ·  ") + "    —    Undo in one step");
    }
}

void FinishingDialog::saveAs()
{
    bool ok = false;
    const auto name = QInputDialog::getText(this, "Save finishing preset", "New preset name",
                                            QLineEdit::Normal, {}, &ok).trimmed();
    if (!ok) return;
    auto preset = selectedPreset();
    preset.insert("name", name);
    QString error;
    if (!Finishing::saveNamed(preset, error)) { message->setText(error); return; }
    reload(name);
    message->setText("Saved “" + name + "” to your finishing presets.");
}

void FinishingDialog::importPreset()
{
    const auto path = QFileDialog::getOpenFileName(this, "Import finishing preset", {},
                                                   "CAI finishing presets (*.cazyfinish)");
    if (path.isEmpty()) return;
    QJsonObject preset;
    QString error;
    if (!Finishing::loadFile(path, preset, error)) { message->setText(error); return; }
    bool ok = false;
    const auto name = QInputDialog::getText(this, "Import finishing preset", "Save as",
        QLineEdit::Normal, preset.value("name").toString(), &ok).trimmed();
    if (!ok) return;
    preset.insert("name", name);
    if (!Finishing::saveNamed(preset, error)) { message->setText(error); return; }
    reload(name);
    message->setText("Imported “" + name + "”. Check its settings before applying.");
}

void FinishingDialog::exportPreset()
{
    auto path = QFileDialog::getSaveFileName(this, "Export finishing preset", "Finishing preset.cazyfinish",
                                            "CAI finishing presets (*.cazyfinish)");
    if (path.isEmpty()) return;
    if (!path.endsWith(".cazyfinish", Qt::CaseInsensitive)) path.append(".cazyfinish");
    QString error;
    if (!Finishing::writeFile(path, selectedPreset(), error)) { message->setText(error); return; }
    message->setText("Exported the checked sections.");
}

void FinishingDialog::deletePreset()
{
    if (presets->currentIndex() < firstNamed) return;
    const auto preset = presets->currentData().toJsonObject();
    const auto question = "Delete “" + preset.value("name").toString()
        + "” from your preset library? Your saved projects will keep their settings.";
    if (QMessageBox::question(this, "Delete finishing preset", question,
                               QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    QString error;
    if (!Finishing::removeNamed(preset, error)) { message->setText(error); return; }
    reload();
    message->setText("Removed the library preset.");
}

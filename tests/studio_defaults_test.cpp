#include "director_chat.h"
#include "ollama_request.h"
#include "mmd_dialog.h"
#include "montage_dialog.h"
#include "motion_studio.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <cstdio>

namespace {
#define CHECK_STUDIO(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "Studio defaults regression at line %d: %s\n", __LINE__, #expr); \
    return false; } } while (false)

QPushButton* action(QWidget& panel, const QString& text)
{
    for (auto* button : panel.findChildren<QPushButton*>())
        if (button->text() == text) return button;
    return nullptr;
}

bool directorOptions()
{
    const auto tag=[](const char* name,int size,const char* family) {
        return QJsonObject{{"name",name},{"size",size},{"details",QJsonObject{{"family",family}}}};
    };
    const auto encoder=tag("all-minilm:latest",40,"bert");
    const auto ocr=tag("glm-ocr:q8_0",100,"glm4");
    const auto writer=tag("local:small",500,"llama");
    auto remote=tag("remote-test",80,"llama");
    remote.insert("remote_host","example.invalid");
    auto embedding=tag("other",60,"unknown");
    embedding.insert("capabilities",QJsonArray{"embedding"});
    QJsonArray entries{encoder,ocr,remote,embedding};
    CHECK_STUDIO(cazyWriterChoice(entries).isEmpty());
    CHECK_STUDIO(!cazyLocalWriter(encoder) && !cazyLocalWriter(remote) && !cazyLocalWriter(embedding));
    entries.append(writer);
    CHECK_STUDIO(cazyWriterChoice(entries)=="local:small");
    CHECK_STUDIO(cazyWriterChoice(entries,"all-minilm:latest").isEmpty());
    entries.append(tag("qwen2.5-coder:7b",800,"qwen2"));
    CHECK_STUDIO(cazyWriterChoice(entries)=="qwen2.5-coder:7b");
    CHECK_STUDIO(cazyWriterChoice(entries,"local:small")=="local:small");
    QSettings store;
    store.setValue("director/visionQuality", 3);
    store.setValue("director/automaticConfirmedRamps", true);
    DirectorChat chat;
    auto* models = chat.findChild<QComboBox*>("directorModel");
    auto* reset = chat.findChild<QPushButton*>("directorResetDefaults");
    auto* transcript = chat.findChild<QTextBrowser*>();
    QPlainTextEdit *prompt = nullptr, *proposal = nullptr;
    for (auto* field : chat.findChildren<QPlainTextEdit*>())
        (field->isReadOnly() ? proposal : prompt) = field;
    CHECK_STUDIO(reset && prompt && proposal && models && transcript && chat.visionQuality() == 3);
    models->addItem("Test model", "local-model");
    models->setItemData(1, 11436, Qt::UserRole + 1);
    models->setCurrentIndex(1);
    models->activated(1);
    chat.showHistory({{"user", "Preserve my chat", {"original.mp4"}}});
    chat.setProposal({QJsonObject{{"tool", "cut"}}}, "Pending edit");
    prompt->setPlainText("Keep my draft");
    chat.setBusy(true);
    CHECK_STUDIO(!reset->isEnabled() && !chat.resetToDefaults() && chat.selectedPort() == 11436);
    chat.setBusy(false);
    reset->click();
    CHECK_STUDIO(chat.selectedModel().isEmpty() && chat.selectedPort() == 0 && chat.visionQuality() == 1);
    CHECK_STUDIO(!store.contains("director/model") && !store.contains("director/port")
                 && !store.contains("director/visionQuality") && store.value("director/automaticConfirmedRamps").toBool());
    CHECK_STUDIO(proposal->toPlainText().contains("Pending edit") && prompt->toPlainText() == "Keep my draft"
                 && transcript->toPlainText().contains("Preserve my chat"));
    return true;
}

bool motionOptions()
{
    MotionStudio studio(nullptr);
    auto* reset = studio.findChild<QPushButton*>("motionResetDefaults");
    auto* mode = studio.findChild<QComboBox*>("characterReplacementMode");
    auto* map = studio.findChild<QLineEdit*>("motionBoneMap");
    auto* tracks = studio.findChild<QTableWidget*>();
    CHECK_STUDIO(reset && mode && map && tracks);
    mode->setCurrentIndex(1);
    map->setText("chosen.json");
    auto* rig = new QComboBox;
    rig->addItems({"None", "Selected rig"});
    rig->setCurrentIndex(1);
    tracks->setRowCount(1);
    tracks->setCellWidget(0, 2, rig);
    QHash<QSpinBox*, int> numbers;
    QHash<QCheckBox*, bool> switches;
    for (auto* field : studio.findChildren<QSpinBox*>()) {
        numbers.insert(field, field->value());
        field->setValue(field->maximum());
    }
    for (auto* box : studio.findChildren<QCheckBox*>()) {
        switches.insert(box, box->isChecked());
        box->toggle();
    }
    CHECK_STUDIO(numbers.size() == 3 && switches.size() == 4);
    reset->click();
    for (auto* field : numbers.keys()) CHECK_STUDIO(field->value() == numbers.value(field));
    for (auto* box : switches.keys()) CHECK_STUDIO(box->isChecked() == switches.value(box));
    CHECK_STUDIO(mode->currentIndex() == 1 && map->text() == "chosen.json"
                 && tracks->cellWidget(0, 2) == rig && rig->currentIndex() == 1);
    return true;
}

bool montageOptions(const QTemporaryDir& dir)
{
    QFile dna(dir.filePath("manual.json"));
    CHECK_STUDIO(dna.open(QIODevice::WriteOnly));
    dna.write(R"({"format":"cazy-edit-dna","version":1,"shots":[{"start":0,"end":1}]})");
    dna.close();
    const auto still = dir.filePath("replacement.png");
    QImage image(16, 16, QImage::Format_RGB32);
    image.fill(Qt::blue);
    CHECK_STUDIO(image.save(still));
    MontageDialog panel;
    panel.seed("Creative and aggressive", {still, dna.fileName()});
    auto* reset = panel.findChild<QPushButton*>("montageResetDefaults");
    auto* build = action(panel, "Build montage");
    QTableWidget* shots = nullptr;
    for (auto* table : panel.findChildren<QTableWidget*>())
        if (table->columnCount() == 8) shots = table;
    CHECK_STUDIO(reset && build && shots && shots->rowCount() == 1);
    shots->item(0, 7)->setToolTip(still);
    shots->item(0, 6)->setText("0.25");
    shots->item(0, 2)->setText("wipeleft");
    for (auto* field : panel.findChildren<QSpinBox*>()) field->setValue(field->maximum());
    for (auto* box : panel.findChildren<QCheckBox*>()) box->setChecked(false);
    reset->click();
    QJsonObject result;
    QObject::connect(&panel, &MontageDialog::runRequested, [&](const QJsonObject& request) { result = request; });
    build->click();
    CHECK_STUDIO(!reset->isEnabled() && result.value("mode") == "Faithful" && result.value("intensity").toDouble() == 1.);
    CHECK_STUDIO(result.value("iterations").toInt() == 2 && result.value("threshold").toDouble() == .88
                 && result.value("creativity").toDouble(-1.) == 0.);
    for (const auto* key : {"motion", "fx", "grade", "typography", "ocr"}) CHECK_STUDIO(result.value(key).toBool());
    const auto pick = result.value("overrides").toObject().value("0").toObject();
    CHECK_STUDIO(result.value("prompt") == "Creative and aggressive" && pick.value("path") == still
                 && pick.value("start").toDouble() == .25);
    CHECK_STUDIO(result.value("dna").toObject().value("shots").toArray().at(0).toObject().value("transition") == "wipeleft");
    panel.completed(false, "Stopped after capturing the request.");
    CHECK_STUDIO(reset->isEnabled());
    return true;
}

bool mmdOptions(const QTemporaryDir& dir)
{
    QSettings store;
    const auto video = dir.filePath("reference.mp4");
    store.setValue("mmd/reference", video);
    store.setValue("mmd/model", dir.filePath("rig.pmx"));
    store.setValue("mmd/addon", dir.path());
    store.setValue("mmd/useVideo", true);
    MmdDialog panel;
    // Exercise the submit boundary without launching Blender or playing any media.
    for (const auto* key : {"mmd/reference", "mmd/model"}) {
        QFile file(store.value(key).toString());
        CHECK_STUDIO(file.open(QIODevice::WriteOnly));
    }
    auto* reset = panel.findChild<QPushButton*>("mmdResetDefaults");
    auto* build = action(panel, "Build Blender scene");
    auto* review = action(panel, "Review reference poses");
    auto* start = panel.findChild<QDoubleSpinBox*>("mmdShotStart");
    auto* length = panel.findChild<QDoubleSpinBox*>("mmdShotLength");
    auto* duration = panel.findChild<QDoubleSpinBox*>("mmdDuration");
    auto* smooth = panel.findChild<QSlider*>("mmdSmoothing");
    auto* samples = panel.findChild<QSpinBox*>();
    CHECK_STUDIO(reset && build && review && start && length && duration && smooth && samples);
    start->setValue(2.);
    length->setValue(3.);
    duration->setValue(4.);
    samples->setValue(120);
    smooth->setValue(99);
    for (auto* box : panel.findChildren<QComboBox*>()) box->setCurrentIndex(1);
    for (auto* box : panel.findChildren<QCheckBox*>()) box->toggle();
    QJsonObject result;
    QObject::connect(&panel, &MmdDialog::runRequested, [&](const QJsonObject& request) { result = request; });
    build->click();
    CHECK_STUDIO(!reset->isEnabled() && result.value("samples").toInt() == 120);
    reset->click();
    CHECK_STUDIO(samples->value() == 120);
    panel.completed(false, {});
    reset->click();
    review->click();
    CHECK_STUDIO(result.value("reviewOnly").toBool() && result.value("reviewModel") == "lightweight");
    panel.completed(false, {});
    build->click();
    CHECK_STUDIO(result.value("fps").toInt() == 60 && result.value("width").toInt() == 1920
                 && result.value("height").toInt() == 1080 && result.value("samples").toInt() == 16);
    CHECK_STUDIO(result.value("reference") == video && result.value("addon") == dir.path()
                 && store.value("mmd/useVideo").toBool()
                 && result.value("reviewStart").toDouble() == 2. && result.value("reviewLength").toDouble() == 3.
                 && result.value("duration").toDouble() == 4. && result.value("captureRange").toBool());
    CHECK_STUDIO(!result.value("transparent").toBool(true) && result.value("smooth").toDouble() == .45);
    for (const auto* key : {"physics", "toon", "blur", "feet", "expression"}) CHECK_STUDIO(result.value(key).toBool());
    return true;
}
}

int verifyStudioDefaults()
{
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) return 1;
    QApplication::setOrganizationName("StudioDefaultsTest");
    QApplication::setApplicationName("StudioDefaultsTest");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, sandbox.path());
    QSettings().setValue("storage/primary", sandbox.path());
    return directorOptions() && motionOptions() && montageOptions(sandbox) && mmdOptions(sandbox) ? 0 : 1;
}

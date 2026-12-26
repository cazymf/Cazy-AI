#include "quality_lab.h"
#include "studio_fx.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDebug>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QMetaProperty>
#include <QProcess>
#include <QScopeGuard>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#define CHECK_PRESET(test) do { if (!(test)) { \
    qWarning().noquote() << "Quality Lab preset regression" << __LINE__ << #test << message(); \
    return 1; } } while (false)

namespace {
int verifyRecipeReset(const QTemporaryDir& scratch)
{
    QSettings store;
    constexpr auto last = "qualityLab/lastRecipe";
    constexpr auto named = "qualityLab/presets/54657374";
    const QJsonObject custom{
        {"preset", "Ultra"}, {"resolution", "4K Landscape"}, {"fit", "Fit / black bars"},
        {"fps", 120}, {"encoder", "CPU x264"}, {"quality", "Maximum"},
        {"frame_method", "RIFE AI"}, {"motion_blur_mode", "Adaptive temporal smoothing"},
        {"motion_blur", 3}, {"fluid_shutter", 360}, {"fluid_gpu_quality", "Maximum"},
        {"fluid_scene_guard", "Off"}, {"upscale", "Real-ESRGAN Anime"}, {"ai_speed", "Every output frame"},
        {"denoise", 3}, {"sharpen", 55}, {"contrast", 120}, {"saturation", 145},
        {"restoration_model", "RealBasicVSR"}, {"restoration_repo", "repo"}, {"restoration_python", "runtime"},
        {"restoration_weights", "weights"}, {"customScratch", scratch.path()}
    };
    // Compare all edited controls to an actual first launch, not a second
    // hand-maintained table of defaults.
    const auto values = [&](const QualityLab& lab) {
        QVariantMap result;
        for (auto it = custom.constBegin(); it != custom.constEnd(); ++it)
            if (auto* w = lab.findChild<QWidget*>("qualityLab_" + it.key()))
                result.insert(it.key(), w->metaObject()->userProperty().read(w));
        return result;
    };
    const auto defaults = values(QualityLab{});
    const auto saved = QJsonDocument(custom).toJson();
    const auto output = scratch.filePath("existing-export.mp4");
    QFile file(output);
    if (!file.open(QIODevice::WriteOnly) || file.write("retain") != 6) return 1;
    file.close();
    store.setValue(named, saved);
    store.setValue(last, saved);
    store.setValue("qualityLab/lastOutput", output);
    QualityLab lab;
    const auto message = [] { return QString("Reset to defaults"); };
    auto* reset = lab.findChild<QPushButton*>("qualityResetDefaults");
    auto* open = lab.findChild<QPushButton*>("qualityOpenOutput");
    auto* enabled = lab.findChild<QCheckBox*>("qualityEditorEffects");
    auto* start = lab.findChild<QDoubleSpinBox*>("qualityLab_start");
    auto* duration = lab.findChild<QDoubleSpinBox*>("qualityLab_duration");
    CHECK_PRESET(reset && reset->isEnabled() && open && enabled && start && duration);
    const auto before = values(lab);
    CHECK_PRESET(defaults.size() == custom.size());
    for (auto it = defaults.cbegin(); it != defaults.cend(); ++it)
        CHECK_PRESET(it.value().isValid() && before.value(it.key()) != it.value());
    lab.setEditorEffectsProvider([] { return QJsonArray{}; });
    enabled->setChecked(true);
    start->setValue(.25);
    duration->setValue(2.5);
    reset->click();
    CHECK_PRESET(values(lab) == defaults && !enabled->isChecked() && open->isEnabled());
    CHECK_PRESET(start->value() == .25 && duration->value() == 2.5);
    // An earlier edit must not put the deleted recipe back after the debounce.
    QEventLoop pending;
    QTimer::singleShot(500, &pending, &QEventLoop::quit);
    pending.exec();
    CHECK_PRESET(!store.contains(last) && store.value(named).toByteArray() == saved);
    CHECK_PRESET(store.value("storage/primary").toString() == scratch.path());
    CHECK_PRESET(store.value("qualityLab/lastOutput").toString() == output);
    CHECK_PRESET(file.open(QIODevice::ReadOnly) && file.readAll() == "retain");
    CHECK_PRESET(values(QualityLab{}) == defaults);
    return 0;
}
}

int verifyQualityPresets()
{
    QTemporaryDir scratch;
    if (!scratch.isValid()) return 1;
    QCoreApplication::setOrganizationName("CazyQualityPresetTest");
    QCoreApplication::setApplicationName("CazyQualityPresetTest");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, scratch.path());
    QSettings().setValue("storage/primary", scratch.path());
    QSettings().setValue("storage/reserveBytes", 0);
    if (verifyRecipeReset(scratch)) return 1;
    const auto python = studioPython();
    if (python.isEmpty()) return 77;
#ifdef Q_OS_WIN
    // The managed fallback must run the actual bundled worker with only
    // Python's standard library. No package manager or network access.
    const auto managed = scratch.filePath("Dependencies/VectorMotion");
    QProcess venv;
    venv.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
    venv.start(python, {"-I", "-B", "-m", "venv", "--copies", "--without-pip", managed});
    if (!venv.waitForFinished(20000) || venv.exitCode() != 0) {
        qWarning() << "Could not prepare isolated Python runtime" << venv.readAllStandardError();
        return 1;
    }
    const auto launcher = managed + "/Scripts/python.exe";
    if (studioPython() != python || studioMotionPython() != launcher) return 2;
    QFile alias(scratch.filePath("python.exe"));
    if (!alias.open(QFile::WriteOnly)) return 3;
    alias.close();
    const auto previousPath = qgetenv("PATH");
    const auto restore = qScopeGuard([&] { qputenv("PATH", previousPath); });
    qputenv("PATH", scratch.path().toLocal8Bit() + ";" + previousPath);
    if (studioPython() != python) return 4;
    qputenv("PATH", scratch.path().toLocal8Bit() + ";.;.\\relative");
    if (studioPython() != launcher) return 5;
    if (!QFile::rename(launcher, launcher + ".tmp") || !studioPython().isEmpty()
        || !QFile::rename(launcher + ".tmp", launcher)) return 6;
#endif

    int rate = 60, masters = 0, contracts = 0;
    const auto prepare = [&](auto done) {
        ++masters;
        done(false, "Test timeline has no media.");
    };
    const auto describe = [&] { return QString("%1 fps timeline").arg(rate); };
    const auto contract = [&] { ++contracts; return QJsonObject{}; };
    QualityLab lab;
    lab.setTimelineProvider(prepare, describe, contract, [&] { return rate; });
    const auto* status = lab.findChild<QLabel*>("qualityLabStatus");
    const auto message = [&] { return status ? status->text() : QString("Missing status"); };
    const auto field = [&](const QString& key) { return lab.findChild<QComboBox*>("qualityLab_" + key); };
    auto* preset = field("preset");
    auto* lock = lab.findChild<QCheckBox*>("qualityPreserveCanvas");
    auto* saturation = lab.findChild<QSpinBox*>("qualityLab_saturation");
    auto* contrast = lab.findChild<QSpinBox*>("qualityLab_contrast");
    auto* inspect = lab.findChild<QPushButton*>("qualityInspector");
    auto* tabs = lab.findChild<QTabWidget*>("qualityTabs");
    auto* reset = lab.findChild<QPushButton*>("qualityResetDefaults");
    auto* scope = lab.findChild<QComboBox*>("qualityTimelineScope");
    CHECK_PRESET(reset && scope);
    CHECK_PRESET(status && preset && lock && saturation && contrast && inspect && tabs && tabs->count() == 4);
    CHECK_PRESET(field("fps") && field("resolution") && field("quality") && field("fit") && field("frame_method"));
    CHECK_PRESET(contrast->value() == 100 && saturation->value() == 100);
    const auto choose = [&](const QString& name) {
        preset->setCurrentText(name);
        preset->activated(preset->currentIndex());
    };
    const auto wait = [&] {
        QElapsedTimer timer;
        timer.start();
        while (lab.busy() && timer.elapsed() < 15000) {
            QApplication::processEvents();
            QThread::msleep(2);
        }
        return !lab.busy();
    };

    // Cold lookup uses the packaged worker. The real timeline provider is
    // intentionally unavailable, so a hidden master render cannot pass.
    choose("Ultra");
    CHECK_PRESET(lab.busy() && !reset->isEnabled() && !lab.resetToDefaults());
    CHECK_PRESET(wait() && !masters && !contracts && preset->currentText() == "Ultra");
    CHECK_PRESET(field("quality")->currentText() == "Maximum" && field("fps")->currentText() == "Source");
    CHECK_PRESET(lock->isChecked() && field("resolution")->currentText() == "Source"
                 && field("fit")->currentText() == "Fit / black bars");
    lock->setChecked(false);
    choose("TikTok Master");
    CHECK_PRESET(!lab.busy() && field("resolution")->currentText() == "1080p TikTok 9:16");
    CHECK_PRESET(field("fps")->currentText() == "60" && saturation->value() == 108);
    choose("Smooth");
    CHECK_PRESET(!lab.busy() && field("fps")->currentText() == "120"
                 && field("frame_method")->currentText() == "Optical Flow");

    // The nonmodal editor may change project FPS before a lookup completes.
    // A stale result must leave all edited values and the old name intact.
    saturation->setValue(117);
    rate = 24;
    choose("Clean");
    rate = 120;
    CHECK_PRESET(wait() && preset->currentText() == "Smooth" && saturation->value() == 117);
    choose("Smooth");
    CHECK_PRESET(wait() && field("fps")->currentText() == "Source"
                 && field("frame_method")->currentText() == "Native / Duplicate");
    choose("Clean");
    CHECK_PRESET(!lab.busy() && saturation->value() == 100 && !masters && !contracts);

    scope->setCurrentIndex(1);
    choose("TikTok Master");
    CHECK_PRESET(!lock->isChecked() && saturation->value() == 108);
    reset->click();
    CHECK_PRESET(lock->isChecked() && !field("resolution")->isEnabled() && !field("fit")->isEnabled());
    CHECK_PRESET(field("resolution")->currentText() == "Source" && field("fps")->currentText() == "Source");
    CHECK_PRESET(saturation->value() == 100 && contrast->value() == 100 && lab.timelineScope() == 1);
    CHECK_PRESET(!masters && !contracts && !lab.busy() && !QSettings().contains("qualityLab/lastRecipe"));

    // Check the interactive selection order, separately from the worker's
    // compatibility path for recipes saved by an older installation.
    auto* motion = field("motion_blur_mode");
    auto* hint = lab.findChild<QLabel*>("qualityRecipeHint");
    CHECK_PRESET(motion && hint && field("upscale") && field("fluid_shutter") && field("fluid_gpu_quality"));
    motion->setCurrentText("Cazy Fluid Motion / RIFE GPU");
    field("frame_method")->setCurrentText("RIFE AI");
    CHECK_PRESET(motion->currentText() == "Temporal mix" && field("frame_method")->currentText() == "RIFE AI");
    motion->setCurrentText("Cazy Fluid Motion / RIFE GPU");
    CHECK_PRESET(field("frame_method")->currentText() == "Native / Duplicate"
                 && field("upscale")->currentText() == "Lanczos");
    rate = 240;
    field("fps")->setCurrentText("30");
    field("fluid_gpu_quality")->setCurrentText("Maximum");
    field("fluid_shutter")->setCurrentText("360");
    CHECK_PRESET(!hint->text().contains("exceeds 16 samples")); // exactly 16
    rate = 12;
    field("fps")->setCurrentText("Source");
    motion->setCurrentText("Cazy Fluid Motion / Optical Flow");
    CHECK_PRESET(hint->text().contains("exceeds 16 samples"));
    field("fluid_shutter")->setCurrentText("180");
    CHECK_PRESET(!hint->text().contains("exceeds 16 samples"));
    rate = 120;
    reset->click();

    // A bad scratch folder or impossible temporal rate must fail before
    // timeline preparation, a destination write, or a media-tool launch.
    for (const auto& failure : {QString("scratch folder"), QString("output rate")}) {
        QualityLab validation;
        validation.setTimelineProvider(prepare, describe, contract, [] { return 24; });
        QJsonObject config{{"fps", 60}, {"motion_blur_mode", "Cazy Fluid Motion / RIFE GPU"}};
        if (failure == "scratch folder")
            config = {{"customScratch", scratch.filePath("missing scratch")}};
        const auto output = scratch.filePath("missing folder/output.mp4");
        int callbacks = 0;
        QString reason;
        validation.renderTimelineMaster(scratch.filePath("input.mp4"), output, config, [&](bool ok, const QString& detail) {
            ++callbacks;
            if (!ok) reason = detail;
        });
        CHECK_PRESET(!validation.busy() && callbacks == 1 && reason.contains(failure));
        CHECK_PRESET(!masters && !contracts && !QFileInfo::exists(scratch.filePath("missing folder")));
    }

    // Operations that inspect actual frames, and legacy providers lacking a
    // rate, must retain full preparation and report the provider's failure.
    inspect->click();
    CHECK_PRESET(masters == 1 && contracts == 1 && message() == "Test timeline has no media.");
    lab.setTimelineProvider(prepare, describe, contract);
    choose("Ultra");
    CHECK_PRESET(masters == 2 && contracts == 2 && message() == "Test timeline has no media.");
    return 0;
}

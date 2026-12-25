#include "quality_lab.h"
#include "studio_fx.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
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

    // Operations that inspect actual frames, and legacy providers lacking a
    // rate, must retain full preparation and report the provider's failure.
    inspect->click();
    CHECK_PRESET(masters == 1 && contracts == 1 && message() == "Test timeline has no media.");
    lab.setTimelineProvider(prepare, describe, contract);
    choose("Ultra");
    CHECK_PRESET(masters == 2 && contracts == 2 && message() == "Test timeline has no media.");
    return 0;
}

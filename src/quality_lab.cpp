#include "quality_lab.h"
#include "editor_viewport.h"
#include "render_complete_dialog.h"
#include "storage_paths.h"
#include "video_export.h"

#include <QComboBox>
#include <QDebug>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QSlider>
#include <QPainter>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QVBoxLayout>
#include <utility>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
bool motionConflict(const QJsonObject& values)
{
    return values.value("motion_blur_mode").toString().startsWith("Cazy Fluid Motion")
        && (values.value("frame_method").toString("Native / Duplicate") != "Native / Duplicate"
            || values.value("upscale").toString("Lanczos") != "Lanczos");
}

QString prepareOutput(const QString& destination, const QString& source)
{
    const QFileInfo target(destination);
    if (destination.trimmed().isEmpty() || target.fileName().isEmpty() || target.isDir())
        return "Choose a file name for the Quality Lab export.";
    if (!source.isEmpty() && target == QFileInfo(source))
        return "Choose an output different from the source video.";
    if (target.exists() && (!target.isFile() || !target.isWritable()))
        return "Choose a writable output file. Cannot replace " + QDir::toNativeSeparators(destination);

    const auto folder = target.absolutePath();
    if (!QDir().mkpath(folder))
        return "Could not create the export folder " + QDir::toNativeSeparators(folder);
    // Check actual create permission without opening the user's destination for writing.
    QTemporaryFile probe(QDir(folder).filePath(".cazy-quality-check-XXXXXX.mp4"));
    if (!probe.open())
        return "Cannot write to " + QDir::toNativeSeparators(folder) + ". " + probe.errorString();
    return {};
}

QString workerDirectory()
{
    const auto scratch = cazyTempDirectory();
    return QDir(scratch.isEmpty() ? QDir::tempPath() : scratch).filePath("cazy-quality-worker-XXXXXX");
}

QString legacyFFmpeg()
{
    const auto primary = cazyStorageConfig().primary;
    const auto own = QDir(primary).filePath("Dependencies/QualityLab/ffmpeg-win-x86_64-v7.1.exe");
    const auto studio = QDir(qEnvironmentVariable("LOCALAPPDATA"))
        .filePath("CazyStudio/ffmpeg-compat/ffmpeg-win-x86_64-v7.1.exe");
    for (const auto& path : {own, studio})
        if (QDir::isAbsolutePath(path) && QFileInfo(path).isFile())
            return path;
    return {};
}

QJsonObject managedRealBasicVsr(const CazyStorageConfig& storage)
{
    if (!QDir::isAbsolutePath(storage.primary) || !QDir::isAbsolutePath(storage.secondary))
        return {};
    const QDir dependencies(QDir(storage.primary).filePath("Dependencies/QualityLab"));
    const auto repo = dependencies.filePath("RealBasicVSR");
    const auto python = dependencies.filePath("RealBasicVSRPython/Scripts/python.exe");
    const auto weights = QDir(storage.secondary).filePath("ModelLibrary/QualityLab/RealBasicVSR/RealBasicVSR.pth");
    if (!QFileInfo(QDir(repo).filePath("inference_realbasicvsr.py")).isFile()
        || !QFileInfo(python).isFile() || !QFileInfo(weights).isFile())
        return {};
    return {{"restoration_repo", repo}, {"restoration_python", python}, {"restoration_weights", weights}};
}
}

QualityLab::QualityLab(QWidget* parent) : QDialog(parent), workspace(workerDirectory())
{
    setWindowTitle("Quality Lab");
    EditorViewport::fit(this, {870, 760});
    auto* layout = new QVBoxLayout(this);
    controls = new QWidget(this);
    auto* options = new QVBoxLayout(controls);
    auto* open = new QPushButton("Choose source video…", controls);
    open->setObjectName("qualityLabSource");
    options->addWidget(open);
    media = new QLabel("Choose a video to see its source dimensions and frame rate.", controls);
    media->setWordWrap(true);
    media->setTextFormat(Qt::PlainText);
    options->addWidget(media);
    scope = new QComboBox(controls);
    scope->setObjectName("qualityTimelineScope");
    scope->addItems({"Entire edited timeline", "Marked timeline range", "Selected clip time span"});
    scope->hide();
    options->addWidget(scope);
    connect(scope, &QComboBox::currentIndexChanged, this, [this] {
        if (describeTimeline) media->setText(describeTimeline());
    });
    preserveCanvas = new QCheckBox("Preserve edited canvas (no second crop or resize)", controls);
    preserveCanvas->setChecked(true);
    preserveCanvas->hide();
    options->addWidget(preserveCanvas);
    auto* container = new QWidget(controls);
    auto* form = new QFormLayout(container);
    auto* scroll = new QScrollArea(controls);
    scroll->setWidgetResizable(true);
    scroll->setWidget(container);
    options->addWidget(scroll, 1);
    const auto combo = [this, form, container](const QString& caption, const QString& key, const QStringList& list) {
        auto* box = new QComboBox(container);
        box->setObjectName("qualityLab_" + key);
        box->addItems(list);
        fields.insert(key, box);
        form->addRow(caption, box);
        return box;
    };
    const auto integer = [this, form, container](const QString& caption, const QString& key, int min, int max) {
        auto* spin = new QSpinBox(container);
        spin->setRange(min, max);
        fields.insert(key, spin);
        form->addRow(caption, spin);
    };
    const auto number = [this, form, container](const QString& caption, const QString& key) {
        auto* spin = new QDoubleSpinBox(container);
        spin->setRange(0, 86400);
        spin->setDecimals(3);
        spin->setSuffix(" s");
        fields.insert(key, spin);
        form->addRow(caption, spin);
    };
    const auto path = [this, form, container](const QString& caption, const QString& key, bool directory) {
        auto* row = new QWidget(container);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto* edit = new QLineEdit(row);
        auto* browse = new QPushButton("Browse…", row);
        rowLayout->addWidget(edit, 1);
        rowLayout->addWidget(browse);
        fields.insert(key, edit);
        form->addRow(caption, row);
        connect(browse, &QPushButton::clicked, row, [this, edit, directory] {
            const auto chosen = directory ? QFileDialog::getExistingDirectory(this, "Choose folder", edit->text())
                : QFileDialog::getOpenFileName(this, "Choose local file", edit->text());
            if (!chosen.isEmpty())
                edit->setText(chosen);
        });
    };

    auto* preset = combo("Quality preset", "preset", {"Clean", "Smooth", "Ultra", "TikTok Master"});
    preset->setCurrentText("TikTok Master");
    combo("Resolution", "resolution", {"Source", "1080p Landscape", "1440p Landscape", "4K Landscape",
        "1080p TikTok 9:16", "1440p Vertical 9:16", "4K Vertical 9:16"});
    combo("Output frame rate", "fps", {"Source", "30", "60", "120", "240"});
    combo("Frame generation", "frame_method", {"Native / Duplicate", "Optical Flow", "RIFE AI"});
    combo("Upscaling", "upscale", {"Lanczos", "Real-ESRGAN Anime", "Real-ESRGAN General"});
    combo("Frame fitting", "fit", {"Fill / crop", "Fit / black bars"});
    integer("Denoise", "denoise", 0, 3);
    integer("Sharpening", "sharpen", 0, 100);
    integer("Motion blur", "motion_blur", 0, 3);
    integer("Contrast (%)", "contrast", 80, 130);
    integer("Saturation (%)", "saturation", 80, 150);
    combo("Encoder", "encoder", {"Auto / NVIDIA NVENC", "CPU x264", "HEVC / NVIDIA NVENC", "AV1 / NVIDIA NVENC"});
    combo("Encoding quality", "quality", {"High", "Maximum", "Balanced"});
    combo("AI sampling", "ai_speed", {"Fast (30 FPS)", "Balanced (60 FPS)", "Every output frame"});
    combo("Temporal effect", "motion_blur_mode", {"Temporal mix", "Adaptive temporal smoothing",
        "Cazy Fluid Motion", "Cazy Fluid Motion / Optical Flow", "Cazy Fluid Motion / RIFE GPU"});
    combo("Virtual shutter", "fluid_shutter", {"90", "180", "270", "360"});
    combo("GPU motion quality", "fluid_gpu_quality", {"Fast", "Balanced", "Maximum"});
    combo("Scene-cut protection", "fluid_scene_guard", {"On", "Off"});
    combo("Restoration model", "restoration_model", {"Off", "RealBasicVSR", "EGVSR"});
    path("Restoration repository", "restoration_repo", true);
    path("Restoration weights", "restoration_weights", false);
    path("Restoration Python", "restoration_python", false);
    path("Scratch folder (optional)", "customScratch", true);
    number("Start", "start");
    number("Duration (0 = rest of source)", "duration");
    connect(preserveCanvas, &QCheckBox::toggled, this, [this](bool keep) {
        if (!timelineProvider) return;
        fields.value("resolution")->setEnabled(!keep);
        fields.value("fit")->setEnabled(!keep);
        if (keep) setSettings({{"resolution", "Source"}});
    });

    auto* actions = new QHBoxLayout;
    auto* savePreset = new QPushButton("Save preset…", controls);
    auto* loadPreset = new QPushButton("Load preset…", controls);
    auto* importPreset = new QPushButton("Import Studio presets…", controls);
    auto* preflight = new QPushButton("Check AI setup", controls);
    auto* setupAddons = new QPushButton("AI addons setup / repair…", controls);
    auto* recipeLabel = new QLabel(controls);
    recipeLabel->setWordWrap(true);
    recipeLabel->setTextFormat(Qt::PlainText);
    options->addWidget(recipeLabel);
    const auto updateRecipe = [this, recipeLabel] {
        const auto values = settings();
        recipeLabel->setText(QString("%1 · %2 FPS · %3 · %4 · %5\nAI sampling: %6 · Encoder: %7")
            .arg(values.value("resolution").toString())
            .arg(values.value("fps").toInt() ? QString::number(values.value("fps").toInt()) : QString("Source"))
            .arg(values.value("upscale").toString(), values.value("frame_method").toString(),
                values.value("motion_blur_mode").toString(), values.value("ai_speed").toString(),
                values.value("encoder").toString()));
    };
    auto* inspect = new QPushButton("Quality inspector", controls);
    auto* deletePreset = new QPushButton("Delete preset…", controls);
    openOutput = new QPushButton("Open last export", controls);
    auto* compare = new QPushButton("Compare stills", controls);
    auto* sample = new QPushButton("Render sample…", controls);
    auto* exportVideo = new QPushButton("Render video…", controls);
    exportVideo->setProperty("primary", true);
    auto* saved = new QHBoxLayout;
    for (auto* button : {savePreset, loadPreset, deletePreset, importPreset, preflight, inspect, setupAddons})
        saved->addWidget(button);
    for (auto* button : {compare, sample, exportVideo, openOutput})
        actions->addWidget(button);
    options->addLayout(saved);
    options->addLayout(actions);
    useEditorEffects = new QCheckBox("Apply the current project's Studio Visual FX", controls);
    useEditorEffects->hide();
    options->addWidget(useEditorEffects);
    useTimelineTrim = new QCheckBox("Use selected timeline clip trim", controls);
    useTimelineTrim->hide();
    options->addWidget(useTimelineTrim);
    connect(useTimelineTrim, &QCheckBox::toggled, this, [this](bool enabled) {
        setSettings({{"start", enabled ? timelineStart : 0.}, {"duration", enabled ? timelineDuration : 0.}});
    });
    layout->addWidget(controls, 1);
    status = new QLabel("Ready", this);
    status->setObjectName("qualityLabStatus");
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);
    progress = new QProgressBar(this);
    progress->setRange(0, 100);
    layout->addWidget(progress);
    timing = new QLabel(this);
    timing->setTextFormat(Qt::PlainText);
    timing->hide();
    layout->addWidget(timing);
    timingExpiry.setInterval(1000);
    connect(&timingExpiry, &QTimer::timeout, this, [this] {
        if (!isBusy() || !renderClock.isValid()) return;
        const auto elapsed = renderClock.elapsed() / 1000;
        const auto clock = QString("%1:%2:%3").arg(elapsed / 3600, 2, 10, QChar('0'))
            .arg(elapsed / 60 % 60, 2, 10, QChar('0')).arg(elapsed % 60, 2, 10, QChar('0'));
        const bool stale = lastProgressClock.isValid() && lastProgressClock.elapsed() > 30000;
        const auto eta = stale || remainingEstimate.isEmpty() ? QString("estimating…") : remainingEstimate;
        progress->setFormat(QString("%p% · ETA %1").arg(eta));
        timing->setText(QString("Elapsed %1 · ETA %2%3").arg(clock, eta,
            stale ? " · Waiting for next processing update" : ""));
        timing->show();
    });
    cancel = new QPushButton("Cancel processing", this);
    cancel->setEnabled(false);
    layout->addWidget(cancel);

#ifdef Q_OS_WIN
    worker.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* process) {
        process->flags |= CREATE_NO_WINDOW;
    });
#endif
    connect(open, &QPushButton::clicked, this, &QualityLab::chooseSource);
    connect(preflight, &QPushButton::clicked, this, [this] { start("preflight"); });
    connect(setupAddons, &QPushButton::clicked, this, [this] {
        bool accepted = false;
        const auto name = QInputDialog::getItem(this, "AI addons setup / repair", "Download official upstream package",
            {"RIFE", "RealESRGAN", "Both"}, 0, false, &accepted);
        if (!accepted) return;
        if (QMessageBox::question(this, "AI addons setup", "Download and install/repair " + name +
                " in the managed primary storage? RIFE is approximately 432 MB; Real-ESRGAN is 45 MB.") != QMessageBox::Yes)
            return;
        start("setup", name);
    });
    connect(inspect, &QPushButton::clicked, this, [this] { start("inspect"); });
    connect(deletePreset, &QPushButton::clicked, this, [this] {
        QSettings store;
        store.beginGroup("qualityLab/presets");
        QStringList names;
        for (const auto& key : store.childKeys())
            names.append(QString::fromUtf8(QByteArray::fromHex(key.toLatin1())));
        if (names.isEmpty()) { status->setText("No saved presets."); return; }
        bool accepted = false;
        const auto name = QInputDialog::getItem(this, "Delete preset", "Preset", names, 0, false, &accepted);
        if (accepted && QMessageBox::question(this, "Delete preset", "Delete " + name + "?") == QMessageBox::Yes)
            store.remove(QString::fromLatin1(name.toUtf8().toHex()));
    });
    connect(preset, &QComboBox::activated, this, [this] {
        if (!source.isEmpty() || timelineProvider)
            start("probe", {}, false, true);
        else
            hasRecipe = false;
    });
    connect(openOutput, &QPushButton::clicked, this, [this] {
        if (!QFileInfo(lastOutput).isFile() || !QDesktopServices::openUrl(QUrl::fromLocalFile(lastOutput)))
            status->setText("The last export could not be opened.");
    });
    connect(compare, &QPushButton::clicked, this, [this] { start("compare"); });
    connect(sample, &QPushButton::clicked, this, [this] { chooseDestination(true); });
    connect(exportVideo, &QPushButton::clicked, this, [this] { chooseDestination(false); });
    connect(cancel, &QPushButton::clicked, this, [this] {
        worker.write("cancel\n");
        status->setText("Cancelling Quality Lab processing…");
        timing->hide();
        cancel->setEnabled(false);
    });
    ramWatch.setInterval(250);
    connect(&worker, &QProcess::started, this, [this] {
        ramJob.attach(worker.processId());
        ramWatch.start();
    });
    connect(&ramWatch, &QTimer::timeout, this, [this] {
        if (!isBusy() || !ramFailure.isEmpty()) return;
        const auto reason = CazyRam::pressure();
        if (reason.isEmpty()) return;
        ramFailure = reason;
        ramWatch.stop();
        status->setText(ramFailure);
        cancel->setEnabled(false);
        ramJob.close();
        worker.kill();
    });
    connect(&worker, &QProcess::readyReadStandardOutput, this, &QualityLab::readResults);
    connect(&worker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            ramWatch.stop();
            ramJob.close();
            timingExpiry.stop();
            progress->setFormat("Failed");
            status->setText(worker.errorString());
            controls->setEnabled(true);
            cancel->setEnabled(false);
            customScratch.reset();
            if (timelineCompletion) {
                auto done = std::exchange(timelineCompletion, {});
                forcedRecipe = {};
                done(false, worker.errorString());
            }
        }
    });
    connect(&worker, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
        ramWatch.stop();
        ramJob.close();
        readResults();
        const auto diagnostics = QString::fromUtf8(worker.readAllStandardError()).trimmed();
        if (!ramFailure.isEmpty())
            status->setText(ramFailure);
        else if ((code != 0 || exit != QProcess::NormalExit) && !diagnostics.isEmpty())
            status->setText(diagnostics.right(1500));
        if (code != 0 || exit != QProcess::NormalExit || renderFailed || !ramFailure.isEmpty()) {
            progress->setFormat("Stopped · %p%");
            timing->setText("Processing stopped. See the error above.");
            timing->show();
        }
        timingExpiry.stop();
        customScratch.reset();
        controls->setEnabled(true);
        cancel->setEnabled(false);
        if (timelineCompletion) {
            auto done = std::exchange(timelineCompletion, {});
            forcedRecipe = {};
            const bool ok = ramFailure.isEmpty() && code == 0 && exit == QProcess::NormalExit && timelineSucceeded;
            done(ok, ok ? timelineResult : status->text());
        } else if (persist && currentMode == "render" && ramFailure.isEmpty()
                   && !renderFailed && code == 0 && exit == QProcess::NormalExit && timelineSucceeded) {
            showRenderComplete(this, "Quality Lab render complete", timelineResult);
        }
    });
    connect(savePreset, &QPushButton::clicked, this, [this] {
        bool accepted = false;
        const auto name = QInputDialog::getText(this, "Save Quality Lab preset", "Preset name", QLineEdit::Normal, {}, &accepted).trimmed();
        if (!accepted || name.isEmpty())
            return;
        QSettings store;
        store.beginGroup("qualityLab/presets");
        auto recipe = settings();
        recipe.remove("start");
        recipe.remove("duration");
        store.setValue(QString::fromLatin1(name.toUtf8().toHex()), QJsonDocument(recipe).toJson(QJsonDocument::Compact));
        status->setText("Quality Lab preset saved.");
    });
    connect(loadPreset, &QPushButton::clicked, this, [this] {
        QSettings store;
        store.beginGroup("qualityLab/presets");
        QStringList names;
        for (const auto& key : store.childKeys())
            names.append(QString::fromUtf8(QByteArray::fromHex(key.toLatin1())));
        if (names.isEmpty()) {
            status->setText("No saved Quality Lab presets.");
            return;
        }
        bool accepted = false;
        const auto name = QInputDialog::getItem(this, "Load Quality Lab preset", "Preset", names, 0, false, &accepted);
        if (accepted) {
            auto recipe = QJsonDocument::fromJson(store.value(QString::fromLatin1(name.toUtf8().toHex())).toByteArray()).object();
            recipe.remove("start");
            recipe.remove("duration");
            setSettings(recipe);
            hasRecipe = true;
        }
    });
    connect(importPreset, &QPushButton::clicked, this, [this] {
        const auto original = QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath("CazyStudio/render_presets.json");
        QFile file(QFileDialog::getOpenFileName(this, "Import Quality Lab presets", original, "JSON (*.json)"));
        if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024)
            return;
        const auto studio = QJsonDocument::fromJson(file.readAll()).object().value("presets").toObject();
        QSettings store;
        store.beginGroup("qualityLab/presets");
        for (auto item = studio.constBegin(); item != studio.constEnd(); ++item)
            if (item.value().isObject()) {
                auto recipe = item.value().toObject();
                if (recipe.contains("scratch_dir") && !recipe.contains("customScratch"))
                    recipe.insert("customScratch", recipe.value("scratch_dir"));
                store.setValue(QString::fromLatin1(item.key().toUtf8().toHex()), QJsonDocument(recipe).toJson(QJsonDocument::Compact));
            }
        status->setText(QString("Imported %1 Quality Lab presets.").arg(studio.size()));
    });
    const QSettings store;
    auto recipe = QJsonDocument::fromJson(store.value("qualityLab/lastRecipe").toByteArray()).object();
    recipe.remove("start");
    recipe.remove("duration");
    hasRecipe = !recipe.isEmpty();
    setSettings(recipe);
    lastOutput = store.value("qualityLab/lastOutput").toString();
    openOutput->setEnabled(QFileInfo(lastOutput).isFile());
    recipeAutosave.setSingleShot(true);
    recipeAutosave.setInterval(350);
    connect(&recipeAutosave, &QTimer::timeout, this, [this] {
        if (!persist || !hasRecipe || isBusy()) return;
        auto recipe = settings();
        recipe.remove("start");
        recipe.remove("duration");
        QSettings store;
        store.setValue("qualityLab/lastRecipe", QJsonDocument(recipe).toJson(QJsonDocument::Compact));
    });
    const auto changed = [this, updateRecipe] { recipeAutosave.start(); updateRecipe(); };
    for (const auto* name : {"frame_method", "upscale", "motion_blur_mode"}) {
        auto* box = qobject_cast<QComboBox*>(fields.value(name));
        const bool temporal = box == fields.value("motion_blur_mode");
        connect(box, &QComboBox::currentIndexChanged, this, [this, temporal] {
            if (!applyingSettings) reconcileMotion(temporal);
        });
    }
    for (auto* field : fields) {
        if (auto* choice = qobject_cast<QComboBox*>(field))
            connect(choice, &QComboBox::currentIndexChanged, this, changed);
        else if (auto* spin = qobject_cast<QSpinBox*>(field))
            connect(spin, &QSpinBox::valueChanged, this, changed);
        else if (auto* spin = qobject_cast<QDoubleSpinBox*>(field))
            connect(spin, &QDoubleSpinBox::valueChanged, this, changed);
        else if (auto* edit = qobject_cast<QLineEdit*>(field))
            connect(edit, &QLineEdit::textChanged, this, changed);
    }
    updateRecipe();
}

QualityLab::~QualityLab()
{
    if (isBusy()) {
        worker.write("cancel\n");
        worker.waitForBytesWritten(500);
        worker.waitForFinished(1500);
        if (isBusy()) {
            ramJob.close();
            worker.kill();
            worker.waitForFinished(1500);
        }
    }
    if (!ownedTimelineMaster.isEmpty()) QFile::remove(ownedTimelineMaster);
}

int QualityLab::timelineScope() const
{
    return scope->currentIndex();
}

void QualityLab::setTimelineProvider(TimelineProvider provider, std::function<QString()> describe,
    std::function<QJsonObject()> expectedMaster)
{
    if (isBusy()) return;
    timelineProvider = std::move(provider);
    describeTimeline = std::move(describe);
    expectedTimelineMaster = std::move(expectedMaster);
    timelineInput = true;
    scope->show();
    preserveCanvas->show();
    preserveCanvas->setChecked(true);
    setSettings({{"resolution", "Source"}, {"start", 0}, {"duration", 0}});
    for (const auto* key : {"start", "duration", "resolution", "fit"})
        if (auto* field = fields.value(key)) field->setEnabled(false);
    if (auto* button = findChild<QPushButton*>("qualityLabSource")) button->hide();
    useEditorEffects->hide();
    useTimelineTrim->hide();
    media->setText(describeTimeline());
    status->setText("Choose your Quality Lab settings, then render. Timeline edits are included automatically.");
}

void QualityLab::setSourceGuard(std::function<bool(const QString&)> guard)
{
    sourceGuard = std::move(guard);
}

void QualityLab::setEditorEffectsProvider(std::function<QJsonArray()> provider)
{
    editorEffects = std::move(provider);
    useEditorEffects->setVisible(bool(editorEffects) && !timelineInput);
}

bool QualityLab::verifyEditorTimelineRender(const QString& output)
{
    if (!timelineProvider || isBusy()) return false;
    persist = false;
    // Deliberately load a conflicting resolution/trim recipe to test the
    // editor canvas and whole-timeline contract at the actual worker boundary.
    setSettings({{"preset", "Clean"}, {"resolution", "4K Landscape"}, {"fps", 0},
        {"frame_method", "Native / Duplicate"}, {"upscale", "Lanczos"}, {"fit", "Fill / crop"},
        {"denoise", 0}, {"sharpen", 0}, {"motion_blur", 0}, {"motion_blur_mode", "Temporal mix"},
        {"contrast", 100}, {"saturation", 100}, {"encoder", "Auto / NVIDIA NVENC"},
        {"restoration_model", "Off"}, {"customScratch", ""}, {"start", .6}, {"duration", .1}});
    start("render", output);
    QElapsedTimer timeout;
    timeout.start();
    QEventLoop loop;
    QTimer poll;
    connect(&poll, &QTimer::timeout, &loop, [&] {
        if (!isBusy() || timeout.elapsed() > 90000) loop.quit();
    });
    poll.start(50);
    if (isBusy()) loop.exec();
    if (isBusy() || !timelineSucceeded || !QFileInfo(output).isFile()) {
        qWarning().noquote() << status->text();
        return false;
    }
    return progress->value() == 100;
}

bool QualityLab::verifyRender(const QString& input, const QString& output, const QJsonArray& effects, bool restore)
{
    persist = false;
    if (!effects.isEmpty()) {
        setEditorEffectsProvider([effects] { return effects; });
        useEditorEffects->setChecked(true);
    }
    const auto wait = [this] {
        if (!isBusy())
            return false;
        QEventLoop loop;
        connect(&worker, &QProcess::finished, &loop, &QEventLoop::quit);
        connect(&worker, &QProcess::errorOccurred, &loop, &QEventLoop::quit);
        QTimer::singleShot(60000, &loop, &QEventLoop::quit);
        loop.exec();
        return !isBusy() && worker.exitCode() == 0;
    };
    source = input;
    setSettings({{"preset", restore ? "Clean" : "TikTok Master"}, {"customScratch", ""}, {"restoration_model", "Off"}});
    start("probe", {}, false, true);
    if (!wait())
        return false;
    const auto testScratch = workspace.filePath("verified-scratch");
    if (!QDir().mkpath(testScratch))
        return false;
    setSettings({{"duration", 1.5}, {"customScratch", testScratch}});
    if (restore)
        setSettings({{"restoration_model", "RealBasicVSR"}, {"restoration_repo", ""}, {"restoration_python", ""},
            {"restoration_weights", ""}, {"duration", .25}, {"fps", 30}});
    start("render", output);
    return wait() && QFileInfo(output).size() > 1000 && progress->value() == 100
        && timing->text().startsWith("Render time ");
}

bool QualityLab::isBusy() const
{
    return preparingTimeline || worker.state() != QProcess::NotRunning;
}

QJsonObject QualityLab::settings() const
{
    QJsonObject result;
    for (auto item = fields.cbegin(); item != fields.cend(); ++item) {
        auto* widget = item.value();
        if (const auto* choice = qobject_cast<QComboBox*>(widget)) {
            const auto text = choice->currentText();
            if (item.key() == "fps" || item.key() == "fluid_shutter")
                result.insert(item.key(), text.toInt());
            else
                result.insert(item.key(), text);
        } else if (const auto* spin = qobject_cast<QSpinBox*>(widget))
            result.insert(item.key(), spin->value());
        else if (const auto* number = qobject_cast<QDoubleSpinBox*>(widget))
            result.insert(item.key(), number->value());
        else if (const auto* path = qobject_cast<QLineEdit*>(widget))
            result.insert(item.key(), path->text());
    }
    return result;
}

void QualityLab::setSettings(const QJsonObject& values)
{
    // Resolve the complete recipe once, independently of JSON key order.
    const QScopedValueRollback<bool> applying(applyingSettings, true);
    for (auto item = values.constBegin(); item != values.constEnd(); ++item) {
        auto* widget = fields.value(item.key());
        if (auto* choice = qobject_cast<QComboBox*>(widget)) {
            const auto text = item.key() == "fps" && item.value().toInt(-1) == 0
                ? QString("Source") : item.value().toVariant().toString();
            choice->setCurrentText(text);
        } else if (auto* spin = qobject_cast<QSpinBox*>(widget))
            spin->setValue(item.value().toInt());
        else if (auto* number = qobject_cast<QDoubleSpinBox*>(widget))
            number->setValue(item.value().toDouble());
        else if (auto* path = qobject_cast<QLineEdit*>(widget))
            path->setText(item.value().toString());
    }
    reconcileMotion(false);
}

void QualityLab::reconcileMotion(bool preferFluid)
{
    if (!motionConflict(settings())) return;
    const QScopedValueRollback<bool> applying(applyingSettings, true);
    if (preferFluid) {
        qobject_cast<QComboBox*>(fields.value("frame_method"))->setCurrentText("Native / Duplicate");
        qobject_cast<QComboBox*>(fields.value("upscale"))->setCurrentText("Lanczos");
        status->setText("Using Native / Duplicate and Lanczos for Fluid Motion.");
    } else {
        qobject_cast<QComboBox*>(fields.value("motion_blur_mode"))->setCurrentText("Temporal mix");
        status->setText("Switched to Temporal mix to keep your frame generation and upscaling settings.");
    }
}

void QualityLab::chooseSource()
{
    const auto file = QFileDialog::getOpenFileName(this, "Choose Quality Lab source", source,
        "Video (*.mp4 *.mov *.mkv *.avi *.webm *.m4v)");
    if (!file.isEmpty())
        loadSource(file);
}

void QualityLab::loadSource(const QString& path, double startSeconds, double durationSeconds)
{
    loadInput(path, startSeconds, durationSeconds, false);
}

void QualityLab::loadInput(const QString& path, double startSeconds, double durationSeconds, bool edited)
{
    if (isBusy() || path.isEmpty() || (timelineProvider && !edited))
        return;
    timelineInput = edited;
    useEditorEffects->setChecked(false);
    useEditorEffects->setVisible(bool(editorEffects) && !timelineInput);
    source = path;
    media->setText((timelineInput ? QString("EDITED TIMELINE SNAPSHOT — speed and effects included · ")
                                 : QString("ORIGINAL FOOTAGE — timeline speed and clip edits not included · "))
                   + QFileInfo(path).fileName());
    timelineStart = startSeconds;
    timelineDuration = durationSeconds;
    useTimelineTrim->setVisible(durationSeconds > 0);
    useTimelineTrim->setChecked(durationSeconds > 0);
    setSettings({{"start", startSeconds}, {"duration", durationSeconds}});
    start("probe");
}

void QualityLab::loadTimelineMaster(const QString& path)
{
    loadInput(path, 0, 0, true);
}

void QualityLab::renderTimelineMaster(const QString& path, const QString& destination, const QJsonObject& recipe,
    std::function<void(bool, const QString&)> completion)
{
    if (isBusy()) { completion(false, "Quality Lab is busy."); return; }
    persist = false;
    timelineInput = true;
    source = path;
    useEditorEffects->setChecked(false);
    useEditorEffects->hide();
    forcedRecipe = recipe;
    // The automated neural export omits the effect. Display the worker's
    // default instead of carrying over a saved manual Fluid Motion choice.
    if (!forcedRecipe.contains("motion_blur_mode") || motionConflict(forcedRecipe))
        forcedRecipe.insert("motion_blur_mode", "Temporal mix");
    setSettings(forcedRecipe);
    hasRecipe = true;
    media->setText("Composited timeline master · " + QFileInfo(path).fileName());
    timelineSucceeded = false;
    timelineResult.clear();
    timelineCompletion = std::move(completion);
    start("render", destination);
    if (!isBusy() && timelineCompletion) {
        auto done = std::exchange(timelineCompletion, {});
        forcedRecipe = {};
        done(false, status->text());
    }
}

void QualityLab::chooseDestination(bool sample)
{
    if (source.isEmpty() && !timelineProvider) {
        status->setText("Choose a source video first.");
        return;
    }
    const auto baseName = timelineProvider ? QString("Edited timeline") : QFileInfo(source).completeBaseName();
    auto target = QFileDialog::getSaveFileName(this, "Save Quality Lab render", QDir(cazyExportsDirectory()).filePath(
        baseName + (sample ? " - Quality Sample.mp4" : " - Quality Lab.mp4")), "MP4 (*.mp4)");
    if (!target.isEmpty())
        start("render", target.endsWith(".mp4", Qt::CaseInsensitive) ? target : target + ".mp4", sample);
}

void QualityLab::start(const QString& mode, const QString& destination, bool sample, bool usePreset)
{
    if (isBusy())
        return;
    if (mode == "render" && !preparedInput) {
        timelineSucceeded = false;
        timelineResult.clear();
        progress->setValue(0);
        progress->setFormat("%p%");
        timing->hide();
        const auto error = sourceGuard && sourceGuard(destination)
            ? tr("Choose an output different from the original footage.")
            : prepareOutput(destination, source);
        if (!error.isEmpty()) {
            status->setText(error);
            progress->setFormat("Export not started");
            return;
        }
    }
    if (timelineProvider && !preparedInput && mode != "setup" && mode != "preflight") {
        masterContract = expectedTimelineMaster ? expectedTimelineMaster() : QJsonObject{};
        preparingTimeline = true;
        media->setText(describeTimeline());
        controls->setEnabled(false);
        status->setText("Preparing current edited timeline, including speed, audio and effects…");
        timelineProvider([this, mode, destination, sample, usePreset](bool ok, const QString& result) {
            preparingTimeline = false;
            controls->setEnabled(true);
            if (!ok) { status->setText(result); return; }
            const QFileInfo master(result);
            if (!master.isFile() || master.size() < 1 || masterContract.isEmpty()) {
                status->setText("Edited timeline master is missing or invalid. No original footage fallback.");
                return;
            }
            if (!ownedTimelineMaster.isEmpty() && ownedTimelineMaster != result) QFile::remove(ownedTimelineMaster);
            ownedTimelineMaster = result;
            source = result;
            masterContract.insert("path", master.canonicalFilePath());
            masterContract.insert("bytes", master.size());
            media->setText("EDITED TIMELINE MASTER · " + describeTimeline());
            timelineInput = true;
            useEditorEffects->setChecked(false);
            useEditorEffects->hide();
            preparedInput = true;
            start(mode, destination, sample, usePreset);
            preparedInput = false;
        });
        return;
    }
    ramFailure.clear();
    renderFailed = false;
    timelineSucceeded = false;
    timelineResult.clear();
    lastPercent = -1;
    remainingEstimate.clear();
    currentMode = mode;
    const auto pressure = CazyRam::pressure();
    if (!pressure.isEmpty()) {
        status->setText(pressure);
        return;
    }
    if ((source.isEmpty() && mode != "preflight" && mode != "setup") || !workspace.isValid() || !VideoExport::isAvailable()) {
        status->setText("Quality Lab needs a source video, a writable workspace and the media tools.");
        return;
    }
    const auto python = QStandardPaths::findExecutable("python");
    if (python.isEmpty()) {
        status->setText("Quality Lab needs the local Python runtime on PATH.");
        return;
    }

    for (const auto* name : {"engine.py", "quality_engine.py", "quality_worker.py", "quality_compat.py", "install_ai_addons.py"}) {
        const auto target = workspace.filePath(name);
        if (!QFile::exists(target) && !QFile::copy(QString(":/quality-lab/") + name, target)) {
            status->setText("Could not prepare the Quality Lab worker.");
            return;
        }
    }
    const auto state = QDir(cazyCacheDirectory()).filePath("QualityLab");
    if (!QDir().mkpath(state)) {
        status->setText("Could not create the Quality Lab cache folder.");
        return;
    }
    auto values = forcedRecipe.isEmpty() ? settings() : forcedRecipe;
    const bool editorJob = bool(timelineProvider) && mode != "setup" && mode != "preflight";
    if (editorJob) {
        if (!preparedInput || ownedTimelineMaster != source || masterContract.isEmpty()) {
            status->setText("Edited timeline master required. Export stopped.");
            return;
        }
        values.insert("start", 0);
        values.insert("duration", 0);
        if (preserveCanvas->isChecked()) {
            values.insert("resolution", "Source");
            values.insert("fit", "Fit / black bars");
        }
    }
    const auto config = cazyStorageConfig();
    if (values.value("restoration_model") == QStringLiteral("RealBasicVSR")
        && values.value("restoration_repo").toString().isEmpty() && values.value("restoration_python").toString().isEmpty()
        && values.value("restoration_weights").toString().isEmpty()) {
        const auto managed = managedRealBasicVsr(config);
        setSettings(managed);
        for (auto item = managed.constBegin(); item != managed.constEnd(); ++item)
            values.insert(item.key(), item.value());
    }
    const auto scratch = values.take("customScratch").toString().trimmed();
    QString scratchPath = workspace.path();
    if (!scratch.isEmpty() && mode == "render") {
        if (!QDir::isAbsolutePath(scratch) || !QFileInfo(scratch).isDir()) {
            status->setText("Choose an existing local scratch folder.");
            return;
        }
        customScratch = std::make_unique<QTemporaryDir>(QDir(scratch).filePath(".cazy-quality-XXXXXX"));
        if (!customScratch->isValid()) {
            status->setText("Could not create a workspace in the selected scratch folder.");
            customScratch.reset();
            return;
        }
        scratchPath = customScratch->path();
    }
    const auto compatibilityTool = legacyFFmpeg();
    const auto effects = !timelineInput && editorEffects && useEditorEffects->isChecked() ? editorEffects() : QJsonArray{};
    const QJsonObject request{{"timelineMaster", editorJob ? masterContract : QJsonObject{}},
        {"preserveCanvas", editorJob && preserveCanvas->isChecked()}, {"mode", mode}, {"source", source}, {"output", destination}, {"sample", sample},
        {"preset", values.value("preset")}, {"settings", mode == "probe" && (usePreset || !hasRecipe) ? QJsonObject{} : values},
        {"ffmpeg", compatibilityTool.isEmpty() ? VideoExport::ffmpegExecutable() : compatibilityTool},
        {"ffprobe", VideoExport::ffprobeExecutable()}, {"legacyFFmpeg", compatibilityTool}, {"primary", config.primary},
        {"scratch", scratchPath}, {"privateState", state}, {"previewDirectory", workspace.path()}, {"visualFx", effects}};
    QSaveFile job(workspace.filePath("job.json"));
    const auto bytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    if (!job.open(QIODevice::WriteOnly) || job.write(bytes) != bytes.size() || !job.commit()) {
        status->setText("Could not prepare the Quality Lab settings.");
        customScratch.reset();
        return;
    }
    buffer.clear();
    controls->setEnabled(false);
    cancel->setEnabled(mode == "render" || mode == "setup");
    progress->setValue(0);
    progress->setFormat("0% · ETA estimating…");
    renderClock.start();
    lastProgressClock.start();
    timing->setText("Elapsed 00:00:00 · ETA estimating…");
    timing->show();
    if (mode == "render" || mode == "setup" || mode == "compare") timingExpiry.start();
    status->setText("Starting Quality Lab…");
    worker.setWorkingDirectory(workspace.path());
    worker.start(python, {"-B", workspace.filePath("quality_worker.py"), workspace.filePath("job.json")});
}

void QualityLab::readResults()
{
    buffer += worker.readAllStandardOutput();
    qsizetype end = 0;
    while ((end = buffer.indexOf('\n')) >= 0) {
        handleResult(QJsonDocument::fromJson(buffer.left(end)).object());
        buffer.remove(0, end + 1);
    }
}

void QualityLab::handleResult(const QJsonObject& response)
{
    const auto event = response.value("event").toString();
    if (event == "preflight") {
        status->setText(response.value("text").toString());
    } else if (event == "inspect") {
        QMessageBox::information(this, "Video quality inspector", response.value("text").toString());
        status->setText("Quality inspection complete.");
    } else if (event == "probe") {
        auto recipe = response.value("settings").toObject();
        recipe.remove("start");
        recipe.remove("duration");
        if (timelineProvider && preserveCanvas->isChecked()) recipe.insert("resolution", "Source");
        setSettings(recipe);
        hasRecipe = true;
        media->setText((timelineInput ? QString("EDITED TIMELINE SNAPSHOT — speed and effects included · ")
                                     : QString("ORIGINAL FOOTAGE — timeline speed and clip edits not included · "))
                       + QFileInfo(source).fileName() + " · " + response.value("info").toString());
        status->setText(timelineInput ? "Edited timeline ready. New processing jobs automatically include the latest edits."
                                      : "Original source analyzed.");
    } else if (event == "progress") {
        if (!cancel->isEnabled())
            return;
        const auto percent = qBound(0, qRound(response.value("percent").toDouble()), 100);
        if (percent != lastPercent) {
            lastPercent = percent;
            lastProgressClock.restart();
        }
        progress->setValue(percent);
        auto stage = response.value("text").toString();
        if (response.value("done").isDouble() && response.value("total").isDouble())
            stage += QString(" · %L1 / %L2 frames").arg(response.value("done").toInteger()).arg(response.value("total").toInteger());
        status->setText(stage);
        const auto elapsed = response.value("elapsed").toString();
        remainingEstimate = response.value("remaining").toString();
        const auto eta = remainingEstimate.isEmpty() ? QString("estimating…") : remainingEstimate;
        progress->setFormat(QString("%p% · ETA %1").arg(eta));
        timing->setText(QString("Elapsed %1 · ETA %2").arg(elapsed, eta));
        timing->show();
    } else if (event == "status" || event == "error" || event == "delivery") {
        status->setText(response.value("text").toString());
        if (event == "error") {
            renderFailed = true;
            progress->setFormat("Failed · %p%");
        }
    } else if (event == "complete") {
        timelineSucceeded = true;
        timelineResult = response.value("output").toString();
        if (persist) {
            auto recipe = settings();
            recipe.remove("start");
            recipe.remove("duration");
            lastOutput = response.value("output").toString();
            QSettings store;
            store.setValue("qualityLab/lastRecipe", QJsonDocument(recipe).toJson(QJsonDocument::Compact));
            store.setValue("qualityLab/lastOutput", lastOutput);
            openOutput->setEnabled(QFileInfo(lastOutput).isFile());
        }
        progress->setValue(100);
        progress->setFormat("100% · Complete");
        status->setText("Quality Lab export complete · " + response.value("output").toString());
        timing->setText(QString("Render time %1").arg(response.value("elapsed").toString()));
        timing->show();
    } else if (event == "compare") {
        auto* dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle("Quality Lab spatial comparison");
        auto* columns = new QVBoxLayout(dialog);
        auto* label = new QLabel("Original ← drag to compare → Enhanced", dialog);
        columns->addWidget(label);
        auto* image = new QLabel(dialog);
        image->setAlignment(Qt::AlignCenter);
        columns->addWidget(image);
        auto* split = new QSlider(Qt::Horizontal, dialog);
        split->setRange(0, 100);
        split->setValue(50);
        columns->addWidget(split);
        auto* note = new QLabel("Still-frame comparison: temporal and neural models are excluded.", dialog);
        note->setWordWrap(true);
        columns->addWidget(note);
        const QPixmap original(response.value("original").toString());
        const QPixmap enhanced(response.value("enhanced").toString());
        const auto size = enhanced.size().scaled(780, 640, Qt::KeepAspectRatio);
        const auto update = [=](int position) {
            if (size.isEmpty() || original.isNull() || enhanced.isNull())
                return;
            QPixmap result(size);
            result.fill(Qt::black);
            QPainter painter(&result);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawPixmap(QRect(QPoint{}, size), enhanced);
            const auto edge = size.width() * position / 100;
            painter.setClipRect(0, 0, edge, size.height());
            painter.drawPixmap(QRect(QPoint{}, size), original);
            painter.setClipping(false);
            if (position > 0 && position < 100) {
                painter.setPen(QPen(Qt::white, 2));
                painter.drawLine(edge, 0, edge, size.height());
            }
            painter.end();
            image->setPixmap(result);
        };
        connect(split, &QSlider::valueChanged, dialog, update);
        update(50);
        dialog->show();
        status->setText("Spatial preview ready.");
    }
}

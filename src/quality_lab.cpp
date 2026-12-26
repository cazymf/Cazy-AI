#include "quality_lab.h"
#include "editor_number_field.h"
#include "editor_style.h"
#include "editor_viewport.h"
#include "render_complete_dialog.h"
#include "storage_paths.h"
#include "studio_fx.h"
#include "video_export.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDebug>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include "media_picker.h"
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QMessageBox>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSlider>
#include <QPainter>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryFile>
#include <QVBoxLayout>
#include <cmath>
#include <utility>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
// Draw both images into the same aspect-correct rectangle. Moving the
// divider only repaints this widget, even when comparing a 4K export.
class StillComparison final : public QWidget {
public:
    StillComparison(QPixmap before, QPixmap after, QSlider* divider, QWidget* parent)
        : QWidget(parent), original(std::move(before)), processed(std::move(after)), split(divider)
    {
        setObjectName("qualitySplitPreview");
        setMinimumSize(160, 128);
        setCursor(Qt::SplitHCursor);
        setToolTip("Drag to compare. Double-click to center the divider.");
        connect(split, &QSlider::valueChanged, this, [this] { update(); });
    }

    QSize sizeHint() const override { return processed.size().scaled(872, 700, Qt::KeepAspectRatio); }

private:
    QRect frame() const
    {
        QRect area(QPoint(), processed.size().scaled(size(), Qt::KeepAspectRatio));
        area.moveCenter(rect().center());
        return area;
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        const auto area = frame();
        const auto edge = qRound(area.width() * split->value() / 100.);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(area, processed);
        painter.setClipRect(area.left(), area.top(), edge, area.height());
        painter.drawPixmap(area, original);
        painter.setClipping(false);
        if (edge > 0 && edge < area.width())
            painter.fillRect(area.left() + edge - 1, area.top(), 2, area.height(), Qt::white);
    }

    void moveDivider(const QMouseEvent* event)
    {
        const auto area = frame();
        if (area.width() > 0 && event->buttons().testFlag(Qt::LeftButton))
            split->setValue(qRound((event->position().x() - area.left()) * 100. / area.width()));
    }
    void mousePressEvent(QMouseEvent* event) override { moveDivider(event); }
    void mouseMoveEvent(QMouseEvent* event) override { moveDivider(event); }
    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton) split->setValue(50);
    }

    QPixmap original, processed;
    QSlider* split;
};

QLabel* labLabel(const QString& text, const char* role, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    label->setProperty("role", role);
    return label;
}

QFormLayout* settingsPage(QTabWidget* tabs, const QString& name, EditorStyle::Symbol icon)
{
    auto* scroll = new QScrollArea(tabs);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setFocusPolicy(Qt::NoFocus);
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setContentsMargins(2, 16, 12, 8);
    form->setVerticalSpacing(10);
    form->setHorizontalSpacing(18);
    scroll->setWidget(page);
    tabs->addTab(scroll, EditorStyle::icon(icon), name);
    return form;
}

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

QString workerError(const QString& detail)
{
    // The editor's smaller FFmpeg distribution may lack filters or encoders
    // used by a recipe. Preserve the original diagnostics, and only suggest
    // the compatibility tool when we know that it's actually missing.
    if ((detail.contains("No such filter", Qt::CaseInsensitive)
         || detail.contains("hqdn3d=", Qt::CaseInsensitive)
         || detail.contains("Filter not found", Qt::CaseInsensitive)
         || detail.contains("Unknown encoder", Qt::CaseInsensitive)
         || detail.contains("Encoder not found", Qt::CaseInsensitive))
        && studioCompatibilityFFmpeg().isEmpty())
        return "This recipe needs additional FFmpeg filters or encoders. Open Advanced → Media tools to install FFmpeg 7.1, then retry.\n" + detail;
    if (detail.contains("AI Addons Setup"))
        return "Open Advanced → Set up or repair AI to install missing tools.\n" + detail;
    return detail;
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
    EditorViewport::fit(this, {962, 686});
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(9);
    controls = new QWidget(this);
    auto* options = new QVBoxLayout(controls);
    options->setContentsMargins(0, 0, 0, 0);
    options->setSpacing(10);
    layout->addWidget(controls, 1);

    const auto button = [this](const QString& text, const char* name) {
        auto* action = new QPushButton(text, controls);
        action->setObjectName(name);
        action->setAutoDefault(false);
        return action;
    };
    const auto addField = [this](QFormLayout* form, const QString& caption, const QString& key, QWidget* field) {
        field->setObjectName("qualityLab_" + key);
        field->setAccessibleName(caption);
        fields.insert(key, field);
        if (form) form->addRow(caption, field);
    };
    const auto combo = [&](QFormLayout* form, const QString& caption, const QString& key, const QStringList& list) {
        auto* box = new QComboBox(controls);
        box->addItems(list);
        addField(form, caption, key, box);
        return box;
    };
    const auto integer = [&](QFormLayout* form, const QString& caption, const QString& key, int min, int max) {
        auto* spin = new EditorNumberField<QSpinBox>(controls);
        spin->setRange(min, max);
        if (!min) spin->setSpecialValueText("Off");
        addField(form, caption, key, spin);
        return spin;
    };

    using Icon = EditorStyle::Symbol;
    auto* header = new QHBoxLayout;
    auto* title = labLabel("Quality Lab", "section", controls);
    auto titleFont = title->font();
    titleFont.setPixelSize(21);
    title->setFont(titleFont);
    header->addWidget(title);
    header->addStretch();
    auto* open = button("Choose source video…", "qualityLabSource");
    EditorStyle::decorate(open, Icon::Open, "Choose an original video file");
    header->addWidget(open);
    scope = new QComboBox(controls);
    scope->setObjectName("qualityTimelineScope");
    scope->setAccessibleName("Timeline export range");
    scope->addItems({"Entire edited timeline", "Marked timeline range", "Selected clip time span"});
    scope->hide();
    header->addWidget(scope);
    header->addSpacing(10);
    auto* preset = combo(nullptr, "Quality preset", "preset", {"Clean", "Smooth", "Ultra", "TikTok Master"});
    preset->setCurrentText("TikTok Master");
    auto* presetLabel = labLabel("Base preset", "muted", controls);
    presetLabel->setBuddy(preset);
    header->addWidget(presetLabel);
    header->addWidget(preset);
    auto* presets = button("Saved presets", "qualitySavedPresets");
    auto* presetMenu = new QMenu(presets);
    auto* savePreset = presetMenu->addAction("Save preset…");
    auto* loadPreset = presetMenu->addAction("Load preset…");
    auto* importPreset = presetMenu->addAction("Import Studio presets…");
    presetMenu->addSeparator();
    auto* deletePreset = presetMenu->addAction("Delete preset…");
    presets->setMenu(presetMenu);
    header->addWidget(presets);
    options->addLayout(header);
    media = labLabel("Choose a video to see its dimensions and frame rate.", "muted", controls);
    media->setObjectName("qualitySourceInfo");
    media->setWordWrap(true);
    media->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    options->addWidget(media);
    connect(scope, &QComboBox::currentIndexChanged, this, [this] {
        if (describeTimeline) media->setText(describeTimeline());
        refreshRecipe();
    });

    auto* body = new QHBoxLayout;
    body->setSpacing(16);
    auto* tabs = new QTabWidget(controls);
    tabs->setObjectName("qualityTabs");
    tabs->setAccessibleName("Quality settings");
    tabs->setToolTip("Switch sections with Ctrl+Tab or Ctrl+Shift+Tab. Alt+O, M, P or A opens a section.");
    tabs->setIconSize({17, 17});
    tabs->setMinimumSize(360, 185);
    body->addWidget(tabs, 1);
    options->addLayout(body, 1);
    // Qt normally handles these only inside the tab pane. Make them work
    // from the source chooser, export buttons and status area as well.
    const auto cycleSection = [tabs](int step) {
        if (!tabs->isEnabled()) return;
        tabs->setCurrentIndex((tabs->currentIndex() + tabs->count() + step) % tabs->count());
        tabs->setFocus(Qt::ShortcutFocusReason);
    };
    new QShortcut(QKeySequence("Ctrl+Tab"), this, [cycleSection] { cycleSection(1); });
    new QShortcut(QKeySequence("Ctrl+Shift+Tab"), this, [cycleSection] { cycleSection(-1); });

    auto* output = settingsPage(tabs, "&Output", Icon::Export);
    preserveCanvas = new QCheckBox("Keep the edited canvas size and framing", controls);
    preserveCanvas->setObjectName("qualityPreserveCanvas");
    preserveCanvas->setChecked(true);
    preserveCanvas->setToolTip("Clear this to change the resolution or crop again after the timeline is rendered.");
    preserveCanvas->hide();
    output->addRow(preserveCanvas);
    combo(output, "Resolution", "resolution", {"Source", "1080p Landscape", "1440p Landscape", "4K Landscape",
        "1080p TikTok 9:16", "1440p Vertical 9:16", "4K Vertical 9:16"});
    combo(output, "Frame fitting", "fit", {"Fill / crop", "Fit / black bars"});
    combo(output, "Frame rate", "fps", {"Source", "30", "60", "120", "240"});
    combo(output, "Encoder", "encoder", {"Auto / NVIDIA NVENC", "CPU x264", "HEVC / NVIDIA NVENC", "AV1 / NVIDIA NVENC"});
    combo(output, "Encoding quality", "quality", {"High", "Maximum", "Balanced"});
    sourceTrim = new QWidget(controls);
    auto* trim = new QHBoxLayout(sourceTrim);
    trim->setContentsMargins(0, 0, 0, 0);
    const auto seconds = [&](const QString& caption, const QString& key) {
        auto* spin = new EditorNumberField<QDoubleSpinBox>(sourceTrim);
        spin->setRange(0, 86400);
        spin->setDecimals(3);
        spin->setSuffix(" s");
        if (key == "duration") spin->setSpecialValueText("To end");
        addField(nullptr, caption, key, spin);
        auto* label = labLabel(caption, "muted", sourceTrim);
        label->setBuddy(spin);
        trim->addWidget(label);
        trim->addWidget(spin, 1);
    };
    seconds("Start", "start");
    seconds("Duration", "duration");
    output->addRow(sourceTrim);
    useTimelineTrim = new QCheckBox("Use selected timeline clip trim", controls);
    useTimelineTrim->hide();
    output->addRow(useTimelineTrim);
    connect(useTimelineTrim, &QCheckBox::toggled, this, [this](bool enabled) {
        setSettings({{"start", enabled ? timelineStart : 0.}, {"duration", enabled ? timelineDuration : 0.}});
    });
    connect(preserveCanvas, &QCheckBox::toggled, this, [this](bool keep) {
        if (!timelineProvider) return;
        fields.value("resolution")->setEnabled(!keep);
        fields.value("fit")->setEnabled(!keep);
        if (keep) setSettings({{"resolution", "Source"}});
        else refreshRecipe();
    });

    auto* motion = settingsPage(tabs, "&Motion", Icon::Clock);
    combo(motion, "Frame generation", "frame_method", {"Native / Duplicate", "Optical Flow", "RIFE AI"});
    combo(motion, "Temporal effect", "motion_blur_mode", {"Temporal mix", "Adaptive temporal smoothing",
        "Cazy Fluid Motion", "Cazy Fluid Motion / Optical Flow", "Cazy Fluid Motion / RIFE GPU"});
    integer(motion, "Motion blur", "motion_blur", 0, 3);
    combo(motion, "Shutter angle (°)", "fluid_shutter", {"90", "180", "270", "360"});
    combo(motion, "GPU motion quality", "fluid_gpu_quality", {"Fast", "Balanced", "Maximum"});
    combo(motion, "Scene-cut protection", "fluid_scene_guard", {"On", "Off"});
    auto* motionTip = labLabel("Fluid Motion uses its own sampling. Selecting it sets frame generation to "
        "Native / Duplicate and upscaling to Lanczos.", "muted", controls);
    motionTip->setWordWrap(true);
    motion->addRow(motionTip);

    auto* picture = settingsPage(tabs, "&Picture", Icon::Color);
    combo(picture, "Upscaling", "upscale", {"Lanczos", "Real-ESRGAN Anime", "Real-ESRGAN General"});
    combo(picture, "AI sampling", "ai_speed", {"Fast (30 FPS)", "Balanced (60 FPS)", "Every output frame"})
        ->setToolTip("Caps Real-ESRGAN sampling. Interpolation uses the source rate instead.");
    integer(picture, "Denoise", "denoise", 0, 3);
    integer(picture, "Sharpening", "sharpen", 0, 100);
    integer(picture, "Contrast", "contrast", 80, 130)->setSuffix("%");
    integer(picture, "Saturation", "saturation", 80, 150)->setSuffix("%");
    useEditorEffects = new QCheckBox("Apply the current project's Studio Visual FX", controls);
    useEditorEffects->setObjectName("qualityEditorEffects");
    useEditorEffects->hide();
    picture->addRow(useEditorEffects);

    auto* advanced = settingsPage(tabs, "&Advanced", Icon::Settings);
    combo(advanced, "Restoration model", "restoration_model", {"Off", "RealBasicVSR", "EGVSR"});
    const auto pathField = [&](const QString& caption, const QString& key, bool directory) {
        auto* row = new QWidget(controls);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto* edit = new QLineEdit(row);
        auto* browse = new QPushButton("Browse…", row);
        browse->setAutoDefault(false);
        browse->setAccessibleName("Browse for " + caption.toLower());
        if (key == "customScratch") edit->setPlaceholderText("Default workspace");
        rowLayout->addWidget(edit, 1);
        rowLayout->addWidget(browse);
        addField(nullptr, caption, key, edit);
        auto* label = labLabel(caption, "section", row);
        label->setBuddy(edit);
        advanced->addRow(label, row);
        connect(browse, &QPushButton::clicked, row, [this, edit, directory] {
            const auto chosen = directory ? QFileDialog::getExistingDirectory(this, "Choose folder", edit->text())
                : QFileDialog::getOpenFileName(this, "Choose local file", edit->text());
            if (!chosen.isEmpty()) edit->setText(chosen);
        });
    };
    pathField("Model repository", "restoration_repo", true);
    pathField("Model weights", "restoration_weights", false);
    pathField("Python runtime", "restoration_python", false);
    pathField("Scratch folder", "customScratch", true);
    auto* tools = new QHBoxLayout;
    tools->setSpacing(8);
    auto* preflight = button("Check tools", "qualityCheckAI");
    auto* mediaTools = button("Media tools…", "qualityMediaTools");
    mediaTools->setToolTip("Install or repair the optional FFmpeg 7.1 filters and encoders.");
    auto* setupAddons = button("Set up or repair AI…", "qualitySetupAI");
    tools->addWidget(preflight);
    tools->addWidget(mediaTools);
    tools->addWidget(setupAddons);
    tools->addStretch();
    advanced->addRow(tools);
    auto* setupHint = labLabel("Media tools add color, denoise and Studio Visual FX support. Leave all three model paths "
        "empty to use managed RealBasicVSR. The scratch folder stores temporary files.", "muted", controls);
    setupHint->setWordWrap(true);
    advanced->addRow(setupHint);

    auto* rail = new QScrollArea(controls);
    rail->setObjectName("qualitySummary");
    rail->setFocusPolicy(Qt::NoFocus);
    rail->setMinimumWidth(316);
    rail->setFrameShape(QFrame::NoFrame);
    rail->setWidgetResizable(true);
    auto* card = new QWidget;
    card->setBackgroundRole(QPalette::Base);
    rail->setWidget(card);
    auto* recipeBox = new QVBoxLayout(card);
    recipeBox->setContentsMargins(16, 14, 16, 14);
    recipeBox->setSpacing(11);
    auto* recipeHeader = new QHBoxLayout;
    recipeHeader->addWidget(labLabel("Export recipe", "section", card));
    recipeHeader->addStretch();
    auto* reset = button("Reset to defaults", "qualityResetDefaults");
    EditorStyle::decorate(reset, Icon::Undo,
        "Reset all Quality Lab settings. Keep the source, time range, saved presets and last export.");
    recipeHeader->addWidget(reset);
    recipeBox->addLayout(recipeHeader);
    connect(reset, &QPushButton::clicked, this, &QualityLab::resetToDefaults);
    recipeTitle = labLabel({}, "accent", card);
    recipeTitle->setObjectName("qualityRecipeTitle");
    recipeTitle->setWordWrap(true);
    recipeBox->addWidget(recipeTitle);
    auto* summary = new QFormLayout;
    summary->setLabelAlignment(Qt::AlignLeft | Qt::AlignTop);
    summary->setVerticalSpacing(8);
    summary->setHorizontalSpacing(12);
    for (const auto& [name, caption] : QList<QPair<QString, QString>>{
            {"quality", "Quality"}, {"encoder", "Encoder"}, {"fit", "Framing"}, {"frame_method", "Frames"},
            {"motion_blur_mode", "Motion"}, {"upscale", "Upscale"}, {"ai_speed", "Sampling"},
            {"restoration_model", "Restore"}}) {
        auto* value = new QLabel(card);
        value->setTextFormat(Qt::PlainText);
        value->setObjectName("qualitySummary_" + name);
        value->setWordWrap(true);
        summary->addRow(labLabel(caption, "muted", card), value);
        recipeRows.insert(name, value);
    }
    recipeBox->addLayout(summary);
    recipeBox->addStretch();
    recipeHint = labLabel({}, "muted", card);
    recipeHint->setObjectName("qualityRecipeHint");
    recipeHint->setWordWrap(true);
    recipeBox->addWidget(recipeHint);
    body->addWidget(rail);

    auto* inspect = button("Quality inspector", "qualityInspector");
    auto* compare = button("Compare stills", "qualityCompare");
    openOutput = button("Open last export", "qualityOpenOutput");
    auto* sample = button("Render sample…", "qualitySample");
    auto* exportVideo = button("Render video…", "qualityExport");
    exportVideo->setProperty("primary", true);
    EditorStyle::decorate(exportVideo, Icon::Export, "Choose a destination and render the video as MP4");
    EditorStyle::decorate(sample, Icon::Play, "Render up to three seconds with the current settings");
    compare->setToolTip("Compare a still image before and after spatial processing. Excludes neural and temporal effects.");
    inspect->setToolTip("Check source details and requested output settings before rendering.");
    auto* actions = new QHBoxLayout;
    actions->addWidget(inspect);
    actions->addWidget(compare);
    actions->addStretch();
    actions->addWidget(openOutput);
    actions->addWidget(sample);
    actions->addWidget(exportVideo);
    options->addLayout(actions);

    auto* messageArea = new QScrollArea(this);
    messageArea->setObjectName("qualityMessages");
    messageArea->setWidgetResizable(true);
    messageArea->setFrameShape(QFrame::NoFrame);
    messageArea->setFixedHeight(fontMetrics().lineSpacing() * 3 + 4);
    status = labLabel("Ready", "muted", messageArea);
    status->setObjectName("qualityLabStatus");
    status->setWordWrap(true);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    status->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    // A long, unbreakable file path must be reachable via scroll or copy.
    status->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    messageArea->setWidget(status);
    layout->addWidget(messageArea);
    progress = new QProgressBar(this);
    progress->setRange(0, 100);
    progress->setObjectName("qualityProgress");
    progress->hide();
    cancel = new QPushButton("Cancel processing", this);
    cancel->setObjectName("qualityCancel");
    cancel->setAutoDefault(false);
    cancel->setEnabled(false);
    cancel->hide();
    auto* progressRow = new QHBoxLayout;
    progressRow->addWidget(progress, 1);
    progressRow->addWidget(cancel);
    openTest = new QPushButton("Open test", this);
    openTest->setObjectName("qualityOpenTest");
    openTest->setAutoDefault(false);
    openTest->hide();
    retryTest = new QPushButton("Retry test…", this);
    retryTest->setObjectName("qualityRetryTest");
    retryTest->setAutoDefault(false);
    retryTest->hide();
    progressRow->addWidget(openTest);
    progressRow->addWidget(retryTest);
    connect(retryTest, &QPushButton::clicked, this, &QualityLab::chooseTest);
    connect(openTest, &QPushButton::clicked, this, [this] {
        if (!QFileInfo(lastTest).isFile() || !QDesktopServices::openUrl(QUrl::fromLocalFile(lastTest)))
            status->setText("Could not open the saved test. Check " + QDir::toNativeSeparators(lastTest));
    });
    layout->addLayout(progressRow);
    timing = labLabel({}, "muted", this);
    timing->setWordWrap(true);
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
#ifdef Q_OS_WIN
    worker.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* process) {
        process->flags |= CREATE_NO_WINDOW;
    });
#endif
    connect(open, &QPushButton::clicked, this, &QualityLab::chooseSource);
    connect(preflight, &QPushButton::clicked, this, [this] { start("preflight"); });
    connect(mediaTools, &QPushButton::clicked, this, [this] {
        const auto root = studioMediaRoot();
        if (root.isEmpty()) {
            status->setText("Choose a local primary folder in Settings → Storage and Resources first.");
            return;
        }
        QMessageBox prompt(QMessageBox::Question, "Quality Lab media tools",
            "Install or repair FFmpeg 7.1 for Quality Lab and Studio Visual FX?",
            QMessageBox::Yes | QMessageBox::No, this);
        prompt.setTextFormat(Qt::PlainText);
        QString details = "CAI checks existing tools first. If needed, it downloads imageio-ffmpeg 0.6.0 from PyPI "
            "(31 MB download, 88 MB installed) and verifies the separate GPL 3.0 or later executable. "
            "An existing damaged copy will be backed up.\n\n";
        if (cazyStorageConfig().primary.isEmpty())
            details += "No primary folder is set. To pick a data drive, choose No and open Settings → Storage and Resources.\n\n";
        details += QDir::toNativeSeparators(QDir(root).filePath("Dependencies/QualityLab"));
        prompt.setInformativeText(details);
        prompt.setDefaultButton(QMessageBox::No);
        if (prompt.exec() == QMessageBox::Yes && studioMediaRoot() == root) start("setup", "FFmpeg");
    });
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
    connect(deletePreset, &QAction::triggered, this, [this] {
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
    connect(preset, &QComboBox::activated, this, [this, preset] {
        const int fps = timelineProvider && timelineRate ? timelineRate() : 0;
        if (fps >= 1 && fps <= 240) {
            // Keep the current recipe and name together until a complete
            // response arrives. A failed lookup must leave the edit intact.
            requestedPreset = preset->currentText();
            {
                const QSignalBlocker blocked(preset);
                preset->setCurrentText(appliedPreset);
            }
            progress->hide();
            timing->hide();
            if (timelinePresets.value("fps").toInt() == fps) applyTimelinePreset();
            else {
                timelinePresets = {};
                start("timelinePresets");
            }
            return;
        }
        // File inputs and providers without a known rate still use the
        // regular probe, including all timeline master safeguards.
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
        timingExpiry.stop();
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
            timing->hide();
            progress->setFormat("Failed");
            status->setText(worker.errorString());
            controls->setEnabled(true);
            cancel->setEnabled(false);
            cancel->hide();
            customScratch.reset();
            if (testing()) finishTest(false);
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
        else if (!renderFailed && (code != 0 || exit != QProcess::NormalExit) && !diagnostics.isEmpty())
            status->setText(workerError(diagnostics.right(1500)));
        else if (!renderFailed && currentMode == "render" && !timelineSucceeded) {
            renderFailed = true;
            status->setText("Quality Lab stopped before confirming delivery. Check the output folder before retrying.");
        }
        if (code != 0 || exit != QProcess::NormalExit || renderFailed || !ramFailure.isEmpty()) {
            const bool cancelled = status->text() == "Cancelled by user." || status->text() == "Quality Lab render cancelled."
                || status->text() == "Media tool setup cancelled." || status->text() == "AI addon setup cancelled.";
            progress->setFormat(cancelled ? "Cancelled · %p%" : "Stopped · %p%");
            timing->setText("Processing stopped. See the error above.");
            timing->setVisible(!cancelled);
        }
        timingExpiry.stop();
        customScratch.reset();
        controls->setEnabled(true);
        cancel->setEnabled(false);
        cancel->hide();
        if (currentMode == "timelinePresets") {
            if (code == 0 && exit == QProcess::NormalExit && !renderFailed && ramFailure.isEmpty())
                applyTimelinePreset();
            else
                timelinePresets = {};
        }
        if (testing()) {
            finishTest(ramFailure.isEmpty() && code == 0 && exit == QProcess::NormalExit
                       && !renderFailed && timelineSucceeded);
        } else if (timelineCompletion) {
            auto done = std::exchange(timelineCompletion, {});
            forcedRecipe = {};
            const bool ok = ramFailure.isEmpty() && code == 0 && exit == QProcess::NormalExit && !renderFailed && timelineSucceeded;
            done(ok, ok ? timelineResult : status->text());
        } else if (persist && currentMode == "render" && ramFailure.isEmpty()
                   && !renderFailed && code == 0 && exit == QProcess::NormalExit && timelineSucceeded) {
            showRenderComplete(this, "Quality Lab render complete", timelineResult);
        }
    });
    connect(savePreset, &QAction::triggered, this, [this] {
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
    connect(loadPreset, &QAction::triggered, this, [this] {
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
    connect(importPreset, &QAction::triggered, this, [this] {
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
    const QSettings savedSettings;
    auto restored = QJsonDocument::fromJson(savedSettings.value("qualityLab/lastRecipe").toByteArray()).object();
    restored.remove("start");
    restored.remove("duration");
    hasRecipe = !restored.isEmpty();
    // A first timeline export does not go through a file probe. Never use
    // the minimum contrast and saturation of the spin boxes as a grade.
    setSettings({{"contrast", 100}, {"saturation", 100}, {"fluid_shutter", 180},
                 {"fluid_gpu_quality", "Balanced"}, {"ai_speed", "Balanced (60 FPS)"}});
    // Capture the same neutral recipe on every launch, including advanced
    // fields. A clip's selected range is source state, never part of a preset.
    defaultRecipe = settings();
    defaultRecipe.remove("start");
    defaultRecipe.remove("duration");
    setSettings(restored);
    lastOutput = savedSettings.value("qualityLab/lastOutput").toString();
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
    const auto changed = [this] {
        recipeAutosave.start();
        if (!applyingSettings) refreshRecipe();
    };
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
        else if (auto* decimal = qobject_cast<QDoubleSpinBox*>(field))
            connect(decimal, &QDoubleSpinBox::valueChanged, this, changed);
        else if (auto* edit = qobject_cast<QLineEdit*>(field))
            connect(edit, &QLineEdit::textChanged, this, changed);
    }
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

void QualityLab::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);
    // A nonmodal Lab can outlive an edit. Refresh from read-only callbacks,
    // never from the expensive timeline preparation or commit callbacks.
    if (event->type() == QEvent::ActivationChange && isActiveWindow() && timelineProvider && !isBusy()) {
        if (describeTimeline) media->setText(describeTimeline());
        refreshRecipe();
    }
}

void QualityLab::setTimelineProvider(TimelineProvider provider, std::function<QString()> describe,
    std::function<QJsonObject()> expectedMaster, std::function<int()> frameRate)
{
    if (isBusy()) return;
    timelineProvider = std::move(provider);
    describeTimeline = std::move(describe);
    expectedTimelineMaster = std::move(expectedMaster);
    timelineRate = std::move(frameRate);
    sourceRate = 0;
    timelineInput = true;
    scope->show();
    preserveCanvas->show();
    sourceTrim->hide();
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

bool QualityLab::verifyRender(const QString& input, const QString& output, const QJsonArray& effects, bool restore, bool clean)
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
    setSettings({{"preset", (restore || clean) ? "Clean" : "TikTok Master"}, {"customScratch", ""}, {"restoration_model", "Off"}});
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

bool QualityLab::resetToDefaults()
{
    if (isBusy() || !isEnabled()) return false;
    if (persist) {
        QSettings store;
        store.remove("qualityLab/lastRecipe");
        store.sync();
        if (store.status() != QSettings::NoError) {
            status->setText("Could not clear the last Quality Lab settings. Check your preferences folder.");
            return false;
        }
    }
    preserveCanvas->setChecked(true);
    useEditorEffects->setChecked(false);
    setSettings(defaultRecipe);
    hasRecipe = true;
    // Stop both a pending user edit and any autosave scheduled by setSettings.
    recipeAutosave.stop();
    progress->hide();
    timing->hide();
    status->setText("Quality Lab defaults restored. Your source, time range and saved presets are unchanged.");
    return true;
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
    appliedPreset = qobject_cast<QComboBox*>(fields.value("preset"))->currentText();
    reconcileMotion(false);
    refreshRecipe();
}

void QualityLab::applyTimelinePreset()
{
    auto values = timelinePresets.value("defaults").toObject().value(requestedPreset).toObject();
    bool complete = true;
    for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
        if (it.key() == "customScratch" || it.key() == "start" || it.key() == "duration") continue;
        if (!values.contains(it.key())) { complete = false; break; }
    }
    if (!complete || values.value("preset").toString() != requestedPreset || !timelineRate
        || timelinePresets.value("fps").toInt() != timelineRate()) {
        timelinePresets = {};
        status->setText("Could not match the preset to the current timeline. Choose the preset again.");
        return;
    }
    if (preserveCanvas->isChecked()) {
        values.insert("resolution", "Source");
        values.insert("fit", "Fit / black bars");
    }
    setSettings(values);
    hasRecipe = true;
    if (describeTimeline) media->setText(describeTimeline());
    status->setText(requestedPreset + " applied. Timeline edits will be included when rendering.");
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

void QualityLab::refreshRecipe()
{
    const auto values = settings();
    const auto method = values.value("frame_method").toString();
    const auto temporal = values.value("motion_blur_mode").toString();
    const bool fluid = temporal.startsWith("Cazy Fluid Motion");
    const bool fluidGpu = fluid && temporal.endsWith("RIFE GPU");
    fields.value("motion_blur")->setEnabled(!fluid);
    fields.value("fluid_shutter")->setEnabled(fluid);
    fields.value("fluid_scene_guard")->setEnabled(fluid);
    fields.value("fluid_gpu_quality")->setEnabled(fluidGpu);

    const bool locked = timelineProvider && preserveCanvas->isChecked();
    QString size = locked ? QString("Edited canvas") : values.value("resolution").toString();
    if (size == "Source") size = "Original size";
    const auto input = timelineRate ? double(timelineRate()) : sourceRate;
    const auto fps = values.value("fps").toInt();
    const auto target = fps > 0 ? fps : qRound(input);
    const auto rate = target > 0 ? QString::number(target) + " fps" : QString("Source fps");
    recipeTitle->setText(size + "  ·  " + rate + "  ·  MP4");
    for (auto row = recipeRows.cbegin(); row != recipeRows.cend(); ++row)
        row.value()->setText(values.value(row.key()).toString());
    if (locked) recipeRows.value("fit")->setText("Edited canvas");
    const bool aiUpscale = values.value("upscale").toString() != "Lanczos";
    const bool interpolating = method != "Native / Duplicate" && input > 0
        && target > input + (method == "RIFE AI" ? .5 : .4);
    fields.value("ai_speed")->setEnabled(aiUpscale && !interpolating);
    if (!aiUpscale) recipeRows.value("ai_speed")->setText("Off");
    else if (interpolating) recipeRows.value("ai_speed")->setText("All source frames");
    if (!fluid) {
        const auto amount = values.value("motion_blur").toInt();
        recipeRows.value("motion_blur_mode")->setText(amount ? temporal + "  ·  " + QString::number(amount) : "Off");
    }

    // Explain the worker's applicable mode without changing the recipe or
    // rendering a timeline master to find its FPS.
    QString hint;
    frameRateIssue.clear();
    if (fluid && input > 0 && target > input * (fluidGpu ? 2. : 1.) + .1) {
        frameRateIssue = fluidGpu ? "GPU Fluid Motion needs an output rate no higher than double the input rate."
                                  : "Fluid Motion needs an output rate at or below the input rate.";
        frameRateIssue += " Lower the frame rate or choose Temporal mix.";
    } else if (fluid && input > 240 && temporal.endsWith("Optical Flow")) {
        frameRateIssue = "Fluid Motion with Optical Flow supports sources up to 240 fps. Choose another temporal effect.";
    } else if (fluid) {
        // Mirror the Studio renderer's exposure integration limit, including
        // GPU sampling before output decimation. Avoid a doomed timeline bake.
        double samples = input;
        if (fluidGpu) {
            const auto level = values.value("fluid_gpu_quality").toString();
            const double cap = level == "Fast" ? 60. : level == "Balanced" ? 120. : 240.;
            samples = 2 * qMin(input, qMax(cap, target / 2.));
        } else if (temporal.endsWith("Optical Flow"))
            samples = qMax(240., std::ceil(input * 2));
        if (input > 0 && target > 0 && samples * values.value("fluid_shutter").toInt() / (360. * target) > 16. + 1e-8)
            frameRateIssue = "This exposure exceeds 16 samples. Lower the shutter angle or raise the output frame rate.";
        hint = QString("Fluid Motion uses a %1° shutter and controls its own sampling.")
            .arg(values.value("fluid_shutter").toInt());
    } else if (method != "Native / Duplicate") {
        hint = !fps || (input > 0 && !interpolating)
            ? "Frame generation is idle at this rate. Choose a higher output frame rate to create new frames."
            : (method == "RIFE AI" ? "RIFE generates extra frames on the GPU when output FPS is higher."
                                  : "Optical Flow generates extra frames on the CPU when output FPS is higher.");
    } else if (input > 0 && target > input + .5) {
        hint = "Extra frames will repeat. Choose Optical Flow or RIFE AI in Motion to generate new frames.";
    } else {
        hint = testSource ? "Test a demanding interval with this recipe before rendering the full range."
                          : "Render a sample to check up to three seconds with this recipe.";
    }
    recipeHint->setText(frameRateIssue.isEmpty() ? hint : "Check frame rate\n" + frameRateIssue);
}

void QualityLab::chooseSource()
{
    const auto file = pickMediaFiles(this, "Choose Quality Lab source", source,
        "Video (*.mp4 *.mov *.mkv *.avi *.webm *.m4v)", false).value(0);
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
    sourceRate = 0;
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
    sourceRate = 0;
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
    refreshRecipe();
    if (!frameRateIssue.isEmpty()) {
        progress->hide();
        timing->hide();
        status->setText(frameRateIssue);
        return;
    }
    if (sample && timelineProvider && testSource) {
        chooseTest();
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
    if (!preparedInput) {
        progress->hide();
        timing->hide();
    }
    if (mode == "render" && !preparedInput) {
        timelineSucceeded = false;
        timelineResult.clear();
        refreshRecipe();
        if (!frameRateIssue.isEmpty()) {
            status->setText(frameRateIssue);
            return;
        }
        const auto scratch = (forcedRecipe.isEmpty() ? settings() : forcedRecipe)
            .value("customScratch").toString().trimmed();
        if (!scratch.isEmpty()) {
            if (!QDir::isAbsolutePath(scratch) || !QFileInfo(scratch).isDir()) {
                status->setText("Choose an existing local scratch folder.");
                return;
            }
            QTemporaryDir check(QDir(scratch).filePath(".cazy-quality-check-XXXXXX"));
            if (!check.isValid()) {
                status->setText("Choose an existing writable local scratch folder.");
                return;
            }
        }
        const auto error = sourceGuard && sourceGuard(destination)
            ? tr("Choose an output different from the original footage.")
            : prepareOutput(destination, source);
        if (!error.isEmpty()) {
            status->setText(error);
            return;
        }
    }
    const bool defaultsOnly = mode == "timelinePresets";
    if (timelineProvider && !preparedInput && mode != "setup" && mode != "preflight" && !defaultsOnly) {
        masterContract = expectedTimelineMaster ? expectedTimelineMaster() : QJsonObject{};
        preparingTimeline = true;
        media->setText(describeTimeline());
        controls->setEnabled(false);
        status->setText("Preparing current edited timeline, including speed, audio and effects…");
        timelineProvider([this, mode, destination, sample, usePreset](bool ok, const QString& result) {
            const auto cleanup = qScopeGuard([this] {
                if (testing() && !isBusy()) finishTest(false);
            });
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
    if (!workspace.isValid() || (!defaultsOnly && (!VideoExport::isAvailable()
        || (source.isEmpty() && mode != "preflight" && mode != "setup")))) {
        status->setText("Quality Lab needs a source video, a writable workspace and the media tools.");
        return;
    }
    const auto python = studioPython();
    if (python.isEmpty()) {
        status->setText("Quality Lab needs Python. Install Python 3.11 or newer with Add to PATH enabled, "
                        "or repair the Vector Motion runtime. Restart CAI afterward.");
        return;
    }

    for (const auto* name : {"engine.py", "quality_engine.py", "quality_worker.py", "quality_compat.py", "install_ai_addons.py"}) {
        const auto target = workspace.filePath(name);
        if (!QFile::exists(target) && !QFile::copy(QString(":/quality-lab/") + name, target)) {
            status->setText("Could not prepare the Quality Lab worker.");
            return;
        }
    }
    if (defaultsOnly) {
        launchWorker(python, mode, {{"mode", mode}, {"fps", timelineRate()}});
        return;
    }
    const bool mediaSetup = mode == "setup" && destination == "FFmpeg";
    const auto state = mediaSetup ? workspace.path() : QDir(cazyCacheDirectory()).filePath("QualityLab");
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
        if (!testing()) setSettings(managed);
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
    const auto compatibilityTool = studioCompatibilityFFmpeg();
    const auto effects = !timelineInput && editorEffects && useEditorEffects->isChecked() ? editorEffects() : QJsonArray{};
    QJsonObject request{{"timelineMaster", editorJob ? masterContract : QJsonObject{}},
        {"preserveCanvas", editorJob && preserveCanvas->isChecked()}, {"mode", mode}, {"source", source}, {"output", destination}, {"sample", sample},
        {"preset", values.value("preset")}, {"settings", mode == "probe" && (usePreset || !hasRecipe) ? QJsonObject{} : values},
        {"ffmpeg", compatibilityTool.isEmpty() ? VideoExport::ffmpegExecutable() : compatibilityTool},
        {"ffprobe", VideoExport::ffprobeExecutable()}, {"legacyFFmpeg", compatibilityTool}, {"primary", config.primary},
        {"scratch", scratchPath}, {"privateState", state}, {"previewDirectory", workspace.path()}, {"visualFx", effects}};
    if (mode == "render")
        request.insert("recoveryDirectory", QDir(cazyExportsDirectory()).filePath("Recovered"));
    if (testing()) request.insert("newTestOnly", true);
    if (mediaSetup) {
        request.insert("mediaApproved", true);
        request.insert("mediaRoot", studioMediaRoot());
        request.insert("mediaLicense", QDir(QCoreApplication::applicationDirPath()).filePath("licenses/GPL-3.0.txt"));
    }
    launchWorker(python, mode, request);
}

void QualityLab::launchWorker(const QString& python, const QString& mode, const QJsonObject& request)
{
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
    cancel->setVisible(cancel->isEnabled());
    progress->setVisible(mode == "render" || mode == "setup");
    progress->setValue(0);
    progress->setFormat("0% · ETA estimating…");
    renderClock.start();
    lastProgressClock.start();
    timing->setText("Elapsed 00:00:00 · ETA estimating…");
    timing->setVisible(mode == "render" || mode == "setup" || mode == "compare");
    if (mode == "render" || mode == "setup" || mode == "compare") timingExpiry.start();
    status->setText(mode == "timelinePresets" ? "Loading timeline presets…" : "Starting Quality Lab…");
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
    if (currentMode == "timelinePresets" && event != "error") {
        if (event == "timelinePresets") timelinePresets = response;
        return;
    }
    if (event == "preflight") {
        status->setText(response.value("text").toString());
        if (currentMode == "setup") {
            timingExpiry.stop();
            timing->hide();
            progress->setValue(100);
            progress->setFormat("100% · Installed");
        }
    } else if (event == "inspect") {
        QMessageBox::information(this, "Video quality inspector", response.value("text").toString());
        status->setText("Quality inspection complete.");
    } else if (event == "probe") {
        // Keep sub-frame-rate precision. The readable summary is rounded.
        sourceRate = response.value("fps").toDouble();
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
        const auto text = response.value("text").toString();
        status->setText(event == "error" ? workerError(text) : text);
        if (event == "error") {
            renderFailed = true;
            progress->setFormat("Failed · %p%");
            const QFileInfo recovered(response.value("recovered").toString());
            if (persist && !testing() && recovered.isAbsolute() && recovered.isFile()
                && recovered.suffix().compare("mp4", Qt::CaseInsensitive) == 0) {
                // A valid recovery is available to open, but the requested
                // destination failed. Do not persist it as a successful job.
                lastOutput = recovered.absoluteFilePath();
                openOutput->setText("Open recovery copy");
                openOutput->setEnabled(true);
            }
        }
    } else if (event == "complete") {
        timelineSucceeded = true;
        timelineResult = response.value("output").toString();
        if (testing()) return; // Confirm worker exit and target before announcing a saved test.
        if (persist) {
            auto recipe = settings();
            recipe.remove("start");
            recipe.remove("duration");
            lastOutput = response.value("output").toString();
            openOutput->setText("Open last export");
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
        timingExpiry.stop();
        timing->hide();
        const QPixmap original(response.value("original").toString());
        const QPixmap enhanced(response.value("enhanced").toString());
        if (original.isNull() || enhanced.isNull()) {
            status->setText("Could not read both comparison stills. Check the workspace and try again.");
            return;
        }
        auto* dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle("Quality Lab spatial comparison");
        auto* columns = new QVBoxLayout(dialog);
        auto* labels = new QHBoxLayout;
        labels->addWidget(labLabel("Original", "section", dialog));
        labels->addStretch();
        labels->addWidget(labLabel("Enhanced", "accent", dialog));
        columns->addLayout(labels);
        auto* split = new QSlider(Qt::Horizontal, dialog);
        split->setAccessibleName("Original image percentage");
        split->setRange(0, 100);
        split->setValue(50);
        columns->addWidget(new StillComparison(original, enhanced, split, dialog), 1);
        columns->addWidget(split);
        auto* note = labLabel("Drag the divider or use the arrow keys. This still excludes temporal and neural effects.",
                              "muted", dialog);
        note->setWordWrap(true);
        columns->addWidget(note);
        EditorViewport::fit(dialog, dialog->sizeHint().expandedTo({360, 240}));
        dialog->show();
        status->setText("Spatial preview ready.");
    }
}

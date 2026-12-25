#include "motion_studio.h"
#include "editor_number_field.h"
#include "studio_defaults.h"
#ifdef Q_OS_WIN
#include "motion_viewport.h"
#endif

#include "storage_paths.h"
#include "video_export.h"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#include <QAudioOutput>
#include <QComboBox>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QTimer>
#include <QSpinBox>
#include <QFileDialog>
#include "media_picker.h"
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QStackedWidget>
#include <QRegularExpression>
#include <QTextCursor>
#include <QSlider>
#include <QStandardPaths>
#include <QTableWidget>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>
#include <QVideoWidget>

namespace {
bool writeJson(const QString& path, const QJsonObject& object)
{
    QSaveFile file(path);
    const auto data = QJsonDocument(object).toJson(QJsonDocument::Compact);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QString findBlender()
{
    const auto saved = QSettings().value("motionStudio/blender").toString();
    if (QFileInfo(saved).isFile()) return saved;
    const auto executable = QStandardPaths::findExecutable("blender");
    if (!executable.isEmpty()) return executable;
    const QDir base(qEnvironmentVariable("ProgramFiles") + "/Blender Foundation");
    for (const auto& folder : base.entryList({"Blender *"}, QDir::Dirs, QDir::Name | QDir::Reversed)) {
        const auto path = base.filePath(folder + "/blender.exe");
        if (QFileInfo(path).isFile()) return path;
    }
    return {};
}
}

MotionStudio::MotionStudio(QWidget* parent)
    : QDialog(parent), workspace(QDir(cazyTempDirectory()).filePath("motion-studio-XXXXXX"))
{
    setWindowTitle("CAZY AI 3D Studio");
    setWindowFlags(Qt::Window | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    resize(1180, 780);
    auto* layout = new QVBoxLayout(this);
    controls = new QWidget(this);
    layout->addWidget(controls, 1);
    auto* body = new QVBoxLayout(controls);
    body->setContentsMargins(0, 0, 0, 0);
    auto* top = new QHBoxLayout;
    body->addLayout(top);
    auto* import = new QPushButton("Import reference video…");
    auto* setupButton = new QPushButton("Set up local capture");
    analyzeButton = new QPushButton("Detect performers");
    mode = new QComboBox;
    mode->setObjectName("characterReplacementMode");
    mode->addItems({"Motion copy / transparent", "Character Replacement (beta)"});
    top->addWidget(mode);
    top->addWidget(import);
    top->addWidget(analyzeButton);
    top->addStretch();
    top->addWidget(setupButton);
    connect(import, &QPushButton::clicked, this, &MotionStudio::pickVideo);
    connect(setupButton, &QPushButton::clicked, this, &MotionStudio::setup);
    connect(analyzeButton, &QPushButton::clicked, this, &MotionStudio::analyze);

    auto* help = new QLabel("1  Import one continuous shot     2  Assign one rig to a continuous track     3  Replace and review");
    help->setWordWrap(true);
    help->hide();
    firstPerformer = new QLabel;
    firstPerformer->hide();
    top->insertWidget(3, firstPerformer);
    body->addWidget(help);
    connect(mode, &QComboBox::currentIndexChanged, this, [this, help] {
        help->setVisible(replacing());
        generateButton->setText(replacing() ? "Replace character" : "Generate animation");
        exportVideo->setText(replacing() ? "Export replacement MP4…" : "Export transparent MOV…");
        if (!reference.isEmpty()) analyze();
    });
    auto* screens = new QHBoxLayout;
    body->addLayout(screens, 3);
    auto* referenceColumn = new QVBoxLayout;
    screens->addLayout(referenceColumn, 1);
    referenceColumn->addWidget(new QLabel("Reference video"));
    auto* referenceVideo = new QVideoWidget;
    referenceVideo->setMinimumSize(300, 180);
    referenceColumn->addWidget(referenceVideo, 1);
    referencePlayer = new QMediaPlayer(this);
    referencePlayer->setVideoOutput(referenceVideo);

    auto* reviewColumn = new QVBoxLayout;
    screens->addLayout(reviewColumn, 1);
    auto* reviewHeader = new QHBoxLayout;
    reviewColumn->addLayout(reviewHeader);
    reviewHeader->addWidget(new QLabel("3D preview"), 1);
    showRender = new QPushButton("Show rendered video");
    showRender->hide();
    reviewHeader->addWidget(showRender);
    reviewStack = new QStackedWidget;
    auto* placeholder = new QLabel("Generate an animation to review the scene here.");
    placeholder->setAlignment(Qt::AlignCenter);
    reviewStack->addWidget(placeholder);
    auto* reviewVideo = new QVideoWidget;
    reviewVideo->setMinimumSize(300, 180);
    reviewStack->addWidget(reviewVideo);
    reviewColumn->addWidget(reviewStack, 1);
    reviewPlayer = new QMediaPlayer(this);
    reviewPlayer->setVideoOutput(reviewVideo);
#ifdef Q_OS_WIN
    if (workspace.isValid()) {
        viewport = new MotionViewport(workspace.path(), reviewStack);
        reviewStack->addWidget(viewport);
        connect(viewport, &MotionViewport::available, this, [this] {
            viewportReady = true;
            const bool composite = replacing() && !reviewPlayer->source().isEmpty();
            reviewStack->setCurrentIndex(composite ? 1 : 2);
            showRender->setText(composite ? "Show interactive 3D" : "Show rendered video");
            showRender->setVisible(!reviewPlayer->source().isEmpty());
        });
        connect(viewport, &MotionViewport::unavailable, this, [this](const QString& reason) {
            viewportError = reason;
            viewportReady = false;
            showRender->hide();
            if (!reviewPlayer->source().isEmpty()) reviewStack->setCurrentIndex(1);
            statusLabel->setText(reason + " The Blender scene is still available.");
        });
        connect(showRender, &QPushButton::clicked, this, [this] {
            if (!viewportReady) return;
            const bool render = reviewStack->currentWidget() == viewport;
            reviewStack->setCurrentIndex(render ? 1 : 2);
            showRender->setText(render ? "Show interactive 3D" : "Show rendered video");
        });
    }
#endif
    referencePlayer->setAudioOutput(new QAudioOutput(this));
    auto* playback = new QHBoxLayout;
    body->addLayout(playback);
    auto* play = new QPushButton("Play / pause");
    position = new QSlider(Qt::Horizontal);
    playback->addWidget(play);
    playback->addWidget(position, 1);
    connect(play, &QPushButton::clicked, this, [this] {
        if (referencePlayer->playbackState() == QMediaPlayer::PlayingState) referencePlayer->pause();
        else referencePlayer->play();
    });
    connect(referencePlayer, &QMediaPlayer::playbackStateChanged, this, [this](auto state) {
        if (state == QMediaPlayer::PlayingState && !reviewPlayer->source().isEmpty()) {
            reviewPlayer->setPosition(referencePlayer->position());
            reviewPlayer->play();
        } else reviewPlayer->pause();
#ifdef Q_OS_WIN
        if (viewport) viewport->setClock(referencePlayer->position(), state == QMediaPlayer::PlayingState);
#endif
    });
    connect(referencePlayer, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        position->setRange(0, int(qMin<qint64>(duration, INT_MAX)));
    });
    connect(referencePlayer, &QMediaPlayer::positionChanged, this, [this](qint64 ms) {
        if (!position->isSliderDown()) position->setValue(int(ms));
        if (!reviewPlayer->source().isEmpty() && qAbs(reviewPlayer->position() - ms) > 140)
            reviewPlayer->setPosition(ms);
#ifdef Q_OS_WIN
        if (viewport) viewport->setClock(ms, referencePlayer->playbackState() == QMediaPlayer::PlayingState);
#endif
    });
    connect(position, &QSlider::sliderMoved, this, [this](int ms) {
        referencePlayer->setPosition(ms);
        reviewPlayer->setPosition(ms);
#ifdef Q_OS_WIN
        if (viewport) viewport->setClock(ms, referencePlayer->playbackState() == QMediaPlayer::PlayingState);
#endif
    });
    connect(referencePlayer, &QMediaPlayer::errorOccurred, this, [this](auto, const QString& reason) {
        statusLabel->setText("Reference playback: " + reason);
    });
    connect(reviewPlayer, &QMediaPlayer::errorOccurred, this, [this](auto, const QString& reason) {
        statusLabel->setText("Video review: " + reason + " You can still open the 3D scene in Blender.");
    });

    summary = new QLabel("Import a reference video to find performers.");
    summary->setTextFormat(Qt::PlainText);
    body->addWidget(summary);
    report = new QLabel;
    report->setWordWrap(true);
    report->setTextFormat(Qt::PlainText);
    report->hide();
    body->addWidget(report);
    tracks = new QTableWidget(0, 4);
    tracks->setHorizontalHeaderLabels({"Performer", "Coverage", "Rigged model", "Include"});
    tracks->verticalHeader()->hide();
    tracks->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    body->addWidget(tracks, 2);
    auto* addModel = new QPushButton("Import rigged model…");
    auto* modelOptions = new QHBoxLayout;
    body->addLayout(modelOptions);
    modelOptions->addWidget(addModel);
    modelOptions->addStretch();
    connect(addModel, &QPushButton::clicked, this, [this] {
        const auto files = QFileDialog::getOpenFileNames(this, "Import rigged models", {},
            "Rigged models (*.glb *.gltf *.fbx *.vrm)");
        for (const auto& path : files) {
            if (models.contains(path)) continue;
            models.append(path);
            for (int row = 0; row < tracks->rowCount(); ++row) {
                auto* combo = qobject_cast<QComboBox*>(tracks->cellWidget(row, 2));
                combo->addItem(QFileInfo(path).fileName(), path);
                if (replacing() && tracks->rowCount() == 1 && files.size() == 1)
                    combo->setCurrentIndex(combo->count() - 1);
            }
        }
    });

    auto* advanced = new QToolButton;
    advanced->setText("Advanced");
    advanced->setCheckable(true);
    modelOptions->addWidget(advanced);
    auto* advancedPanel = new QWidget;
    body->addWidget(advancedPanel);
    auto* advancedLayout = new QVBoxLayout(advancedPanel);
    auto* correction = new QHBoxLayout;
    advancedLayout->addLayout(correction);
    firstId = new QComboBox;
    secondId = new QComboBox;
    auto* swap = new QPushButton("Swap IDs from playhead");
    swap->setToolTip("Pick two track IDs and seek to the first frame that should be swapped.");
    auto* clear = new QPushButton("Clear swaps");
    correction->addWidget(firstId);
    correction->addWidget(secondId);
    correction->addWidget(swap);
    correction->addWidget(clear);
    connect(swap, &QPushButton::clicked, this, &MotionStudio::addSwap);
    connect(clear, &QPushButton::clicked, this, [this] { swaps = {}; statusLabel->setText("ID swaps cleared."); });
    auto* paths = new QHBoxLayout;
    advancedLayout->addLayout(paths);
    saveBlend = new QPushButton("Export Blender scene...");
    paths->addWidget(saveBlend);
    connect(saveBlend, &QPushButton::clicked, this, [this] { exportFile("Scene.blend", "Blender scene (*.blend)"); });
    auto* detectorBudget = new QHBoxLayout;
    advancedLayout->addLayout(detectorBudget);
    detectorBudget->addWidget(new QLabel("Simultaneous pose candidates"));
    maxPoses = new EditorNumberField<QSpinBox>;
    maxPoses->setRange(1, 64);
    maxPoses->setValue(8);
    maxPoses->setToolTip("Increase for crowded scenes. Detect performers again to apply.");
    detectorBudget->addWidget(maxPoses);
    padding = new EditorNumberField<QSpinBox>;
    padding->setRange(0, 100);
    padding->setValue(24);
    padding->setPrefix("Mask padding: ");
    padding->setSuffix(" px");
    padding->setToolTip("Increase if edges of the original performer remain. Generate again to apply.");
    padding->hide();
    connect(mode, &QComboBox::currentIndexChanged, padding, [this] { padding->setVisible(replacing()); });
    auto* replacementOptions = new QHBoxLayout;
    advancedLayout->addLayout(replacementOptions);
    replacementOptions->addWidget(padding);
    foreground = new EditorNumberField<QSpinBox>;
    foreground->setRange(0, 80);
    foreground->setPrefix("Keep original bottom: ");
    foreground->setSuffix("%");
    foreground->setToolTip("Preserve a foreground crowd or railing along the bottom. Generate again to apply.");
    foreground->hide();
    connect(mode, &QComboBox::currentIndexChanged, foreground, [this] { foreground->setVisible(replacing()); });
    replacementOptions->addWidget(foreground);
    replacementOptions->addStretch();
    auto* enhancements = new QHBoxLayout;
    advancedLayout->addLayout(enhancements);
    depth = new QCheckBox("Foreground depth");
    cameraTracking = new QCheckBox("Track pan, roll and zoom");
    detail = new QCheckBox("Face and fingers");
    for (auto* option : {depth, cameraTracking, detail}) {
        enhancements->addWidget(option);
        option->hide();
        option->setChecked(true);
        connect(mode, &QComboBox::currentIndexChanged, option, [this, option] { option->setVisible(replacing()); });
    }
    enhancements->addStretch();
    detectorBudget->addStretch();
    makeFbx = new QCheckBox("Also generate FBX");
    detectorBudget->addWidget(makeFbx);
    // Changing the workspace mode would rerun detection and lose manual
    // track assignments. Keep it, the bone map, ID swaps and scene keys.
    modelOptions->addWidget(StudioDefaults::button("motionResetDefaults",
        "Restore capture, replacement and FBX options. Keep the current mode, tracks, models and scene edits.",
        maxPoses, padding, foreground, depth, cameraTracking, detail, makeFbx));
    saveFbx = new QPushButton("Export FBX...");
    detectorBudget->addWidget(saveFbx);
    connect(saveFbx, &QPushButton::clicked, this, [this] { exportFile("Scene.fbx", "Autodesk FBX (*.fbx)"); });
    auto* chooseBlender = new QPushButton("Locate Blender…");
    auto* chooseMap = new QPushButton("Load bone map JSON…");
    boneMap = new QLineEdit;
    boneMap->setObjectName("motionBoneMap");
    boneMap->setPlaceholderText("Optional map keyed by performer ID");
    paths->addWidget(chooseBlender);
    paths->addWidget(chooseMap);
    paths->addWidget(boneMap, 1);
    connect(chooseBlender, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, "Locate Blender", blender, "Blender (blender.exe)");
        if (!path.isEmpty()) {
            blender = path;
            QSettings().setValue("motionStudio/blender", path);
        }
    });
    connect(chooseMap, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, "Open bone map", {}, "JSON (*.json)");
        if (!path.isEmpty()) boneMap->setText(path);
    });
    auto* sceneControls = new QPushButton("Edit camera, lights and bone keys…");
    advancedLayout->addWidget(sceneControls);
    connect(sceneControls, &QPushButton::clicked, this, [this] {
        bool ok=false;
        const auto initial=sceneEdits.isEmpty()?QJsonObject{{"camera",QJsonArray{}},{"lights",QJsonArray{}},{"bones",QJsonArray{}}}:sceneEdits;
        const auto text=QInputDialog::getMultiLineText(this,"Editable 3D scene",
            "Camera keys: ms, position [x,y,z], target [x,y,z], zoom. Lights: position, target, power. Bone keys: actor (track ID), bone (actual name), ms, rotation [w,x,y,z]. Generate to apply.",
            QString::fromUtf8(QJsonDocument(initial).toJson(QJsonDocument::Indented)),&ok);
        if(!ok) return;
        const auto doc=QJsonDocument::fromJson(text.toUtf8());
        if(!doc.isObject()||text.size()>256000){QMessageBox::warning(this,"3D scene","Use a JSON object under 256 KB.");return;}
        sceneEdits=doc.object();
        statusLabel->setText("Scene edits saved for the next generation.");
    });
    advancedPanel->hide();
    connect(advanced, &QToolButton::toggled, advancedPanel, &QWidget::setVisible);

    auto* actions = new QHBoxLayout;
    body->addLayout(actions);
    generateButton = new QPushButton("Generate animation");
    openScene = new QPushButton("Open interactive scene");
    exportScene = new QPushButton("Export animated GLB…");
    exportVideo = new QPushButton("Export transparent MOV…");
    sendVideo = new QPushButton("Send to CAI timeline…");
    for (auto* button : {generateButton, openScene, exportScene, exportVideo, sendVideo})
        actions->addWidget(button);
    connect(generateButton, &QPushButton::clicked, this, &MotionStudio::generate);
    connect(openScene, &QPushButton::clicked, this, [this] {
        if (!QProcess::startDetached(blender, {"--disable-autoexec", QDir(output).filePath("Scene.blend")}))
            statusLabel->setText("Could not open Blender.");
    });
    connect(exportScene, &QPushButton::clicked, this, [this] { exportFile("Scene.glb", "Animated glTF (*.glb)"); });
    const auto saveVideo = [this](bool send) {
        if (replacing()) exportFile("Replacement.mp4", "Replacement video (*.mp4)", send);
        else exportFile("Scene.mov", "Transparent video (*.mov)", send);
    };
    connect(exportVideo, &QPushButton::clicked, this, [saveVideo] { saveVideo(false); });
    connect(sendVideo, &QPushButton::clicked, this, [saveVideo] { saveVideo(true); });

    auto* progress = new QHBoxLayout;
    layout->addLayout(progress);
    statusLabel = new QLabel;
    statusLabel->setTextFormat(Qt::PlainText);
    statusLabel->setWordWrap(true);
    cancel = new QPushButton("Cancel job");
    progress->addWidget(statusLabel, 1);
    progress->addWidget(cancel);
    connect(cancel, &QPushButton::clicked, this, [this] { if (job != Job::Setup) worker.kill(); });
    auto* details = new QToolButton;
    details->setText("Job log");
    details->setCheckable(true);
    progress->addWidget(details);
    logView = new QPlainTextEdit;
    logView->setReadOnly(true);
    logView->setMaximumHeight(125);
    logView->hide();
    layout->addWidget(logView);
    connect(details, &QToolButton::toggled, logView, &QWidget::setVisible);
    connect(&worker, &QProcess::readyReadStandardOutput, this, [this] {
        const auto chunk = QString::fromLocal8Bit(worker.readAllStandardOutput());
        workerLog = (workerLog + chunk).right(24000);
        if (job == Job::Capture && replacing() && firstPerformer->isHidden()
            && workerLog.contains("CAI_FIRST_PERFORMER")) {
            const QPixmap first(QDir(sceneDirectory).filePath("track-1.jpg"));
            if (!first.isNull()) {
                firstPerformer->setPixmap(first.scaled(52, 44, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                firstPerformer->setToolTip("First candidate. Checking continuity across the shot.");
                firstPerformer->show();
            }
        }
        logView->setPlainText(workerLog);
        logView->moveCursor(QTextCursor::End);
        const auto lines = chunk.trimmed().split('\n');
        if (!lines.isEmpty()) {
            const auto last = lines.last().trimmed().left(200);
            statusLabel->setText(last == "CAI_FIRST_PERFORMER" ? "First candidate found. Checking the rest of the shot…" : last);
        }
    });
    connect(&worker, &QProcess::finished, this, &MotionStudio::finished);
    connect(&worker, &QProcess::errorOccurred, this, [this](auto error) {
        if (error == QProcess::FailedToStart) {
            job = Job::Idle;
            statusLabel->setText(worker.errorString());
            updateControls();
        }
    });
#ifdef Q_OS_WIN
    worker.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
#endif
    worker.setProcessChannelMode(QProcess::MergedChannels);
    blender = findBlender();
    for (const auto* name : {"capture.py", "replace.py", "vision.py", "retarget.py", "setup_runtime.py", "requirements.txt"}) {
        if (!workspace.isValid() || !QFile::copy(QString(":/motion-studio/") + name, script(name)))
            statusLabel->setText("Could not prepare the 3D Studio working directory.");
    }
    updateControls();
}

MotionStudio::~MotionStudio()
{
#ifdef Q_OS_WIN
    delete viewport;
#endif
    if (worker.state() != QProcess::NotRunning) {
        worker.disconnect(this);
        worker.kill();
        worker.waitForFinished(3000);
    }
}

QString MotionStudio::blenderPath()
{
    return findBlender();
}

QString MotionStudio::runtime()
{
    const auto legacy = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
        .filePath("MotionStudio/v1");
    const auto primary = cazyStorageConfig().primary;
    if (primary.isEmpty() || !QFileInfo(primary).isWritable())
        return legacy;
    const auto local = QDir(primary).filePath("Dependencies/MotionStudio/v1");
    if (QFileInfo(QDir(legacy).filePath("ready-v1")).isFile()
        && !QFileInfo(QDir(local).filePath("ready-v1")).isFile())
        return legacy;
    return local;
}

QString MotionStudio::script(const QString& name) const
{
    return workspace.filePath(name);
}

bool MotionStudio::verifyReplacement(const QString& video, const QString& rig, const QString& destination)
{
    if (!QFileInfo(video).isFile() || !QFileInfo(rig).isFile() || QFileInfo::exists(destination)
        || !QFileInfo(QDir(runtime()).filePath("ready-v1")).isFile()) return false;
    const auto wait = [this] {
        QEventLoop loop;
        QTimer poll;
        connect(&poll, &QTimer::timeout, &loop, [&] { if (job == Job::Idle) loop.quit(); });
        poll.start(50);
        QTimer::singleShot(180000, &loop, &QEventLoop::quit);
        loop.exec();
        qInfo() << statusLabel->text() << workerLog.right(450);
        return job == Job::Idle;
    };
    mode->setCurrentIndex(1);
    foreground->setValue(0);
    reference = video;
    models.append(rig);
    analyze();
    if (!wait() || !tracks->rowCount()) return false;
    qobject_cast<QComboBox*>(tracks->cellWidget(0, 2))->setCurrentIndex(1);
    generateButton->click();
    if (!wait() || !sendVideo->isEnabled() || reviewStack->currentIndex() != 1) return false;
    if (QFileInfo(QDir(runtime()).filePath("ready-detail-v1")).isFile()
        && (!report->text().contains("Camera matches") || !report->text().contains("Foreground")
            || !report->text().contains("Hands") || !report->text().contains("Face"))) return false;
    if (!QFile::copy(QDir(output).filePath("Replacement.mp4"), destination)) return false;
    emit sendToTimeline(destination, captureDuration);
    return true;
}

bool MotionStudio::replacing() const
{
    return mode->currentIndex() == 1;
}

void MotionStudio::pickVideo()
{
    const auto path = pickMediaFiles(this, "Import reference video", {},
        "Video (*.mp4 *.mov *.mkv *.avi *.m4v *.webm);;All files (*)", false).value(0);
    if (path.isEmpty()) return;
    reference = path;
    referencePlayer->setSource(QUrl::fromLocalFile(path));
    clearReview();
    capturePath.clear();
    sceneDirectory.clear();
    output.clear();
    swaps = {};
    tracks->setRowCount(0);
    firstId->clear();
    secondId->clear();
    summary->setText(QFileInfo(path).fileName() + " · Ready to detect performers");
    updateControls();
    if (QFileInfo(QDir(runtime()).filePath("ready-v1")).isFile()) analyze();
    else statusLabel->setText("Set up local capture once to start detecting performers.");
}

void MotionStudio::setup()
{
    if (!workspace.isValid()) return;
    const auto py = QStandardPaths::findExecutable("py");
    if (py.isEmpty()) {
        statusLabel->setText("Install 64-bit Python 3.11 with its Windows launcher, then run setup again.");
        return;
    }
    launch(Job::Setup, py, {"-3.11", script("setup_runtime.py"), runtime()});
}

void MotionStudio::analyze()
{
    const QDir root(runtime());
    if (reference.isEmpty() || !workspace.isValid()) return;
    if (!QFileInfo(root.filePath("ready-v1")).isFile()) {
        setup();
        return;
    }
    capturePath.clear();
    output.clear();
    clearReview();
    tracks->setRowCount(0);
    firstId->clear();
    secondId->clear();
    swaps = {};
    const auto name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir(workspace.path()).mkdir(name)) {
        statusLabel->setText("Could not create a capture folder.");
        return;
    }
    sceneDirectory = workspace.filePath(name);
    QStringList args{script("capture.py"), reference, root.filePath("pose.task"), QDir(sceneDirectory).filePath("capture.json"),
        "--max-poses", QString::number(maxPoses->value())};
    if (replacing()) args << "--masks";
    launch(Job::Capture, root.filePath("python/Scripts/python.exe"), args);
}

void MotionStudio::readCapture()
{
    const QDir directory(sceneDirectory);
    QFile file(directory.filePath("capture.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        statusLabel->setText("No capture results were written.");
        return;
    }
    const auto result = QJsonDocument::fromJson(file.readAll()).object();
    if (result.value("schema").toInt() != 1) {
        statusLabel->setText("Capture data could not be read.");
        return;
    }
    capturePath = file.fileName();
    captureDuration = result.value("duration_ms").toInteger();
    const auto list = result.value("tracks").toArray();
    tracks->setRowCount(list.size());
    for (int row = 0; row < list.size(); ++row) {
        const auto track = list.at(row).toObject();
        const auto id = track.value("id").toInt();
        const auto samples = track.value("samples").toArray();
        const auto first = samples.first().toObject().value("ms").toInt();
        const auto last = samples.last().toObject().value("ms").toInt();
        const auto name = QString("Track %1").arg(id);
        auto* performer = new QTableWidgetItem(QIcon(directory.filePath(QString("track-%1.jpg").arg(id))), name);
        performer->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        performer->setData(Qt::UserRole, id);
        tracks->setItem(row, 0, performer);
        const auto seek = [this, first] { referencePlayer->setPosition(first); };
        auto* coverage = new QPushButton(QString("%1–%2 s · %3 poses").arg(first / 1000., 0, 'f', 1)
            .arg(last / 1000., 0, 'f', 1).arg(samples.size()));
        connect(coverage, &QPushButton::clicked, this, seek);
        tracks->setCellWidget(row, 1, coverage);
        auto* model = new QComboBox;
        model->addItem("Empty");
        for (const auto& path : models) model->addItem(QFileInfo(path).fileName(), path);
        if (replacing() && list.size() == 1 && models.size() == 1) model->setCurrentIndex(1);
        tracks->setCellWidget(row, 2, model);
        auto* included = new QTableWidgetItem;
        included->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        included->setCheckState(Qt::Checked);
        tracks->setItem(row, 3, included);
        firstId->addItem(name, id);
        secondId->addItem(name, id);
    }
    tracks->setIconSize(QSize(52, 50));
    tracks->verticalHeader()->setDefaultSectionSize(56);
    tracks->resizeColumnToContents(0);
    tracks->resizeColumnToContents(1);
    if (secondId->count() > 1) secondId->setCurrentIndex(1);
    summary->setText(QString("%1 usable tracks · up to %2 detected together").arg(list.size())
        .arg(result.value("max_simultaneous").toInt()));
    if (replacing() && !QFileInfo(QDir(runtime()).filePath("ready-detail-v1")).isFile()) {
        report->setText("Choose Set up local capture for depth, face and finger tracking. Body capture is available.");
        report->show();
    }
    statusLabel->setText(list.isEmpty() ? "No usable poses found. Try a clearer, full-body reference."
                                       : "Assign a model to each track you want to animate.");
}

void MotionStudio::addSwap()
{
    const auto a = firstId->currentData().toInt();
    const auto b = secondId->currentData().toInt();
    if (a <= 0 || b <= 0 || a == b) return;
    const auto ms = referencePlayer->position();
    swaps.append(QJsonObject{{"a", a}, {"b", b}, {"ms", ms}});
    statusLabel->setText(QString("Swap %1 and %2 from %3 s · %4 corrections")
        .arg(a).arg(b).arg(ms / 1000., 0, 'f', 2).arg(swaps.size()));
}

void MotionStudio::generate()
{
    if (!QFileInfo(blender).isFile()) {
        statusLabel->setText("Install Blender 4.5 or newer, then locate it under Advanced.");
        return;
    }
    QJsonObject maps;
    if (!boneMap->text().trimmed().isEmpty()) {
        QFile file(boneMap->text().trimmed());
        QJsonParseError error;
        if (!file.open(QIODevice::ReadOnly)) {
            statusLabel->setText("Could not open the bone map.");
            return;
        }
        const auto json = QJsonDocument::fromJson(file.readAll(), &error);
        if (error.error != QJsonParseError::NoError || !json.isObject()) {
            statusLabel->setText("Bone map must contain a JSON object keyed by performer ID.");
            return;
        }
        maps = json.object();
    }
    QJsonArray assignments;
    for (int row = 0; row < tracks->rowCount(); ++row) {
        const auto path = qobject_cast<QComboBox*>(tracks->cellWidget(row, 2))->currentData().toString();
        if (path.isEmpty() || tracks->item(row, 3)->checkState() != Qt::Checked) continue;
        const auto id = tracks->item(row, 0)->data(Qt::UserRole).toInt();
        assignments.append(QJsonObject{{"tracks", QJsonArray{id}}, {"model", path}, {"mapping", maps.value(QString::number(id)).toObject()}});
    }
    if (replacing() && (assignments.size() != 1 || !sceneEdits.value("camera").toArray().isEmpty())) {
        statusLabel->setText("Replacement needs one assigned track and no custom camera keys.");
        return;
    }
    if (assignments.isEmpty()) {
        statusLabel->setText("Assign at least one model to an included performer.");
        return;
    }
    const auto name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir(sceneDirectory).mkdir(name)) {
        statusLabel->setText("Could not create an output folder.");
        return;
    }
    output = QDir(sceneDirectory).filePath(name);
    const auto jobFile = QDir(output).filePath("job.json");
    const bool enhanced = QFileInfo(QDir(runtime()).filePath("ready-detail-v1")).isFile();
    if (!writeJson(jobFile, {{"runtime", runtime()}, {"cameraTracking", replacing() && cameraTracking->isChecked()},
        {"depth", replacing() && enhanced && depth->isChecked()}, {"detail", replacing() && enhanced && detail->isChecked()},
        {"replace", replacing()}, {"padding", padding->value()}, {"foreground", foreground->value()}, {"reference", reference}, {"capture", capturePath}, {"output", output}, {"assignments", assignments}, {"swaps", swaps}, {"fbx", makeFbx->isChecked()}, {"sceneEdits", sceneEdits}})) {
        statusLabel->setText("Could not write the scene job.");
        return;
    }
    clearReview();
    if (replacing() && !enhanced) {
        report->setText("Body only. Choose Set up local capture to install foreground depth and face/hand tracking.");
        report->show();
    }
    if (replacing())
        launch(Job::Prepare, QDir(runtime()).filePath("python/Scripts/python.exe"), {script("replace.py"), jobFile});
    else launchBlender();
}

void MotionStudio::launchBlender()
{
    const auto jobFile = QDir(output).filePath("job.json");
    launch(Job::Generate, blender, {"--background", "--factory-startup", "--disable-autoexec",
        "--python-exit-code", "1", "--python", script("retarget.py"), "--", jobFile});
}

void MotionStudio::launch(Job next, const QString& program, const QStringList& args)
{
    referencePlayer->pause();
    job = next;
    workerLog.clear();
    logView->clear();
    updateControls();
    worker.start(program, args);
}

void MotionStudio::finished(int code, QProcess::ExitStatus exit)
{
    firstPerformer->hide();
    const auto completed = job;
    job = Job::Idle;
    if (code != 0 || exit != QProcess::NormalExit) {
        const auto lines = workerLog.trimmed().split('\n');
        const auto errors = lines.filter(QRegularExpression("Error:|Exception:|ERROR:|RuntimeError:|ValueError:"));
        statusLabel->setText(exit == QProcess::CrashExit ? "Job stopped. See Job log for details."
            : errors.isEmpty() ? QString("Job failed (%1). See Job log for details.").arg(code)
                               : errors.last().left(300));
        updateControls();
        return;
    }
    if (completed == Job::Setup) {
        statusLabel->setText("Local capture is ready.");
        if (!reference.isEmpty()) analyze();
    } else if (completed == Job::Capture) {
        readCapture();
    } else if (completed == Job::Prepare) {
        launchBlender();
    } else if (completed == Job::Generate) {
#ifdef Q_OS_WIN
        if (viewport) viewport->loadScene(QDir(workspace.path()).relativeFilePath(QDir(output).filePath("Scene.glb")));
#endif
        const auto ffmpeg = VideoExport::ffmpegExecutable();
        if (ffmpeg.isEmpty()) {
            statusLabel->setText("3D scene ready. FFmpeg is required for rendered review and timeline send.");
        } else {
            const QDir folder(output);
            if (replacing()) {
                QStringList args{"-hide_banner", "-v", "error", "-y", "-nostdin",
                    "-framerate", "30", "-i", folder.filePath("background/frame-%04d.png"),
                    "-framerate", "30", "-i", folder.filePath("frames/frame-%04d.png"), "-i", reference};
                auto graph = QString("[1:v]crop=iw:floor(ih*%1/100):0:0[model];"
                    "[0:v][model]overlay=shortest=1:format=auto").arg(100 - foreground->value());
                if (QFileInfo(folder.filePath("front/frame-0001.png")).isFile()) {
                    args += {"-framerate", "30", "-i", folder.filePath("front/frame-%04d.png")};
                    graph += "[scene];[scene][3:v]overlay=shortest=1:format=auto";
                }
                args += {"-filter_complex", graph + ",format=yuv420p[out]", "-map", "[out]", "-map", "2:a:0?",
                    "-c:a", "aac", "-b:a", "192k", "-c:v", "libopenh264", "-b:v", "12M", "-t",
                    QString::number(captureDuration / 1000., 'f', 3), "-movflags", "+faststart", folder.filePath("Replacement.mp4")};
                launch(Job::Encode, ffmpeg, args);
            } else launch(Job::Encode, ffmpeg, {"-hide_banner", "-v", "error", "-y", "-framerate", "30",
                "-i", folder.filePath("frames/frame-%04d.png"), "-an", "-c:v", "qtrle", "-pix_fmt", "argb",
                folder.filePath("Scene.mov")});
        }
    } else if (completed == Job::Encode) {
        reviewPlayer->setSource(QUrl::fromLocalFile(QDir(output).filePath(replacing() ? "Replacement.mp4" : "Scene.mov")));
        referencePlayer->setPosition(0);
        if (!viewportReady || replacing()) reviewStack->setCurrentIndex(1);
        if (replacing()) showRender->setText("Show interactive 3D");
        showRender->setVisible(viewportReady);
        statusLabel->setText(viewportError.isEmpty() ? "Animation ready. Use the shared playback controls to review."
            : "Rendered review is ready. " + viewportError);
        if (replacing()) {
            statusLabel->setText("Replacement ready. Check edges, background and overlaps before exporting.");
            QFile file(QDir(output).filePath("report.json"));
            if (file.open(QIODevice::ReadOnly)) {
                QStringList stats;
                if (!report->isHidden()) stats << report->text();
                for (const auto& item : QJsonDocument::fromJson(file.readAll()).array())
                    stats << item.toString();
                report->setText(stats.join("  |  "));
                report->setVisible(!stats.isEmpty());
            }
            QDir(QDir(output).filePath("front")).removeRecursively();
            QDir(QDir(output).filePath("background")).removeRecursively();
        }
        QDir(QDir(output).filePath("frames")).removeRecursively();
    }
    updateControls();
}

void MotionStudio::clearReview()
{
    report->hide();
#ifdef Q_OS_WIN
    if (viewport) viewport->loadScene({});
#endif
    viewportReady = false;
    viewportError.clear();
    showRender->hide();
    reviewPlayer->setSource({});
    reviewStack->setCurrentIndex(0);
}

void MotionStudio::updateControls()
{
    const bool idle = job == Job::Idle;
    controls->setEnabled(idle);
    cancel->setEnabled(!idle && job != Job::Setup);
    analyzeButton->setEnabled(!reference.isEmpty() && workspace.isValid());
    generateButton->setEnabled(!capturePath.isEmpty() && tracks->rowCount() > 0);
    const auto complete = [this](const QString& name) {
        return !output.isEmpty() && QFileInfo(QDir(output).filePath(name)).size() > 0;
    };
    openScene->setEnabled(complete("Scene.blend"));
    saveFbx->setEnabled(complete("Scene.fbx"));
    saveBlend->setEnabled(openScene->isEnabled());
    exportScene->setEnabled(complete("Scene.glb"));
    exportVideo->setEnabled(complete(replacing() ? "Replacement.mp4" : "Scene.mov") && !reviewPlayer->source().isEmpty());
    sendVideo->setEnabled(exportVideo->isEnabled());
}

void MotionStudio::exportFile(const QString& filename, const QString& filter, bool send)
{
    const auto path = QFileDialog::getSaveFileName(this, send ? "Save video for the timeline" : "Export scene",
        QDir(cazyExportsDirectory()).filePath(filename), filter);
    if (path.isEmpty()) return;
    if (QFileInfo(path) == QFileInfo(reference) || models.contains(path, Qt::CaseInsensitive)) {
        statusLabel->setText("Choose a new filename to preserve the original source.");
        return;
    }
    QFile source(QDir(output).filePath(filename));
    QSaveFile destination(path);
    bool ok = source.open(QIODevice::ReadOnly) && destination.open(QIODevice::WriteOnly);
    while (ok && !source.atEnd()) {
        const auto chunk = source.read(1024 * 1024);
        ok = !chunk.isEmpty() && destination.write(chunk) == chunk.size();
    }
    if (!ok || !destination.commit()) {
        statusLabel->setText("Could not save the export.");
        return;
    }
    statusLabel->setText("Saved " + QFileInfo(path).fileName());
    if (send) emit sendToTimeline(path, reviewPlayer->duration() > 0 ? reviewPlayer->duration() : captureDuration);
}

bool MotionStudio::verifyViewport(const QString& animatedGlb)
{
#ifdef Q_OS_WIN
    const auto relative = QStringLiteral("11aa/22bb/Scene.glb");
    if (!viewport || !QDir(workspace.path()).mkpath("11aa/22bb")
        || !QFile::copy(animatedGlb, workspace.filePath(relative))) return false;
    QEventLoop wait;
    connect(viewport, &MotionViewport::available, &wait, &QEventLoop::quit);
    connect(viewport, &MotionViewport::unavailable, &wait, &QEventLoop::quit);
    QTimer::singleShot(18000, &wait, &QEventLoop::quit);
    viewport->loadScene(relative);
    if (!viewportReady && viewportError.isEmpty()) wait.exec();
    if (!viewportReady) qWarning("Motion viewport failed: %s", qPrintable(viewportError));
    return viewportReady;
#else
    Q_UNUSED(animatedGlb);
    return false;
#endif
}

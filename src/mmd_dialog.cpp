#include "mmd_dialog.h"
#include "editor_number_field.h"
#include "media_picker.h"
#include "studio_defaults.h"

#include <QAudioOutput>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QVideoWidget>

namespace {
QPushButton* addButton(QBoxLayout* layout, const QString& label)
{
    auto button = new QPushButton(label);
    button->setAutoDefault(false);
    layout->addWidget(button);
    return button;
}

QLineEdit* fileRow(QFormLayout* form, const QString& label, const QString& hint,
                   const QString& filter, const QString& key)
{
    auto row = new QHBoxLayout;
    auto input = new QLineEdit;
    input->setObjectName("mmd_" + key);
    input->setMinimumWidth(130);
    input->setPlaceholderText(hint);
    input->setClearButtonEnabled(true);
    input->setText(QSettings().value("mmd/" + key).toString());
    row->addWidget(input, 1);
    auto browse = addButton(row, "Browse");
    browse->setObjectName("mmd_browse_" + key);
    browse->setAccessibleName("Browse for " + label);
    QObject::connect(browse, &QPushButton::clicked, input, [=] {
        QString path;
        if (key == "reference" || key == "audio")
            path = pickMediaFiles(input, label, input->text(), filter, false).value(0);
        else if (filter.isEmpty())
            path = QFileDialog::getExistingDirectory(input, label, input->text());
        else
            path = QFileDialog::getOpenFileName(input, label, input->text(), filter);
        if (!path.isEmpty()) input->setText(path);
    });
    QObject::connect(input, &QLineEdit::textChanged, input, [key](const QString& value) {
        QSettings().setValue("mmd/" + key, value.trimmed());
    });
    form->addRow(label, row);
    return input;
}

void reveal(const QString& path)
{
    if (QFileInfo(path).isFile())
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}
}

MmdDialog::MmdDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle("MMD Studio");
    resize(1120, 720);
    auto root = new QVBoxLayout(this);
    auto split = new QSplitter;
    split->setChildrenCollapsible(false);
    root->addWidget(split, 1);
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    controls = new QWidget;
    scroll->setWidget(controls);
    split->addWidget(scroll);
    auto left = new QVBoxLayout(controls);
    auto form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto header = new QHBoxLayout;
    left->addLayout(header);
    header->addWidget(new QLabel("<h2>MMD Studio</h2>"));
    header->addStretch();
    auto* fight = new QPushButton("Fight Studio…");
    fight->setObjectName("mmdFight");
    fight->setToolTip("Choreograph two fighters and check their contacts.");
    header->addWidget(fight);
    connect(fight,&QPushButton::clicked,this,&MmdDialog::fightRequested);
    left->addLayout(form);
    model = fileRow(form, "Character", "Extracted PMX or PMD", "MMD character (*.pmx *.pmd)", "model");
    source = new QComboBox;
    source->setObjectName("mmd_source");
    source->addItems({"Import VMD motion", "Capture from video"});
    form->addRow("Movement", source);
    motion = fileRow(form, "Motion", "Dance or action", "MMD motion (*.vmd)", "motion");
    reference = fileRow(form, "Reference", "Video with one performer",
                        "Video (*.mp4 *.mkv *.mov *.webm *.avi *.m4v)", "reference");
    audio = fileRow(form, "Soundtrack", "Optional music",
                    "Audio or video (*.wav *.mp3 *.m4a *.flac *.aac *.ogg *.mp4 *.mov *.mkv *.webm)", "audio");
    stage = fileRow(form, "Stage", "Optional scenery", "Stage (*.pmx)", "stage");
    camera = fileRow(form, "Camera", "Automatic framing", "MMD camera (*.vmd)", "camera");

    resolution = new QComboBox;
    resolution->addItem("Landscape   1920 × 1080", QSize(1920, 1080));
    resolution->addItem("Portrait   1080 × 1920", QSize(1080, 1920));
    resolution->addItem("Classic   1440 × 1080", QSize(1440, 1080));
    resolution->addItem("Square   1080 × 1080", QSize(1080, 1080));
    resolution->addItem("Preview   960 × 540", QSize(960, 540));
    fps = new QComboBox;
    fps->addItem("60 fps", 60);
    fps->addItem("30 fps", 30);
    auto sizeRow = new QHBoxLayout;
    sizeRow->addWidget(resolution, 1);
    sizeRow->addWidget(fps);
    form->addRow("Output", sizeRow);
    auto option = [](QBoxLayout* row, const QString& title, bool enabled = true) {
        auto box = new QCheckBox(title);
        box->setChecked(enabled);
        row->addWidget(box);
        return box;
    };
    physics = option(left, "Simulate the model’s rigid bodies");
    toon = option(left, "Anime shading");
    auto note = new QLabel("First use downloads verified MMD Tools 4.5.14 with OpenCC unless you choose a local copy.");
    note->setWordWrap(true);
    left->addWidget(note);
    auto advanced = addButton(left, "Advanced");
    advanced->setCheckable(true);
    auto panel = new QWidget;
    auto options = new QVBoxLayout(panel);
    options->setContentsMargins(0, 0, 0, 0);
    auto tuning = new QFormLayout;
    tuning->setRowWrapPolicy(QFormLayout::WrapLongRows);
    options->addLayout(tuning);
    duration = new EditorNumberField<QDoubleSpinBox>;
    duration->setObjectName("mmdDuration");
    duration->setRange(0, 3600);
    duration->setSpecialValueText("Full motion");
    duration->setSuffix(" s");
    tuning->addRow("Duration", duration);
    samples = new EditorNumberField<QSpinBox>;
    samples->setRange(1, 128);
    samples->setValue(16);
    tuning->addRow("Render samples", samples);
    addon = fileRow(tuning, "MMD Tools", "Auto • folder containing mmd_tools", {}, "addon");
    auto trust = new QLabel("Choose only a trusted mmd_tools parent folder. Blender runs Python code from this location.");
    trust->setWordWrap(true);
    options->addWidget(trust);
    blur = option(options, "Motion blur");
    transparent = option(options, "Transparent background", false);
    auto captureOptions = new QWidget;
    auto capture = new QVBoxLayout(captureOptions);
    capture->setContentsMargins(0, 0, 0, 0);
    auto guidance = new QLabel("For one dancer. Keep the whole body visible in a continuous shot. Cuts and hidden limbs can cause pose errors.");
    guidance->setWordWrap(true);
    capture->addWidget(guidance);
    capture->addWidget(new QLabel("Video capture smoothing"));
    smooth = new QSlider(Qt::Horizontal);
    smooth->setObjectName("mmdSmoothing");
    smooth->setRange(0, 100);
    smooth->setValue(45);
    capture->addWidget(smooth);
    feet = option(capture, "Stabilize planted feet");
    expression = option(capture, "Use facial and finger motion");
    auto range = new QFormLayout;
    reviewStart = new EditorNumberField<QDoubleSpinBox>;
    reviewStart->setObjectName("mmdShotStart");
    reviewStart->setRange(0, 86400);
    reviewStart->setSuffix(" s");
    range->addRow("Shot start", reviewStart);
    reviewLength = new EditorNumberField<QDoubleSpinBox>;
    reviewLength->setObjectName("mmdShotLength");
    reviewLength->setRange(.1, 20);
    reviewLength->setValue(4);
    reviewLength->setSuffix(" s");
    range->addRow("Shot length", reviewLength);
    reviewModel = new QComboBox;
    reviewModel->addItem("RTMW lightweight", "lightweight");
    reviewModel->addItem("RTMW large", "performance");
    range->addRow("Pose review model", reviewModel);
    capture->addLayout(range);
    captureRange = option(capture, "Capture only this shot range", false);
    header->addWidget(StudioDefaults::button("mmdResetDefaults",
        "Restore output, shading, physics and pose options. Keep source files, motion duration and the selected shot range.",
        resolution, fps, physics, toon, samples, blur, transparent, smooth, feet, expression, reviewModel));
    auto rangeNote = new QLabel("Pose review always uses the shot range.");
    rangeNote->setWordWrap(true);
    capture->addWidget(rangeNote);
    options->addWidget(captureOptions);
    left->addWidget(panel);
    left->addStretch();
    connect(advanced, &QPushButton::toggled, panel, &QWidget::setVisible);
    panel->hide();

    auto right = new QWidget;
    auto preview = new QVBoxLayout(right);
    heading = new QLabel("Preview");
    heading->setTextFormat(Qt::PlainText);
    heading->setWordWrap(true);
    preview->addWidget(heading);
    monitor = new QStackedWidget;
    auto empty = new QLabel("Choose a reference video or render a motion to preview it here.");
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    auto screen = new QVideoWidget;
    monitor->addWidget(empty);
    monitor->addWidget(screen);
    preview->addWidget(monitor, 1);
    split->addWidget(right);
    split->setSizes({455, 645});
    auto playback = new QHBoxLayout;
    preview->addLayout(playback);
    play = addButton(playback, "Play");
    position = new QSlider(Qt::Horizontal);
    playback->addWidget(position, 1);
    player = new QMediaPlayer(this);
    player->setAudioOutput(new QAudioOutput(player));
    player->setVideoOutput(screen);
    connect(play, &QPushButton::clicked, this, [this] {
        if (player->isPlaying()) player->pause();
        else player->play();
    });
    connect(player, &QMediaPlayer::playingChanged, this, [this](bool playing) {
        play->setText(playing ? "Pause" : "Play");
    });
    connect(player, &QMediaPlayer::durationChanged, this, [this](qint64 ms) {
        position->setRange(0, int(ms));
    });
    connect(player, &QMediaPlayer::positionChanged, this, [this](qint64 ms) {
        if (!position->isSliderDown()) position->setValue(int(ms));
    });
    connect(position, &QSlider::sliderMoved, player, &QMediaPlayer::setPosition);
    auto files = new QGridLayout;
    preview->addLayout(files);
    folder = new QPushButton("Output folder");
    edit = new QPushButton("Open Blender scene");
    saveMotion = new QPushButton("Show VMD file");
    send = new QPushButton("Send to CAI");
    quality = new QPushButton("Open in Quality Lab");
    quality->setAutoDefault(false);
    connect(quality, &QPushButton::clicked, this, [this] {
        player->pause();
        emit qualityRequested(output.value("video").toString());
    });
    files->addWidget(quality, 2, 0, 1, 2);
    openReview = new QPushButton("Open pose sheet");
    files->addWidget(openReview, 3, 0, 1, 2);
    connect(openReview, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(output.value("review").toString()));
    });
    files->addWidget(folder, 0, 0);
    files->addWidget(edit, 0, 1);
    files->addWidget(saveMotion, 1, 0);
    files->addWidget(send, 1, 1);
    for (auto button : {folder, edit, saveMotion, send}) button->setAutoDefault(false);
    connect(folder, &QPushButton::clicked, this, [this] {
        for (const QString key : {"video", "scene", "vmd"}) {
            const auto path = output.value(key).toString();
            if (QFileInfo(path).isFile()) {
                reveal(path);
                return;
            }
        }
    });
    connect(edit, &QPushButton::clicked, this, [this] {
        const auto url = QUrl::fromLocalFile(output.value("scene").toString());
        if (!QDesktopServices::openUrl(url)) reveal(url.toLocalFile());
    });
    connect(saveMotion, &QPushButton::clicked, this, [this] { reveal(output.value("vmd").toString()); });
    connect(send, &QPushButton::clicked, this, [this] {
        player->pause();
        emit importRequested(output.value("video").toString());
    });
    log = new QPlainTextEdit;
    log->setReadOnly(true);
    log->setMaximumBlockCount(250);
    log->setMaximumHeight(110);
    preview->addWidget(log);
    connect(player, &QMediaPlayer::errorOccurred, this, [this](auto, const QString& message) {
        log->appendPlainText("Preview • " + message);
    });
    bar = new QProgressBar;
    root->addWidget(bar);
    auto actions = new QHBoxLayout;
    root->addLayout(actions);
    cancel = addButton(actions, "Cancel job");
    actions->addStretch();
    review = addButton(actions, "Review reference poses");
    connect(review, &QPushButton::clicked, this, [this] {
        const auto path = reference->text().trimmed();
        if (!QFileInfo(path).isFile()) {
            QMessageBox::information(this, "Pose review", "Choose a reference video first.");
            return;
        }
        output = {};
        player->pause();
        log->setPlainText("Preparing local pose review…");
        setBusy(true);
        emit runRequested({{"reviewOnly", true}, {"reference", path},
                           {"reviewStart", reviewStart->value()}, {"reviewLength", reviewLength->value()},
                           {"reviewModel", reviewModel->currentData().toString()}});
    });
    sceneOnly = addButton(actions, "Build Blender scene");
    renderVideo = addButton(actions, "Render video");
    connect(sceneOnly, &QPushButton::clicked, this, [this] { submit(false); });
    connect(renderVideo, &QPushButton::clicked, this, [this] { submit(true); });
    connect(cancel, &QPushButton::clicked, this, [this] {
        cancel->setEnabled(false);
        emit cancelRequested();
    });
    auto changeSource = [this, form, captureOptions] {
        const bool useVideo = source->currentIndex() == 1;
        form->setRowVisible(2, !useVideo);
        form->setRowVisible(3, useVideo);
        captureOptions->setVisible(useVideo);
        review->setVisible(useVideo);
        audio->setPlaceholderText(useVideo ? "Use reference sound" : "Optional music");
        loadPreview(useVideo ? reference->text() : QString());
    };
    source->setCurrentIndex(QSettings().value("mmd/useVideo", false).toBool() ? 1 : 0);
    connect(source, &QComboBox::currentIndexChanged, this, [changeSource](int index) {
        QSettings().setValue("mmd/useVideo", index == 1);
        changeSource();
    });
    connect(reference, &QLineEdit::textChanged, this, [this](const QString& path) {
        if (source->currentIndex() == 1) loadPreview(path);
    });
    changeSource();
    setBusy(false);
    bar->setValue(0);
}

void MmdDialog::loadPreview(const QString& path)
{
    player->stop();
    const bool available = QFileInfo(path).isFile();
    monitor->setCurrentIndex(available ? 1 : 0);
    player->setSource(available ? QUrl::fromLocalFile(path) : QUrl{});
    play->setEnabled(available);
    position->setEnabled(available);
    heading->setText(available ? "Preview • " + QFileInfo(path).fileName() : QString("Preview"));
}

void MmdDialog::hideEvent(QHideEvent* event)
{
    player->pause();
    QDialog::hideEvent(event);
}

void MmdDialog::showFiles()
{
    send->setEnabled(QFileInfo(output.value("video").toString()).isFile());
    quality->setEnabled(send->isEnabled());
    openReview->setEnabled(QFileInfo(output.value("review").toString()).isFile());
    edit->setEnabled(QFileInfo(output.value("scene").toString()).isFile());
    saveMotion->setEnabled(QFileInfo(output.value("vmd").toString()).isFile());
    folder->setEnabled(send->isEnabled() || edit->isEnabled() || saveMotion->isEnabled());
}

void MmdDialog::setBusy(bool busy)
{
    controls->setEnabled(!busy);
    cancel->setEnabled(busy);
    review->setEnabled(!busy);
    sceneOnly->setEnabled(!busy);
    renderVideo->setEnabled(!busy);
    showFiles();
}

void MmdDialog::submit(bool render)
{
    const bool useVideo = source->currentIndex() == 1;
    const auto selected = useVideo ? reference : motion;
    for (auto input : {model, selected, stage, camera, audio, addon}) {
        const auto path = input->text().trimmed();
        if (input != model && input != selected && path.isEmpty()) continue;
        if (input == addon ? QFileInfo(path).isDir() : QFileInfo(path).isFile()) continue;
        QMessageBox::warning(this, "MMD Studio", "Choose a valid file or folder for " + input->objectName().mid(4) + ".");
        input->setFocus();
        return;
    }
    const auto size = resolution->currentData().toSize();
    QJsonObject request{
        {"model", model->text().trimmed()},
        {"reference", useVideo ? reference->text().trimmed() : QString()},
        {"motion", useVideo ? QString() : motion->text().trimmed()},
        {"stage", stage->text().trimmed()}, {"camera", camera->text().trimmed()},
        {"addon", addon->text().trimmed()}, {"audio", audio->text().trimmed()},
        {"width", size.width()}, {"height", size.height()}, {"fps", fps->currentData().toInt()},
        {"physics", physics->isChecked()}, {"toon", toon->isChecked()}, {"blur", blur->isChecked()},
        {"transparent", transparent->isChecked()}, {"samples", samples->value()},
        {"duration", duration->value()}, {"frames", render},
        {"captureRange", useVideo && captureRange->isChecked()},
        {"reviewStart", reviewStart->value()}, {"reviewLength", reviewLength->value()},
        {"feet", feet->isChecked()}, {"expression", expression->isChecked()},
        {"smooth", smooth->value() / 100.0}
    };
    player->stop();
    output = {};
    bar->setValue(0);
    log->setPlainText("Preparing MMD Studio…");
    setBusy(true);
    emit runRequested(request);
}

void MmdDialog::progress(const QJsonObject& event)
{
    if (event.contains("progress")) bar->setValue(qBound(0, int(event.value("progress").toDouble()), 100));
    const auto message = event.value("message").toString();
    if (!message.isEmpty()) log->appendPlainText(message);
    for (const QString key : {"scene", "video", "vmd", "review"}) {
        if (!event.value(key).toString().isEmpty()) output[key] = event.value(key);
    }
}

void MmdDialog::completed(bool ok, const QString& message)
{
    if (!ok) output.remove("video");
    setBusy(false);
    if (!message.isEmpty()) log->appendPlainText(message);
    if (ok) bar->setValue(100);
    if (send->isEnabled()) loadPreview(output.value("video").toString());
    if (edit->isEnabled()) log->appendPlainText(output.value("scene").toString());
    if (saveMotion->isEnabled()) log->appendPlainText(output.value("vmd").toString());
    if (send->isEnabled()) log->appendPlainText(output.value("video").toString());
}

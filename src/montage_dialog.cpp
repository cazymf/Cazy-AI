#include "montage_dialog.h"
#include "editor_number_field.h"
#include "studio_defaults.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFileDialog>
#include "media_picker.h"
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHideEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QTabWidget>
#include <QVideoWidget>
#include <cmath>

namespace {
const QString movies = "Video (*.mp4 *.mkv *.webm *.mov *.avi *.m4v)";
const QString inputs = "Video and images (*.mp4 *.mkv *.webm *.mov *.avi *.m4v *.jpg *.jpeg *.png *.webp *.bmp)";
const QString profiles = "Edit DNA (*.json)";
const QString historyKey = "montage/history-v1";
const QStringList fields = {"start", "end", "text", "x", "y", "size"};

// A common, normalized time axis keeps click-to-seek consistent across shots of different lengths.
class RhythmStrip final : public QWidget {
public:
    QJsonArray cuts;
    QJsonArray beats;
    double end = 0;
    QTableWidget* grid = nullptr;
    explicit RhythmStrip(QTableWidget* t) : grid(t)
    {
        setFixedHeight(36);
        setToolTip("Motion by shot   •   Gold ticks are beats   •   Click to inspect a shot");
        setCursor(Qt::PointingHandCursor);
        connect(t, &QTableWidget::currentCellChanged, this, [this] { update(); });
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter canvas(this);
        canvas.fillRect(rect(), QColor("#101523"));
        if (end <= 0) {
            canvas.setPen(QColor("#abb4ca"));
            canvas.drawText(rect(), Qt::AlignCenter, "Analyze a reference to see cuts and motion");
            return;
        }
        auto x = [this](double sec) { return int(qBound(0., sec / end, 1.) * width()); };
        for (int i = 0; i < cuts.size(); ++i) {
            auto cut = cuts.at(i).toObject();
            const int a = x(cut.value("start").toDouble());
            const int w = qMax(1, x(cut.value("end").toDouble()) - a - 1);
            const int h = 6 + int(25 * qBound(0., cut.value("motion").toDouble(), 1.));
            canvas.fillRect(a, height() - h, w, h, QColor(i == grid->currentRow() ? "#62d8c7" : "#806ced"));
        }
        canvas.setPen(QColor("#edb264"));
        for (auto b : beats) {
            const int a = x(b.toDouble());
            canvas.drawLine(a, 0, a, 5);
        }
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        const double sec = event->position().x() * end / qMax(1, width());
        for (int i = 0; i < cuts.size(); ++i) {
            if (sec >= cuts.at(i).toObject().value("end").toDouble()) continue;
            grid->setCurrentCell(i, 0);
            grid->scrollToItem(grid->item(i, 0));
            grid->cellClicked(i, 0);
            break;
        }
    }
};

QPushButton* button(QBoxLayout* row, const QString& text)
{
    auto* b = new QPushButton(text);
    b->setAutoDefault(false);
    row->addWidget(b);
    return b;
}

QTableWidget* table(const QStringList& names)
{
    auto* t = new QTableWidget(0, names.size());
    t->setHorizontalHeaderLabels(names);
    t->horizontalHeader()->setStretchLastSection(true);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setAlternatingRowColors(true);
    return t;
}

void cell(QTableWidget* table, int row, int column, const QString& text, bool editable = true)
{
    auto* item = new QTableWidgetItem(text);
    if (!editable) item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    table->setItem(row, column, item);
}

QString readCell(QTableWidget* t, int row, int col)
{
    const auto* item = t->item(row, col);
    return item ? item->text().trimmed() : QString{};
}

QString seconds(double time)
{
    return QString::number(time, 'f', 6);
}

QJsonObject readObject(const QString& file)
{
    QFile f(file);
    if (file.isEmpty() || !f.open(QIODevice::ReadOnly) || f.size() > 128 * 1024 * 1024)
        return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}
}

MontageDialog::MontageDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle("CAZY AI   /   Montage Replicator");
    setWindowFlags(Qt::Window | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    resize(1260, 810);
    auto* page = new QVBoxLayout(this);
    auto* header = new QHBoxLayout;
    page->addLayout(header);
    header->addWidget(new QLabel("<b>AI Montage Replicator</b>"));
    instruction = new QLineEdit;
    instruction->setPlaceholderText("Director instruction (optional)");
    header->addWidget(instruction, 1);
    history = new QComboBox;
    history->setMinimumWidth(200);
    history->setMaximumWidth(300);
    header->addWidget(history);
    open = button(header, "Open project");
    auto* body = new QSplitter;
    page->addWidget(body, 1);
    auto* scroll = new QScrollArea;
    body->addWidget(scroll);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    controls = new QWidget;
    scroll->setWidget(controls);
    auto* left = new QVBoxLayout(controls);
    left->addWidget(new QLabel("<b>01   Reference</b>"));
    auto picker = [this, left](const QString& name, const QString& filter, bool video) {
        auto* row = new QHBoxLayout;
        left->addLayout(row);
        auto* field = new QLineEdit;
        field->setReadOnly(true);
        field->setPlaceholderText(video ? "Choose a video" : "Use reference audio");
        row->addWidget(field, 1);
        connect(button(row, name), &QPushButton::clicked, this, [=, this] {
            const auto path = video ? pickMediaFiles(this, "Reference footage", {}, filter, false).value(0)
                                    : QFileDialog::getOpenFileName(this, name, {}, filter);
            if (path.isEmpty()) return;
            if (video) setReference(path);
            else { field->setText(path); field->setToolTip(path); }
        });
        if (!video)
            connect(button(row, "Clear"), &QPushButton::clicked, field, &QLineEdit::clear);
        return field;
    };
    reference = picker("Browse", movies, true);
    song = picker("Song", "Audio (*.mp3 *.wav *.flac *.m4a *.aac *.ogg)", false);
    auto* profile = new QHBoxLayout;
    left->addLayout(profile);
    connect(button(profile, "Import DNA"), &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, "Import Edit DNA", {}, profiles);
        if (!path.isEmpty()) loadProfile(path);
    });
    connect(button(profile, "Export DNA"), &QPushButton::clicked, this, [this] {
        if (dna.isEmpty()) return warn("Analyze a reference or import Edit DNA first.");
        if (!collect()) return;
        const auto path = QFileDialog::getSaveFileName(this, "Export Edit DNA", "edit-dna.json", profiles);
        if (path.isEmpty()) return;
        QSaveFile file(path);
        const auto bytes = QJsonDocument(dna).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            warn("Cannot save Edit DNA.");
    });
    left->addWidget(new QLabel("<b>02   Replacement library</b>"));
    media = new QListWidget;
    media->setMaximumHeight(136);
    media->setMinimumHeight(74);
    media->setSelectionMode(QAbstractItemView::ExtendedSelection);
    left->addWidget(media);
    auto* library = new QHBoxLayout;
    left->addLayout(library);
    connect(button(library, "Add media"), &QPushButton::clicked, this, [this] {
        addMedia(pickMediaFiles(this, "Replacement footage", {}, inputs, true));
    });
    connect(button(library, "Remove"), &QPushButton::clicked, this, [this] {
        const auto selected = media->selectedItems();
        for (auto* item : selected) delete media->takeItem(media->row(item));
    });
    auto* character = button(library, "3D Studio");
    character->setToolTip("Render a character replacement in 3D Studio, then add the result here.");
    connect(character, &QPushButton::clicked, this, &MontageDialog::characterRequested);

    auto* reconstruction = new QHBoxLayout;
    left->addLayout(reconstruction);
    reconstruction->addWidget(new QLabel("<b>03   Reconstruction</b>"));
    reconstruction->addStretch();
    auto* form = new QFormLayout;
    left->addLayout(form);
    mode = new QComboBox;
    mode->addItems({"Faithful", "Adaptive", "Creative", "Maximum Quality"});
    form->addRow("Mode", mode);
    auto spin = [form](const QString& label, int low, int high, int value) {
        auto* field = new EditorNumberField<QSpinBox>;
        field->setRange(low, high);
        if (high >= 100) field->setSuffix("%");
        field->setValue(value);
        form->addRow(label, field);
        return field;
    };
    intensity = spin("Intensity", 0, 200, 100);
    creativity = spin("Creativity", 0, 100, 0);
    threshold = spin("Match target", 0, 100, 88);
    iterations = spin("Preview passes", 1, 8, 2);
    connect(mode, &QComboBox::currentIndexChanged, this, [this](int i) {
        creativity->setValue(i == 2 ? 65 : i == 1 ? 25 : 0);
        iterations->setValue(i == 3 ? 5 : 2);
    });
    auto* options = new QGridLayout;
    left->addLayout(options);
    auto option = [options](int i, const QString& label) {
        auto* box = new QCheckBox(label);
        box->setChecked(true);
        options->addWidget(box, i / 2, i % 2);
        return box;
    };
    motion = option(0, "Camera");
    fx = option(1, "Effects");
    grade = option(2, "Color");
    typography = option(3, "Titles");
    ocr = option(4, "Read text (OCR)");
    reconstruction->addWidget(StudioDefaults::button("montageResetDefaults",
        "Restore Faithful mode and reconstruction settings. Keep the instruction, files, Edit DNA and manual matches.",
        mode, intensity, creativity, threshold, iterations, motion, fx, grade, typography, ocr));
    left->addStretch();
    auto* right = new QWidget;
    body->addWidget(right);
    body->setSizes({320, 900});
    body->setStretchFactor(1, 1);
    auto* viewer = new QVBoxLayout(right);
    auto* players = new QHBoxLayout;
    viewer->addLayout(players, 5);
    auto player = [this, players](const QString& heading) {
        auto* stack = new QVBoxLayout;
        players->addLayout(stack, 1);
        stack->addWidget(new QLabel(heading));
        auto* outputWidget = new QVideoWidget;
        outputWidget->setMinimumSize(120, 110);
        stack->addWidget(outputWidget, 1);
        auto* source = new QMediaPlayer(this);
        source->setVideoOutput(outputWidget);
        connect(source, &QMediaPlayer::errorOccurred, this, [this, heading](auto, const QString& error) {
            log->appendPlainText(heading + " — " + error);
        });
        return source;
    };
    referencePlayer = player("REFERENCE");
    previewPlayer = player("RECONSTRUCTION");
    auto* transport = new QHBoxLayout;
    viewer->addLayout(transport);
    play = button(transport, "Play");
    position = new QSlider(Qt::Horizontal);
    transport->addWidget(position, 1);
    time = new QLabel("0.00 s");
    transport->addWidget(time);
    for (auto* source : {referencePlayer, previewPlayer}) {
        connect(source, &QMediaPlayer::durationChanged, this, [this] {
            position->setRange(0, int(qMax(referencePlayer->duration(), previewPlayer->duration())));
        });
        connect(source, &QMediaPlayer::positionChanged, this, [this, source](qint64 ms) {
            if (position->isSliderDown()) return;
            if (source == previewPlayer && referencePlayer->isPlaying()) return;
            position->setValue(int(ms));
            time->setText(QString::number(ms / 1000., 'f', 2) + " s");
            if (source == referencePlayer && previewPlayer->isPlaying()
                && qAbs(ms - previewPlayer->position()) > 140)
                previewPlayer->setPosition(ms);
        });
        connect(source, &QMediaPlayer::playbackStateChanged, this, [this] {
            play->setText(referencePlayer->isPlaying() || previewPlayer->isPlaying() ? "Pause" : "Play");
        });
    }
    connect(position, &QSlider::sliderMoved, this, &MontageDialog::seek);
    connect(play, &QPushButton::clicked, this, [this] {
        if (referencePlayer->isPlaying() || previewPlayer->isPlaying()) return stopPlayback();
        if (position->value() >= position->maximum() - 20) seek(0);
        for (auto* source : {referencePlayer, previewPlayer})
            if (!source->source().isEmpty()) source->play();
    });
    tabs = new QTabWidget;
    viewer->addWidget(tabs, 5);
    editor = new QWidget;
    auto* dnaLayout = new QVBoxLayout(editor);
    auto* shotBar = new QHBoxLayout;
    dnaLayout->addLayout(shotBar);
    shotBar->addWidget(new QLabel("Select a shot to seek"), 1);
    auto* assign = button(shotBar, "Assign selected media");
    auto* clear = button(shotBar, "Auto match");
    shots = table({"In (s)", "Out (s)", "Transition", "Confidence", "Motion", "Effects", "Source (s)", "Override"});
    for (int i = 0; i < 7; ++i) shots->setColumnWidth(i, i == 5 ? 144 : 94);
    auto* strip = new RhythmStrip(shots);
    strip->setObjectName("rhythmStrip");
    dnaLayout->addWidget(strip);
    dnaLayout->addWidget(shots);
    tabs->addTab(editor, "Edit DNA");
    connect(assign, &QPushButton::clicked, this, [this] {
        const int row = shots->currentRow();
        if (row < 0 || !media->currentItem()) return warn("Choose a shot and an item from the replacement library.");
        auto* item = shots->item(row, 7);
        item->setText(media->currentItem()->text());
        item->setToolTip(media->currentItem()->toolTip());
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        const int row = shots->currentRow();
        if (row < 0) return;
        shots->item(row, 7)->setText("Auto");
        shots->item(row, 7)->setToolTip({});
        shots->item(row, 6)->setText("0");
    });
    auto* captionPage = new QWidget;
    auto* captionLayout = new QVBoxLayout(captionPage);
    auto* captionBar = new QHBoxLayout;
    captionLayout->addLayout(captionBar);
    captionBar->addWidget(new QLabel("Review recognized text • X, Y and size use fractions of the frame"), 1);
    titles = table({"In (s)", "Out (s)", "Text", "X", "Y", "Size"});
    titles->setColumnWidth(2, 260);
    captionLayout->addWidget(titles);
    connect(button(captionBar, "Add title"), &QPushButton::clicked, this, [this] {
        if (dna.isEmpty()) return warn("Analyze a reference or import DNA first.");
        const int row = titles->rowCount();
        titles->insertRow(row);
        const double length = dna.value("duration").toDouble();
        const double sec = qMin(position->value() * .001, qMax(0., length - 1));
        const QStringList values{seconds(sec), seconds(qMin(length, sec + 1)), "Title", "0.5", "0.5", "0.08"};
        for (int i = 0; i < values.size(); ++i) cell(titles, row, i, values[i]);
        titles->setCurrentCell(row, 2);
        titles->editItem(titles->item(row, 2));
    });
    connect(button(captionBar, "Delete"), &QPushButton::clicked, this, [this] {
        if (titles->currentRow() >= 0) titles->removeRow(titles->currentRow());
    });
    tabs->addTab(captionPage, "Typography");
    for (auto* t : {shots, titles})
        connect(t, &QTableWidget::cellClicked, this, [this, t](int row, int) {
            seek(qRound64(qBound(0., readCell(t, row, 0).toDouble(), 86400.) * 1000));
        });
    log = new QPlainTextEdit;
    log->setReadOnly(true);
    log->setMaximumBlockCount(2000);
    details = new QPlainTextEdit;
    details->setReadOnly(true);
    tabs->addTab(details, "Comparison");
    tabs->addTab(log, "Log");
    status = new QLabel("Choose a reference or import Edit DNA to begin.");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    page->addWidget(status);
    auto* actions = new QHBoxLayout;
    page->addLayout(actions);
    bar = new QProgressBar;
    bar->setRange(0, 100);
    actions->addWidget(bar, 1);
    pause = button(actions, "Pause analysis");
    pause->setCheckable(true);
    cancel = button(actions, "Cancel");
    analyze = button(actions, "Analyze reference");
    build = button(actions, "Build montage");
    build->setStyleSheet("QPushButton:enabled { background:#6355d9; color:white; font-weight:600; padding:7px 16px; border-radius:4px; }");
    connect(pause, &QPushButton::clicked, this, [this](bool checked) {
        pause->setText(checked ? "Resume" : "Pause analysis");
        emit pauseRequested(checked);
    });
    connect(cancel, &QPushButton::clicked, this, [this] {
        cancel->setEnabled(false);
        pause->setEnabled(false);
        status->setText("Cancelling…");
        emit cancelRequested();
    });
    connect(analyze, &QPushButton::clicked, this, [this] { submit(false); });
    connect(build, &QPushButton::clicked, this, [this] { submit(true); });
    connect(open, &QPushButton::clicked, this, [this] {
        stopPlayback();
        emit openRequested(output.value("project").toString());
    });
    connect(history, &QComboBox::activated, this, [this](int i) {
        if (i > 0) showOutput(history->itemData(i).toJsonObject());
    });
    restoreHistory();
    setBusy(false);
}

void MontageDialog::warn(const QString& text)
{
    QMessageBox::warning(this, "Montage Replicator", text);
}

void MontageDialog::setReference(const QString& file)
{
    if (file == reference->text()) return;
    stopPlayback();
    reference->setText(file);
    reference->setToolTip(file);
    referencePlayer->setSource(QUrl::fromLocalFile(file));
    dna = {};
    populate();
    showOutput({});
}

void MontageDialog::addMedia(const QStringList& files)
{
    for (const auto& file : files) {
        bool found = false;
        for (int i = 0; i < media->count(); ++i) found |= media->item(i)->toolTip() == file;
        if (found || !QFileInfo(file).isFile()) continue;
        auto* item = new QListWidgetItem(QFileInfo(file).fileName(), media);
        item->setToolTip(file);
    }
}

void MontageDialog::seed(const QString& prompt, const QStringList& attachments)
{
    if (busy) return;
    instruction->setText(prompt);
    if (prompt.contains(QRegularExpression("cinematic|reinterpret|inspir|creative", QRegularExpression::CaseInsensitiveOption)))
        mode->setCurrentIndex(2);
    else if (!prompt.isEmpty()) mode->setCurrentIndex(0);
    if (prompt.contains(QRegularExpression("aggressive|intens|stronger", QRegularExpression::CaseInsensitiveOption)))
        intensity->setValue(135);
    bool first = true;
    QString profile;
    for (const auto& path : attachments) {
        const auto suffix = QFileInfo(path).suffix().toLower();
        if (suffix == "json") profile = path;
        else if (QStringList{"mp3","wav","flac","m4a","ogg","aac"}.contains(suffix)) song->setText(path);
        else if (first && movies.contains("*." + suffix)) { setReference(path); first = false; }
        else addMedia({path});
    }
    if (!profile.isEmpty()) loadProfile(profile);
}

void MontageDialog::loadProfile(const QString& path)
{
    const auto profile = readObject(path);
    const auto rows = profile.value("shots").toArray();
    if (profile.value("format").toString() != "cazy-edit-dna" || profile.value("version").toInt() != 1 ||
        rows.isEmpty() || rows.size() > 20000 || profile.value("titles").toArray().size() > 10000)
        return warn("Cannot read this profile or it exceeds the editor's table capacity.");
    dna = profile;
    populate();
    status->setText(QString("Edit DNA loaded • %1 shots").arg(rows.size()));
}

void MontageDialog::populate()
{
    shots->setRowCount(0);
    const auto list = dna.value("shots").toArray();
    auto* strip = static_cast<RhythmStrip*>(editor->findChild<QWidget*>("rhythmStrip"));
    strip->cuts = list;
    strip->beats = dna.value("audio").toObject().value("beats").toArray();
    strip->end = list.isEmpty() ? 0 : list.last().toObject().value("end").toDouble();
    strip->update();
    shots->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const auto shot = list.at(i).toObject();
        cell(shots, i, 0, seconds(shot.value("start").toDouble()));
        cell(shots, i, 1, seconds(shot.value("end").toDouble()));
        cell(shots, i, 2, shot.value("transition").toString());
        cell(shots, i, 3, QString::number(shot.value("confidence").toDouble() * 100, 'f', 0) + "%", false);
        cell(shots, i, 4, QString::number(shot.value("motion").toDouble(), 'g', 3), false);
        QStringList effects;
        for (auto effect : shot.value("effects").toArray()) effects << effect.toString();
        cell(shots, i, 5, effects.join(", "));
        cell(shots, i, 6, "0");
        cell(shots, i, 7, "Auto", false);
    }
    titles->setRowCount(0);
    const auto captions = dna.value("titles").toArray();
    titles->setRowCount(captions.size());
    for (int i = 0; i < captions.size(); ++i) {
        const auto caption = captions.at(i).toObject();
        for (int j = 0; j < fields.size(); ++j)
            cell(titles, i, j, caption.value(fields[j]).toVariant().toString());
        titles->item(i, 0)->setData(Qt::UserRole, caption);
    }
    tabs->setTabText(0, QString("Edit DNA (%1)").arg(list.size()));
    tabs->setCurrentIndex(0);
}

bool MontageDialog::collect()
{
    if (dna.isEmpty()) return true;
    auto list = dna.value("shots").toArray();
    QJsonArray captions;
    for (auto* t : {shots, titles}) {
        for (int i = 0; i < t->rowCount(); ++i) {
            auto obj = t == shots ? list.at(i).toObject() : t->item(i, 0)->data(Qt::UserRole).toJsonObject();
            for (int j = 0; j < fields.size(); ++j) {
                if (j == 2 || (j > 2 && t == shots)) continue;
                auto text = readCell(t, i, j);
                if (text.isEmpty() && j > 2) continue;
                bool ok = false;
                const double value = text.toDouble(&ok);
                if (!ok || !std::isfinite(value)) {
                    warn(QString("Invalid %1 in row %2.").arg(fields[j]).arg(i + 1));
                    return false;
                }
                if (text != seconds(obj.value(fields[j]).toDouble()) || !obj.contains(fields[j]))
                    obj[fields[j]] = value;
            }
            if (obj.value("start").toDouble() < 0 || obj.value("end").toDouble() <= obj.value("start").toDouble()) {
                warn(QString("Check the times in row %1.").arg(i + 1));
                return false;
            }
            if (t == shots) {
                obj["transition"] = readCell(t, i, 2);
                obj["effects"] = QJsonArray::fromStringList(readCell(t, i, 5).split(QRegularExpression("\\s*,\\s*"), Qt::SkipEmptyParts));
                list[i] = obj;
            } else {
                obj["text"] = readCell(t, i, 2);
                const auto before = t->item(i, 0)->data(Qt::UserRole).toJsonObject();
                if (!before.isEmpty() && obj != before && before.contains("samples")) {
                    const double oldStart = before.value("start").toDouble();
                    const double span = before.value("end").toDouble() - oldStart;
                    const double start = obj.value("start").toDouble();
                    const double duration = obj.value("end").toDouble() - start;
                    QJsonArray samples;
                    for (auto point : before.value("samples").toArray()) {
                        auto sample = point.toObject();
                        const double part = (sample.value("time").toDouble() - oldStart) / qMax(.001, span);
                        sample["time"] = start + part * duration;
                        for (const QString axis : {"x", "y"})
                            sample[axis] = sample.value(axis).toDouble() + obj.value(axis).toDouble() - before.value(axis).toDouble();
                        sample["size"] = sample.value("size").toDouble() * obj.value("size").toDouble() / qMax(.001, before.value("size").toDouble());
                        samples.append(sample);
                    }
                    obj["samples"] = samples;
                }
                captions.append(obj);
            }
        }
    }
    dna["shots"] = list;
    dna["titles"] = captions;
    return true;
}

void MontageDialog::submit(bool rebuild)
{
    if (busy) return;
    if ((!rebuild || dna.isEmpty()) && reference->text().isEmpty())
        return warn("Choose a reference video first.");
    if (rebuild && !media->count()) return warn("Add replacement footage or images first.");
    if (rebuild && !collect()) return;
    QStringList files;
    for (int i = 0; i < media->count(); ++i) files << media->item(i)->toolTip();
    QJsonObject picks;
    if (rebuild) {
        for (int i = 0; i < shots->rowCount(); ++i) {
            const QString path = shots->item(i, 7)->toolTip();
            if (path.isEmpty()) continue;
            bool ok = false;
            const double start = readCell(shots, i, 6).toDouble(&ok);
            if (!files.contains(path) || !ok || !std::isfinite(start) || start < 0)
                return warn(QString("Fix or clear the manual match in shot %1.").arg(i + 1));
            picks[QString::number(i)] = QJsonObject{{"path", path}, {"start", start}};
        }
    }
    QJsonObject request{{"action", rebuild ? "build" : "analyze"}, {"reference", reference->text()},
        {"media", QJsonArray::fromStringList(files)}, {"song", song->text()}, {"mode", mode->currentText()},
        {"intensity", intensity->value() / 100.}, {"creativity", creativity->value() / 100.},
        {"threshold", threshold->value() / 100.}, {"iterations", iterations->value()}, {"overrides", picks},
        {"prompt", instruction->text()}, {"motion", motion->isChecked()}, {"fx", fx->isChecked()},
        {"grade", grade->isChecked()}, {"typography", typography->isChecked()}, {"ocr", ocr->isChecked()}};
    if (rebuild && !dna.isEmpty()) request["dna"] = dna;
    showOutput({});
    output["reference"] = reference->text();
    if (request.contains("dna")) output["reuseDNA"] = true;
    history->setCurrentIndex(0);
    bar->setValue(0);
    setBusy(true);
    status->setText("Starting local analysis…");
    emit runRequested(request);
}

void MontageDialog::progress(const QJsonObject& event)
{
    if (event.contains("progress")) bar->setValue(int(event.value("progress").toDouble()));
    const auto message = event.value("message").toString();
    if (!message.isEmpty()) {
        status->setText(message.left(240));
        log->appendPlainText(message);
    }
    for (const QString key : {"profile", "project", "preview", "report"}) {
        if (!event.value(key).isString() || event.value(key).toString().isEmpty()) continue;
        output[key] = event.value(key);
        if (key == "profile" && (dna.isEmpty() || !output.contains("reuseDNA"))) loadProfile(event.value(key).toString());
    }
}

void MontageDialog::completed(bool ok, const QString& message)
{
    setBusy(false);
    log->appendPlainText(message);
    status->setText(message.left(240));
    if (!ok) {
        open->setEnabled(false);
        tabs->setCurrentWidget(log);
        return;
    }
    bar->setValue(100);
    if (!output.contains("project")) return;
    output["label"] = QDateTime::currentDateTime().toString("MMM d  hh:mm:ss") + "  " + mode->currentText();
    auto entries = QJsonDocument::fromJson(QSettings().value(historyKey).toByteArray()).array();
    entries.prepend(output);
    while (entries.size() > 40) entries.removeLast();
    QSettings().setValue(historyKey, QJsonDocument(entries).toJson(QJsonDocument::Compact));
    restoreHistory();
    history->setCurrentIndex(1);
    showOutput(output);
    if (!details->toPlainText().isEmpty()) tabs->setCurrentWidget(details);
}

void MontageDialog::showOutput(const QJsonObject& entry)
{
    stopPlayback();
    output = entry;
    const auto file = entry.value("preview").toString();
    previewPlayer->setSource(QFileInfo(file).isFile() ? QUrl::fromLocalFile(file) : QUrl{});
    const auto original = entry.value("reference").toString();
    const auto ref = original.isEmpty() ? reference->text() : original;
    if (QFileInfo(ref).isFile())
        referencePlayer->setSource(QUrl::fromLocalFile(ref));
    else referencePlayer->setSource({});
    open->setEnabled(!busy && QFileInfo(entry.value("project").toString()).isFile());
    details->clear();
    const auto report = readObject(entry.value("report").toString());
    if (!report.isEmpty()) details->setPlainText(QString::fromUtf8(QJsonDocument(report).toJson()));
    seek(0);
}

void MontageDialog::restoreHistory()
{
    history->clear();
    history->addItem("Recent builds");
    const auto entries = QJsonDocument::fromJson(QSettings().value(historyKey).toByteArray()).array();
    for (auto value : entries) {
        const auto item = value.toObject();
        if (QFileInfo(item.value("project").toString()).isFile())
            history->addItem(item.value("label").toString(), item);
    }
}

void MontageDialog::seek(qint64 ms)
{
    for (auto* player : {referencePlayer, previewPlayer})
        if (!player->source().isEmpty()) player->setPosition(ms);
}

void MontageDialog::stopPlayback()
{
    for (auto* source : {referencePlayer, previewPlayer})
        if (source->isPlaying()) source->pause();
}

void MontageDialog::setBusy(bool active)
{
    busy = active;
    controls->setEnabled(!active);
    editor->setEnabled(!active);
    tabs->widget(1)->setEnabled(!active);
    history->setEnabled(!active);
    instruction->setEnabled(!active);
    build->setEnabled(!active);
    analyze->setEnabled(!active);
    open->setEnabled(!active && QFileInfo(output.value("project").toString()).isFile());
    pause->setChecked(false);
    pause->setText("Pause analysis");
    pause->setEnabled(active);
    cancel->setEnabled(active);
}

void MontageDialog::hideEvent(QHideEvent* event)
{
    stopPlayback();
    QDialog::hideEvent(event);
}

// Exercise Studio, its actual preset dialog and the final delivery worker.
// Test mode isolates preferences, media, scratch and both delivered movies.
#include <QFileDialog>
#include <QInputDialog>
#include <QListWidget>
#include <QSpinBox>
#include <QScrollBar>
#include <QThread>
#include <cmath>
#include <cstring>

bool Studio::verifyFinishing(const QDir& root)
{
    QString error;
    QLabel* status = nullptr;
#define CHECK_FINISH(expr) do { if (!(expr)) { \
    qWarning().noquote() << "Finishing" << __LINE__ << #expr << error << (status ? status->text() : QString{}); \
    return false; } } while (false)
    const auto run = [&](QStringList args, QByteArray* result = nullptr) {
        QProcess process;
        process.start(VideoExport::ffmpegExecutable(), QStringList{"-v", "error", "-nostdin", "-n", "-xerror"} + args);
        if (!process.waitForFinished(20000) || process.exitCode() || process.exitStatus() != QProcess::NormalExit) {
            qWarning() << process.readAllStandardError();
            return false;
        }
        if (result) *result = process.readAllStandardOutput();
        return true;
    };
    setAttribute(Qt::WA_DontShowOnScreen);
    resize(1340, 800);
    show();
    QApplication::processEvents();
    const auto path = root.filePath("source.mp4");
    CHECK_FINISH(run({"-f", "lavfi", "-i", "color=red:s=320x180:r=24:d=4",
        "-f", "lavfi", "-i", "sine=frequency=630:sample_rate=48000:duration=4", "-c:a", "aac",
        "-pix_fmt", "yuv420p", "-c:v", "libopenh264", "-g", "24", path}));
    EditProject legacy;
    legacy.media = {path};
    legacy.canvas = {320, 180, 24};
    for (int i = 0; i < 3; ++i) {
        EditClip clip;
        clip.path = path;
        clip.timelineStartMs = 1000 * i;
        clip.startMs = 125 + 1000 * i;
        clip.endMs = clip.startMs + 1000;
        clip.sourceDurationMs = 4000;
        legacy.clips.append(clip);
    }
    legacy.clips[0].keyframes = {{0, {}}, {750, {.03, 0., 1.1}}};
    legacy.clips[1].audioGainKeys = {{1125, .8}, {2124, 1.}};
    legacy.clips[1].effect = ClipEffect::Sharpen;
    legacy.clips[2].fadeOutMs = 100;
    EditClip title;
    title.title = "FINISH";
    title.titleSize = 36;
    title.track = 1;
    title.timelineStartMs = 200;
    title.endMs = 350;
    legacy.clips.append(title);
    auto source = legacy;
    source.clips[0].look = ClipLook::Monochrome;
    source.clips[0].brightness = .07;
    source.clips[0].contrast = 1.05;
    source.clips[0].saturation = .92;
    source.setTrackGain(0, .5);
    source.masterVolume = .5;
    source.setTrackGain(-1, .42);
    source.setTrackGain(-1, 0);
    source.trackAudioEffects.insert(-1, TrackAudioEffect::VoiceClarity);
    const auto oldPath = root.filePath("old.cazyai");
    CHECK_FINISH(legacy.save(oldPath, error));
    QSettings store;
    store.setValue("qualityLab/lastOutput", path);
    const QJsonObject base{{"preset", "Clean"}, {"fps", 0}, {"quality", "Maximum"},
        {"frame_method", "Native / Duplicate"}, {"upscale", "Lanczos"}, {"sharpen", 0}, {"denoise", 0},
        {"restoration_model", "Off"}, {"motion_blur", 0}, {"motion_blur_mode", "Temporal mix"},
        {"contrast", 100}, {"saturation", 100}, {"encoder", "Auto / NVIDIA NVENC"},
        {"restoration_repo", "never-copy"}, {"customScratch", root.absolutePath()}};
    store.setValue("qualityLab/lastRecipe", QJsonDocument(base).toJson());
    open(source, {});
    selectClip(0);
    configureQualityLab();
    auto* scope = qualityLab->findChild<QComboBox*>("qualityTimelineScope");
    auto* rate = qualityLab->findChild<QComboBox*>("qualityLab_fps");
    auto* sharp = qualityLab->findChild<QSpinBox*>("qualityLab_sharpen");
    auto* folder = qualityLab->findChild<QLineEdit*>("qualityLab_customScratch");
    auto* repo = qualityLab->findChild<QLineEdit*>("qualityLab_restoration_repo");
    auto* canvas = qualityLab->findChild<QCheckBox*>("qualityPreserveCanvas");
    auto* resolution = qualityLab->findChild<QComboBox*>("qualityLab_resolution");
    auto* fileMenu = menuBar()->findChild<QAction*>("finishingPresets");
    status = qualityLab->findChild<QLabel*>("qualityLabStatus");
    CHECK_FINISH(scope && rate && sharp && folder && repo && canvas && resolution && fileMenu && status);
    rate->setCurrentText("60");
    const QString name = "Quiet silver";
    const auto expected = qualityLab->deliveryState().current;
    CHECK_FINISH(Finishing::validDelivery(expected) && expected.value("fps").toInt() == 60);
    // Save a named preset through the actual menu and nested naming prompt.
    bool saved = false;
    QTimer::singleShot(0, this, [&] {
        auto* dialog = findChild<QDialog*>("finishingDialog");
        if (!dialog) return;
        auto* save = dialog->findChild<QPushButton*>("finishingSave");
        if (!save || !save->isEnabled()) { dialog->reject(); return; }
        QTimer::singleShot(0, dialog, [&] {
            if (auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
                input->setTextValue(name);
                input->accept();
                saved = true;
            }
        });
        save->click();
        dialog->reject();
    });
    fileMenu->trigger();
    int unreadable = 0;
    const auto savedPresets = Finishing::library(unreadable);
    CHECK_FINISH(saved && !unreadable && savedPresets.size() == 1 && !history.count() && project == source);
    const auto preset = savedPresets.first();
    CHECK_FINISH(preset.value("delivery").toObject() == expected && preset.contains("grade") && preset.contains("mix"));
    const auto bytes = QJsonDocument(preset).toJson();
    CHECK_FINISH(!bytes.contains("never-copy") && !bytes.contains("source.mp4") && !bytes.contains("customScratch")
        && !bytes.contains("start") && !bytes.contains("duration"));
    const auto file = root.filePath("silver.cazyfinish");
    QJsonObject imported;
    CHECK_FINISH(Finishing::writeFile(file, preset, error) && Finishing::loadFile(file, imported, error)
        && imported == preset && !Finishing::writeFile(file, preset, error));
    auto bad = preset;
    bad.insert("name", name.toUpper());
    CHECK_FINISH(!Finishing::saveNamed(bad, error));
    for (const auto* forbidden : {"start", "duration", "customScratch", "restoration_python", "output", "script"}) {
        bad = preset;
        auto unsafe = expected;
        unsafe.insert(forbidden, "wrong");
        bad.insert("delivery", unsafe);
        CHECK_FINISH(!Finishing::apply(source, bad, {0}, error) && source == project);
    }
    auto conflict = expected;
    conflict.insert("frame_method", "RIFE AI");
    conflict.insert("motion_blur_mode", "Cazy Fluid Motion / RIFE GPU");
    CHECK_FINISH(!Finishing::validDelivery(conflict));
    bad = preset;
    bad.insert("grade", QJsonObject{{"look", 9}});
    CHECK_FINISH(!Finishing::apply(source, bad, {0}, error) && source == project);
    bad = preset;
    auto mix = preset.value("mix").toObject();
    auto tracks = mix.value("tracks").toArray();
    tracks.append(tracks.first());
    mix.insert("tracks", tracks);
    bad.insert("mix", mix);
    CHECK_FINISH(!Finishing::apply(source, bad, {0}, error) && source == project);
    CHECK_FINISH(!Finishing::apply(source, preset, {0, 3}, error) && source == project);
    const auto invalid = root.filePath("invalid.cazyfinish");
    for (const auto& payload : {QByteArray("[]"), QByteArray("{"), QByteArray(16385, ' '), QJsonDocument(bad).toJson()}) {
        QFile malformed(invalid);
        CHECK_FINISH(malformed.open(QIODevice::WriteOnly) && malformed.write(payload) == payload.size());
        malformed.close();
        CHECK_FINISH(!Finishing::loadFile(invalid, imported, error) && imported == preset);
    }
    error.clear();
    EditProject opened;
    CHECK_FINISH(EditProject::load(oldPath, opened, error) && opened == legacy && opened.finishingRecipe.isEmpty());
    open(opened, oldPath);
    selectClip(0);
    multiSelection = {0, 1, 3};
    timeline->setSelectedClips(multiSelection);
    rate->setCurrentText("Source");
    scope->setCurrentIndex(1);
    copilotContext.rangeStartMs = 250;
    copilotContext.rangeEndMs = 2750;
    const auto marked = qualityTimelineRange(1);
    CHECK_FINISH(marked.first == 250 && marked.second == 2750);
    const auto origin = qualityLab->deliveryState();
    // A successful export alone would miss a stale paused monitor. Once
    // parked, exercise Apply and history without pressing Play or seeking.
    QObject observer;
    qint64 settled = -1;
    connect(&paused, &PausedTimeline::picture, &observer, [&](const QImage&, qint64 at, bool refining) {
        settled = refining ? -1 : at;
    });
    const auto picture = [&](bool mono, const QString& label) {
        QElapsedTimer time;
        time.start();
        QColor observed;
        qint64 first = -1;
        while (time.elapsed() < 5500) {
            QApplication::processEvents(QEventLoop::AllEvents, 12);
            if (playback || monitor->transport()->isPlaying() || monitor->timelineFrameSize().isEmpty()) {
                QThread::msleep(2);
                continue;
            }
            const auto image = monitor->scopeSample();
            if (!image.isNull()) {
                observed = image.pixelColor(image.width() / 3, 3 * image.height() / 4);
                const auto matches = mono
                    ? qAbs(observed.red() - 89) < 10 && qAbs(observed.green() - 89) < 10 && qAbs(observed.blue() - 89) < 10
                    : observed.red() > 215 && observed.green() < 15 && observed.blue() < 15;
                if (matches && first < 0) first = time.elapsed();
                if (matches && settled == playhead) {
                    settled = -1;
                    if (mono && (qAbs(observed.red() - 89) > 3 || qAbs(observed.green() - 89) > 3
                        || qAbs(observed.blue() - 89) > 3)) return false;
                    qInfo() << "Paused monitor" << label << playhead << observed
                            << "first ms" << first << "settled ms" << time.elapsed();
                    return image.save(root.filePath(label + ".png"));
                }
            }
            QThread::msleep(2);
        }
        qWarning() << "Stale monitor" << label << playhead << observed;
        return false;
    };
    framingButton->setChecked(false);
    seek(650);
    CHECK_FINISH(picture(false, "preview-initial"));

    const auto choose = [&](bool all, bool withMix, bool withDelivery, bool palette) {
        bool clicked = false;
        const auto use = [&] {
            auto* dialog = findChild<QDialog*>("finishingDialog");
            if (!dialog) return;
            auto* list = dialog->findChild<QComboBox*>("finishingPicker");
            auto* target = dialog->findChild<QComboBox*>("finishingScope");
            auto* audio = dialog->findChild<QCheckBox*>("finishingMix");
            auto* job = dialog->findChild<QCheckBox*>("finishingDelivery");
            auto* go = dialog->findChild<QPushButton*>("finishingApply");
            if (!list || !target || !audio || !job || !go || list->findText(name) < 0) {
                dialog->reject();
                return;
            }
            list->setCurrentText(name);
            target->setCurrentIndex(all ? 1 : 0);
            audio->setChecked(withMix);
            job->setChecked(withDelivery);
            if (!all) {
                const auto readable = [&] {
                    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                    auto* area = dialog->findChild<QScrollArea*>("editorViewport");
                    if (!area || area->horizontalScrollBar()->maximum() != 0) {
                        qWarning() << "Finishing panel overflows horizontally";
                        return false;
                    }
                    for (auto* label : dialog->findChildren<QLabel*>()) {
                        if (!label->isVisible() || !label->wordWrap()) continue;
                        if (label->height() < label->heightForWidth(label->width())) {
                            qWarning() << "Finishing label clipped" << label->text();
                            return false;
                        }
                    }
                    return true;
                };
                const bool compact = readable();
                dialog->grab().save(root.filePath("finishing.png"));
                if (!compact) { dialog->reject(); return; }
                auto* details = dialog->findChild<QCheckBox*>("finishingDetails");
                if (!details) { dialog->reject(); return; }
                details->click();
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                auto* exact = dialog->findChild<QLabel*>("finishingExact");
                if (!readable() || !exact || !exact->isVisible() || exact->height() < exact->heightForWidth(exact->width())
                    || !exact->text().contains("Unmutes to 42%") || !exact->text().contains("Sharpen 0")) {
                    dialog->reject();
                    return;
                }
                dialog->grab().save(root.filePath("details.png"));
            }
            clicked = go->isEnabled();
            if (clicked) go->click();
            else dialog->reject();
        };
        QTimer click;
        click.setSingleShot(true);
        connect(&click, &QTimer::timeout, this, use);
        if (palette) {
            QTimer::singleShot(0, this, [&] {
                auto* dlg = findChild<QDialog*>("editorCommands");
                if (!dlg) return;
                auto* query = dlg->findChild<QLineEdit*>("commandSearch");
                auto* commands = dlg->findChild<QListWidget*>("commands");
                if (!query || !commands) { dlg->reject(); return; }
                query->setText("finishing presets");
                if (commands->count() != 1) { dlg->reject(); return; }
                click.start(0);
                query->returnPressed();
            });
            findCommand();
        } else {
            click.start(0);
            fileMenu->trigger();
        }
        return clicked;
    };
    CHECK_FINISH(choose(true, false, false, false));
    CHECK_FINISH(playhead == 650 && picture(true, "preview-all"));
    CHECK_FINISH(history.count() == 1 && project.clips.at(2).look == ClipLook::Monochrome
        && project.clips.at(3) == legacy.clips.at(3) && project.masterVolume == 1.
        && project.finishingRecipe.isEmpty() && qualityLab->deliveryState() == origin);
    history.undo();
    CHECK_FINISH(project == legacy && playhead == 650 && picture(false, "preview-undo"));
    CHECK_FINISH(choose(false, true, true, true));
    CHECK_FINISH(playhead == 650 && picture(true, "preview-selected"));
    seek(2400);
    CHECK_FINISH(picture(false, "preview-untouched"));
    seek(1500);
    CHECK_FINISH(picture(true, "preview-second"));
    const auto finished = project;
    CHECK_FINISH(history.count() == 1 && finished.clips[0] == source.clips[0]
        && finished.clips[1].look == ClipLook::Monochrome && finished.clips[1].brightness == .07
        && finished.clips[1].audioGainKeys == legacy.clips[1].audioGainKeys
        && finished.clips[1].effect == legacy.clips[1].effect && finished.clips[1].startMs == 1125
        && finished.clips[2] == legacy.clips[2] && finished.clips[3] == legacy.clips[3]
        && finished.masterVolume == .5 && finished.trackVolumes == source.trackVolumes
        && finished.trackAudioEffects == source.trackAudioEffects && finished.mutedTrackGains == source.mutedTrackGains
        && finished.finishingRecipe.value("delivery").toObject() == expected);
    CHECK_FINISH(rate->currentText() == "60" && scope->currentIndex() == 1 && qualityTimelineRange(1) == marked
        && folder->text() == root.absolutePath() && repo->text() == "never-copy"
        && QSettings().value("qualityLab/lastOutput").toString() == path);
    history.undo();
    CHECK_FINISH(project == legacy && qualityLab->deliveryState() == origin && Finishing::library(unreadable) == savedPresets);
    CHECK_FINISH(playhead == 1500 && picture(false, "preview-second-undo"));
    history.redo();
    CHECK_FINISH(project == finished && qualityLab->deliveryState().current == expected);
    CHECK_FINISH(playhead == 1500 && picture(true, "preview-second-redo"));
    bool unlinked = false;
    QTimer::singleShot(0, this, [&] {
        auto* dialog = findChild<QDialog*>("finishingDialog");
        if (!dialog) return;
        auto* action = dialog->findChild<QAction*>("finishingUnlink");
        if (!action) { dialog->reject(); return; }
        unlinked = true;
        action->trigger();
    });
    fileMenu->trigger();
    CHECK_FINISH(unlinked && project.finishingRecipe.isEmpty() && project.clips == finished.clips
        && project.trackVolumes == finished.trackVolumes && qualityLab->deliveryState() == origin);
    history.undo();
    CHECK_FINISH(project == finished && qualityLab->deliveryState().current == expected);
    sharp->setValue(43);
    history.undo();
    CHECK_FINISH(project == legacy && sharp->value() == 43);
    history.redo();
    CHECK_FINISH(project == finished && sharp->value() == 43);
    const auto projectFile = root.filePath("finished.cazyai");
    CHECK_FINISH(project.save(projectFile, error) && EditProject::load(projectFile, opened, error) && opened == finished);
    auto invalidProject = finished;
    invalidProject.finishingRecipe.insert("script", "wrong");
    CHECK_FINISH(!invalidProject.save(root.filePath("refused.cazyai"), error));
    QByteArray encoded;
    CHECK_FINISH(finished.encodeForSave(encoded, error));
    auto payload = QJsonDocument::fromJson(encoded).object();
    payload.insert("finishingRecipe", invalidProject.finishingRecipe);
    QFile refused(root.filePath("malformed.cazyai"));
    CHECK_FINISH(refused.open(QFile::WriteOnly | QFile::NewOnly) && refused.write(QJsonDocument(payload).toJson()) > 0);
    refused.close();
    CHECK_FINISH(!EditProject::load(refused.fileName(), opened, error) && opened == finished);
    error.clear();
    // A separate Studio must recover the project recipe without depending
    // on the local named library. Clearing a project restores the session.
    CHECK_FINISH(Finishing::removeNamed(preset, error) && Finishing::library(unreadable).isEmpty());
    {
        Studio reopened(false);
        reopened.open(opened, projectFile);
        reopened.configureQualityLab();
        CHECK_FINISH(reopened.qualityLab && reopened.qualityLab->deliveryState().current == expected);
        reopened.open(legacy, oldPath);
        CHECK_FINISH(reopened.qualityLab->deliveryState().previous.isEmpty());
    }
    CHECK_FINISH(Finishing::saveNamed(imported, error));
    // Optional final-size overrides have to survive opening Quality Lab twice.
    auto vertical = expected;
    vertical.insert("preserveCanvas", false);
    vertical.insert("resolution", "1080p TikTok 9:16");
    auto exportOnly = finished.finishingRecipe;
    exportOnly.insert("delivery", vertical);
    CHECK_FINISH(applyFinishing(exportOnly, {}));
    configureQualityLab();
    CHECK_FINISH(!canvas->isChecked() && resolution->currentText() == "1080p TikTok 9:16" && sharp->value() == 0);
    history.undo();
    CHECK_FINISH(sharp->value() == 43 && canvas->isChecked() && project == finished);
    sharp->setValue(0);
    history.undo();
    CHECK_FINISH(project == legacy && qualityLab->deliveryState() == origin);
    error.clear();

    const auto render = [&](const QString& destination, bool undoDuringJob) {
        const auto snapshot = project;
        const auto initial = qualityLab->deliveryState();
        auto* start = qualityLab->findChild<QPushButton*>("qualityExport");
        CHECK_FINISH(start && start->isEnabled());
        QTimer click, close;
        click.setSingleShot(true);
        connect(&click, &QTimer::timeout, this, [&] {
            auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->selectFile(destination);
            if (auto* edit = dlg->findChild<QLineEdit*>("fileNameEdit")) edit->setText(destination);
            static_cast<QDialog*>(dlg)->accept();
            if (dlg->isVisible()) dlg->reject();
        });
        connect(&close, &QTimer::timeout, this, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->reject();
        });
        click.start(40);
        close.start(50);
        start->click();
        CHECK_FINISH(qualityLab->busy() && !applyFinishing(preset, {2})
            && project == snapshot && qualityLab->deliveryState() == initial);
        if (undoDuringJob) {
            history.undo();
            CHECK_FINISH(project == legacy && qualityLab->deliveryState() == initial && qualityLab->busy());
        }
        QElapsedTimer elapsed;
        elapsed.start();
        while ((qualityLab->busy() || (undoDuringJob && qualityLab->deliveryState() != origin))
               && elapsed.elapsed() < 50000) {
            QApplication::processEvents();
            QThread::msleep(3);
        }
        CHECK_FINISH(!qualityLab->busy() && QFileInfo(destination).size() > 0 && qualityTimelineRange(1) == marked
            && qualityLab->deliveryState() == origin && folder->text() == root.absolutePath());
        return true;
    };
    openQualityLab();
    const auto before = root.filePath("before.mp4"), after = root.filePath("after.mp4");
    CHECK_FINISH(render(before, false));
    history.redo();
    CHECK_FINISH(project == finished && qualityLab->deliveryState().current == expected);
    CHECK_FINISH(render(after, true));
    const auto stored = QJsonDocument::fromJson(QSettings().value("qualityLab/lastRecipe").toByteArray()).object();
    CHECK_FINISH(stored.value("fps").toInt(-1) == 0);
    // Inspect every stable patch of the delivered pictures and compare
    // the measured RMS in every inner tone window, including the envelope.
    const auto decode = [&](const QString& input, QByteArray& rgb, QByteArray& pcm) {
        return run({"-threads", "2", "-i", input, "-an", "-fps_mode", "passthrough",
                    "-f", "rawvideo", "-pix_fmt", "rgb24", "-"}, &rgb)
            && run({"-threads", "2", "-i", input, "-vn", "-ac", "1", "-ar", "48000", "-f", "f32le", "-"}, &pcm);
    };
    QByteArray raw, graded, audioA, audioB;
    CHECK_FINISH(decode(before, raw, audioA) && decode(after, graded, audioB));
    constexpr int stride = 320 * 180 * 3;
    CHECK_FINISH(raw.size() == 60 * stride && graded.size() == 150 * stride);
    for (const auto* pixels : {&raw, &graded}) {
        for (int i = 0; i < pixels->size() / stride; ++i) {
            const auto* color = reinterpret_cast<const uchar*>(pixels->constData()) + i * stride + 3 * (144 * 320 + 76);
            if (pixels == &graded && i < 105) {
                CHECK_FINISH(qAbs(int(color[0]) - color[1]) < 12 && qAbs(int(color[1]) - color[2]) < 12 && color[0] > 40);
            } else CHECK_FINISH(color[0] > 180 && color[0] - color[1] > 130);
        }
    }
    const auto rms = [](const QByteArray& pcm, int pos) {
        double power = 0.;
        for (int i = pos; i < pos + 2400; ++i) {
            float v = 0;
            std::memcpy(&v, pcm.constData() + i * sizeof(float), sizeof(v));
            power += v * v;
        }
        return std::sqrt(power / 2400.);
    };
    CHECK_FINISH(qMin(audioA.size(), audioB.size()) >= 120000 * qsizetype(sizeof(float)));
    for (int pos = 2400; pos < 117600; pos += 2400) {
        const double control = rms(audioA, pos), sample = rms(audioB, pos);
        CHECK_FINISH(control > .025 && sample / control > .22 && sample / control < .28);
    }
    return true;
#undef CHECK_FINISH
}

// Included next to the Studio definition so these checks exercise the actual
// menu connections, timeline transport, inspector and displayed pixels.
#include <QThread>

bool Studio::verifyResponsiveEditing(const QString& folder)
{
    const auto fail = [](const char* check) {
        std::fprintf(stderr, "Preview and defaults failed at %s\n", check);
        return false;
    };
    const auto until = [](auto condition, int ms = 5500) {
        QElapsedTimer elapsed;
        elapsed.start();
        while (!condition() && elapsed.elapsed() < ms) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 12);
            QThread::msleep(2);
        }
        return condition();
    };
    const auto capture = [](QWidget* widget, const QString& name) {
        const auto output = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS");
        if (!output.isEmpty()) widget->grab().save(QDir(output).filePath(name + ".png"));
    };
    const auto modal = [this](auto edit) {
        QTimer::singleShot(0, this, [edit] {
            if (auto* page = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                edit(page);
                if (page->isVisible()) page->reject();
            }
        });
    };
    setAttribute(Qt::WA_DontShowOnScreen);
    resize(1520, 900);
    show();
    QApplication::processEvents();
    const auto source = QDir(folder).filePath("Center marker.mp4");
    if (QProcess::execute(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
        "color=c=black:s=1280x720:r=60:d=2,drawbox=x=320:y=90:w=640:h=540:color=red:t=fill,"
        "drawbox=x=320:y=90:w=640:h=540:color=lime:t=fill:enable='gte(t,1)'",
        "-c:v", "libopenh264", "-g", "60", "-b:v", "4M", "-pix_fmt", "yuv420p", source}) != 0)
        return fail("marker footage");
    EditProject original;
    original.canvas = {1920, 1080, 60};
    original.media = {source};
    EditClip clip;
    clip.path = source;
    clip.endMs = clip.sourceDurationMs = 2000;
    clip.transform.scale = 1.69;
    clip.volume = .47;
    original.clips = {clip};
    open(original, {});
    selectClip(0);
    framingButton->setChecked(false);
    auto* scale = inspector->findChild<QDoubleSpinBox*>("clipScale");
    auto* motion = inspector->findChild<QPushButton*>("resetMotion");
    auto* all = inspector->findChild<QPushButton*>("resetAllClipSettings");
    auto* apply = inspector->findChild<QPushButton*>("applyClipSettings");
    auto* revert = inspector->findChild<QPushButton*>("revertClipSettings");
    auto* tabs = inspector->findChild<QTabWidget*>("inspectorTabs");
    if (!scale || !motion || !all || !apply || !revert || !tabs || scale->value() != 169.)
        return fail("inspector controls");
    for (int i = 0; i < tabs->count(); ++i)
        if (tabs->widget(i)->isAncestorOf(motion)) tabs->setCurrentIndex(i);
    if (playbackQuality->currentData().toInt() != -2) return fail("remembered paused override");
    // Read what the user actually sees. Red / green identifies the half of
    // the clip. The bar's left edge distinguishes 100%, 140%, and 169%.
    const auto matches = [&](QSize size, bool green, int percent) {
        if (monitor->timelineFrameSize() != size || playback || monitor->transport()->isPlaying()) return false;
        const auto image = monitor->scopeSample();
        if (image.isNull()) return false;
        int left = 0;
        while (left < image.width() && image.pixelColor(left, image.height() / 2).value() < 100) ++left;
        const auto mid = image.pixelColor(image.width() / 2, image.height() / 2);
        return (green ? (mid.green() > 170 && mid.red() < 85) : (mid.red() > 170 && mid.green() < 85))
            && qAbs(left - qRound(image.width() * (.5 - percent / 400.))) <= 3;
    };
    const QSize low(640, 360), high(1280, 720);
    seek(400);
    playbackQuality->setCurrentIndex(playbackQuality->findData(640));
    if (!until([&] { return matches(low, false, 169); }) || pausedQuality != -3
        || QSettings().value("preview/pausedQuality").toInt() != -3) return fail("360p and override");
    capture(this, "paused-169");
    playbackQuality->setCurrentIndex(playbackQuality->findData(1280));
    if (!until([&] { return matches(high, false, 169); })) return fail("720p");
    for (qint64 mark : {1250, 270, 1790, 560, 1110, 610, 1230}) seek(mark);
    if (!until([&] { return matches(high, true, 169); })) return fail("latest seek");
    const auto hits = paused.cacheHits();
    seek(400);
    if (!until([&] { return matches(high, false, 169); })) return fail("return seek");
#ifdef CAZY_NATIVE_FRAME_READER
    if (paused.cacheHits() <= hits) return fail("repeat seek cache");
#else
    Q_UNUSED(hits)
#endif
    // A drag can deliver many moves before even the fastest decoder can
    // run. Complete one picture, skip the middle moves and show the latest
    // while the button is still held. A release must take priority instead.
    {
        QList<qint64> displayed;
        QObject listener;
        connect(&paused, &PausedTimeline::picture, &listener, [&](const QImage&, qint64 at, bool) {
            displayed.append(at);
        });
        const auto dragTo = [&](int ms) {
            slider->setValue(qRound(ms * double(slider->maximum()) / displayDuration()));
        };
        slider->setSliderDown(true);
        dragTo(640);
        dragTo(1200);
        dragTo(1440);
        if (!until([&] { return playhead == 1440 && matches(high, true, 169); })
            || !displayed.contains(640) || displayed.contains(1200) || !displayed.contains(1440))
            return fail("pointer coalescing without starving the monitor");
        displayed.clear();
        dragTo(1520);
        dragTo(1600);
        dragTo(520);
        slider->setSliderDown(false);
        if (playhead != 520 || !until([&] { return matches(high, false, 169); })
            || displayed.isEmpty() || displayed.contains(1520) || displayed.contains(1600))
            return fail("release takes precedence over queued moves");
        slider->setSliderDown(true);
        dragTo(760);
        dragTo(1560);
        seek(400);
        slider->setSliderDown(false);
        if (!until([&] { return playhead == 400 && matches(high, false, 169); })
            || project != original || history.count()) return fail("new click cancels pending drag");
    }
    scale->setValue(140);
    if (!until([&] { return matches(high, false, 140); }) || canvasZoom->value() != 140.) return fail("paused Scale");
    scale->setValue(135);
    scale->setValue(160);
    scale->setValue(110);
    if (!until([&] { return matches(high, false, 110); })) return fail("live drag");
    seek(1410);
    if (!until([&] { return matches(high, true, 110); }) || project != original || history.count())
        return fail("draft survives seek");
    revert->click();
    if (!until([&] { return matches(high, true, 169); }) || scale->value() != 169.)
        return fail("revert committed scale");
    motion->click();
    if (!until([&] { return matches(high, true, 100); }) || scale->value() != 100. || project != original
        || canvasZoom->value() != 100. || !inspector->hasDraft() || history.count() != 0 || playhead != 1410)
        return fail("reset Motion draft");
    capture(this, "paused-reset");
    apply->click();
    if (!until([&] { return matches(high, true, 100); }) || project.clips.first().transform != ClipTransform{}
        || project.clips.first().volume != clip.volume || history.count() != 1) return fail("apply Motion");
    history.undo();
    if (!until([&] { return matches(high, true, 169); }) || project != original) return fail("undo Motion");
    history.redo();
    if (!until([&] { return matches(high, true, 100); })) return fail("redo Motion");
    history.undo();
    modal([](QDialog* page) {
        if (auto* box = qobject_cast<QMessageBox*>(page))
            for (auto* button : box->buttons()) if (box->buttonRole(button) == QMessageBox::AcceptRole) {
                button->click();
                break;
            }
    });
    all->click();
    EditClip draft;
    if (!inspector->readDraft(draft, false) || draft.transform != ClipTransform{} || draft.volume != 1.
        || draft.path != source || draft.endMs != clip.endMs || project != original)
        return fail("all clip settings");
    revert->click();
    if (!until([&] { return matches(high, true, 169); })) return fail("revert all");
    const auto initialSettings = previewSettings;
    bool pageChecked = false;
    modal([&](QDialog* page) {
        auto* button = page->findChild<QPushButton*>("restoreDefaults");
        if (!button) return;
        button->click();
        const auto combos = page->findChildren<QComboBox*>();
        pageChecked = combos.size() == 4 && combos.first()->currentData().toInt() == -1;
        capture(page, "preview-options");
        page->reject();
    });
    configurePreview();
    if (!pageChecked || initialSettings != previewSettings) return fail("preview reset canceled");

    QSettings store;
    store.setValue("mediaPicker/view", 3);
    store.setValue("mediaPicker/sort", 6);
    store.setValue("qualityLab/lastRecipe", "custom");
    store.setValue("qualityLab/presets/keep", "saved");
    store.setValue("browser/favoriteEffects", QStringList{"keep"});
    store.setValue("storage/minimumCacheBytes", 4321);
    store.setValue("render/ramBudgetGiB", 24);
    store.setValue("motionStudio/blender", "custom location");
    const auto originalHistory = history.count();
    const auto originalRevision = revision;
    auto* reset = findChild<QAction*>("resetPreferences");
    if (!reset) return fail("settings menu");
    modal([](QDialog* page) { page->reject(); });
    reset->trigger();
    if (store.value("mediaPicker/view").toInt() != 3 || initialSettings != previewSettings)
        return fail("cancel all");
    bool selective = false;
    modal([&](QDialog* page) {
        auto* allGroups = page->findChild<QCheckBox*>("resetAllPreferences");
        auto* picker = page->findChild<QCheckBox*>("resetImport");
        auto* confirm = page->findChild<QPushButton*>("confirmAppDefaults");
        if (!allGroups || !picker || !confirm) return;
        allGroups->click();
        if (confirm->isEnabled()) return;
        picker->click();
        selective = confirm->isEnabled() && !allGroups->isChecked();
        confirm->click();
    });
    reset->trigger();
    if (!selective || store.contains("mediaPicker/view") || store.contains("mediaPicker/sort")
        || !store.contains("qualityLab/lastRecipe") || initialSettings != previewSettings)
        return fail("only reset Import");
    scale->setValue(140);
    modal([&](QDialog* page) {
        capture(page, "reset-preferences");
        if (auto* button = page->findChild<QPushButton*>("confirmAppDefaults")) button->click();
    });
    reset->trigger();
    store.sync();
    // Smooth is the default. The user's uncommitted transform must survive
    // the quality change and any dock layout restoration.
    const auto newSize = [&] { return previewDimensions(project.canvas, 1280); };
    if (previewSettings.longEdge != PreviewSettings::smoothChoice || previewSettings.maxFps != 30 || pausedQuality != -3 || pausedFps != -1
        || !quickSeek || store.contains("render/ramBudgetGiB") || store.contains("qualityLab/lastRecipe")
        || store.contains("storage/minimumCacheBytes") || store.value("storage/primary").toString() != folder
        || store.value("qualityLab/presets/keep").toString() != "saved"
        || store.value("browser/favoriteEffects").toStringList() != QStringList{"keep"}
        || store.value("motionStudio/blender").toString() != "custom location"
        || originalHistory != history.count() || originalRevision != revision || project != original
        || !inspector->hasDraft() || scale->value() != 140.) return fail("app reset scope");
    if (!until([&] { return matches(newSize(), true, 140); })) return fail("draft retained during reset");
    revert->click();
    if (!until([&] { return matches(newSize(), true, 169); })) {
        qWarning() << "Revert" << scale->value() << canvasZoom->value() << playhead
                   << monitor->timelineFrameSize() << newSize() << inspector->hasDraft();
        capture(this, "reset-reverted");
        return fail("revert after reset");
    }
    // Auto still follows the viewer after restoring the dock layout.
    playbackQuality->setCurrentIndex(playbackQuality->findData(-1));
    if (!until([&] { return matches(previewDimensions(project.canvas,
        automaticPreviewLongEdge(project.canvas, monitor->size() * monitor->devicePixelRatioF())),
        true, 169); })) return fail("automatic resolution after reset");
    // Exercise the multi-clip video item too. A fixed-size Qt item cache
    // used to scale the picture into the top-left and leave the rest black.
    auto liveProject = original;
    liveProject.clips.first().transform = {};
    auto following = liveProject.clips.first();
    following.timelineStartMs = 2000;
    liveProject.clips.append(following);
    paused.cancel();
    previewResize.stop();
    prepareLiveMonitor();
    monitor->showLive(live);
    for (int edge : {640, 1280}) {
        live->setPlaybackLimit(edge);
        for (const auto mark : {400, 1400}) {
            live->cue(liveProject, mark, liveProject.durationMs(), false);
            if (!until([&] {
                const auto sample = monitor->scopeSample();
                if (sample.isNull()) return false;
                for (int xp : {30, 50, 70}) {
                    const auto pixel = sample.pixelColor(sample.width() * xp / 100, sample.height() * 3 / 4);
                    if (mark < 1000 ? (pixel.red() < 160 || pixel.green() > 90)
                                    : (pixel.green() < 160 || pixel.red() > 90)) return false;
                }
                return true;
            })) {
                const auto sample = monitor->scopeSample();
                qWarning() << "Live at" << edge << mark << "selected" << monitor->showingLive()
                           << sample.size() << sample.pixelColor(sample.width()/2, sample.height()/2);
                return fail("live preview framing and frame changes");
            }
        }
    }
    live->release();
    // A quality-only change on a playing source must neither pause the
    // transport nor reload its URL. The held frame can be resized directly.
    auto direct = original;
    direct.clips.first().transform = {};
    direct.clips.first().path = QDir::toNativeSeparators(source);
    direct.media = {direct.clips.first().path};
    open(direct, {});
    playbackQuality->setCurrentIndex(playbackQuality->findData(640));
    seek(0);
    togglePlayback();
    auto* player = monitor->transport();
    if (!until([&] { return player->isPlaying() && monitor->timelineFrameSize() == low
                            && player->position() > 60; })) return fail("direct playback at 360p");
    bool interrupted = false;
    const auto watch = connect(player, &QMediaPlayer::playbackStateChanged, this,
        [&](auto state) { if (state != QMediaPlayer::PlayingState) interrupted = true; });
    playbackQuality->setCurrentIndex(playbackQuality->findData(1280));
    const bool directChanged = monitor->timelineFrameSize() == high && player->isPlaying() && playback;
    disconnect(watch);
    stopPlayback();
    if (interrupted || !directChanged) return fail("switch quality without reseeking");
    open(liveProject, {});
    seek(0);
    togglePlayback();
    if (!until([&] { return live->running() && monitor->showingLive() && playhead > 60; }))
        return fail("live playback at 720p");
    const auto items = live->scene()->items();
    playbackQuality->setCurrentIndex(playbackQuality->findData(640));
    if (!playback || !live->running() || live->playbackLimit() != 640 || items.isEmpty()
        || items != live->scene()->items()) return fail("live resize without decoder replacement");
    stopPlayback();
    // A group can outlive the primary clip's own time range. Editing the
    // shared scale over the green second half must leave it under the cursor.
    auto group = original;
    auto first = clip;
    first.transform = {};
    first.endMs = 1000;
    auto second = first;
    second.timelineStartMs = second.startMs = 1000;
    second.endMs = 2000;
    group.clips = {first, second};
    open(group, {});
    framingButton->setChecked(false);
    selectClip(0);
    framingButton->setChecked(true);
    seek(1500);
    selectAllClips();
    framingButton->setChecked(false);
    if (!until([&] { return matches(low, true, 100); })) return fail("group start frame");
    scale->setValue(135);
    if (!until([&] { return matches(low, true, 135); }) || playhead != 1500 || selected != 0
        || multiSelection.size() != 2 || project != group) return fail("group scale draft stays on second clip");
    revert->click();
    if (!until([&] { return matches(low, true, 100); }) || playhead != 1500) return fail("group scale revert");
    scale->setValue(140);
    apply->click();
    if (!until([&] { return matches(low, true, 140); }) || playhead != 1500
        || project.clips.at(0).transform.scale != 1.4 || project.clips.at(1).transform.scale != 1.4)
        return fail("apply group scale");
    history.undo();
    if (project != group || playhead != 1500) return fail("undo group scale");
    group.clips[0].keyframes = {{0, {}}, {800, {0, 0, 1.4}}};
    group.clips[1].keyframes = {{0, {0, 0, 1.2}}, {800, {0, 0, .9}}};
    open(group, {});
    selectClip(0);
    selectAllClips();
    seek(1500);
    if (qAbs(canvasZoom->value() - 101.25) > .1) return fail("show visible group member scale");
    canvasZoom->setValue(149);
    QMetaObject::invokeMethod(canvasZoom, "editingFinished", Qt::DirectConnection);
    framingButton->setChecked(false);
    if (playhead != 1500 || selected != 0 || multiSelection.size() != 2
        || !until([&] { return matches(low, true, 149); })) return fail("canvas scale stays on second clip");
    for (const auto& edited : std::as_const(project.clips)) {
        const auto& keys = edited.keyframes;
        if (keys.size() != 3 || keys.at(1).timeMs != 500 || keys.at(1).transform.scale != 1.49)
            return fail("correct group local key time");
    }
    history.undo();
    if (project != group || playhead != 1500) return fail("undo group framing");
    selectClip(0);
    seek(1500);
    framingButton->setChecked(true);
    if (playhead != 0) return fail("unselected clip keeps single framing behavior");
    framingButton->setChecked(false);
    return true;
}

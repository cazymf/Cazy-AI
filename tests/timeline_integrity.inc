// Exercise real editor actions with disposable media and project storage.
bool Studio::verifyTimelineIntegrity(const QDir& scratch)
{
    bool ok = true;
    const auto check = [&ok](bool condition, const char* test) {
        if (!condition) {
            ok = false;
            std::fprintf(stderr, "Timeline integrity: %s\n", test);
        }
        return condition;
    };
    EditClip video;
    video.path = scratch.filePath("recording.mp4");
    QFile offline(video.path);
    if (!offline.open(QFile::WriteOnly | QFile::NewOnly)) return false;
    offline.close();
    video.sourceDurationMs = 7000;
    video.endMs = 2000;
    EditProject single;
    single.clips = {video};
    single.media = {video.path};
    auto pair = single;
    if (detachGameplayAudio(pair, 0) != 1) return false;

    // A detached event may have been independently trimmed, split or slipped.
    // Declining restoration must leave every edit in the sequence untouched.
    auto changed = pair;
    changed.clips[0].audioUnlinked = changed.clips[1].audioUnlinked = true;
    changed.clips[1].timelineStartMs = 325;
    changed.clips[1].volume = .15;
    changed.clips[1].audioGainKeys = {{280, .33}, {820, .88}};
    open(changed, {});
    selectClip(1);
    const auto confirm = [this](bool accept) {
        bool asked = false;
        QObject guard;
        QTimer::singleShot(0, &guard, [&] {
            auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!dialog) return;
            asked = dialog->defaultButton() == dialog->button(QMessageBox::Cancel);
            if (auto* button = dialog->button(accept ? QMessageBox::Yes : QMessageBox::Cancel))
                button->click();
            else dialog->reject();
        });
        relinkSelectedAudio();
        return asked;
    };
    check(confirm(false) && project == changed && !history.canUndo(), "silent loss of independently moved audio");
    if (project == changed) {
        check(confirm(true) && project.clips.size() == 1 && project.clips.first().builtInAudioEnabled(),
              "explicit restoration did not restore source sound");
        history.undo();
        check(project == changed && selected == 1, "undo loses audio edits");
    }
    // A different file with a colliding saved link must never be removed.
    auto collision = pair;
    auto foreign = collision.clips[1];
    foreign.path = scratch.filePath("different.mp4");
    foreign.timelineStartMs = 3000;
    collision.clips.append(foreign);
    check(relinkGameplayAudio(collision, 0) == 0 && collision.clips.size() == 2
        && collision.clips.last() == foreign, "merge removed an unrelated file");

    auto layers = single;
    auto overlay = video;
    overlay.track = 1;
    layers.clips.append(overlay);
    open(layers, {});
    selectClip(1);
    multiSelection = {0,1};
    placeClip(1, 0, 150);
    check(project == layers, "a group move changed video to audio");
    open(layers, {});
    selectClip(1);
    multiSelection = {0,1};
    playhead = 337;
    placeClip(1, 1, 440);
    check(project.clips.at(0).timelineStartMs == 440 && playhead == 440, "group move");
    history.undo();
    check(project == layers && playhead == 337 && selected == 1 && multiSelection.size() == 2, "move undo cursor");
    history.redo();
    check(playhead == 440 && multiSelection.size() == 2, "move redo cursor");

    open(layers, {});
    selectClip(1);
    multiSelection = {0,1};
    playhead = 800;
    splitSelection();
    check(project.clips.size() == 4 && selected == 3 && multiSelection == QSet<int>{1,3},
          "multiple split loses focused clip or selected right-hand pieces");
    history.undo();
    check(project == layers && selected == 1 && multiSelection == QSet<int>{0,1}, "multiple split undo");

    auto separate = single;
    auto second = video;
    second.timelineStartMs = 2000;
    separate.clips.append(second);
    open(separate, {});
    selectClip(0);
    playhead = 2600;
    splitSelection();
    check(project == separate, "split changed an unselected clip on the target track");

    QSet<QKeySequence> shortcuts;
    bool splitAllBound = false;
    for (const auto& binding : std::as_const(shortcutBindings)) {
        for (const auto& key : binding.keys) {
            check(!shortcuts.contains(key), "duplicate default shortcut");
            shortcuts.insert(key);
            if (binding.id == "edit.splitAll" && key == QKeySequence("Ctrl+Alt+K")) splitAllBound = true;
        }
    }
    check(splitAllBound, "missing split all shortcut");
    open(layers, {});
    selectClip(0);
    playhead = 900;
    for (const auto& binding : std::as_const(shortcutBindings))
        if (binding.id == "edit.splitAll") binding.action->trigger();
    check(project.clips.size() == 4 && selected == 1 && multiSelection == QSet<int>{1,3},
          "all tracks action missed a layer");
    history.undo();
    check(project == layers && selected == 0 && !history.canUndo(), "all tracks undo");
    open(pair, {});
    selectClip(1);
    playhead = 400;
    splitSelection();
    if (check(project.clips.size() == 4 && selected == 3
              && linkedEvents(1).contains(3), "audio focus after split")) {
        const auto split = project;
        const auto saved = scratch.filePath("paired.cazyai");
        EditProject loaded;
        QString error;
        check(project.save(saved, error) && EditProject::load(saved, loaded, error) && loaded == project,
              "split save and reopen");
        history.undo();
        history.redo();
        check(project == split && selected == 3, "split redo changed ids");
    }

    auto pan = pair;
    pan.clips[1].pan = -.6;
    pan.clips[1].volume = .53;
    pan.clips[1].audioGainKeys = {{100,1.5},{800,.25}};
    check(!inspectGameplayAudio(pan, 0).needsReview() && relinkGameplayAudio(pan, 0) == 0
        && pan.clips.size() == 1 && pan.clips[0].pan == -.6 && pan.clips[0].volume == .53
        && pan.clips[0].audioGainKeys.size() == 2, "exact audio match loses mix");
    for (int mode = 0; mode < 5; ++mode) {
        auto adjusted = pair;
        auto& audio = adjusted.clips[1];
        if (mode == 0) audio.speed = .5;
        if (mode == 1) audio.endMs = 1600;
        if (mode == 2) adjusted.setTrackGain(audio.track, 0.);
        if (mode == 3) adjusted.trackAudioEffects.insert(audio.track, TrackAudioEffect::VoiceClarity);
        if (mode == 4) audio.sampleOffsetMs = 170;
        const auto original = adjusted;
        check(inspectGameplayAudio(adjusted, 1).needsReview()
            && relinkGameplayAudio(adjusted, 1) == -1 && adjusted == original, "unsafe audio merge");
    }

    if (qEnvironmentVariableIsSet("CAZY_TIME_GROUP_SPLIT")) {
        EditProject dense;
        dense.media = single.media;
        for (int i = 0; i < 500; ++i) {
            for (auto event : pair.clips) {
                event.timelineStartMs = i * 2000;
                event.audioLink = QString("link%1").arg(i);
                dense.clips.append(event);
            }
        }
        open(dense, {});
        selectAllClips();
        playhead = 401000;
        QElapsedTimer elapsed;
        elapsed.start();
        splitSelection();
        std::fprintf(stderr, "1000 events, one linked cut %.2f ms\n", elapsed.nsecsElapsed()/1.e6);
        check(project.clips.size() == 1002, "linked split count");
        history.undo();
        check(project == dense, "1000-event undo");
    }
    return ok;
}

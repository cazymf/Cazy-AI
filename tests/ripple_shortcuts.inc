bool Studio::verifyRippleShortcuts()
{
    const auto fail = [](const char* message) {
        qWarning() << "Ripple keys" << message;
        return false;
    };
    const auto key = [](QWidget* target, int code, const QString& text, bool repeat = false) {
        QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier, text, repeat);
        QApplication::sendEvent(target, &press);
    };
    EditClip video;
    video.path = "ripple-pair.mp4";
    video.endMs = video.sourceDurationMs = 3000;
    auto second = video;
    second.timelineStartMs = 3000;
    EditClip title;
    title.title = "Overlay";
    title.track = 1;
    title.endMs = 5000;
    EditProject fixture;
    fixture.canvas.fps = 60;
    fixture.clips = {video, second, title};
    if (detachGameplayAudio(fixture, 0) != 3 || detachGameplayAudio(fixture, 1) != 4)
        return fail("fixture links");
    open(fixture, {});
    show();
    activateWindow();
    timeline->setFocus();
    QApplication::processEvents();
    selectClip(3);
    const QSet<int> group{0, 3};
    multiSelection = group;
    timeline->setSelectedClips(group);
    seek(1000);
    key(timeline, Qt::Key_Q, "q", true);
    key(timeline, Qt::Key_W, "w", true);
    if (project != fixture || history.count()) return fail("autorepeat");
    for (int code : {Qt::Key_Q, Qt::Key_W}) {
        const bool front = code == Qt::Key_Q;
        timeline->setFocus();
        key(timeline, code, front ? "q" : "w");
        const auto duration = front ? 2000 : 1000;
        if (project.clips.size() != 5 || project.clips.at(2) != title || selected != 3 || multiSelection != group
            || history.count() != 1 || playhead != (front ? 0 : 1000)) return fail("apply or selection");
        for (int i : {0, 3}) {
            if (project.clips.at(i).durationMs() != duration || project.clips.at(i).startMs != (front ? 1000 : 0)
                || project.clips.at(i + 1).timelineStartMs != duration) return fail("shift or trim");
        }
        const auto after = project;
        history.undo();
        if (project != fixture || playhead != 1000 || selected != 3 || multiSelection != group) return fail("undo");
        history.redo();
        if (project != after || selected != 3 || multiSelection != group) return fail("redo");
        history.undo();
    }
    const auto type = [&](QLineEdit* field) {
        if (!field) return false;
        field->setFocus();
        field->selectAll();
        key(field, Qt::Key_Q, "q");
        key(field, Qt::Key_W, "w");
        return field->text() == "qw" && project == fixture;
    };
    selectClip(2);
    auto* revert = inspector->findChild<QPushButton*>("revertClipSettings");
    if (!revert || !type(inspector->findChild<QLineEdit*>("titleText"))) return fail("typing in inspector");
    revert->click();
    auto* search = findChild<QLineEdit*>("catalogSearch");
    if (!type(search)) return fail("typing in search");
    search->clear();
    timeline->setFocus();
    bool found = false;
    QObject guard;
    QTimer::singleShot(0, &guard, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* input = dialog->findChild<QLineEdit*>("commandSearch");
        auto* results = dialog->findChild<QListWidget*>("commands");
        if (results && type(input)) {
            input->setText("previous edit ripple");
            const bool head = results->currentItem() && results->currentItem()->text() == "Ripple trim start to playhead";
            input->setText("tail close gap");
            found = head && results->currentItem() && results->currentItem()->text() == "Ripple trim end to playhead";
            if (const auto dir = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !dir.isEmpty()) {
                input->setText("ripple trim");
                dialog->grab().save(QDir(dir).filePath("ripple-commands.png"));
            }
        }
        dialog->reject();
    });
    findCommand();
    if (!found || project != fixture) return fail("typing or search in command palette");
    return true;
}

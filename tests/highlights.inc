// Real editor key handling, project persistence and reversible highlight assembly.
bool Studio::verifyHighlights(const QDir& scratch)
{
    bool passed = true;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // An offscreen platform has no Windows DirectWrite fallback for CJK.
    // Optionally use a local test font without packaging fonts in CAI.
    if (QGuiApplication::platformName() == "offscreen" && qEnvironmentVariableIsSet("CAZY_TEST_CJK_FONT")) {
        const auto id = QFontDatabase::addApplicationFont(qEnvironmentVariable("CAZY_TEST_CJK_FONT"));
        const auto families = QFontDatabase::applicationFontFamilies(id);
        if (families.isEmpty()) return false;
        QFontDatabase::setApplicationFallbackFontFamilies(QChar::Script_Katakana, families);
        QFontDatabase::setApplicationFallbackFontFamilies(QChar::Script_Han, families);
    }
#endif
    const auto check = [&](bool success, const char* description) {
        if (!success) std::fprintf(stderr, "Highlight regression: %s\n", description);
        passed &= success;
        return success;
    };
    const auto key = [this](int code, Qt::KeyboardModifiers mods = Qt::NoModifier, bool repeat = false) {
        QKeyEvent down(QEvent::KeyPress, code, mods, {}, repeat);
        QApplication::sendEvent(timeline, &down);
        QKeyEvent up(QEvent::KeyRelease, code, mods);
        QApplication::sendEvent(timeline, &up);
    };
    EditProject source;
    source.canvas = {640, 360, 60};
    EditClip title;
    title.title = "Opening";
    title.endMs = 10000;
    title.titleStyle.revealMs = 800;
    source.clips = {title};
    open(source, {});
    selectClip(0);
    const auto oldRevision = revision;
    playback = true;
    playhead = 1534;
    key(Qt::Key_M);
    if (!check(playback && revision == oldRevision && project.markers.size() == 1
        && project.markers.at(0).at == 1533 && hasUnsavedChanges(), "placing while running")) return false;
    playhead = 1600;
    key(Qt::Key_M, Qt::NoModifier, true);
    playhead = 1533;
    key(Qt::Key_M);
    check(playback && history.count() == 1, "held key or duplicate marker added an undo step");
    playhead = 5800;
    key(Qt::Key_I);
    playhead = 7100;
    key(Qt::Key_O);
    key(Qt::Key_M, Qt::ControlModifier);
    if (!check(project.markers.size() == 2 && project.markers[1].at == 5800 && project.markers[1].end == 7100,
               "keep I/O range")) return false;
    stopPlayback();
    key(Qt::Key_Left, Qt::ControlModifier);
    check(playhead == 5800, "previous range");
    key(Qt::Key_Left, Qt::ControlModifier);
    check(playhead == 1533, "previous marker");
    key(Qt::Key_Right, Qt::ControlModifier);
    check(playhead == 5800 && history.count() == 2, "next marker");
    bool visited = false;
    QObject guard;
    const auto captures = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS");
    QTimer::singleShot(0, &guard, [&] {
        auto* dlg = dynamic_cast<MarkerDialog*>(QApplication::activeModalWidget());
        if (!dlg) return;
        auto* button = dlg->findChild<QPushButton*>("markerEdit");
        if (!button) { dlg->reject(); return; }
        QTimer::singleShot(0, &guard, [&] {
            auto* edit = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!edit) return;
            auto* field = edit->findChild<QLineEdit*>("markerName");
            auto* kind = edit->findChild<QComboBox*>("markerKind");
            auto* accept = edit->findChild<QDialogButtonBox*>();
            if (!field || !kind || !accept) { edit->reject(); return; }
            field->setText(QString::fromUtf8("Attack · ブロック"));
            kind->setCurrentIndex(TimelineMarker::Block);
            if (!captures.isEmpty()) edit->grab().save(QDir(captures).filePath("marker-note.png"));
            accept->button(QDialogButtonBox::Ok)->click();
        });
        button->click();
        const auto cues = dlg->markers();
        visited = cues.size() == 2 && cues[1].kind == TimelineMarker::Block && !cues[1].label.isEmpty();
        if (!captures.isEmpty()) {
            dlg->grab().save(QDir(captures).filePath("marker-list.png"));
            dlg->resize(455, 395);
            QApplication::processEvents();
            dlg->grab().save(QDir(captures).filePath("marker-compact.png"));
            const auto* table = dlg->findChild<QWidget*>("markerList");
            check(table && table->geometry().bottom() < button->geometry().top(), "compact layout overlaps actions");
        }
        dlg->accept();
    });
    key(Qt::Key_M, Qt::ShiftModifier);
    check(visited && project.markers.at(1).kind == TimelineMarker::Block, "modal marker edit");
    const auto stored = project;
    EditProject loaded;
    QString error;
    const auto path = scratch.filePath("markers.cazyai");
    check(project.save(path, error) && EditProject::load(path, loaded, error) && loaded == project, "marker round trip");
    const auto oldTime = playhead;
    key(Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier);
    const auto assembled = project;
    check(project.clips.size() == 2 && project.durationMs() == 4333 && project.clips[1].timelineStartMs == 3033
        && project.clips[1].revealAdvanceMs == 5800 && project.markers.size() == 2
        && project.markers[1].at == 3033 && project.markers[1].end == 4333 && playhead == 0
        && copilotContext.rangeStartMs < 0, "two kept windows, including a title cut and notes");
    history.undo();
    check(project == stored && playhead == oldTime && selected == 0 && copilotContext.rangeStartMs == 5800
        && copilotContext.rangeEndMs == 7100, "restore sequence and selection");
    history.redo();
    check(project == assembled, "rough cut redo");
    history.undo();

    QTimer::singleShot(0, &guard, [&] {
        auto* dlg = dynamic_cast<MarkerDialog*>(QApplication::activeModalWidget());
        if (!dlg) return;
        dlg->findChild<QPushButton*>("markerRemove")->click();
        dlg->reject();
    });
    key(Qt::Key_M, Qt::ShiftModifier);
    check(project == stored, "dismissed marker delete applied");

    auto list = stored.markers;
    auto rejected = source;
    auto expect = [&](bool valid) {
        check(!valid && rejected == source && !error.isEmpty(), "invalid highlights not atomic");
    };
    expect(Highlights::assemble(stored, {}, 1, 2, rejected, error));
    auto invalid = list;
    invalid[0].end = 10090;
    expect(Highlights::assemble(stored, invalid, 2000, 1500, rejected, error));
    auto blocked = stored;
    blocked.studioMotion = {{"block",true}};
    expect(Highlights::assemble(blocked, list, 2000, 1500, rejected, error));
    {
        MarkerDialog conflict(blocked, 0, -1, -1, this);
        conflict.findChild<QPushButton*>("markerRemove")->click();
        conflict.findChild<QPushButton*>("markerBuild")->click();
        check(conflict.result() == 0 && conflict.markers().size() == 1
              && conflict.findChild<QLabel*>("markerSummary")->text().contains("global motion"),
              "failed cut closed or discarded the marker draft");
        MarkerDialog okay(stored, 0, -1, -1, this);
        okay.findChild<QPushButton*>("markerBuild")->click();
        const auto draft = okay.takeAssembly();
        check(okay.result() == MarkerDialog::Assemble && draft == assembled, "marker button and shortcut disagree");
        auto massive = stored;
        massive.clips[0].title = QString(4096, QChar('x'));
        massive.clips[0].endMs = 7000000;
        massive.clips.append(massive.clips.at(0));
        massive.markers.clear();
        for (int i = 0; i < 2400; ++i)
            massive.markers.append({i * 2500LL, i * 2500LL + 1000, "Keep"});
        expect(Highlights::assemble(massive, massive.markers, 0, 0, rejected, error));
        check(error.contains("16 MB"), "oversize highlight fan-out");
    }
    list.insert(1, {2100, 6600, "Merge"});
    const auto plan = Highlights::plan(stored, list, 2000, 1500, error);
    check(plan.spans.size() == 1 && plan.frames() == 426, "overlap union duplicated a highlight");
    const auto clean = source;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    auto root = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    for (const auto& bad : QList<QJsonValue>{true, 7, QJsonArray{QJsonObject{{"ms", 10.5}, {"kind",0}}},
             QJsonArray{QJsonObject{{"ms", 5}, {"endMs",4}, {"kind",0}}},
             QJsonArray{QJsonObject{{"ms", 5}, {"kind",8}}}, QJsonArray{QJsonObject{{"ms", 5}, {"kind",1}},
             QJsonObject{{"ms", 5}, {"kind",1}}}}) {
        root.insert("timelineMarkers", bad);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        file.write(QJsonDocument(root).toJson());
        file.close();
        auto unchanged = clean;
        check(!EditProject::load(path, unchanged, error) && unchanged == clean, "bad marker data changed active project");
    }

    // A visible marker is a direct seek target in the lower ruler.
    TimelineView view;
    view.setAttribute(Qt::WA_DontShowOnScreen);
    view.resize(954, 234);
    view.setFrameRate(60);
    view.setClips({title});
    view.setTrackCounts(1,1);
    view.setTimelineMarkers(stored.markers);
    view.show();
    view.setZoomPercent(0);
    QApplication::processEvents();
    qint64 at = -1;
    connect(&view, &TimelineView::seekRequested, &guard, [&](qint64 time) { at = time; });
    const auto rect = view.viewportClipRect(0);
    const double x = rect.left() + rect.width() * .58;
    if (!captures.isEmpty()) view.grab().save(QDir(captures).filePath("marker-track.png"));
    auto* viewport = view.viewport();
    const auto send = [&](QEvent::Type type, QPointF point, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent event(type, point, point, button, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    };
    send(QEvent::MouseButtonPress, {x,22.}, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, {x,22.}, Qt::LeftButton, Qt::NoButton);
    check(at == 5800, "ruler target missed");
    view.setPlayhead(0);
    view.setSnapping(true);
    qint64 edge = -1;
    connect(&view, &TimelineView::clipTrimRequested, &guard, [&](int, qint64, qint64 out, qint64) { edge = out; });
    send(QEvent::MouseButtonPress, {rect.right()-2.,rect.center().y()}, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, {x+3.,rect.center().y()}, Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, {x+3.,rect.center().y()}, Qt::LeftButton, Qt::NoButton);
    check(edge == 5800, "trim did not snap to a marked edge");
    view.setTimelineMarkers({});
    const auto dragEdge = [&] {
        edge = -1;
        send(QEvent::MouseButtonPress, {rect.right()-2.,rect.center().y()}, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, {x+3.,rect.center().y()}, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, {x+3.,rect.center().y()}, Qt::LeftButton, Qt::NoButton);
        return edge;
    };
    const auto freeEdge = dragEdge();
    check(freeEdge != 5800 && freeEdge > 0, "stale marker snap after clear");
    view.setGameplayMarkers({7200, 5800, 3100});
    check(dragEdge() == 5800, "visible gameplay event did not attract trim");
    view.setSnapping(false);
    check(dragEdge() == freeEdge, "disabled snap changed trim");
    // Optional silent, independently generated motion fixture. Verify real
    // transport progress on both sides of M without disturbing the decoder.
    const auto movie = qEnvironmentVariable("CAZY_TEST_HIGHLIGHT_CAPTURE");
    if (!movie.isEmpty()) {
        EditClip recording;
        recording.path = movie;
        recording.sourceDurationMs = recording.endMs = 5000;
        EditProject sample;
        sample.canvas = {640,360,60};
        sample.media = {movie};
        sample.clips = {recording};
        open(sample, {});
        setAttribute(Qt::WA_DontShowOnScreen);
        show();
        QApplication::processEvents();
        const auto awaitTime = [&](qint64 until) {
            QElapsedTimer timer;
            timer.start();
            while (playback && playhead < until && timer.elapsed() < 8000) {
                QApplication::processEvents(QEventLoop::AllEvents, 15);
                QThread::msleep(4);
            }
            return playback && playhead >= until;
        };
        togglePlayback();
        check(awaitTime(320), "could not start real marker playback");
        const auto activeRevision = revision;
        const auto liveAt = playhead;
        key(Qt::Key_M);
        const auto moving = awaitTime(liveAt + 300);
        std::fprintf(stderr,"Live marker capture %lld -> %lld ms, revision delta %lld\n",
            (long long)liveAt, (long long)playhead, (long long)(revision - activeRevision));
        check(project.markers.size() == 1 && project.markers.first().at == markerTime(liveAt)
            && moving && activeRevision == revision, "interrupted actual playback");
        stopPlayback();
        hide();
    }
    return passed;
}

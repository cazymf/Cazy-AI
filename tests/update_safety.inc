// Only reached after test preferences and recovery paths have been isolated.
// Setup is deliberately absent. The real approval flow receives a launch spy.
bool Studio::verifyUpdateSafety(const QDir& scratch)
{
    const auto fail = [](const char* reason) {
        qWarning() << "Update safety:" << reason;
        return false;
    };
    int attempts = 0;
    const auto check = [&](QList<QMessageBox::StandardButton> answers, bool launchSucceeds,
                           bool shouldAttempt, int startJobAfter = -1) {
        int answered = 0;
        bool unexpected = false;
        const int before = attempts;
        QTimer click;
        connect(&click, &QTimer::timeout, this, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            if (answered >= answers.size() || !box->button(answers[answered])) {
                unexpected = true;
                box->reject();
                return;
            }
            if (answered == 0 && confirmUpdateInstall([&] { ++attempts; return true; }))
                unexpected = true;
            if (answered == startJobAfter) neuralExportActive = true;
            box->button(answers[answered++])->click();
        });
        click.start(2);
        const bool approved = confirmUpdateInstall([&] { ++attempts; return launchSucceeds; });
        click.stop();
        neuralExportActive = false;
        return !unexpected && !confirmingUpdate && answered == answers.size()
            && attempts == before + int(shouldAttempt) && approved == (shouldAttempt && launchSucceeds);
    };
    using Box = QMessageBox;
    if (!check({Box::No}, true, false)) return fail("decline");
    neuralExportActive = true;
    if (!check({}, true, false)) return fail("active export");
    mmdJob = scratch.path();
    if (!check({}, true, false)) return fail("active MMD job");
    mmdJob.clear();
    montageJob = scratch.path();
    if (!check({}, true, false)) return fail("active montage job");
    montageJob.clear();
    if (!check({Box::Yes}, true, false, 0)) return fail("job starting during initial confirmation");

    EditProject saved;
    EditClip title;
    title.title = "Existing project";
    title.endMs = 1000;
    saved.clips = {title};
    QString reason;
    const auto file = scratch.filePath("existing.cazyai");
    if (!saved.save(file, reason)) return fail("fixture");
    open(saved, file);
    auto changed = saved;
    changed.clips[0].title = "Uncommitted title";
    changed.markers = {{200, 600, "Review"}};
    commit("Update test edit", changed, 0);
    writeRecovery();
    const auto snapshot = recoveryPath;
    QByteArray snapshotBytes;
    EditProject recovered;
    if (!EditProject::load(snapshot, recovered, reason, &snapshotBytes) || recovered != changed
        || QJsonDocument::fromJson(snapshotBytes).object().value("schema").toInt() != 5)
        return fail("recovery lost a new edit or used an older file format");
    if (!ownsRecovery() || !check({Box::Yes, Box::Cancel}, true, false)
        || !check({Box::Yes, Box::Discard}, true, false, 1))
        return fail("timeline veto or late export");

    // The provider observes a genuine busy Quality Lab before any worker
    // starts. End preparation locally without generating media.
    bool guarded = false;
    qualityLab = new QualityLab(this);
    qualityLab->setTimelineProvider([&](auto done) {
        guarded = qualityLab->busy() && check({}, true, false);
        done(false, QStringLiteral("End of test"));
    }, [] { return QStringLiteral("Test timeline"); }, [] { return QJsonObject{}; });
    qualityLab->renderTimelineMaster(file, scratch.filePath("unused.mp4"), {}, [](bool, const QString&) {});
    if (!guarded || qualityLab->busy()) return fail("active Quality Lab");

    // Recover an original plan through the real UI without starting Blender.
    const auto key = "fightStudio/drafts/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto plan = R"({"format":"cazy-fight","schema":1,"plan":{"fps":30,"frames":60,"beats":[{"frame":21,"actor":0,"move":"jab","response":"block","side":"L"}]}})";
    QSettings().setValue(key, QByteArray(plan));
    fightStudio = new FightStudio(this);
    auto* recover = fightStudio->findChild<QPushButton*>("fightRecover");
    if (!recover || !recover->menu() || recover->menu()->actions().size() != 1)
        return fail("draft menu");
    recover->menu()->actions().first()->trigger();
    if (!check({Box::Yes, Box::Discard, Box::Cancel}, true, false)
        || !check({Box::Yes, Box::Discard, Box::Discard}, true, false, 2)
        || !check({Box::Yes, Box::Discard, Box::Discard}, false, true))
        return fail("fight veto, late job or rejected setup");
    EditProject disk;
    if (!ownsRecovery() || !QSettings().contains(key) || project != changed
        || !EditProject::load(file, disk, reason) || disk != saved)
        return fail("rejected update changed a project or recovery file");
    if (!check({Box::Yes, Box::Save, Box::Discard}, true, true)
        || attempts != 2 || QFileInfo::exists(snapshot) || QSettings().contains(key)
        || !EditProject::load(file, disk, reason) || disk != changed)
        return fail("successful handoff, explicit save or draft cleanup");
    qInfo() << "Update safety verified. No installer launched.";
    return true;
}

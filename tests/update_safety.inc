#include <QScopeGuard>

// Only inject metadata. No requests, installer files, launch calls or changes
// to the user's settings. Exercise the same Updater after an opt-out.
struct UpdateChannelTest {
    static bool run(const QDir& scratch)
    {
        QSettings settings;
        const auto relative = scratch.relativeFilePath(settings.fileName());
        if (settings.format() != QSettings::IniFormat || QDir::isAbsolutePath(relative)
            || relative.startsWith("../")) return false;
        const auto key = QStringLiteral("updates/experimental");
        const auto saved = settings.value(key);
        const auto restore = qScopeGuard([&] {
            if (saved.isValid()) settings.setValue(key, saved);
            else settings.remove(key);
        });
        const auto metadata = [](const QString& tag, bool experimental, bool draft = false) {
            const QString file = experimental ? "CazyAI-Experimental-Setup.exe" : "CazyAI-Setup.exe";
            const auto url = QStringLiteral("https://github.com/" CAZY_RELEASE_REPO "/releases/download/")
                + tag + "/" + file;
            return QJsonObject{{"tag_name", tag}, {"draft", draft}, {"prerelease", experimental},
                {"assets", QJsonArray{QJsonObject{{"name", file}, {"browser_download_url", url},
                    {"size", 42}, {"digest", "sha256:" + QString(64, 'a')}}}}};
        };
        const QString stable = "v901.1.2";
        const QString preview = "v901.1.3-experimental.1";
        const auto trial = metadata(preview, true);
        const QJsonArray releases{metadata(stable, false), trial, metadata("v901.1.4", false, true)};
        QString offered;
        int failures = 0;
        Updater probe;
        QObject::connect(&probe, &Updater::updateAvailable, [&](const QString& tag) { offered = tag; });
        QObject::connect(&probe, &Updater::failed, [&] { ++failures; });
        const auto select = [&](const QJsonArray& list, bool mixed, const QString& expected) {
            offered.clear();
            probe.active = true;
            probe.acceptReleases(list, false, mixed);
            return !probe.busy() && offered == expected;
        };

        settings.setValue(key, true);
        if (!select({trial}, false, {}) || !select(releases, true, preview)
            || !probe.installerAllowed() || failures) return false;
        settings.setValue(key, false);
        if (probe.installerAllowed() || failures != 1 || probe.busy()) return false;
        // Even a mixed result in flight now selects only the stable release.
        if (!select(releases, true, stable) || !probe.installerAllowed()) return false;
        return select({metadata(stable, false)}, false, stable) && probe.installerAllowed() && failures == 1;
    }
};

// Only reached after test preferences and recovery paths have been isolated.
// Setup is deliberately absent. The real approval flow receives a launch spy.
bool Studio::verifyUpdateSafety(const QDir& scratch)
{
    const auto fail = [](const char* reason) {
        qWarning() << "Update safety:" << reason;
        return false;
    };
    if (!UpdateChannelTest::run(scratch)) return fail("stable and experimental release selection");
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

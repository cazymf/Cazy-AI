// Run real Studio controls against generated media and an isolated settings store.
#include <QAudioBufferOutput>
#include <QThread>
#include <QPromise>
#include <QtEndian>

bool Studio::verifyPlaybackReview(const QDir& root)
{
#define CHECK_REVIEW(expr) do { if (!(expr)) { \
    qWarning().noquote() << "Playback review" << __LINE__ << #expr << previewTitle->text() \
        << statusBar()->currentMessage() << playhead << proxyStart << proxyDuration; \
    return false; } } while (false)
    const auto wait = [](auto done, int timeout = 15000) {
        QElapsedTimer timer;
        timer.start();
        do {
            QApplication::processEvents(QEventLoop::AllEvents, 20);
            if (done()) return true;
            QThread::msleep(4);
        } while (timer.elapsed() < timeout);
        return false;
    };
    const auto ff = [](const QStringList& args, QByteArray* bytes = nullptr) {
        QProcess p;
        p.start(VideoExport::ffmpegExecutable(), QStringList{"-v", "error", "-nostdin", "-n", "-xerror"} + args);
        if (!p.waitForFinished(30000) || p.exitStatus() != QProcess::NormalExit || p.exitCode()) {
            qWarning() << p.readAllStandardError();
            return false;
        }
        if (bytes) *bytes = p.readAllStandardOutput();
        return true;
    };
    const auto packets = [&](const QString& path) {
        QByteArray data;
        ff({"-i", path, "-map", "0:v:0", "-c:v", "copy", "-f", "h264", "pipe:1"}, &data);
        return data;
    };
    const auto peak = [&](const QString& path) {
        QByteArray audio;
        if (!ff({"-i", path, "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "s16le", "pipe:1"}, &audio)
            || audio.size() < 40000) return -1;
        int high = 0;
        for (int i = 0; i + 1 < audio.size(); i += 2)
            high = qMax(high, qAbs(int(qFromLittleEndian<qint16>(audio.constData() + i))));
        return high;
    };
    setAttribute(Qt::WA_DontShowOnScreen);
    resize(1400, 880);
    show();
    QApplication::processEvents();
    const auto movie = root.filePath("scene.mp4"), bed = root.filePath("bed.wav");
    CHECK_REVIEW(ff({"-f", "lavfi", "-i", "testsrc2=size=320x180:rate=120:duration=2",
        "-f", "lavfi", "-i", "sine=frequency=431:sample_rate=48000:duration=3",
        "-map", "0:v", "-c:v", "libopenh264", "-pix_fmt", "yuv420p", "-g", "30", movie,
        "-map", "1:a", "-c:a", "pcm_s16le", bed}));
    EditProject edit;
    edit.media = {movie, bed};
    edit.canvas = {320, 180, 30};
    EditClip first;
    first.path = movie;
    first.endMs = 1300;
    first.sourceDurationMs = 2000;
    auto ramp = first;
    ramp.timelineStartMs = ramp.startMs = 1300;
    ramp.endMs = 1640;
    ramp.velocity = {{1300, .10}, {1640, .65}};
    ramp.motionInterpolation = true;
    ramp.effect = ClipEffect::Vignette;
    auto sound = first;
    sound.path = bed;
    sound.endMs = sound.sourceDurationMs = 3000;
    sound.track = -1;
    edit.clips = {first, ramp, sound};
    QAudioBufferOutput audio;
    auto* player = monitor->transport();
    player->setAudioOutput(nullptr);
    player->setAudioBufferOutput(&audio);
    int renders = 0, loads = 0;
    QString cache;
    connect(&preview, &SequencePreview::rendering, &audio, [&] { ++renders; });
    connect(&preview, &SequencePreview::ready, &audio, [&](const QString& path) { ++loads; cache = path; });
    // Exercise the complete-movie fallback under a low memory budget.
    // The independent streaming regression exercises the normal path.
    draftPlayer.setPictureBudget(0);
    warm->setChecked(true);
    pausedFps = 120;
    previewSettings.continuous = true;
    previewSettings.maxFps = 60;
    open(edit, {});
    const int quick = playbackQuality->findData(PreviewSettings::smoothChoice);
    CHECK_REVIEW(quick >= 0);
    playbackQuality->setCurrentIndex(quick);
    CHECK_REVIEW(previewSettings.longEdge == PreviewSettings::smoothChoice && pausedFps == 120);
    CHECK_REVIEW(wait([&] { return preview.warmedCount == 1; }));
    CHECK_REVIEW(!player->isPlaying() && !playback && loads == 0);
    togglePlayback();
    CHECK_REVIEW(wait([&] { return player->isPlaying() && playhead > 300; }));
    CHECK_REVIEW(renders == 0 && loads == 1 && proxyStart == 0 && proxyDuration == 3000
        && proxyRate == 30 && preview.reuseCount == 1 && !monitor->showingLive() && edit == project);
    const auto original = cache;
    togglePlayback();
    const auto stop = playhead;
    CHECK_REVIEW(!playback && !player->isPlaying() && stop >= 100);
    togglePlayback();
    CHECK_REVIEW(wait([&] { return playhead > stop + 150 && player->isPlaying(); }));
    CHECK_REVIEW(loads == 2 && renders == 0 && cache == original);

    // Replacing a rendered preview must stop the old sound immediately.
    playbackQuality->setCurrentIndex(playbackQuality->findData(640));
    CHECK_REVIEW(!player->isPlaying() && playback && renders == 1);
    CHECK_REVIEW(wait([&] { return loads == 3 && player->isPlaying(); }));
    CHECK_REVIEW(cache != original);
    playbackQuality->setCurrentIndex(quick);
    CHECK_REVIEW(wait([&] { return loads == 4 && player->isPlaying(); }));
    CHECK_REVIEW(cache == original && renders == 1);
    CHECK_REVIEW(wait([&] { return !playback; }));
    CHECK_REVIEW(playhead == 3000 && loads == 4);
    const auto video = packets(original);
    CHECK_REVIEW(!video.isEmpty() && peak(original) > 500);

    // The change invalidates the soundtrack, even after a quality round trip.
    warm->setChecked(false);
    auto muted = project;
    muted.masterVolume = 0;
    commit("Mute for review", muted, 0);
    seek(1460);
    togglePlayback();
    CHECK_REVIEW(wait([&] { return loads == 5 && player->isPlaying(); }));
    CHECK_REVIEW(preview.remixedCount == 1 && preview.remixFallbacks == 0
        && proxyStart == 0 && proxyDuration == 3000 && cache != original);
    stopPlayback();
    CHECK_REVIEW(packets(cache) == video && peak(cache) == 0);
    history.undo();
    CHECK_REVIEW(project == edit);
    seek(0);
    togglePlayback();
    CHECK_REVIEW(wait([&] { return loads == 6 && player->isPlaying(); }));
    CHECK_REVIEW(cache == original && peak(cache) > 500);
    // Simulate the wait threshold without depending on machine speed.
    playbackQuality->setCurrentIndex(playbackQuality->findData(854));
    CHECK_REVIEW(slowPlayback.isActive() && !player->isPlaying());
    CHECK_REVIEW(QMetaObject::invokeMethod(&slowPlayback, "timeout", Qt::DirectConnection));
    CHECK_REVIEW(smoothShortcut->isVisible());
    smoothShortcut->click();
    CHECK_REVIEW(wait([&] { return player->isPlaying() && loads == 7; }));
    CHECK_REVIEW(cache == original && !smoothShortcut->isVisible());
    stopPlayback();

    // Partial ranges must not interrupt a longer continuous review.
    copilotContext.rangeStartMs = 600;
    copilotContext.rangeEndMs = 2250;
    prerenderSelection();
    CHECK_REVIEW(wait([&] { return !manualRenderer.isRunning() && manualPreviews.size() == 1; }));
    const auto manual = manualPreviews.constFirst().path;
    const auto frames = packets(manual);
    CHECK_REVIEW(!frames.isEmpty() && peak(manual) > 500);
    seek(1000);
    CHECK_REVIEW(!useManualPreview(true, 3000) && useManualPreview(true, 2250));
    stopPlayback();
    commit("Mute selected range", muted, 0);
    CHECK_REVIEW(manualPreviews.isEmpty() && manualPictures.size() == 1);
    prerenderSelection();
    CHECK_REVIEW(wait([&] { return !manualRenderer.isRunning() && manualPreviews.size() == 1; }));
    const auto revised = manualPreviews.constFirst().path;
    CHECK_REVIEW(manualRemixes == 1 && revised != manual && packets(revised) == frames && peak(revised) == 0);
    warm->setChecked(true);
    history.undo();
    CHECK_REVIEW(wait([&] { return manualRemixes == 2 && manualPreviews.size() == 1; }));
    CHECK_REVIEW(peak(manualPreviews.constFirst().path) > 500);
    // Even a file with an intact cached stamp can have a broken header.
    // A waiting Play should continue normally and forget the rejected seed.
    warm->setChecked(false);
    commit("Prepare fallback", muted, 0);
    CHECK_REVIEW(manualPictures.size() == 1 && manualPreviews.isEmpty());
    auto& seed = manualPictures.first();
    QFile corrupt(seed.path);
    CHECK_REVIEW(corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate) && corrupt.write("bad") == 3);
    corrupt.close();
    seed.output = PreviewFileStamp::read(QFileInfo(seed.path));
    playSelectedRange = true;
    rangeFollowsClips = false;
    seek(1100);
    togglePlayback();
    CHECK_REVIEW(wait([&] { return player->isPlaying() && manualPictures.isEmpty(); }));
    CHECK_REVIEW(playback && proxyStart == 1100 && proxyDuration == 1150 && peak(cache) == 0);
    stopPlayback();
    playSelectedRange = false;
    history.undo();
    prerenderSelection();
    CHECK_REVIEW(wait([&] { return !manualRenderer.isRunning() && manualPreviews.size() == 1; }));
    auto graded = project;
    graded.clips[0].brightness = .13;
    commit("Change visible picture", graded, 0);
    CHECK_REVIEW(manualPreviews.isEmpty() && manualPictures.isEmpty());
    invalidateManualPreviews();
    preview.clear();
    // Trigger the queued startup turn only. No encoder callbacks can
    // finish during this transition. Cancel before displaying a frame.
    EditProject cards;
    cards.canvas = {320, 180, 30};
    EditClip card;
    card.title = "CANCEL BEFORE PLAYBACK";
    card.endMs = 1200;
    card.titleStyle.revealMs = 900;
    cards.clips = {card};
    warm->setChecked(false);
    draftPlayer.setMuted(true);
    draftPlayer.setPictureBudget(256 * 1024 * 1024);
    previewSettings.longEdge = PreviewSettings::smoothChoice;
    previewSettings.maxFps = 30;
    // Simulate a queued analysis without an installed provider. Opening
    // a different project must release the slot before the old task exits.
    QPromise<MusicAnalysisResult> former;
    former.start();
    auto prior = former.future();
    musicJob = new QFutureWatcher<MusicAnalysisResult>(this);
    musicJob->setFuture(prior);
    open(cards, {});
    const bool abandoned = !musicJob && prior.isCanceled();
    former.finish();
    CHECK_REVIEW(abandoned);
    togglePlayback();
    QCoreApplication::sendPostedEvents(&draftPlayer, QEvent::MetaCall);
    CHECK_REVIEW(draftPlayer.requested() && draftPlayer.stats.videoStarts && !draftPlayer.playing());
    togglePlayback();
    CHECK_REVIEW(!draftPlayer.busy() && !draftPlayer.usingDevice());
    // A temporary mixer output must not detach a monitor tap on close.
    bool metered = false;
    QTimer::singleShot(0, this, [&] {
        if (auto* dialog = findChild<MixerDialog*>()) {
            metered = player->audioBufferOutput() == &audio;
            dialog->reject();
        }
    });
    adjustMix();
    CHECK_REVIEW(metered && player->audioBufferOutput() == &audio);
    player->setAudioBufferOutput(nullptr);
    QAudioBufferOutput replacement;
    QTimer::singleShot(0, this, [&] {
        if (auto* dialog = findChild<MixerDialog*>()) {
            player->setAudioBufferOutput(&replacement);
            dialog->reject();
        }
    });
    adjustMix();
    CHECK_REVIEW(player->audioBufferOutput() == &replacement);
    player->setAudioBufferOutput(nullptr);
    // A tap can retain its former player even after an explicit detach.
    // Destruction order is deterministic, unlike triggering a dangling read.
    bool destroyedWhileLive = false;
    {
        PreviewMonitor owner;
        QPointer<QMediaPlayer> alive(owner.transport());
        QAudioBufferOutput other;
        auto* tap = owner.mixerMeter();
        QObject::connect(tap, &QObject::destroyed, this, [alive, &destroyedWhileLive] {
            destroyedWhileLive = !alive.isNull();
        });
        owner.transport()->setAudioBufferOutput(tap);
        owner.transport()->setAudioBufferOutput(&other);
        owner.transport()->setAudioBufferOutput(nullptr);
    }
    CHECK_REVIEW(destroyedWhileLive);
    qInfo() << "Studio playback" << loads << "loads" << renders << "foreground jobs"
            << preview.remixedCount << "automatic remixes" << manualRemixes << "range remixes";
    return true;
#undef CHECK_REVIEW
}

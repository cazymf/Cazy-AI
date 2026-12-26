#include "review_color.inc"
#include "review_windows.inc"

// Real editor transport with muted, isolated audio. Pattern and test tone
// have independent clocks so a silent or stale soundtrack cannot pass.
bool Studio::verifyStreamReview(const QDir& root)
{
#define LIVE_CHECK(expr) do { if (!(expr)) { \
    qWarning().noquote() << "Stream review" << __LINE__ << #expr << previewTitle->text() \
        << statusBar()->currentMessage() << playhead << draftPlayer.stats.shown; return false; } } while (false)
    resize(1320, 820);
    show();
    QApplication::processEvents();
    auto wait = [](auto f, int timeout = 12000) {
        QElapsedTimer age;
        age.start();
        while (age.elapsed() < timeout) {
            QApplication::processEvents(QEventLoop::AllEvents, 15);
            if (f()) return true;
            QThread::msleep(2);
        }
        return false;
    };
    const auto path = root.filePath("colors.mp4");
    const auto bed = root.filePath("signal.wav");
    QProcess generator;
    generator.start(VideoExport::ffmpegExecutable(), {"-v","error","-nostdin","-n","-f","lavfi","-i",
        "color=red:s=320x180:r=120:d=2,drawbox=c=blue:t=fill:enable='gte(t,1.3)'",
        "-f","lavfi","-i","sine=frequency=401:sample_rate=48000:duration=3",
        "-map","0:v","-c:v","libopenh264","-pix_fmt","yuv420p","-g","30",path,
        "-map","1:a","-c:a","pcm_s16le",bed});
    LIVE_CHECK(generator.waitForFinished(20000) && !generator.exitCode());
    EditProject sequence;
    sequence.canvas = {320, 180, 30};
    sequence.media = {path, bed};
    EditClip a;
    a.path = path;
    a.endMs = 1300;
    a.sourceDurationMs = 2000;
    auto b = a;
    b.timelineStartMs = b.startMs = a.endMs;
    b.endMs = 1640;
    b.velocity = {{1300,.1},{1640,.65}};
    b.motionInterpolation = true;
    b.effect = ClipEffect::Vignette;
    auto sound = a;
    sound.track = -1;
    sound.endMs = sound.sourceDurationMs = 3000;
    sound.path = bed;
    sequence.clips = {a, b, sound};

    warm->setChecked(false);
    previewSettings.longEdge = PreviewSettings::smoothChoice;
    previewSettings.continuous = true;
    previewSettings.maxFps = 60;
    pausedFps = 120;
    monitor->transport()->setAudioOutput(nullptr);
    draftPlayer.setMuted(true);
    open(sequence, {});
    int fallback = 0;
    float peak = 0.f;
    qint64 firstBlue = -1, lastRed = -1, previous = -1;
    bool bad = false, speaker = false, changed = false;
    QElapsedTimer waitTime;
    qint64 latency = -1;
    QObject guard;
    connect(&preview, &SequencePreview::rendering, &guard, [&]{ ++fallback; });
    connect(&draftPlayer, &ReviewTransport::unavailable, &guard, [&](const QString& why) {
        qWarning() << why;
        bad = true;
    });
    connect(&draftPlayer, &ReviewTransport::soundPeak, &guard, [&](float p){ peak = qMax(peak,p); });
    connect(&draftPlayer, &ReviewTransport::picture, &guard, [&](const QImage& frame, qint64 at, int rate) {
        if (latency < 0) latency = waitTime.elapsed();
        speaker |= draftPlayer.usingDevice();
        const auto pixel = frame.pixelColor(160,90);
        if (at != playhead || frame.size() != monitor->timelineFrameSize() || rate != 30
            || !playback || play->text() != "Pause" || monitor->transport()->isPlaying()) bad = true;
        if (!changed) {
            if (at < 1300) {
                if (pixel.red() < 145 || pixel.blue() >= 85) bad = true;
                lastRed = at;
            } else if (EditFrameGrid{rate}.index(at) < EditFrameGrid{rate}.index(b.timelineEndMs())) {
                if (pixel.blue() < 140 || pixel.red() >= 85) bad = true;
                if (firstBlue < 0) firstBlue = at;
            } else {
                // Audio continues alone. The last frame must not freeze
                // across the intentional empty tail.
                if (qMax(pixel.red(), qMax(pixel.green(), pixel.blue())) > 15) bad = true;
            }
        }
        if (bad) qWarning() << "Stream mismatch" << at << pixel << rate << frame.size()
                            << monitor->timelineFrameSize() << playhead << playback << play->text();
        previous = at;
    });
    waitTime.start();
    play->click();
    LIVE_CHECK(wait([&]{ return !playback; }) && !bad && fallback == 0);
    const auto& stats = draftPlayer.stats;
    qInfo() << "Stream start ms" << latency << "red through" << lastRed << "blue from" << firstBlue
            << "received" << stats.shown << "skipped" << stats.skipped << "peak" << peak;
    LIVE_CHECK(firstBlue >= 1300 && firstBlue < 1434 && lastRed >= 1166 && previous >= 2866);
    LIVE_CHECK((!speaker || peak > .01f) && playhead == 3000 && stats.underruns == 0
               && stats.videoStarts == 1 && stats.audioStarts == 1 && project == sequence);
    LIVE_CHECK(draftPlayer.bufferedRange().first == 0 && draftPlayer.bufferedRange().second == 3000);
    const auto oldHits = stats.seekHits;
    seek(1450);
    LIVE_CHECK(stats.seekHits == oldHits + 1 && monitor->scopeSample().pixelColor(150,90).blue() >= 140);
    dragPlayhead(1100);
    LIVE_CHECK(!dragInFlight && monitor->scopeSample().pixelColor(150,90).red() >= 145);
    dragPlayhead(1450);
    LIVE_CHECK(!dragInFlight && stats.seekHits == oldHits+3 && monitor->scopeSample().pixelColor(150,90).blue() >= 140);
    // No neighbouring 24 fps buckets or stale edits are allowed.
    LIVE_CHECK(draftPlayer.cachedPicture(project.clips, project.canvas, 1367, 24).isNull());
    LIVE_CHECK(draftPlayer.cachedPicture(project.clips, project.canvas, 1400, 60).isNull());
    auto annotated = project.clips;
    annotated[1].gameplayMarkers = {{1400, "impact", 30}};
    annotated[1].music.beats = {1340, 1450};
    const auto noted = draftPlayer.cachedPicture(annotated, project.canvas, 1400, 30);
    LIVE_CHECK(!noted.isNull() && noted == draftPlayer.cachedPicture(project.clips, project.canvas, 1400, 30));
    EditClip markerLeft, markerRight;
    LIVE_CHECK(splitParts(a, 601, markerLeft, markerRight));
    markerRight.sampleOffsetMs = 0;
    LIVE_CHECK(VideoExport::samePreviewPictures({a}, {markerLeft, markerRight}));
    markerRight.gameplayMarkers = {{850, "impact", 30}};
    LIVE_CHECK(!VideoExport::samePreviewPictures({a}, {markerLeft, markerRight}));
    auto recolored = project.clips;
    recolored[1].brightness = 0.3;
    LIVE_CHECK(draftPlayer.cachedPicture(recolored, project.canvas, 1400, 30).isNull());
    play->click();
    LIVE_CHECK(wait([&]{return playhead >= 1700 && draftPlayer.playing();}));
    play->click();
    LIVE_CHECK(!playback && !draftPlayer.playing() && playhead == previous && playhead < 3000);
    const auto held = playhead;
    play->click();
    LIVE_CHECK(wait([&]{return playhead >= held+90;}));
    LIVE_CHECK(stats.hits >= 2 && stats.videoStarts == 1 && stats.audioStarts == 1);
    seek(1100);
    LIVE_CHECK(!playback && !draftPlayer.requested() && !draftPlayer.usingDevice());
    auto edited = sequence;
    edited.masterVolume = 0;
    commit("Mute", edited, 0);
    peak = 0.f;
    seek(1340);
    play->click();
    LIVE_CHECK(wait([&]{return playhead > 1600;}) && !bad && stats.videoStarts == 1 && stats.audioStarts == 2);
    stopPlayback();
    LIVE_CHECK(peak == 0.f);
    edited.clips[1].transform.scale = 1.4;
    commit("Zoom", edited, 1);
    changed = true;
    seek(1350);
    play->click();
    LIVE_CHECK(wait([&]{return playhead > 1750;}) && !bad && stats.videoStarts == 2 && stats.audioStarts == 2);
    stopPlayback();
    // A pending render must not restart playback after a seek or clear.
    edited.clips[1].transform.scale = 1.9;
    commit("Another zoom", edited, 1);
    seek(1410);
    play->click();
    LIVE_CHECK(wait([&]{return stats.videoStarts == 3;}));
    seek(340);
    const auto shown = stats.shown;
    waitTime.restart();
    LIVE_CHECK(wait([&]{return waitTime.elapsed() > 300;}) && !playback && playhead == 340 && stats.shown == shown);
    LIVE_CHECK(!bad && !fallback && !stats.underruns && draftPlayer.cachedBytes() < 64 * 1024 * 1024);
    draftPlayer.clear();
    LIVE_CHECK(draftPlayer.cachedBytes() == 0 && draftPlayer.bufferedRange().second == 0);
#ifdef Q_OS_WIN
    // A conforming tool may rewrite audio in place and preserve mtime.
    // The test file is private and is no longer needed by the editor.
    QFile test(root.filePath("stamp.dat"));
    LIVE_CHECK(test.open(QIODevice::WriteOnly) && test.write("1234") == 4);
    test.close();
    const auto beforeSave = PreviewFileStamp::read(QFileInfo(test));
    if (beforeSave.changed) {
        QThread::msleep(25);
        LIVE_CHECK(test.open(QIODevice::ReadWrite) && test.write("4321") == 4 && test.flush()
            && test.setFileTime(beforeSave.modified, QFileDevice::FileModificationTime));
        test.close();
        const auto afterSave = PreviewFileStamp::read(QFileInfo(test));
        LIVE_CHECK(beforeSave.bytes == afterSave.bytes && beforeSave.modified == afterSave.modified
            && beforeSave.created == afterSave.created && !beforeSave.unchanged());
    }
#endif
    LIVE_CHECK(verifyReviewColor(root));
    LIVE_CHECK(verifyReviewWindows(bed));
    {
        // Keep exactly one second per video block. The final cached
        // picture is valid for a still, not enough to resume sound and
        // animation without the first frames of the adjacent block.
        ReviewTransport edge;
        edge.setMuted(true);
        edge.setPictureBudget(320LL * 180 * 3 / 2 * 30 * 3);
        ExportSettings options{320, 180, 30, 17, false};
        options.canvas = {320, 180, 30};
        EditClip shot;
        shot.path = path;
        shot.sourceDurationMs = shot.endMs = 2000;
        auto next = shot;
        next.timelineStartMs = 2000;
        const QList<EditClip> clips{shot, next, sound};
        bool failed = false;
        connect(&edge, &ReviewTransport::unavailable, &edge, [&](const QString&) { failed = true; });
        LIVE_CHECK(edge.cue(clips, options, {}, 0, 4000, true));
        LIVE_CHECK(wait([&]{ return !edge.busy(); }) && edge.bufferedRange().second == 1000);
        // Let the pending neighbour start, then change quality or turn
        // off warming. The first second must remain immediately reusable.
        LIVE_CHECK(edge.cue(clips, options, {}, 967, 4000, false));
        QCoreApplication::sendPostedEvents(&edge, QEvent::MetaCall);
        LIVE_CHECK(edge.stats.videoStarts == 2);
        edge.pause();
        edge.stopWarming();
        LIVE_CHECK(!edge.busy() && edge.bufferedRange().second == 1000);
        LIVE_CHECK(!edge.cachedPicture(clips, options.canvas, 967, 30).isNull());
        QImage starting;
        bool handedOff = false;
        connect(&edge, &ReviewTransport::startingPicture, &edge, [&](const QImage& frame, qint64 at, int fps) {
            failed |= edge.playing() || edge.usingDevice() || edge.heldPosition() >= 0
                || !starting.isNull() || at != 967 || fps != 30;
            starting = frame;
        });
        connect(&edge, &ReviewTransport::picture, &edge, [&](const QImage& frame, qint64 at, int) {
            if (at == 967) handedOff = !starting.isNull() && frame == starting;
        });
        LIVE_CHECK(edge.cue(clips, options, {}, 967, 4000, false) && edge.stats.hits == 0);
        LIVE_CHECK(wait([&]{ return failed || edge.heldPosition() >= 1100; }));
        LIVE_CHECK(!failed && handedOff && edge.stats.underruns == 0);
        edge.pause();
        LIVE_CHECK(edge.cue(clips, options, {}, 967, 4000, false) && edge.stats.hits == 1);
        edge.clear();
    }

    {
        // Four short overlapping pictures, then a single shot, then a
        // cut. A 30 fps review should restore 720p at the next block.
        // The final frame before that change is still in the 540p block.
        ReviewTransport adaptive;
        adaptive.setMuted(true);
        constexpr qint64 cap = 3LL * 1280 * 720 * 3 / 2 * 30;
        adaptive.setPictureBudget(cap);
        ExportSettings settings{1280, 720, 30, 17, false};
        settings.canvas = {1920, 1080, 30};
        auto shot = a;
        shot.endMs = 2000;
        auto second = shot;
        second.timelineStartMs = 2000;
        QList<EditClip> layers{shot, second, sound};
        for (int track = 1; track <= 3; ++track) {
            auto pip = shot;
            pip.endMs = 450;
            pip.track = track;
            pip.transform.scale = .45;
            layers.append(pip);
        }
        bool failed = false, crossed = false;
        connect(&adaptive, &ReviewTransport::unavailable, &adaptive, [&](const QString&) { failed = true; });
        connect(&adaptive, &ReviewTransport::picture, &adaptive,
            [&](const QImage& pic, qint64 at, int rate) {
                failed |= rate != 30 || pic.size() != (at < 1767 ? QSize(960,540) : QSize(1280,720));
                if (at < 2000) failed |= pic.pixelColor(pic.width()/2, pic.height()/2).blue() < 190;
                crossed |= at >= 1767;
            });
        LIVE_CHECK(adaptive.cue(layers, settings, {}, 0, 4000, true));
        LIVE_CHECK(wait([&]{return !adaptive.busy();}) && adaptive.bufferedRange().second == 1767);
        LIVE_CHECK(adaptive.cue(layers, settings, {}, 1733, 4000, false));
        LIVE_CHECK(wait([&]{return failed || crossed;}) && crossed && !failed);
        adaptive.pause();
        LIVE_CHECK(adaptive.cachedPicture(layers, settings.canvas, 1733, 30).size() == QSize(960,540));
        LIVE_CHECK(adaptive.cachedPicture(layers, settings.canvas, 1767, 30).size() == QSize(1280,720));
        LIVE_CHECK(!adaptive.stats.underruns && adaptive.cachedBytes() <= cap + 4 * 1024 * 1024);
        adaptive.clear();
        // The same stack later in the edit must not shrink the opener.
        // Even an offline fourth shot outside the window must not block it.
        for (auto& layer : layers)
            if (layer.track > 0) layer.timelineStartMs = 1400;
        auto absent = second;
        absent.timelineStartMs = 4000;
        absent.path = root.filePath("offline.mov");
        absent.track = 0;
        absent.audioLink = "detached";
        layers.append(absent);
        LIVE_CHECK(adaptive.cue(layers, settings, {}, 0, 6000, true));
        LIVE_CHECK(wait([&]{return !adaptive.busy();}) && adaptive.bufferedRange().second == 1000);
        LIVE_CHECK(adaptive.cachedPicture(layers, settings.canvas, 967, 30).size() == QSize(1280,720));
        adaptive.clear();
        LIVE_CHECK(adaptive.cue(layers, settings, {}, 4000, 6000, false));
        LIVE_CHECK(wait([&]{return failed;}) && !adaptive.busy());
        failed = false;
        layers.last().audioLink.clear();
        // Sound that contributes to the mix must still be resolved.
        LIVE_CHECK(adaptive.cue(layers, settings, {}, 0, 6000, false));
        LIVE_CHECK(wait([&]{return failed;}) && !adaptive.busy());
    }

    // An expensive 60 fps shot precedes offline media that contributes
    // no sound. Prepare the first picture without touching the later
    // source, then confirm that a direct seek there reports an error.
    {
        ReviewTransport edge;
        edge.setMuted(true);
        auto opening = a;
        opening.endMs = 1800;
        opening.speed = .5;
        opening.audioLink = "detached";
        opening.effect = ClipEffect::EdgeGlow;
        auto later = opening;
        later.timelineStartMs = opening.timelineEndMs();
        later.path = root.filePath("later-offline.mov");
        later.effect = ClipEffect::None;
        later.endMs = later.sourceDurationMs = 4800;
        later.speed = 1.;
        const QList<EditClip> shots{opening, later};
        ExportSettings settings{1280, 720, 60, 17, false};
        settings.canvas = {1920, 1080, 60};
        bool failed = false;
        QSize openingSize;
        connect(&edge, &ReviewTransport::unavailable, &edge, [&](const QString&) { failed = true; });
        connect(&edge, &ReviewTransport::picture, &edge,
                [&](const QImage& image, qint64, int) { openingSize = image.size(); });
        LIVE_CHECK(edge.cue(shots, settings, {}, 0, later.timelineEndMs(), false));
        LIVE_CHECK(wait([&]{ return failed || openingSize.isValid(); }) && !failed && openingSize == QSize(640,360));
        edge.clear();
        LIVE_CHECK(edge.cue(shots, settings, {}, later.timelineStartMs, later.timelineEndMs(), false));
        LIVE_CHECK(wait([&]{ return failed; }) && !edge.busy());
    }

    // Give the opening pitch stretch a head start, then retain the
    // whole mix. A paused seek across the original seam must hit it.
    {
        ReviewTransport rapid;
        rapid.setMuted(true);
        auto left = sound;
        left.endMs = 1400;
        left.speed = .4;
        auto right = left;
        right.timelineStartMs = left.timelineEndMs();
        right.startMs = left.endMs;
        right.endMs = 2800;
        right.speed = .35;
        auto backing = sound;
        backing.track = -2;
        backing.timelineStartMs = 2400;
        auto cover = a;
        cover.endMs = 1900;
        cover.speed = .25;
        cover.audioLink = "detached";
        const QList<EditClip> clips{left,right,backing,cover};
        ExportSettings options{320,180,30,17,false};
        options.canvas = {320,180,30};
        const auto duration = right.timelineEndMs();
        bool failed = false;
        connect(&rapid, &ReviewTransport::unavailable, &rapid, [&](const QString&) { failed = true; });
        LIVE_CHECK(rapid.cue(clips, options, {}, 0, duration, false));
        LIVE_CHECK(wait([&]{return failed || (rapid.stats.audioStarts == 2
                       && rapid.bufferedRange().second == duration);}) && !failed);
        rapid.pause();
        const auto marker = right.timelineStartMs - 33;
        LIVE_CHECK(rapid.cue(clips, options, {}, marker, duration, false) && rapid.stats.hits == 1);
        LIVE_CHECK(wait([&]{return failed || rapid.heldPosition() >= marker + 150;}) && !failed);
        LIVE_CHECK(rapid.stats.audioStarts == 2 && !rapid.stats.underruns);
        rapid.clear();
    }

    // Force non-integral millisecond seeks through five rolling windows.
    // Every other source picture is blue. A one-sample error in demux
    // preroll changes an entire section from red to blue.
    const auto clockFile = root.filePath("alternating.mov");
    generator.start(VideoExport::ffmpegExecutable(), {"-v","error","-nostdin","-n","-f","lavfi","-i",
        "color=red:s=320x180:r=60:d=6,drawbox=c=blue:t=fill:enable='mod(n,2)'",
        "-c:v","libopenh264","-pix_fmt","yuv420p","-g","60","-video_track_timescale","15360",clockFile});
    LIVE_CHECK(generator.waitForFinished(20000) && !generator.exitCode());
    auto stripesClip = a;
    stripesClip.path = clockFile;
    stripesClip.sourceDurationMs = 6000;
    stripesClip.endMs = 5200;
    const QList<EditClip> stripe{stripesClip};
    ExportSettings playbackOptions;
    playbackOptions.width = 320;
    playbackOptions.height = 180;
    playbackOptions.canvas = sequence.canvas;
    playbackOptions.fps = 30;
    ReviewTransport loop;
    loop.setMuted(true);
    const auto budget = 3LL * 320 * 180 * 3 / 2 * 31;
    loop.setPictureBudget(budget);
    bool ended = false;
    qint64 last = -1, colorMiss = -1, largest = 0;
    connect(&loop, &ReviewTransport::ended, &guard, [&] { ended = true; });
    connect(&loop, &ReviewTransport::unavailable, &guard, [&](const QString& e){ qWarning() << e; bad = true; });
    connect(&loop, &ReviewTransport::picture, &guard, [&](const QImage& image, qint64 at, int) {
        const auto color = image.pixelColor(80, 70);
        if (color.red() < 160 || color.blue() >= 70 || last >= at) {
            if (colorMiss < 0) qWarning() << "Unexpected review sample" << at << color << last;
            colorMiss = at;
        }
        last = at;
        largest = qMax(largest, qint64(loop.cachedBytes()));
    });
    LIVE_CHECK(loop.cue(stripe, playbackOptions, {}, 500, 5200, true));
    LIVE_CHECK(wait([&]{ return !loop.busy(); }) && loop.stats.videoStarts == 1);
    LIVE_CHECK(loop.cue(stripe, playbackOptions, {}, 500, 5200, false));
    LIVE_CHECK(wait([&]{ return ended || bad; }) && !bad && ended);
    qInfo() << "Rolling stream" << loop.stats.shown << loop.stats.skipped << loop.stats.videoStarts << largest;
    LIVE_CHECK(colorMiss < 0 && last >= 5066 && loop.stats.shown + loop.stats.skipped >= 139
        && loop.stats.videoStarts == 5 && loop.stats.audioStarts == 1
        && loop.stats.underruns == 0 && largest <= budget + 4 * 1024 * 1024);
    // Warming near the playhead must retain a partial cached tail.
    loop.clear();
    last = -1;
    loop.setPictureBudget(64LL * 1024 * 1024);
    LIVE_CHECK(loop.cue(stripe, playbackOptions, {}, 4200, 5200, false));
    LIVE_CHECK(wait([&]{ return loop.playing() || bad; }) && !bad);
    loop.pause();
    LIVE_CHECK(loop.cue(stripe, playbackOptions, {}, 4200, 5200, true));
    LIVE_CHECK(wait([&]{ return !loop.busy(); }));
    LIVE_CHECK(loop.stats.videoStarts == 6 && loop.bufferedRange().first == 4200);
    LIVE_CHECK(loop.cue(stripe, playbackOptions, {}, 4400, 5200, false));
    loop.clear();
    LIVE_CHECK(!loop.requested() && !loop.playing() && !loop.busy() && loop.cachedBytes() == 0);
    return true;
#undef LIVE_CHECK
}

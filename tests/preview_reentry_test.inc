// Include beside preview_remix_test.inc. Run after test INI isolation.
int verifyPreviewReentry()
{
    QTemporaryDir files;
    QString detail;
    if (!files.isValid() || !saveCazyStorageConfig({files.path(), {}, 0}, detail)) return 1;
    EditClip clip;
    clip.path = files.filePath("seed.mkv");
    clip.endMs = clip.sourceDurationMs = 900;
    if (QProcess::execute(VideoExport::ffmpegExecutable(), {"-v","error","-nostdin","-f","lavfi","-i",
        "testsrc2=size=160x90:rate=30:duration=0.9","-f","lavfi","-i","sine=frequency=997:sample_rate=48000:duration=0.9",
        "-c:a","pcm_s16le","-c:v","ffv1","-threads:v","2",clip.path}) != 0) return 2;
    SequencePreview preview(files.path());
    PreviewSettings view;
    view.continuous = true;
    view.longEdge = 160;
    const auto cue = [&](quint64 version, double gain) {
        preview.request({clip}, 900, gain, 0, true, version, {}, {160,90,30}, {}, view);
    };
    const auto peak = [](const QString& path) {
        QProcess ff;
        ff.start(VideoExport::ffmpegExecutable(), {"-v","error","-nostdin","-i",path,"-map","0:a:0",
            "-ac","2","-ar","48000","-f","s16le","pipe:1"});
        if (!ff.waitForFinished(6000) || ff.exitCode()) return -1;
        const auto bytes = ff.readAllStandardOutput();
        if (bytes.size() < 40000 * 4) return -1;
        int high = 0;
        for (int i = 8000; i < 40000; ++i)
            high = qMax(high, std::abs(int(qFromLittleEndian<qint16>(bytes.constData() + 4 * i))));
        return high;
    };
    QString last;
    int phase = 0, total = 0;
    bool rejected = false;
    QObject::connect(&preview, &SequencePreview::unavailable, &preview, [&](const QString& why) {
        qWarning() << "Unexpected stale failure" << phase << why;
        rejected = true;
    });
    QObject::connect(&preview, &SequencePreview::ready, &preview, [&](const QString& movie) {
        last = movie;
        ++total;
    });
    QObject::connect(&preview, &SequencePreview::rendering, &preview, [&] {
        if (phase == 1) {
            phase = 2;
            // Supersede one remix before its worker process has even launched.
            cue(3, .2);
        } else if (phase == 4) {
            // Invalidate only the selected cached output during announcement.
            phase = 5;
            QFile seed(last);
            if (!seed.open(QIODevice::WriteOnly | QIODevice::Truncate) || seed.write("stale") != 5)
                rejected = true;
        } else if (phase == 6) {
            phase = 7;
            preview.clear();
            cue(7, .5);
        }
    });
    QObject::connect(&preview, &SequencePreview::renderProgress, &preview, [&](int n) {
        if (phase == 2 && n == 100) {
            // The old file has just been published. A replacement issued from
            // here must suppress both its ready and unavailable signals.
            phase = 3;
            cue(4, .8);
        }
    });
    const auto wait = [&](int wanted) {
        QElapsedTimer elapsed;
        elapsed.start();
        while (!rejected && total < wanted && elapsed.elapsed() < 8000) {
            QEventLoop poll;
            QTimer::singleShot(16, &poll, &QEventLoop::quit);
            poll.exec();
        }
        const int level = last.isEmpty() ? -1 : peak(last);
        qInfo() << "Late completion" << phase << total << preview.remixedCount << preview.remixFallbacks << level;
        return !rejected && total == wanted ? level : -1;
    };
    cue(1, 0);
    if (wait(1) != 0) return 3;
    phase = 1;
    cue(2, .1);
    const int high = wait(2);
    if (phase != 3 || high < 1700 || preview.remixedCount != 1) return 4;
    phase = 4;
    cue(5, .4);
    const int medium = wait(3);
    if (phase != 5 || medium < high * .45 || medium > high * .58 || preview.remixFallbacks != 1) return 5;
    phase = 6;
    cue(6, .1);
    const int half = wait(4);
    if (phase != 7 || half < high * .55 || half > high * .7 || preview.remixedCount != 1) return 6;
    // Cancel an actual process and supersede it rapidly. Only the last
    // request may become playable, even when revision 8 arrives late.
    cue(8, .05);
    preview.cancel();
    for (quint64 rev = 9; rev <= 18; ++rev) cue(rev, rev == 18 ? .25 : .65);
    cue(8, 1.);
    const int quiet = wait(5);
    if (quiet < high * .25 || quiet > high * .4 || preview.remixedCount != 2) return 7;
    return 0;
}

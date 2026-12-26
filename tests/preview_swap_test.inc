// Include in the same isolated test harness as preview_reentry_test.inc.
int verifyPreviewSourceSwap()
{
    QTemporaryDir dir;
    QString detail;
    if (!dir.isValid() || !saveCazyStorageConfig({dir.path(), {}, 0}, detail)) return 1;
    const auto fixture = [&](const QString& target, const QString& color) {
        return QProcess::execute(VideoExport::ffmpegExecutable(), {"-v","error","-nostdin",
            "-f","lavfi","-i",QString("color=c=%1:s=160x90:r=30:d=0.8").arg(color),
            "-c:v","ffv1","-threads:v","2",target}) == 0;
    };
    EditClip clip;
    clip.path = dir.filePath("same-path.mkv");
    clip.endMs = clip.sourceDurationMs = 800;
    if (!fixture(clip.path, "red") || !fixture(dir.filePath("blue.mkv"), "blue")
        || !fixture(dir.filePath("white.mkv"), "white")) return 2;
    SequencePreview preview(dir.path());
    PreviewSettings view;
    view.continuous = true;
    view.longEdge = 160;
    int arrivals = 0, dropped = 0;
    QString current, replacement;
    bool switched = false;
    QObject::connect(&preview, &SequencePreview::ready, &preview, [&](const QString& file) {
        current = file;
        ++arrivals;
    });
    QObject::connect(&preview, &SequencePreview::unavailable, &preview, [&](const QString& error) {
        qInfo() << "Invalidated full draft" << error;
        ++dropped;
    });
    QObject::connect(&preview, &SequencePreview::rendering, &preview, [&] {
        if (replacement.isEmpty()) return;
        const auto target = dir.filePath(replacement + "-old.mkv");
        switched = QFile::rename(clip.path, target) && QFile::rename(dir.filePath(replacement), clip.path);
        replacement.clear();
    });
    const auto cue = [&](int revision, const QString& color) {
        replacement = color;
        switched = color.isEmpty();
        const auto before = arrivals + dropped;
        preview.request({clip}, 800, revision * .1, 0, true, revision, {}, {160,90,30}, {}, view);
        QElapsedTimer clock;
        clock.start();
        while (arrivals + dropped == before && clock.elapsed() < 6000) {
            QEventLoop loop;
            QTimer::singleShot(12, &loop, &QEventLoop::quit);
            loop.exec();
        }
        qInfo() << "Source swap" << revision << arrivals << dropped << switched << preview.remixFallbacks;
        return switched && arrivals + dropped == before + 1;
    };
    const auto sample = [&]() {
        QProcess ff;
        ff.start(VideoExport::ffmpegExecutable(), {"-v","error","-nostdin","-i",current,
            "-frames:v","1","-vf","scale=1:1","-pix_fmt","rgb24","-f","rawvideo","pipe:1"});
        if (!ff.waitForFinished(6000) || ff.exitCode()) return QColor{};
        const auto rgb = ff.readAllStandardOutput();
        qInfo() << "Decoded pixel" << rgb.toHex();
        return rgb.size() != 3 ? QColor{} : QColor(quint8(rgb[0]), quint8(rgb[1]), quint8(rgb[2]));
    };
    if (!cue(1, {}) || dropped != 0 || sample().red() < 230) return 3;
    // The seed was selected as compatible, then its source changed just
    // before startup. Discard the dangerous copy and recover via full render.
    if (!cue(2, "blue.mkv") || dropped != 0 || preview.remixFallbacks != 1
        || preview.remixedCount != 0 || sample().blue() < 230) return 4;
    preview.clear();
    // No retained picture is available after a project reset. A change
    // between capture and launch must be rejected until the next request.
    if (!cue(3, "white.mkv") || dropped != 1 || arrivals != 2) return 5;
    if (!cue(4, {}) || arrivals != 3 || dropped != 1) return 6;
    const auto white = sample();
    return white.red() > 230 && white.green() > 230 && white.blue() > 230 ? 0 : 7;
}

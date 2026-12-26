// Included inside the creative renderer test's anonymous namespace.
int verifyPreviewRemix()
{
    const auto tool = QDir(qEnvironmentVariable("CAZY_TEST_PRIMARY")).filePath("Dependencies/RubberBand");
    if (!QFileInfo(QDir(tool).filePath("rubberband.exe")).isFile()) return 77;
    // Process-local only. Keep even the full comparison renders inside this fixture.
    qputenv("PATH", (tool + QDir::listSeparator()).toLocal8Bit() + qgetenv("PATH"));
    QTemporaryDir dir;
    QString error;
    if (!dir.isValid() || !saveCazyStorageConfig({dir.path(), {}, 0}, error)) return 1;
    const auto media = [](const QStringList& args, QByteArray* result = nullptr) {
        QProcess process;
        process.start(VideoExport::ffmpegExecutable(), QStringList{"-nostdin", "-v", "error", "-xerror"} + args);
        if (!process.waitForFinished(20000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
            qWarning() << "Preview remix fixture" << process.readAllStandardError();
            return false;
        }
        if (result) *result = process.readAllStandardOutput();
        return true;
    };
    EditClip first;
    first.path = dir.filePath("source.mkv");
    first.sourceDurationMs = 2000;
    first.startMs = 120;
    first.endMs = 950;
    first.velocity = {{120, 1.}, {950, .52}};
    first.audioLink = "one";
    auto second = first;
    second.startMs = 950;
    second.endMs = 1290;
    second.velocity = {{950, .10}, {1290, .65}};
    second.timelineStartMs = first.timelineEndMs();
    second.audioLink = "two";
    second.motionInterpolation = true;
    auto lead = first, tail = second;
    lead.track = tail.track = -1;
    tail.motionInterpolation = false;
    EditClip bed;
    bed.path = dir.filePath("bed.wav");
    bed.sourceDurationMs = 2000;
    bed.track = -2;
    bed.startMs = 250;
    bed.endMs = 1900;
    bed.timelineStartMs = 700;
    const bool hd = qEnvironmentVariableIntValue("CAZY_TEST_REMIX_HD") == 1;
    const auto size = hd ? "2560x1440" : "160x90";
    if (!media({"-f", "lavfi", "-i", QString("testsrc2=size=%1:rate=120:duration=2").arg(size),
            "-f", "lavfi", "-i", "aevalsrc='0.12*sin(2*PI*367*t)|0':s=48000:d=2",
            "-c:v", hd ? "libopenh264" : "ffv1", "-threads:v", "2", "-c:a", "pcm_s16le", first.path})
        || !media({"-f", "lavfi", "-i", "aevalsrc='0|0.16*sin(2*PI*917*t)':s=48000:d=2",
            "-c:a", "pcm_s16le", bed.path})) return 2;

    ExportSettings settings{hd ? 640 : 160, hd ? 360 : 90, 60, 22, false};
    settings.preview = true;
    settings.rangeStartMs = 450;
    settings.rangeDurationMs = 1400;
    settings.masterVolume = 0;
    const auto original = dir.filePath("old.mp4");
    const auto marked = dir.filePath("picture.mp4");
    const auto reference = dir.filePath("fresh.mp4");
    const auto output = dir.filePath("remix.mp4");
    // Inject a unique SEI marker so even a deterministic re-encode fails the packet check.
    if (!render({first, lead, second, tail}, original, settings)
        || !media({"-i", original, "-map", "0", "-c", "copy", "-bsf:v",
            "h264_metadata=sei_user_data=4AC23A8723E940C8B83A9927BAD00ED1+CazyPacketIdentity", marked})) return 3;

    settings.masterVolume = .83;
    settings.trackVolumes = {{-1, .79}, {-2, .65}};
    settings.trackAudioEffects = {{-2, TrackAudioEffect::LowPass}};
    bed.audioGainKeys = {{250, .8}, {650, .2}, {1200, 1.}};
    tail.audioFadeInMs = 70;
    QList<EditClip> clips{first, lead, second, tail, bed};
    VideoExport worker;
    enum class Case { Success, Reject, Cancel, Stale, Full };
    const auto run = [&](const QString& source, const QString& target, const ExportSettings& options, Case test) {
        QEventLoop loop;
        int signalsSeen = 0;
        bool success = false, changed = false;
        QString detail;
        QObject::connect(&worker, &VideoExport::finished, &loop, [&](bool ok, const QString& message) {
            ++signalsSeen;
            success = ok;
            detail = message;
            loop.quit();
        });
        QTimer::singleShot(25000, &loop, [&] { worker.cancel(); });
        QElapsedTimer clock;
        clock.start();
        if (test == Case::Full)
            worker.start(clips, target, options);
        else
            worker.startPreviewRemix(clips, target, options, source);
        if (test == Case::Cancel) worker.cancel();
        if (test == Case::Stale) {
            QFile file(source);
            changed = file.open(QIODevice::Append) && file.write("stale") == 5;
        }
        if (worker.isRunning()) loop.exec();
        qInfo() << "Preview remix" << int(test) << "elapsed ms" << clock.elapsed()
                << "success" << success << (success ? QString() : detail);
        return signalsSeen == 1 && !worker.isRunning() && (test != Case::Stale || changed)
            && success == (test == Case::Success || test == Case::Full)
            && (success ? QFileInfo(target).size() > 0 : !detail.isEmpty());
    };
    const auto packetData = [&](const QString& path, QByteArray& data) {
        return media({"-i", path, "-map", "0:v:0", "-c:v", "copy", "-f", "h264", "pipe:1"}, &data);
    };
    const auto pcm = [&](const QString& path, QByteArray& data) {
        return media({"-i", path, "-map", "0:a:0", "-ac", "2", "-ar", "48000", "-f", "s16le", "pipe:1"}, &data);
    };
    QByteArray packets, remixed, stale, fresh, actual;
    if (!run(marked, output, settings, Case::Success)
        || !packetData(marked, packets) || !packets.contains("CazyPacketIdentity")
        || !packetData(output, remixed) || packets != remixed) return 4;
    const auto rejected = dir.filePath("rejected.mp4");
    auto mismatch = settings;
    mismatch.rangeDurationMs -= 100;
    if (!run(marked, rejected, mismatch, Case::Reject)
        || !run(marked, rejected, settings, Case::Cancel)
        || !run(marked, marked, settings, Case::Reject)
        || !run(rejected, rejected, settings, Case::Reject)
        || !run(first.path, rejected, settings, Case::Reject)) return 5;
    const auto changing = dir.filePath("changing.mp4");
    if (!QFile::copy(marked, changing) || !run(changing, rejected, settings, Case::Stale)
        || QFileInfo::exists(rejected) || !packetData(marked, remixed) || packets != remixed) return 6;
    // Reuse the same worker after failed/cancelled starts. A normal full
    // render must use the new settings and never retain the old picture.
    if (!run({}, reference, settings, Case::Full) || !packetData(reference, remixed)
        || remixed.contains("CazyPacketIdentity") || !pcm(reference, fresh)
        || !pcm(output, actual) || !pcm(marked, stale) || fresh == stale || actual != fresh
        || std::abs(actual.size() / 4 - settings.rangeDurationMs * 48) > 1024) return 7;
    // The linked ramps occupy the left channel. The independent bed must
    // begin 250 ms into this nonzero window and continue across the cut.
    const auto peak = [&](int channel, int startMs, int endMs) {
        int value = 0;
        for (int i = startMs * 48; i < endMs * 48; ++i)
            value = qMax(value, std::abs(int(qFromLittleEndian<qint16>(actual.constData() + i * 4 + channel * 2))));
        return value;
    };
    qInfo() << "Unchanged H.264 bytes" << packets.size() << "identical fresh PCM samples" << actual.size() / 4
            << "left/right peaks" << peak(0, 50, 200) << peak(0, 950, 1200)
            << peak(1, 50, 200) << peak(1, 300, 390) << peak(1, 950, 1200);
    if (peak(0, 50, 200) <= 300 || peak(0, 950, 1200) <= 300 || peak(1, 50, 200) >= 60
        || peak(1, 300, 390) <= 300 || peak(1, 950, 1200) <= 300) return 8;
    // Moving and removing the independent bed must not retain the old
    // onset or an echo from the cached AAC stream. The linked pair remains.
    const auto moved = dir.filePath("moved.mp4");
    const auto removed = dir.filePath("removed.mp4");
    clips.last().timelineStartMs += 300;
    if (!run(output, moved, settings, Case::Success) || !pcm(moved, actual) || actual.size() != fresh.size()
        || peak(1, 300, 390) >= 60 || peak(1, 600, 690) <= 300) return 9;
    clips.removeLast();
    if (!run(moved, removed, settings, Case::Success) || !pcm(removed, actual) || actual.size() != fresh.size()
        || peak(1, 600, 1200) >= 60 || peak(0, 950, 1200) <= 300) return 10;

    // A maximum-quality preview may have no audible inputs at all.
    settings.preview = false;
    settings.masterVolume = 0;
    const auto quiet = dir.filePath("quiet.mp4");
    if (!run(output, quiet, settings, Case::Success) || !packetData(quiet, remixed)
        || packets != remixed || !pcm(quiet, actual) || actual != stale) return 11;
    return 0;
}

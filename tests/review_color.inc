// The stream path uses raw YUV. Exercise the actual decoded QImage with
// software readback, both in isolation and when the time range spans a cut.
static bool verifyReviewColor(const QDir& root)
{
    const auto makeBars = [&](const QString& stem, bool bt709, bool full, int y, int u, int v, int y2, int u2, int v2) {
        const auto path = root.filePath(stem + ".mkv");
        const QString signal = bt709 ? "bt709" : "smpte170m";
        const QString range = full ? "pc" : "tv";
        const auto bars = QString("color=black:s=192x108:r=24:d=7,format=yuv420p,"
                                  "geq=lum='if(lt(X,W/2),%1,%2)':cb='if(lt(X,W/2),%3,%4)':cr='if(lt(X,W/2),%5,%6)',"
                                  "setparams=colorspace=%7:color_primaries=%7:color_trc=%7:range=%8")
                             .arg(y).arg(y2).arg(u).arg(u2).arg(v).arg(v2).arg(signal, range);
        QProcess make;
        make.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-n",
            "-f", "lavfi", "-i", bars, "-c:v", "ffv1", "-threads:v", "1",
            "-color_range", range, "-colorspace", signal, "-color_primaries", signal, "-color_trc", signal, path});
        if (!make.waitForFinished(15000) || make.exitCode() != 0) {
            qWarning() << "Creating review chart" << stem << make.readAllStandardError();
            return QString{};
        }
        return path;
    };
    // Four independent YUV encodings of RGB (240,20,14) and (22,54,230).
    const auto limited = makeBars("tv709", true, false, 73,103,225, 67,209,107);
    const auto full = makeBars("pc709", true, true, 66,100,238, 60,220,104);
    const auto legacy = makeBars("tv601", false, false, 89,93,225, 71,210,101);
    const auto legacyFull = makeBars("pc601", false, true, 85,88,238, 64,221,98);
    if (limited.isEmpty() || full.isEmpty() || legacy.isEmpty() || legacyFull.isEmpty()) return false;
    const auto waitFor = [](auto completed) {
        QElapsedTimer timeout;
        timeout.start();
        while (!completed() && timeout.elapsed() < 9000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(1);
        }
        return completed();
    };
    const auto colors = [](const QImage& image) {
        if (image.size() != QSize(192,108)) return false;
        const auto within = [&](int x, int r, int g, int b) {
            const auto p = image.pixel(x,54);
            return qAbs(qRed(p)-r) <= 5 && qAbs(qGreen(p)-g) <= 5 && qAbs(qBlue(p)-b) <= 5;
        };
        return within(48, 240, 20, 14) && within(144, 22, 54, 230);
    };
    ExportSettings output;
    output.width = 192;
    output.height = 108;
    output.fps = 24;
    output.preferHardware = false;
    ReviewTransport stream;
    stream.setMuted(true);
    enum Test { Single, Mixed, Ramp, Zoom, Backdrop };
    for (const auto& path : {limited, full, legacy, legacyFull}) {
        for (const auto pass : {Single, Mixed, Ramp, Zoom, Backdrop}) {
            EditClip first;
            first.path = path;
            first.endMs = 6000;
            first.sourceDurationMs = 7000;
            auto second = first;
            second.path = path == legacy ? limited : legacy;
            second.endMs = 7000;
            output.canvas = {192, 108, 24};
            if (pass == Ramp) {
                first.velocity = {{0, 1.}, {6000, .8}};
                first.motionInterpolation = true;
            } else if (pass == Zoom) {
                first.keyframes = {{0, {}}, {1000, {0, 0, .3}}, {2000, {}}};
            } else if (pass == Backdrop) {
                first.transform.scale = .38;
                output.canvas.mode = CanvasMode::Blurred;
                output.canvas.brightness = 100;
                output.canvas.blur = 0;
            }
            second.timelineStartMs = first.timelineEndMs();
            const QList<EditClip> clips{first, second};
            stream.clear();
            const qint64 start = pass == Single || pass == Zoom ? 0 : 2000;
            if (!stream.cue(clips, output, {}, start, second.timelineEndMs(), true)
                || !waitFor([&]{ return !stream.busy(); })) return false;
            const auto frame = stream.cachedPicture(clips, output.canvas, 2000, output.fps);
            if (pass == Zoom) {
                const auto tiny = stream.cachedPicture(clips, output.canvas, 1000, output.fps);
                if (tiny.isNull() || qGray(tiny.pixel(48,54)) > 7 || qGray(tiny.pixel(144,54)) > 7
                    || qRed(tiny.pixel(89,54)) < 180) {
                    qWarning() << "Review scale stopped following the keyframes" << path;
                    return false;
                }
            }
            if (!colors(frame)) {
                qWarning() << "Review chart" << path << int(pass) << frame.size();
                if (!frame.isNull()) qWarning() << frame.pixelColor(48,54) << frame.pixelColor(144,54);
                return false;
            }
            if (pass == Mixed) {
                auto paused = output;
                paused.setTimelineRange(2000,2042);
                bool done = false, ok = false;
                VideoExport renderer;
                QObject::connect(&renderer, &VideoExport::finished, [&](bool success, const QString&){
                    done = true;
                    ok = success;
                });
                renderer.startPausedFrame(clips, paused);
                if (!waitFor([&]{ return done; }) || !ok || !colors(renderer.pausedFrame())) {
                    qWarning() << "Paused chart" << path;
                    return false;
                }
            }
        }
    }
    return true;
}

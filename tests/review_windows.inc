// A short timeline can require several filter graphs. A caption boundary
// in one lane must never truncate, restart or offset the other lane.
static bool verifyReviewWindows(const QString& tone)
{
    const EditFrameGrid grid{29}; // 48 kHz is not an integral number of samples per frame.
    QList<EditClip> layers;
    for (int i = 0; i < 26; ++i) {
        EditClip card;
        card.title = QString("Card %1").arg(i + 1);
        card.titleStyle.background = i % 2 ? "#1932ee" : "#cf2020";
        card.titleStyle.backgroundAlpha = 255;
        card.timelineStartMs = i * 100;
        card.endMs = 100;
        layers.append(card);
        EditClip clip;
        clip.track = -1;
        clip.timelineStartMs = card.timelineStartMs;
        clip.path = tone;
        clip.sourceDurationMs = 3000;
        clip.endMs = 100;
        clip.volume = i % 2 ? 0.8 : 0.3;
        layers.append(clip);
    }
    ExportSettings options{320, 180, grid.fps, 17, false};
    options.canvas = {320, 180, grid.fps};
    options.setTimelineRange(0, grid.time(grid.index(2600)));
    for (const auto track : {VideoExport::ReviewTrack::Sound, VideoExport::ReviewTrack::Picture}) {
        bool done = false, ok = false;
        VideoExport renderer;
        QObject::connect(&renderer, &VideoExport::finished, [&](bool solved, const QString& message) {
            done = true;
            ok = solved;
            if (!ok) qWarning() << "Windowed review" << message;
        });
        auto buffer = std::make_shared<VideoExport::ReviewBuffer>();
        renderer.startReview(layers, options, track, buffer);
        QElapsedTimer elapsed;
        elapsed.start();
        while (!done && elapsed.elapsed() < 20000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(2);
        }
        if (!done || !ok) return false;
        const bool picture = track == VideoExport::ReviewTrack::Picture;
        const auto through = [&](qint64 frame) {
            return picture ? frame * options.width * options.height * 3 / 2
                           : qRound64(frame * (48000. / grid.fps)) * 4;
        };
        if (buffer->data.size() != through(grid.index(2600))) return false;
        const auto* data = reinterpret_cast<const unsigned char*>(buffer->data.constData());
        for (int i = 0; i < 26; ++i) {
            const auto frame = grid.index(i * 100) + 1;
            const auto begin = through(frame);
            if (picture) {
                // A red background has high Cr. Sample away from text.
                const int cr = data[begin + options.width * options.height * 5 / 4 + 2];
                if (i % 2 ? cr >= 140 : cr < 175) {
                    qWarning() << "Late or stale card" << i << cr;
                    return false;
                }
            } else {
                int peak = 0;
                for (auto j = begin; j < through(frame + 1); j += 4) {
                    const int value = qint16(data[j] | int(data[j + 1]) << 8);
                    peak = qMax(peak, qAbs(value));
                }
                if (i % 2 ? peak < 1750 : peak < 490 || peak > 1400) {
                    qWarning() << "Wrong signal in audio section" << i << peak;
                    return false;
                }
            }
        }
    }
    return true;
}

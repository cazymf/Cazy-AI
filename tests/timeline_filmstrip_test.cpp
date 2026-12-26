#include "timeline_view.h"
#include "timeline_filmstrip.h"
#include "video_export.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QProcess>
#include <QSaveFile>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>
#include <cstdio>

namespace {
bool makeSource(const QString& path, bool reversed)
{
    QStringList colors{"0xf04244", "0x13d883", "0x297cfd", "0xf7c226"};
    if (reversed) std::reverse(colors.begin(), colors.end());
    QString filter;
    for (int i = 0; i < colors.size(); ++i)
        filter += QString("color=c=%1:s=256x144:r=25:d=1[v%2];").arg(colors.at(i)).arg(i);
    filter += "[v0][v1][v2][v3]concat=n=4:v=1:a=0";
    QProcess process;
    process.start(VideoExport::ffmpegExecutable(), {"-nostdin", "-loglevel", "error", "-y",
        "-f", "lavfi", "-i", filter, "-f", "lavfi", "-i", "sine=frequency=256:duration=4",
        "-filter_threads", "1", "-threads", "1", "-c:v", "ffv1", "-c:a", "pcm_s16le", path});
    if (!process.waitForFinished(15000) || process.exitCode() || process.exitStatus() != QProcess::NormalExit) {
        qWarning() << process.readAllStandardError();
        return false;
    }
    return true;
}

bool matches(QColor c, int id)
{
    const int r = c.red(), g = c.green(), b = c.blue();
    switch (id) {
    case 0: return r > 180 && g < 110 && b < 110;
    case 1: return r < 70 && g > 165 && b > 85;
    case 2: return r < 100 && g < 160 && b > 200;
    case 3: return r > 190 && g > 150 && b < 100;
    }
    return false;
}
}

int verifyTimelineFilmstrip()
{
    if (VideoExport::ffmpegExecutable().isEmpty()) return 77;
    QTemporaryDir dir;
    const auto source = dir.filePath(QString::fromUtf8("Camera 01 · take.mkv"));
    const auto second = dir.filePath("reversed.mkv");
    if (!dir.isValid() || !makeSource(source, false) || !makeSource(second, true)) return 1;
    TimelineView view;
    view.setAttribute(Qt::WA_DontShowOnScreen);
    view.setTrackCounts(1, 1);
    view.resize(1198, 248);
    EditClip clip;
    clip.endMs = clip.sourceDurationMs = 4000;
    clip.path = source;
    clip.volume = 0;
    EditClip sound = clip;
    sound.track = -1;
    sound.volume = 1.;
    auto set = [&] {
        view.setClips({clip, sound});
        view.setZoomPercent(0);
        view.setSelectedTrack(0);
        view.setSelectedClip(0);
        QApplication::processEvents();
    };
    set();
    view.show();
    QApplication::processEvents();
    const auto compact = view.viewportClipRect(0).height();
    const auto audio = view.viewportClipRect(1).height();
    if (view.filmstripsVisible()) return qWarning("Filmstrips must be an opt-in preference"), 1;
    view.setFilmstrips(true);
    if (view.viewportClipRect(0).height() < 60 || view.viewportClipRect(1).height() != audio)
        return qWarning("Incorrect filmstrip track heights"), 1;

    const auto screenshots = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS");
    const auto save = [&](const QString& name) {
        if (!screenshots.isEmpty()) view.grab().save(QDir(screenshots).filePath("strip-" + name + ".png"));
    };
    // Measure actual pixels in the visible widget. The oracle uses known
    // colour changes, independent of the production interpolation functions.
    auto check = [&](const QString& name, QList<QPair<double, int>> positions) {
        QElapsedTimer clock;
        clock.start();
        auto* viewport = view.viewport();
        int bad = 0;
        QImage image;
        while (clock.elapsed() < 6500) {
            QApplication::processEvents(QEventLoop::AllEvents, 20);
            auto rect = view.viewportClipRect(0);
            if (name == "quick-cuts") rect.setRight(view.viewportClipRect(11).right());
            image = viewport->grab().toImage();
            const auto dpr = image.devicePixelRatio();
            bad = 0;
            for (const auto& [t, id] : positions) {
                const int x = qRound((rect.left() + t * rect.width()) * dpr);
                const int y = qRound((rect.top() + 39) * dpr);
                int votes = 0;
                for (int delta = -4; delta <= 4; ++delta) {
                    if (image.valid(x + delta, y) && matches(image.pixelColor(x + delta, y), id)) ++votes;
                }
                bad += votes < 4;
            }
            if (!bad) {
                qInfo() << name << "verified" << positions.size() << "at" << clock.elapsed() << "ms";
                save(name);
                return true;
            }
            QThread::msleep(15);
        }
        save(name + "-failed");
        qWarning() << name << bad << "incorrect thumbnail regions";
        return false;
    };
    const QList<QPair<double,int>> original{{.115,0},{.365,1},{.635,2},{.885,3}};
    if (!check("original", original)) return 1;
    // Video and its detached audio share a source and trim. Metadata can
    // be reused, but the lower lane must still request the waveform.
    QElapsedTimer waveTime;
    waveTime.start();
    int lit = 0;
    while (waveTime.elapsed() < 3000 && lit < 70) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        const auto waveform = view.viewport()->grab().toImage();
        const auto dpr = waveform.devicePixelRatio();
        const auto lane = view.viewportClipRect(1);
        lit = 0;
        for (int x = 400; x < 1000; ++x)
            for (int y = 20; y < lane.height(); ++y) {
                const auto pixel = waveform.pixelColor(qRound(x * dpr), qRound((lane.top() + y) * dpr));
                if (pixel.green() >= 175 && pixel.blue() >= 150 && pixel.red() < 145) ++lit;
            }
        QThread::msleep(12);
    }
    save("detached-audio");
    if (lit < 70) return std::fprintf(stderr, "No detached waveform under matching video.\n"), 1;
    clip.startMs = 1000;
    clip.endMs = 3000;
    clip.speed = .5;
    set();
    if (!check("trim", {{.12,1},{.37,1},{.62,2},{.87,2}})) return 1;
    clip.startMs = 0;
    clip.endMs = 4000;
    clip.speed = 1.;
    clip.velocity = {{0,1.},{999,1.},{1000,.25},{2000,.25},{2001,1.},{4000,1.}};
    set();
    if (!check("ramp", {{.05,0},{.28,1},{.55,1},{.80,2},{.956,3}})) return 1;
    view.setZoomPercent(100);
    view.horizontalScrollBar()->setValue(view.horizontalScrollBar()->maximum());
    if (!check("scrolled", {{.91,3},{.96,3}})) return 1;
    view.hide();
    view.setFilmstrips(false);
    if (view.viewportClipRect(0).height() != compact) return qWarning("Unexpected compact row height"), 1;
    clip.velocity.clear();
    set();
    view.show();
    view.setFilmstrips(true);
    if (!check("restored", original)) return 1;
    // Rewrite an existing file without triggering a project edit.
    QFile replacement(second);
    QSaveFile overwrite(source);
    if (!replacement.open(QIODevice::ReadOnly) || !overwrite.open(QIODevice::WriteOnly)
        || overwrite.write(replacement.readAll()) != replacement.size() || !overwrite.commit())
        return qWarning("Could not atomically replace the test file"), 1;
    const QList<QPair<double,int>> reversed{{.115,3},{.365,2},{.635,1},{.885,0}};
    if (!check("overwritten", reversed)) return 1;
    // Max zoom on a very long source must only visit the visible cells.
    // Change it immediately, invalidate stale work and check the final pixels.
    clip.sourceDurationMs = clip.endMs = 23LL * 3600000;
    set();
    view.setZoomPercent(100);
    QElapsedTimer drag;
    drag.start();
    for (int i = 0; i < 80; ++i) {
        auto* bar = view.horizontalScrollBar();
        bar->setValue(int(i * qint64(bar->maximum()) / 79));
        view.viewport()->repaint();
    }
    qInfo() << "80 viewport changes over 23h in" << drag.elapsed() << "ms";
    if (drag.elapsed() > 4500) return qWarning("Timeline paint scales with hidden cells"), 1;
    clip.sourceDurationMs = clip.endMs = 4000;
    clip.volume = 1.;
    set();
    if (!check("after-scroll", reversed)) return 1;
    // A rapid edit of a single long take should not resolve and wait for
    // every audio waveform serially before sampling the last video tile.
    QList<EditClip> shorts;
    QList<QPair<double, int>> expected;
    for (int i = 0; i < 12; ++i) {
        EditClip event = clip;
        event.startMs = (i % 4) * 1000 + (i / 4) * 100;
        event.endMs = event.startMs + 500;
        event.timelineStartMs = i * 500;
        shorts.append(event);
        expected.append({(i + .5) / 12, 3 - (i % 4)});
    }
    view.setClips(shorts);
    view.setZoomPercent(0);
    QElapsedTimer cuts;
    cuts.start();
    if (!check("quick-cuts", expected)) return 1;
    std::printf("Twelve distinct cuts visible after %lld ms.\n", static_cast<long long>(cuts.elapsed()));
    // Distinct trims share the source file but each needs its own peaks.
    // Hide during an active scan, then verify that all visible cuts resume.
    {
        TimelineView waves;
        waves.setAttribute(Qt::WA_DontShowOnScreen);
        waves.setTrackCounts(1, 1);
        waves.resize(1198, 248);
        for (auto& event : shorts) {
            event.track = -1;
            event.volume = 1.;
        }
        waves.setClips(shorts);
        waves.setZoomPercent(0);
        waves.show();
        QElapsedTimer elapsed;
        elapsed.start();
        bool interrupted = false;
        qsizetype drawn = 0;
        while (elapsed.elapsed() < 10000 && drawn < shorts.size()) {
            QApplication::processEvents(QEventLoop::AllEvents, 10);
            if (!interrupted) {
                auto* job = waves.findChild<QFutureWatcherBase*>(QString(), Qt::FindDirectChildrenOnly);
                if (job && job->isRunning()) {
                    waves.hide();
                    if (!job->isCanceled() && !job->isFinished())
                        return std::fprintf(stderr, "Hidden timeline kept scanning audio.\n"), 1;
                    waves.show();
                    interrupted = true;
                }
            }
            const auto image = waves.viewport()->grab().toImage();
            const auto dpr = image.devicePixelRatio();
            drawn = 0;
            for (int i = 0; i < shorts.size(); ++i) {
                const auto rect = waves.viewportClipRect(i);
                for (int y = rect.top() + 20; y < rect.bottom(); ++y) {
                    const auto pixel = image.pixelColor(qRound(rect.center().x() * dpr), qRound(y * dpr));
                    if (pixel.green() >= 175 && pixel.blue() >= 150 && pixel.red() < 145) {
                        ++drawn;
                        break;
                    }
                }
            }
            QThread::msleep(8);
        }
        if (drawn != shorts.size()) return std::fprintf(stderr, "Missing waveform after resume.\n"), 1;
        std::printf("Twelve detached waveform trims visible after %lld ms.\n", static_cast<long long>(elapsed.elapsed()));
    }
    // A still image can have a non-zero trim despite having one picture.
    QImage still(180, 320, QImage::Format_RGB32);
    still.fill(QColor(41,124,253));
    clip.path = dir.filePath("Portrait.png");
    if (!still.save(clip.path)) return 1;
    clip.startMs = 1000;
    clip.volume = 0;
    sound.endMs = 3000;
    set();
    const auto band = view.viewportClipRect(0).adjusted(3., 20., -3., -3.);
    const int columns = qMax(1, qRound(band.width() / (band.height() * 16. / 9.)));
    if (!check("still", {{.5 / columns,2},{1.-.5/columns,2}})) return 1;
    std::printf("Filmstrip verified 9 visual states and 80 long-timeline viewport changes.\n");
    const auto footage = qEnvironmentVariable("CAZY_TEST_FILMSTRIP_SOURCE");
    if (!footage.isEmpty() && !screenshots.isEmpty()) {
        // Optional, local 16:9 recording, with frames outside the repo.
        bool valid;
        const int duration = qEnvironmentVariableIntValue("CAZY_TEST_FILMSTRIP_MS", &valid);
        if (!valid || duration < 4000 || !QFileInfo(footage).isFile()) return 1;
        clip.path = footage;
        clip.startMs = 0;
        clip.volume = 1.;
        clip.sourceDurationMs = clip.endMs = duration;
        view.setClips({clip});
        view.setFrameRate(60);
        view.setZoomPercent(0);
        const auto area = view.viewportClipRect(0).adjusted(3., 20., -3., -18.);
        const auto n = qMax(1, qRound(area.width() / (area.height() * 16. / 9.)));
        const auto pitch = area.width() / n;
        QElapsedTimer elapsed;
        elapsed.start();
        int firstMs = -1, readyMs = -1;
        while (elapsed.elapsed() < 30000) {
            QApplication::processEvents(QEventLoop::AllEvents, 10);
            const auto sample = view.viewport()->grab().toImage();
            const auto dpr = sample.devicePixelRatio();
            int present = 0;
            for (int i = 0; i < n; ++i) {
                const auto x = qRound((area.left() + pitch * (i + .5)) * dpr);
                const auto y = qRound(area.center().y() * dpr);
                if (sample.pixelColor(x, y) != QColor(0x111e2c)
                    && sample.pixelColor(x, y) != QColor(0x344f6c)) ++present;
            }
            if (present && firstMs < 0) firstMs = int(elapsed.elapsed());
            if (present == n && readyMs < 0) readyMs = int(elapsed.elapsed());
            if (readyMs >= 0 && elapsed.elapsed() > readyMs + 800) break;
            QThread::msleep(12);
        }
        save("recording");
        std::printf("First tile %d ms, visible strip %d ms, %d cells, x=%.2f, pitch=%.2f, y=%.2f\n",
            firstMs, readyMs, n, area.left(), pitch, area.top());
        if (readyMs < 0) return 1;
    }
    return 0;
}

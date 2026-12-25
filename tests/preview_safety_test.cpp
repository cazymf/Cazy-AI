#include "live_timeline.h"
#include "preview_monitor.h"
#include "sequence_preview.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QGraphicsScene>
#include <QGraphicsVideoItem>
#include <QLabel>
#include <QStackedLayout>
#include <QTemporaryDir>
#include <QThread>
#include <QVideoFrame>
#include <QVideoSink>
#include <thread>

namespace {
template <typename Condition>
bool waitFor(Condition done, int timeoutMs = 6000)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < timeoutMs) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
    return done();
}

bool failedSourceDoesNotKeepOldImage(const QString& path)
{
    PreviewMonitor monitor;
    auto* player = monitor.transport();
    monitor.load(path, 0, 1, 0, ClipLook::Normal, false);
    if (!waitFor([&] { return !monitor.isLoading() && player->videoSink()->videoFrame().isValid(); })) {
        qWarning() << "Unable to decode preview fixture" << player->errorString();
        return false;
    }
    monitor.load(path + ".missing", 0, 1, 0, ClipLook::Normal, true);
    if (!waitFor([&] { return !monitor.isLoading() && player->mediaStatus() == QMediaPlayer::InvalidMedia; }))
        return false;
    const auto* view = static_cast<QStackedLayout*>(monitor.layout())->currentWidget();
    const auto* label = qobject_cast<const QLabel*>(view);
    if (!label || label->text() != "Preview unavailable" || player->isPlaying()) return false;
    monitor.load(path, 250, 1, 0, ClipLook::Normal, true);
    monitor.pause();
    return waitFor([&] { return !monitor.isLoading() && player->videoSink()->videoFrame().isValid(); })
        && !player->isPlaying() && static_cast<QStackedLayout*>(monitor.layout())->currentWidget() != label;
}

bool decoderNotificationsExpire(const QString& path)
{
    EditClip clip;
    clip.path = path;
    clip.endMs = clip.sourceDurationMs = 1000;
    clip.volume = 0;
    EditProject project;
    project.clips = {clip};
    project.canvas = {320, 180, 60};
    LiveTimeline live(nullptr);
    live.measure = true;
    live.cue(project, 0, 1000, false);
    const auto items = live.scene()->items();
    if (items.size() != 1) return false;
    auto* sink = static_cast<QGraphicsVideoItem*>(items.first())->videoSink();
    bool stale = false;
    QObject::connect(&live, &LiveTimeline::seekFrame, &live, [&](qint64 time) {
        if (time == 987654) stale = true;
    });
    // The renderer can deliver a notification on another thread. Switch decoder
    // before the event reaches the UI, keeping the same clip index.
    QImage pixels(32, 32, QImage::Format_ARGB32);
    pixels.fill(Qt::red);
    QVideoFrame marker(pixels);
    marker.setStartTime(987654000);
    std::thread([&] { emit sink->videoFrameChanged(marker); }).join();
    live.release();
    live.cue(project, 0, 1000, false);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    live.release();
    return !stale;
}

bool preciseStillCache(const QString& directory)
{
    EditClip title;
    title.title = "Frame";
    title.endMs = 2000;
    PreviewSettings settings{0, 0, false, true, true};
    SequencePreview preview(directory);
    QString path;
    bool failed = false;
    QObject::connect(&preview, &SequencePreview::ready, &preview,
        [&](const QString& p) { path = p; });
    QObject::connect(&preview, &SequencePreview::unavailable, &preview, [&](const QString& reason) {
        qWarning() << reason;
        failed = true;
    });
    auto request = [&](qint64 position) {
        path.clear();
        preview.request({title}, title.endMs, 1, position, false, 1, {}, {320, 180, 60}, {}, settings);
        waitFor([&] { return !path.isEmpty() || failed; });
        return path;
    };
    // VideoExport rounds positions to the nearest canvas frame. 15 ms and
    // 17 ms both select frame 1 at 60 FPS, but 0 ms must select frame 0.
    const auto first = request(0);
    const auto second = request(15);
    return !first.isEmpty() && !second.isEmpty() && first != second && request(17) == second;
}

bool latestSeekWins(const QString& directory, const QString& movie)
{
    EditClip clip;
    clip.path = movie;
    clip.endMs = clip.sourceDurationMs = 1000;
    SequencePreview preview(directory);
    QStringList outputs;
    bool failed = false;
    QObject::connect(&preview, &SequencePreview::ready, &preview,
        [&](const QString& path, qint64, qint64, qint64 position, bool play) {
            if (position != 500 || !play) failed = true;
            outputs.append(path);
        });
    QObject::connect(&preview, &SequencePreview::unavailable, &preview, [&](const QString& reason) {
        qWarning() << reason;
        failed = true;
    });
    const auto request = [&](qint64 position, bool play, quint64 revision) {
        preview.request({clip}, clip.endMs, 1, position, play, revision, {}, {320, 180, 60});
    };
    request(0, true, 1);
    preview.cancel();
    request(100, false, 1);
    request(500, true, 2);
    request(300, false, 1); // Late callback from an earlier edit.
    if (!waitFor([&] { return failed || !outputs.isEmpty(); }) || failed || outputs.size() != 1) return false;
    preview.cancel();
    // The cached preview can be truncated outside the renderer. Do not
    // re-deliver a broken file forever on every press of Play.
    QFile cache(outputs.first());
    if (!cache.open(QIODevice::ReadWrite) || cache.size() < 2 || !cache.resize(1)) return false;
    cache.close();
    request(500, true, 2);
    return waitFor([&] { return failed || outputs.size() >= 2; }) && !failed && outputs.size() == 2
        && outputs.first() != outputs.last();
}
}

int verifyPreviewSafety()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    const auto movie = directory.filePath("preview.mp4");
    QProcess generator;
    generator.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-f", "lavfi",
        "-i", "color=c=red:s=320x180:r=60:d=1", "-an", "-c:v", "libopenh264", movie});
    if (!generator.waitForFinished(10000) || generator.exitCode() != 0) {
        qWarning() << generator.readAllStandardError();
        return 2;
    }
    int failures = 0;
    if (!failedSourceDoesNotKeepOldImage(movie)) { qWarning() << "Preview did not clear failed source"; ++failures; }
    if (!decoderNotificationsExpire(movie)) { qWarning() << "Released decoder still delivered frames"; ++failures; }
    if (!preciseStillCache(directory.path())) { qWarning() << "Preview reused the wrong still"; ++failures; }
    if (!latestSeekWins(directory.path(), movie)) { qWarning() << "Preview used a stale request or damaged cache"; ++failures; }
    return failures;
}

#include "live_timeline.h"
#include "preview_monitor.h"
#include "sequence_preview.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGraphicsScene>
#include <QGraphicsVideoItem>
#include <QLabel>
#include <QPainter>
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

bool decoderFrameTiming(const QString& path)
{
    PreviewMonitor monitor;
    auto* player = monitor.transport();
    auto* sink = player->videoSink();
    const auto exactFrame = [](const QVideoFrame& frame, int index) {
        return frame.isValid() && qRound64(frame.startTime() * 60. / 1'000'000.) == index;
    };
    // Integer-ms seeks to frame boundaries previously repeated a sample
    // or skipped one, including when stepping backward.
    for (int i : {30, 31, 32, 33, 32, 31, 30}) {
        monitor.load(path, qRound64(i * 1000. / 60.), 1, 0, ClipLook::Normal, false, 60);
        if (!waitFor([&] { return !monitor.isLoading() && exactFrame(sink->videoFrame(), i); }, 2000))
            return false;
    }
    monitor.load(path, 500, 1, 0, ClipLook::Normal, true, 60);
    if (!waitFor([&] { return monitor.heldPosition() >= 550; }, 2000)) return false;
    monitor.pause();
    const auto held = monitor.heldPosition();
    if (held < 550 || player->isPlaying()) return false;
    monitor.load(path, held, 1, 0, ClipLook::Normal, true, 60);
    if (!waitFor([&] { return player->mediaStatus() == QMediaPlayer::EndOfMedia; }, 3000)) return false;
    monitor.pause();
    QApplication::processEvents();
    const auto image = monitor.scopeSample();
    if (player->position() < 980 || image.isNull() || image.pixelColor(10, 10).red() < 190)
        return false;

    EditClip clip;
    clip.volume = 0;
    clip.path = path;
    clip.startMs = 316;
    clip.endMs = clip.sourceDurationMs = 1000;
    EditProject project;
    project.canvas = {320, 180, 60};
    project.clips = {clip};
    LiveTimeline live(nullptr);
    live.cue(project, 200, project.durationMs(), false);
    const auto showing = [&](int index) {
        for (auto* item : live.scene()->items()) {
            auto* video = dynamic_cast<QGraphicsVideoItem*>(item);
            if (video && video->isVisible() && exactFrame(video->videoSink()->videoFrame(), index))
                return true;
        }
        return false;
    };
    if (!waitFor([&] { return showing(31); }, 2000)) return false;
    // Decoding a replacement span is asynchronous. Retain a valid picture
    // until it arrives, then release it and never show it over a real gap.
    project.clips[0].startMs = 100;
    live.cue(project, 200, project.durationMs(), false);
    if (!showing(31) && !showing(18)) return false;
    if (!waitFor([&] { return showing(18) && live.scene()->items().size() == 1; }, 2000))
        return false;
    project.clips[0].timelineStartMs = 500;
    live.cue(project, 0, project.durationMs(), false);
    for (auto* item : live.scene()->items())
        if (item->isVisible()) return false;
    live.release();
    return live.scene()->items().isEmpty();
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

bool liveSourceCanRecover(const QString& directory, const QString& movie)
{
    EditClip clip;
    clip.path = QDir(directory).filePath("restored.mp4");
    clip.startMs = 30;
    clip.endMs = 950;
    clip.sourceDurationMs = 1000;
    clip.volume = 0;
    EditProject project;
    project.clips = {clip};
    project.canvas = {320, 180, 60};
    if (!LiveTimeline::supports(project)) return false;
    LiveTimeline live(nullptr);
    int failures = 0, frames = 0;
    QObject::connect(&live, &LiveTimeline::failed, &live, [&] { ++failures; });
    QObject::connect(&live, &LiveTimeline::sampleReady, &live, [&] { ++frames; });
    const auto color = [&]() -> QColor {
        const auto items = live.scene()->items();
        if (items.size() != 1) return {};
        const auto image = static_cast<QGraphicsVideoItem*>(items.first())->videoSink()->videoFrame().toImage();
        return image.isNull() ? QColor{} : image.pixelColor(10, 10);
    };

    // Restore a missing source at the same URL without changing any edits.
    live.cue(project, 0, 900, true);
    if (!waitFor([&] { return failures > 0; }) || !QFile::copy(movie, clip.path)) return false;
    live.cue(project, 0, 900, true);
    if (!waitFor([&] { return frames > 0; }) || failures != 1 || color().red() < 200) return false;
    live.pause();

    // Replace the file contents while a decoded red frame is still cached.
    const auto blue = QDir(directory).filePath("blue.mp4");
    QProcess generate;
    generate.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-f", "lavfi",
        "-i", "color=c=blue:s=320x180:r=60:d=1", "-an", "-c:v", "libopenh264", blue});
    if (!generate.waitForFinished(10000) || generate.exitCode()) return false;
    QFile input(blue), destination(clip.path);
    if (!input.open(QIODevice::ReadOnly) || !destination.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || destination.write(input.readAll()) != input.size() || !destination.flush()
        || !destination.setFileTime(QDateTime::currentDateTime().addSecs(-120), QFileDevice::FileModificationTime))
        return false;
    destination.close();
    const int before = frames;
    live.cue(project, 150, 900, true);
    return waitFor([&] { return frames > before; }) && failures == 1 && color().blue() > 200;
}

bool liveZoom(const QString& directory)
{
    // A 1440p picture at 200% on a 720p canvas is an exact pixel crop.
    // At 360p it still has enough resolution for one-pixel stripes.
    // Lavfi color and drawbox generate SD matrix values. Convert the HD test
    // clip and tag its bitstream, so both Qt decoding paths see the same RGB.
    // In particular, unlabelled 601 lime can decode as (0,215,0) in 709.
    const auto path = QDir(directory).filePath("live-zoom.mp4");
    QProcess generator;
    generator.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-n",
        "-f", "lavfi", "-i", "color=c=blue:s=2560x1440:r=24:d=2",
        "-f", "lavfi", "-i", "nullsrc=s=2560x128:r=24:d=2,geq=lum='if(bitand(X,2),230,20)':cb=128:cr=128",
        "-filter_complex", "[0:v][1:v]overlay=0:656:shortest=1,"
            "drawbox=x=1140:y=585:w=44:h=30:c=white:t=fill,"
            "drawbox=x=1140:y=585:w=44:h=30:c=lime:t=fill:enable='gte(t,1)',"
            "scale=in_color_matrix=bt601:out_color_matrix=bt709,setsar=1",
        "-an", "-c:v", "libopenh264", "-b:v", "9M", "-pix_fmt", "yuv420p",
        "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
        "-bsf:v", "h264_metadata=colour_primaries=1:transfer_characteristics=1:matrix_coefficients=1:video_full_range_flag=0", path});
    if (!generator.waitForFinished(20000) || generator.exitCode() != 0) {
        qWarning() << generator.readAllStandardError();
        return false;
    }
    EditClip clip;
    clip.path = path;
    clip.sourceDurationMs = clip.endMs = 2000;
    clip.volume = 0;
    clip.transform.scale = 2.;
    EditProject project;
    project.canvas = {1920, 1080, 60};
    project.clips = {clip};
    if (!LiveTimeline::supports(project)) return false;
    LiveTimeline live(nullptr);
    int frames = 0;
    qint64 pts = -1;
    QObject::connect(&live, &LiveTimeline::sampleReady, &live, [&](int, qint64 at, qint64) {
        ++frames;
        pts = at;
    });
    const auto check = [&](int width, const QString& stage, bool green = false, QPoint offset = {}) {
        const int height = width * 9 / 16;
        const int stripe = width / 640;
        QImage image(width, height, QImage::Format_RGB32);
        image.fill(Qt::black);
        QPainter painter(&image);
        live.scene()->render(&painter, QRectF(image.rect()), live.sceneRect());
        painter.end();
        int response = 0;
        for (int x = 0; x < width; ++x)
            response += (((x - offset.x()) & stripe) ? 1 : -1) * qGray(image.pixel(x, height / 2 + offset.y()));
        const auto contrast = response * 2. / width;
        const auto marker = image.pixelColor(QPoint(260 * stripe, 120 * stripe) + offset);
        const auto background = image.pixelColor(QPoint(225 * stripe, 120 * stripe) + offset);
        const auto out = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS");
        if (!out.isEmpty()) image.save(QDir(out).filePath("live-zoom-" + stage + ".png"));
        qInfo() << "Live zoom" << stage << width << "contrast" << contrast << "marker" << marker;
        return contrast > 165 && (green ? marker.red() < 45 : marker.red() > 220) && marker.green() > 220
            && background.red() < 45 && background.blue() > 180;
    };
    live.setPlaybackLimit(1280);
    live.cue(project, 0, project.durationMs(), true);
    if (!waitFor([&] { return frames >= 2 && live.running(); })) return false;
    const bool high = check(1280, "720");
    const int before = frames;
    live.setPlaybackLimit(640);
    if (!waitFor([&] { return frames > before && live.running(); })) return false;
    const bool low = check(640, "360");
    live.pause();
    const bool held = check(640, "paused");
    live.setPlaybackLimit(1280);
    const bool restored = check(1280, "return");
    live.cue(project, 1250, project.durationMs(), true);
    if (!waitFor([&] { return pts >= 1'200'000 && live.running(); })) return false;
    const bool resumed = check(1280, "resumed", true);
    project.clips[0].transform.x = .125;
    project.clips[0].transform.y = .1;
    const auto prior = frames;
    live.cue(project, 0, project.durationMs(), true);
    if (!waitFor([&] { return frames > prior + 1 && pts >= 0 && pts < 1'000'000 && live.running(); })) return false;
    const bool panned = check(1280, "panned", false, {160, 72});
    live.pause();
    live.setPlaybackLimit(640);
    const bool pannedLow = check(640, "panned-low", false, {80, 36});
    return high && low && held && restored && resumed && panned && pannedLow;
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

bool renderInputsAreIsolated(const QString& directory, const QString& movie)
{
    EditClip clip;
    clip.path = movie;
    clip.endMs = clip.sourceDurationMs = 1000;
    CreativeEffect exposure{"color.exposure", .8};
    exposure.keys = {{0, 0}, {500, .8}, {1000, 0}};
    clip.creativeEffects = {exposure};
    SequencePreview preview(directory);
    QString ready;
    bool failed = false;
    bool replacingSource = false;
    QObject::connect(&preview, &SequencePreview::ready, &preview, [&](const QString& path) { ready = path; });
    QObject::connect(&preview, &SequencePreview::unavailable, &preview, [&](const QString& reason) {
        if (!replacingSource) qWarning() << reason;
        failed = true;
    });
    QJsonArray fx;
    PreviewSources::ProxyOrigins origins;
    auto request = [&] {
        ready.clear();
        // Exercise callers that reuse an edit revision while switching presets.
        preview.request({clip}, 1000, 1, 0, true, 1, {}, {320, 180, 60}, {}, {}, fx, {}, origins);
        waitFor([&] { return !ready.isEmpty() || failed; });
        preview.cancel();
        return ready;
    };
    const auto first = request();
    if (first.isEmpty() || request() != first || preview.reuseCount != 1) return false;
    clip.creativeEffects[0].keyOffsetMs = 250;
    const auto shifted = request();
    if (shifted.isEmpty() || shifted == first) return false;
    fx = {QJsonObject{{"name", "Film Grain"}, {"enabled", false}}};
    const auto preset = request();
    if (preset.isEmpty() || preset == shifted || request() != preset) return false;
    QFile source(movie);
    if (!source.open(QIODevice::ReadWrite)
        || !source.setFileTime(QDateTime::currentDateTime().addSecs(-120), QFileDevice::FileModificationTime))
        return false;
    source.close();
    const auto replaced = request();
    if (replaced.isEmpty() || replaced == preset || request() != replaced || failed) return false;

    // Mutate the input after the range was sampled. The finished job must
    // not publish that render as a hit for the new generation.
    bool changed = false;
    const auto changeAtStart = QObject::connect(&preview, &SequencePreview::rendering, &preview, [&] {
        changed = source.open(QIODevice::ReadWrite)
            && source.setFileTime(QDateTime::currentDateTime().addSecs(-240), QFileDevice::FileModificationTime);
        source.close();
    });
    clip.creativeEffects[0].keyOffsetMs = 125;
    replacingSource = true;
    const auto stale = request();
    replacingSource = false;
    QObject::disconnect(changeAtStart);
    if (!changed || !stale.isEmpty() || !failed) return false;
    failed = false;
    const auto fresh = request();
    if (fresh.isEmpty() || fresh == replaced || request() != fresh || failed) return false;

    // A render can read an unchanged proxy while its original is replaced.
    // Reject it before the first stale frame reaches the preview monitor.
    QFile original(QDir(directory).filePath("origin.mp4"));
    if (!QFile::copy(movie, original.fileName())) return false;
    origins.insert(movie, PreviewFileStamp::read(QFileInfo(original)));
    changed = false;
    const auto changeProxyOrigin = QObject::connect(&preview, &SequencePreview::rendering, &preview, [&] {
        changed = original.open(QIODevice::Append) && original.write("x") == 1;
        original.close();
    });
    replacingSource = true;
    const auto staleProxy = request();
    replacingSource = false;
    QObject::disconnect(changeProxyOrigin);
    if (!changed || !staleProxy.isEmpty() || !failed) return false;
    origins.clear();
    failed = false;
    if (request().isEmpty() || failed) return false;

    // External LUTs are real render inputs. Disabled LUTs and unrelated
    // timeline ranges should not invalidate this segment.
    QFile lut(QDir(directory).filePath("source.cube"));
    if (!lut.open(QIODevice::WriteOnly) || lut.write("a") != 1) return false;
    lut.close();
    auto other = clip;
    other.timelineStartMs = 5000;
    other.path = lut.fileName();
    QJsonObject entry{{"name", "3D LUT Import (.cube)"}, {"lut", lut.fileName()}};
    const auto active = PreviewSources::capture({clip, other}, {entry}, 0, 1000, 60);
    entry.insert("enabled", false);
    const auto inactive = PreviewSources::capture({clip, other}, {entry}, 0, 1000, 60);
    if (!active.unchanged() || !inactive.unchanged() || !lut.open(QIODevice::Append) || lut.write("b") != 1)
        return false;
    lut.close();
    return !active.unchanged() && inactive.unchanged();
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
    if (!decoderFrameTiming(movie)) { qWarning() << "Incorrect decoder frame stepping or EOF"; ++failures; }
    if (!failedSourceDoesNotKeepOldImage(movie)) { qWarning() << "Preview did not clear failed source"; ++failures; }
    if (!decoderNotificationsExpire(movie)) { qWarning() << "Released decoder still delivered frames"; ++failures; }
    if (!liveSourceCanRecover(directory.path(), movie)) { qWarning() << "Live preview did not reopen restored media"; ++failures; }
    if (!liveZoom(directory.path())) { qWarning() << "Live zoom lost source detail or framing"; ++failures; }
    if (!preciseStillCache(directory.path())) { qWarning() << "Preview reused the wrong still"; ++failures; }
    if (!latestSeekWins(directory.path(), movie)) { qWarning() << "Preview used a stale request or damaged cache"; ++failures; }
    if (!renderInputsAreIsolated(directory.path(), movie)) { qWarning() << "Preview reused changed media or effects"; ++failures; }
    return failures;
}

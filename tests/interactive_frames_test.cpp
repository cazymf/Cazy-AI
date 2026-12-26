#include "paused_timeline.h"
#include "edit_commands.h"
#include "frame_reader.h"
#include "paused_spatial.h"

#include <QCoreApplication>

#include <QDebug>
#include <QEventLoop>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

namespace {
constexpr int width = 320, height = 180, fps = 60;

bool ffmpeg(const QStringList& args, QByteArray* output = nullptr)
{
    QProcess process;
    process.start(VideoExport::ffmpegExecutable(), QStringList{"-v", "error", "-nostdin", "-n"} + args);
    if (!process.waitForFinished(20000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        qWarning() << "Interactive preview fixture" << process.readAllStandardError();
        return false;
    }
    if (output) *output = process.readAllStandardOutput();
    return true;
}

// Exercise the real asynchronous path, including any delayed replacement
// of a low-resolution picture. A good draft cannot mask a bad final frame.
QImage settledProject(PausedTimeline& timeline, const EditProject& project, int frame, QString* failure = nullptr,
                      PreviewSettings options = {0, 0})
{
    const auto rate = project.canvas.fps;
    const auto expectedSize = previewDimensions(project.canvas, options.longEdge);
    const auto clock = options.maxFps > 0 ? qMin(rate, options.maxFps) : rate;
    const auto target = qRound64(frame * 1000. / clock);
    QImage result;
    QEventLoop wait;
    bool finished = false;
    QObject::connect(&timeline, &PausedTimeline::picture, &wait, [&](const QImage& image, qint64 at, bool draft) {
        if (draft) return;
        if (at == target && image.size() == expectedSize) result = image;
        finished = true;
        wait.quit();
    });
    QObject::connect(&timeline, &PausedTimeline::unavailable, &wait, [&](const QString& error) {
        if (failure) *failure = error;
        else qWarning() << "Interactive preview unavailable" << error;
        finished = true;
        wait.quit();
    });
    QTimer::singleShot(10000, &wait, &QEventLoop::quit);
    timeline.request(project, target, options);
    if (!finished) wait.exec();
    if (!finished) timeline.cancel();
    return result;
}

QImage settled(PausedTimeline& timeline, const EditClip& clip, int frame, CanvasMode mode = CanvasMode::Fit,
               QString* failure = nullptr, int rate = fps, PreviewSettings options = {0, 0})
{
    EditProject project;
    project.canvas = {width, height, rate, mode};
    project.clips = {clip};
    return settledProject(timeline, project, frame, failure, options);
}

bool verifyCrop(const QTemporaryDir& dir)
{
    // A 4:1 downsample before a 4x crop destroys every stripe.
    QImage stripes(1280, 720, QImage::Format_RGB32);
    for (int y = 0; y < stripes.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(stripes.scanLine(y));
        for (int x = 0; x < stripes.width(); ++x) row[x] = (x & 2) ? qRgb(255, 255, 255) : qRgb(0, 0, 0);
    }
    const auto png = dir.filePath("stripes.png");
    const auto video = dir.filePath("stripes.mp4");
    const auto wide = dir.filePath("wide.png");
    if (!stripes.save(png) || !stripes.copy(0, 0, 1280, height).save(wide)
        || !ffmpeg({"-loop", "1", "-i", png, "-t", "1", "-c:v", "libopenh264", "-pix_fmt", "yuv420p",
                    "-b:v", "6M", video})) return false;
    PausedTimeline timeline;
    for (const auto& path : {png, video, wide}) {
        EditClip clip;
        clip.path = path;
        clip.sourceDurationMs = clip.endMs = 1000;
        if (path != wide) clip.cropLeft = clip.cropRight = clip.cropTop = clip.cropBottom = .375;
        const auto image = settled(timeline, clip, 24, path == wide ? CanvasMode::Fill : CanvasMode::Fit);
        if (image.isNull()) return false;
        for (int x = 8; x < width - 8; ++x) {
            const int luma = qGray(image.pixel(x, 90));
            if ((x & 2) ? luma < 190 : luma > 65) {
                qWarning() << "Crop lost stripe" << path << x << luma;
                return false;
            }
        }
    }
    return true;
}

bool verifyDisplayMetadata(const QTemporaryDir& dir)
{
    const auto source = dir.filePath("original.mp4");
    if (!ffmpeg({"-f", "lavfi", "-i", "testsrc2=size=320x180:rate=30:duration=1", "-c:v", "libopenh264",
                 "-b:v", "1500k", source})) return false;
    PausedTimeline timeline;
    for (const auto& flag : QStringList{"-display_hflip", "-display_vflip", "-display_rotation"}) {
        EditClip clip;
        clip.path = dir.filePath(flag.mid(1) + ".mp4");
        clip.sourceDurationMs = clip.endMs = 1000;
        QStringList transform{flag};
        if (flag == "-display_rotation") transform << "30";
        QByteArray expected;
        if (!ffmpeg(transform + QStringList{"-i", source, "-c", "copy", clip.path})
            || !ffmpeg({"-i", clip.path, "-frames:v", "1", "-pix_fmt", "rgba", "-f", "rawvideo", "-"}, &expected)
            || expected.size() != width * height * 4) return false;
        const auto image = settled(timeline, clip, 0).convertToFormat(QImage::Format_RGBA8888);
        if (image.isNull()) return false;
        qint64 total = 0;
        for (int i = 0; i < expected.size(); ++i)
            total += qAbs(int(image.constBits()[i]) - int(uchar(expected.at(i))));
        const auto error = total / double(width * height * 3);
        if (error > 8.) {
            qWarning() << "Incorrect display matrix" << flag << "mean absolute error" << error;
            return false;
        }
    }
    // Eight-bit H.264 is not necessarily SDR BT.709. Tag the bitstream
    // itself as Display P3 so both decoders see the same primaries.
    EditClip p3;
    p3.path = dir.filePath("display-p3.mp4");
    p3.sourceDurationMs = p3.endMs = 1000;
    if (!ffmpeg({"-i", source, "-c", "copy", "-bsf:v",
                 "h264_metadata=colour_primaries=12:transfer_characteristics=1:matrix_coefficients=1",
                 p3.path})) return false;
    QString failure;
    if (!settled(timeline, p3, 0, CanvasMode::Fit, &failure).isNull() || !failure.contains("wide-gamut")) {
        qWarning() << "Expected the unsupported wide-gamut warning for Display P3, got" << failure;
        return false;
    }
    return true;
}

bool verifyReorderedFrames(const QTemporaryDir& dir)
{
    // Ten bars encode the source frame number. Hold five source ticks in
    // the slow region, then switch back to 60 fps right before a keyframe.
    // The software MPEG-4 encoder supports B frames even without NVENC.
    EditClip clip;
    clip.path = dir.filePath("reordered.mp4");
    clip.sourceDurationMs = 4000;
    clip.startMs = 111;
    clip.endMs = 3873;
    clip.timelineStartMs = 171;
    if (!ffmpeg({"-f", "lavfi", "-i", "nullsrc=size=320x180:rate=60:duration=4,"
                 "geq=lum='if(bitand(floor(N/pow(2,floor(X/32))),1),230,25)':cb=128:cr=128",
                 "-vf", "select='if(between(n,70,160),not(mod(n,5)),1)'", "-fps_mode", "vfr",
                 "-c:v", "mpeg4", "-q:v", "2", "-bf", "2", "-g", "30", "-sc_threshold", "1000000000",
                 clip.path})) return false;
    PausedTimeline timeline;
    const auto check = [&](int at) {
        const auto image = settled(timeline, clip, at);
        if (image.isNull()) return false;
        int id = 0;
        for (int bit = 0; bit < 10; ++bit)
            if (qGray(image.pixel(bit * 32 + 12, 86)) > 155) id |= 1 << bit;
        // Clip begins on timeline sample 10, source sample 7.
        const int source = at - 10 + 7;
        const int expected = source >= 70 && source <= 160 ? source - source % 5 : source;
        if (id != expected) {
            qWarning() << "Wrong VFR frame" << at << "expected" << expected << "got" << id
                       << "with effects" << (clip.look != ClipLook::Normal);
            return false;
        }
        return true;
    };
    for (int at : {161, 32, 162, 62, 163, 194, 164, 224, 165, 161})
        if (!check(at)) return false;
    if (!timeline.cacheHits()) return false;
    // A parked FX frame goes through the production compositor even on
    // machines with the fast decoder. That independent seek must agree.
    clip.look = ClipLook::Monochrome;
    return check(161) && check(32) && check(164);
}

// Compare the full paused graph with and without a native source handoff.
// A reference render must always read the file independently.
QImage fileRender(const EditClip& clip, int frame, PausedFrames samples = {}, bool* sent = nullptr,
                  CanvasMode mode = CanvasMode::Fit, int rate = fps)
{
    ExportSettings options{width, height, rate};
    options.canvas = {width, height, rate, mode};
    options.preview = true;
    options.rangeStartMs = qRound64(frame * 1000. / rate);
    VideoExport render;
    QEventLoop wait;
    bool ok = false;
    QObject::connect(&render, &VideoExport::finished, &wait, [&](bool success, const QString& detail) {
        if (!success) qWarning() << detail;
        ok = success;
        wait.quit();
    });
    QTimer::singleShot(10000, &wait, &QEventLoop::quit);
    render.startPausedFrame({clip}, options, std::move(samples));
    if (render.isRunning()) wait.exec();
    if (sent) *sent = render.usedPausedOriginal();
    return ok ? render.pausedFrame() : QImage{};
}

bool supersedeDuringRefine(const EditClip& clip, int from = 73)
{
    PausedTimeline view;
    EditProject project;
    project.canvas = {width, height, fps};
    project.clips = {clip};
    PreviewSettings options;
    options.maxFps = options.longEdge = 0;
    QEventLoop wait;
    const auto target = qRound64(from * 1000. / fps);
    bool superseded = false;
    QImage received;
    QObject::connect(&view, &PausedTimeline::picture, &wait, [&](const QImage& frame, qint64 at, bool draft) {
        if (!superseded) {
            if (draft) {
                // Move again after the draft, before the final picture.
                QTimer::singleShot(2, &wait, [&] {
                    superseded = true;
                    view.request(project, target, options);
                });
            }
            return;
        }
        if (at != target || !draft) {
            if (at == target) received = frame;
            wait.quit();
        }
    });
    QObject::connect(&view, &PausedTimeline::unavailable, &wait, &QEventLoop::quit);
    QTimer::singleShot(10000, &wait, &QEventLoop::quit);
    view.request(project, 125, options);
    wait.exec();
    return !received.isNull() && received == fileRender(clip, from);
}

bool cancelSourceWrite(const EditClip& clip, const PausedFrames& samples)
{
    ExportSettings options{width, height, fps};
    options.canvas = {width, height, fps};
    options.preview = true;
    options.rangeStartMs = 500;
    VideoExport job;
    QEventLoop wait;
    QTimer observe;
    bool cancelled = false, rejected = false;
    QObject::connect(&observe, &QTimer::timeout, &wait, [&] {
        if (job.usedPausedOriginal() && job.isRunning()) {
            observe.stop();
            cancelled = true;
            job.cancel();
        }
    });
    QObject::connect(&job, &VideoExport::finished, &wait, [&](bool success, const QString& reason) {
        rejected = !success && reason.contains("cancel", Qt::CaseInsensitive);
        wait.quit();
    });
    QTimer::singleShot(10000, &wait, &QEventLoop::quit);
    observe.start(1);
    job.startPausedFrame({clip}, options, samples);
    if (job.isRunning()) wait.exec();
    return cancelled && rejected && !job.isRunning() && job.pausedFrame().isNull();
}

bool verifyOriginals(const QTemporaryDir& dir)
{
    // Stream 0 is intentionally audio. A rawvideo pipe renumbers the
    // selected stream to 0 and must not inherit the MP4 stream index.
    EditClip clip;
    clip.path = QDir::toNativeSeparators(dir.filePath("graded source.mp4"));
    clip.sourceDurationMs = clip.endMs = 2000;
    clip.cropRight = .25;
    clip.effect = ClipEffect::Sharpen;
    if (!ffmpeg({"-f", "lavfi", "-i", "anullsrc=cl=stereo:r=48000:d=2", "-f", "lavfi", "-i",
                 "testsrc2=size=640x360:rate=120:duration=2", "-map", "0:a", "-map", "1:v",
                 "-c:a", "aac", "-c:v", "libopenh264", "-b:v", "5M", "-colorspace", "bt709",
                 "-color_trc", "bt709", "-color_primaries", "bt709", "-color_range", "tv", clip.path}))
        return false;
    bool native = false;
#ifdef CAZY_NATIVE_FRAME_READER
    native = QFileInfo::exists(QCoreApplication::applicationDirPath() + "/tools/ffmpeg/avcodec-62.dll");
#endif
    PausedFrames stale;
    QImage reference;
    {
        PausedTimeline timeline;
        const auto check = [&](int index, bool expectReuse, CanvasMode mode = CanvasMode::Fit, int rate = fps) {
            const auto before = timeline.reusedOriginals() + timeline.spatialFrames();
            const auto actual = settled(timeline, clip, index, mode, nullptr, rate);
            const auto expected = fileRender(clip, index, {}, nullptr, mode, rate);
            const auto reused = timeline.reusedOriginals() + timeline.spatialFrames() != before;
            if (actual.isNull() || actual != expected || reused != (native && expectReuse)) {
                qWarning() << "Paused source mismatch" << index << clip.motionBlurFrames
                           << clip.speed << "native" << native << "reused" << reused
                           << "identical" << (actual == expected);
                return false;
            }
            return true;
        };
        if (!check(97, true) || !check(97, true, CanvasMode::Fit, 120)
            || !check(11, true, CanvasMode::Blurred)) return false;
        if (!check(61, true)) return false;
        // Adding a shutter to a parked picture needs the previous three
        // source samples, even when the display-sized current frame is hot.
        clip.motionBlurFrames = 4;
        if (native && !supersedeDuringRefine(clip)) return false;
        if (!check(61, true) || !check(62, true)) return false;
        clip.brightness = .12;
        if (!check(62, true)) return false;
        clip.motionBlurFrames = 3;
        if (!check(62, true) || !check(1, true)) return false;
        clip.motionBlurFrames = 1;
        clip.speed = .5;
        if (!check(74, false)) return false;
        if (!native) return true;
        clip.speed = 1.;
        FrameReader reader;
        const auto edge = qRound64(30.5e6 / fps);
        if (reader.before(clip.path, edge, {width, height}).image.isNull()) return false;
        stale.append(reader.original(clip.path, edge));
        if (!stale.first() || stale.first()->stream != 1 || !cancelSourceWrite(clip, stale)) return false;
        bool sent = false;
        reference = fileRender(clip, 30, stale, &sent);
        if (reference.isNull() || !sent || reference != fileRender(clip, 30)) return false;
        // A different edge and a missing shutter history must both force
        // the normal file graph, even with a genuine native frame.
        if (fileRender(clip, 31, stale, &sent) != fileRender(clip, 31) || sent) return false;
        clip.motionBlurFrames = 4;
        if (fileRender(clip, 30, stale, &sent) != fileRender(clip, 30) || sent) return false;
        clip.motionBlurFrames = 1;
    }
    // A different file can occupy the same path between sample and refine.
    if (!QFile::rename(clip.path, dir.filePath("prior generation.mp4"))
        || !ffmpeg({"-f", "lavfi", "-i", "anullsrc=cl=stereo:r=48000:d=2", "-f", "lavfi", "-i",
                    "color=blue:size=640x360:rate=120:duration=2", "-map", "0:a", "-map", "1:v",
                    "-c:a", "aac", "-c:v", "libopenh264", "-b:v", "2M", clip.path})) return false;
    bool sent = false;
    const auto changed = fileRender(clip, 30, stale, &sent);
    return !sent && !changed.isNull() && changed != reference && changed == fileRender(clip, 30);
}

QImage decodedFrame(const QString& source, const QString& filter)
{
    QByteArray pixels;
    if (!ffmpeg({"-i", source, "-vf", filter, "-frames:v", "1", "-pix_fmt", "rgba",
                 "-f", "rawvideo", "-"}, &pixels) || pixels.size() != width * height * 4) return {};
    return QImage(reinterpret_cast<const uchar*>(pixels.constData()), width, height, QImage::Format_RGBA8888).copy();
}

bool renderClips(const QList<EditClip>& clips, const QString& movie, qint64 duration)
{
    VideoExport render;
    ExportSettings options{width, height, fps, 14, false};
    options.canvas = {width, height, fps};
    options.rangeDurationMs = duration;
    QEventLoop wait;
    bool ok = false;
    QObject::connect(&render, &VideoExport::finished, &wait, [&](bool success, const QString& detail) {
        if (!success) qWarning() << detail;
        ok = success;
        wait.quit();
    });
    QTimer::singleShot(20000, &wait, &QEventLoop::quit);
    render.start(clips, movie, options);
    if (render.isRunning()) wait.exec();
    return ok;
}

QImage exportedFrame(const EditClip& clip, const QString& movie)
{
    return renderClips({clip}, movie, 250) ? decodedFrame(movie, "null") : QImage{};
}

bool verifyGradedCut(const QTemporaryDir& dir, EditClip graded)
{
    // Reload a real edit. Unmodified neighbours bracket the half-second
    // colour and scale change so a one-frame spill is observable.
    EditClip before;
    before.path = graded.path;
    before.sourceDurationMs = graded.sourceDurationMs;
    before.endMs = graded.startMs = graded.timelineStartMs = 250;
    EditClip after = before;
    after.startMs = after.timelineStartMs = graded.endMs = 750;
    after.endMs = graded.sourceDurationMs;
    EditProject source, project;
    source.canvas = {width, height, fps};
    source.media = {graded.path};
    source.clips = {before, graded, after};
    const auto path = dir.filePath("graded.cazyai");
    const auto movie = dir.filePath("graded-output.mp4");
    QString error;
    if (!source.save(path, error) || !EditProject::load(path, project, error) || source.clips != project.clips
        || !renderClips(project.clips, movie, project.durationMs())) {
        qWarning() << "Spatial project or export failed" << error;
        return false;
    }
    QByteArray pixels;
    constexpr int stride = width * height * 4;
    if (!ffmpeg({"-i", movie, "-pix_fmt", "rgba", "-f", "rawvideo", "-"}, &pixels)
        || pixels.size() != fps * stride) return false;
    PausedTimeline timeline;
    for (int frame : {14, 15, 30, 44, 45}) {
        const auto preview = settledProject(timeline, project, frame);
        const auto* buffer = reinterpret_cast<const uchar*>(pixels.constData()) + frame * stride;
        const QImage output(buffer, width, height, QImage::Format_RGBA8888);
        if (preview.isNull() || preview.size() != output.size()) return false;
        qint64 difference = 0;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto a = preview.pixel(x, y);
                const auto b = output.pixel(x, y);
                difference += qAbs(qRed(a) - qRed(b)) + qAbs(qGreen(a) - qGreen(b)) + qAbs(qBlue(a) - qBlue(b));
            }
        }
        const auto mae = difference / double(width * height * 3);
        qInfo() << "Spatial graded MP4 frame" << frame << "RGB MAE" << mae;
        const auto out = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS");
        if (!out.isEmpty()) {
            preview.save(QDir(out).filePath(QString("graded-preview-%1.png").arg(frame)));
            output.save(QDir(out).filePath(QString("graded-movie-%1.png").arg(frame)));
        }
        if (mae >= 5.) return false;
    }
    return true;
}

bool verifyKeyed(EditClip clip, bool native)
{
    clip.transform = {};
    clip.startMs = 109;
    clip.endMs = 916;
    clip.timelineStartMs = 79;
    clip.look = ClipLook::Warm;
    clip.brightness = .07;
    clip.keyframes = {{0, {}, {.05, .95}}, {312, {-.13, .04, 1.36}}, {807, {.1, .15, .84}}};
    PausedTimeline timeline;
    const auto check = [&](int frame, bool eligible = true) {
        const auto prior = timeline.spatialFrames();
        const auto actual = settled(timeline, clip, frame);
        const auto expected = fileRender(clip, frame);
        const auto filtered = timeline.spatialFrames() != prior;
        qInfo() << "Paused keys" << frame << "local" << filtered << "matches file" << (actual == expected);
        return !actual.isNull() && actual == expected && filtered == (native && eligible);
    };
    if (!check(17) || !check(45)) return false;
    clip.keyframes[1].transform.x = .04;
    if (!check(45) || (native && !supersedeDuringRefine(clip, 43))) return false;
    clip.keyframes[1].transform.rotation = 5;
    if (!check(17, false)) return false;
    clip.keyframes[1].transform.rotation = 0;
    clip.keyframes[1].transform.opacity = .8;
    if (!check(17, false)) return false;
    clip.keyframes[1].transform.opacity = 1.;

    // A legacy split stored no sampling phase. Its pieces may share a
    // single clock in the renderer even though only one layer is visible.
    EditClip left, right;
    if (!splitParts(clip, 208, left, right)) return false;
    right.sampleOffsetMs = 0;
    EditProject split;
    split.canvas = {width, height, fps};
    split.clips = {left, right};
    const auto before = timeline.spatialFrames();
    const auto joined = settledProject(timeline, split, 15);
    const auto expected = fileRender(clip, 15);
    qInfo() << "Joined keys" << (timeline.spatialFrames() != before) << (joined == expected);
    return !joined.isNull() && joined == expected && timeline.spatialFrames() == before;
}

bool verifySpatial(EditClip clip, const QTemporaryDir& dir)
{
    bool native = false;
#ifdef CAZY_NATIVE_FRAME_READER
    native = QFileInfo::exists(QCoreApplication::applicationDirPath() + "/tools/ffmpeg/avfilter-11.dll");
#endif
    PausedTimeline timeline;
    clip.transform = {};
    if (settled(timeline, clip, 17).isNull()) return false;
    int drafts = 0;
    QObject observer;
    QObject::connect(&timeline, &PausedTimeline::picture, &observer, [&](const QImage&, qint64, bool draft) {
        if (draft) ++drafts;
    });
    const auto check = [&](int frame, const QString& stage, bool eligible = true) {
        const auto prior = timeline.spatialFrames();
        const auto actual = settled(timeline, clip, frame);
        const auto expected = fileRender(clip, frame);
        const bool filtered = timeline.spatialFrames() != prior;
        qInfo() << "Spatial" << stage << "local graph" << filtered << "equal to file" << (actual == expected);
        return !actual.isNull() && actual == expected && filtered == (native && eligible);
    };

    // Asymmetric, non-integer crops require exact crop rounding before
    // Fit and even transform sizing. A second operation reuses the same
    // original, and must not show a cached picture from another edit.
    clip.transform.scale = 1.69;
    clip.transform.x = -.133;
    clip.transform.y = .061;
    clip.cropLeft = .083;
    clip.cropRight = .146;
    clip.cropTop = .029;
    clip.cropBottom = .192;
    if (!check(17, "crop pan") || (native && drafts != 1)) return false;
    drafts = 0;
    clip.brightness = .061;
    clip.contrast = 1.09;
    clip.saturation = .64;
    if (!check(17, "grade") || (native && drafts != 0)) return false;
    clip.look = ClipLook::Warm;
    if (!check(17, "warm") || !check(43, "warm seek") || !verifyGradedCut(dir, clip)) return false;
    clip.look = ClipLook::Monochrome;
    if (!check(43, "mono")) return false;
    clip.transform.x = .65;
    if (!check(17, "exposed edge")) return false;
    clip.effect = ClipEffect::Sharpen;
    if (!check(17, "scale after sharpen")) return false;
    clip.effect = ClipEffect::Vignette;
    clip.transform.scale = .73;
    if (!check(17, "scale after vignette")) return false;
    // The display image survives more edits than the original YUV planes.
    // On return, show that draft once and recover the verified original
    // for the current edit, then reuse it on the next inspector change.
    if (!check(18, "move") || !check(19, "move") || !check(20, "move")) return false;
    drafts = 0;
    clip.transform.scale = .74;
    if (!check(17, "recover while parked") || (native && drafts != 1)) return false;
    clip.transform.scale = 1.6;
    if (!check(17, "reuse after recovery") || (native && drafts != 1)) return false;
    clip.keyframes = {{0, {}}, {500, {.07, .03, 1.2}}};
    if (!check(17, "keyed vignette", false)) return false;
    clip.keyframes.clear();
    clip.transform.scale = 4.;
    if (!pausedSpatialGraph(clip, {2560, 1440}, {1920, 1080}, fps, 0, true).isEmpty()) return false;
    clip.effect = ClipEffect::Sharpen;
    clip.transform = {};
    if (!check(17, "sharpen crop")) return false;
    clip.effect = ClipEffect::None;
    clip.cropLeft = clip.cropRight = clip.cropTop = clip.cropBottom = 0.;
    if (!check(17, "grade only")) return false;
    clip.transform.scale = 1.69;
    if (!check(17, "zoom grade") || !verifyKeyed(clip, native)) return false;
    auto untagged = clip;
    untagged.path = dir.filePath("untagged.mp4");
    if (!ffmpeg({"-f", "lavfi", "-i", "testsrc2=size=320x180:rate=60:duration=1,setsar=1",
                 "-c:v", "libopenh264", "-b:v", "3M", "-pix_fmt", "yuv420p", untagged.path})
        || !verifyKeyed(untagged, native)) return false;
    if (native) {
        if (!supersedeDuringRefine(clip, 43)) return false;
        FrameReader reader;
        const auto source = reader.readOriginal(clip.path, qRound64(17.5e6 / fps), {});
        if (!source || !source->squareLimited709) return false;
        const auto draw = [&](const PausedSourceFrame& sample, const FrameReader::Abort& stop = {}) {
            return renderPausedSpatial(clip, sample, {width, height}, fps, stop);
        };
        int polls = 0;
        if (!draw(*source, [&] { return ++polls >= 8; }).isNull() || polls < 8) return false;
        auto damaged = *source;
        damaged.planes.chop(1);
        if (!draw(damaged).isNull()) return false;
        damaged = *source;
        damaged.range = 0;
        if (!draw(damaged).isNull()) return false;
        damaged = *source;
        damaged.source.bytes += 1;
        if (!draw(damaged).isNull() || draw(*source) != fileRender(clip, 17)) return false;
        clip.motionInterpolation = true;
        if (!draw(*source).isNull()) return false;
    }
    return true;
}

bool verifyStaticZoom(const QTemporaryDir& dir)
{
    // At 400% the middle 320x180 of a 1280x720 source maps one to one
    // onto the viewer. A premature fit wipes out the two-pixel bars.
    EditClip clip;
    clip.path = dir.filePath("zoom.mp4");
    clip.sourceDurationMs = clip.endMs = 1000;
    clip.transform.scale = 4.;
    if (!ffmpeg({"-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=30:duration=1",
                 "-f", "lavfi", "-i", "nullsrc=size=1280x96:rate=30:duration=1,"
                 "geq=lum='if(bitand(X,2),230,20)':cb=128:cr=128",
                 "-filter_complex", "[0:v][1:v]overlay=0:340:shortest=1,setsar=1",
                 "-c:v", "libopenh264", "-b:v", "8M", "-pix_fmt", "yuv420p", "-colorspace", "bt709",
                 "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv", "-bsf:v",
                 "h264_metadata=colour_primaries=1:transfer_characteristics=1:matrix_coefficients=1:"
                 "video_full_range_flag=0", clip.path}))
        return false;
    const auto reference = decodedFrame(clip.path, "crop=320:180:480:270");
    if (reference.isNull()) return false;

    PausedTimeline timeline;
    const auto viewer = settled(timeline, clip, 0);
    const auto graph = fileRender(clip, 0);
    const auto output = exportedFrame(clip, dir.filePath("zoom-output.mp4"));
    const auto check = [&](const QImage& image, const QString& what, const QImage& expected) {
        if (image.isNull() || image.size() != expected.size()) return false;
        int response = 0;
        qint64 difference = 0;
        for (int x = 0; x < width; ++x) {
            response += ((x & 2) ? 1 : -1) * qGray(image.pixel(x, 90));
            for (int y = 0; y < height; ++y) {
                const auto a = image.pixel(x, y);
                const auto b = expected.pixel(x, y);
                difference += qAbs(qRed(a) - qRed(b)) + qAbs(qGreen(a) - qGreen(b))
                    + qAbs(qBlue(a) - qBlue(b));
            }
        }
        const double contrast = response * 2. / width;
        const double mae = difference / double(width * height * 3);
        qInfo() << "Static zoom" << what << "stripe contrast" << contrast << "RGB MAE" << mae;
        return contrast > 180. && mae < 8.;
    };
    const bool inView = check(viewer, "viewer", reference);
    const bool inGraph = check(graph, "full paused graph", reference);
    const bool inMovie = check(output, "decoded MP4", reference);
    if (!inView || !inGraph || !inMovie) return false;

    // The exact-pixel shortcut cannot bypass alpha or a timed fade.
    clip.transform.opacity = .5;
    const auto translucent = settled(timeline, clip, 0);
    if (translucent.isNull() || translucent != fileRender(clip, 0)
        || qAbs(qGray(translucent.pixel(102, 90)) - 125) > 14) return false;
    clip.transform.opacity = 1.;
    clip.fadeInMs = 500;
    const auto transparent = settled(timeline, clip, 0);
    if (transparent.isNull() || transparent != fileRender(clip, 0)
        || qGray(transparent.pixel(102, 90)) > 4) return false;
    clip.fadeInMs = 0;

    // Moving the same clip by 40 and 18 pixels should move the source
    // window by exactly those offsets in the opposite direction.
    clip.transform.x = .125;
    clip.transform.y = .1;
    const auto shifted = decodedFrame(clip.path, "crop=320:180:440:252");
    if (!check(settled(timeline, clip, 0), "offset viewer", shifted)
        || !check(fileRender(clip, 0), "offset graph", shifted)) return false;

    if (!verifySpatial(clip, dir)) return false;

    // The middle 75% of this source is 960x540. At 300% its center
    // maps exactly to the same 320x180 region as the 400% control.
    clip.transform = {};
    clip.transform.scale = 3.;
    clip.cropLeft = clip.cropRight = clip.cropTop = clip.cropBottom = .125;
    if (!check(settled(timeline, clip, 0), "cropped viewer", reference)
        || !check(fileRender(clip, 0), "cropped graph", reference)
        || !check(exportedFrame(clip, dir.filePath("cropped-output.mp4")), "cropped MP4", reference))
        return false;
    clip.cropLeft = clip.cropRight = clip.cropTop = clip.cropBottom = 0.;

    // Encoded dimensions can match the canvas while display dimensions
    // do not. Both transforms must keep the fitted side bars at 150%.
    const auto original = clip.path;
    clip.transform = {};
    clip.transform.scale = 1.5;
    for (const auto rotation : {true, false}) {
        clip.path = dir.filePath(rotation ? "turned.mp4" : "narrow.mp4");
        const QStringList input = rotation
            ? QStringList{"-display_rotation", "90", "-i", original}
            : QStringList{"-i", original, "-bsf:v", "h264_metadata=sample_aspect_ratio=1/2", "-aspect", "8:9"};
        if (!ffmpeg(input + QStringList{"-c", "copy", clip.path})) return false;
        const auto image = settled(timeline, clip, 0);
        if (image.isNull()) return false;
        const auto direct = fileRender(clip, 0);
        qInfo() << "Static zoom metadata" << QFileInfo(clip.path).fileName() << (image == direct)
            << qGray(image.pixel(12, 90)) << qGray(image.pixel(160, 90)) << qGray(image.pixel(308, 90));
        if (image != direct || qGray(image.pixel(12, 90)) > 5 || qGray(image.pixel(308, 90)) > 5
            || qGray(image.pixel(160, 90)) < 50) return false;
    }
    // Refuse a wide-gamut source even when its dimensions would make
    // it a perfect one-to-one crop of the selected viewer.
    clip.path = dir.filePath("zoom-p3.mp4");
    clip.transform.scale = 4.;
    if (!ffmpeg({"-i", original, "-c", "copy", "-color_primaries", "smpte432", "-bsf:v",
                 "h264_metadata=colour_primaries=12:transfer_characteristics=1:matrix_coefficients=1",
                 clip.path})) return false;
    QString failure;
    return settled(timeline, clip, 0, CanvasMode::Fit, &failure).isNull() && failure.contains("wide-gamut");
}

bool verifyPausedToggles(const QTemporaryDir& dir)
{
    EditClip clip;
    clip.path = dir.filePath("toggle.mp4");
    clip.sourceDurationMs = clip.endMs = 1000;
    if (!ffmpeg({"-f", "lavfi", "-i", "testsrc2=size=640x360:rate=30:duration=1",
                 "-c:v", "libopenh264", "-b:v", "3M", "-pix_fmt", "yuv420p", clip.path})) return false;

    PausedTimeline view;
    const auto sample = [&](int edge, int cap, bool max, bool expectedHit) {
        const auto hits = view.cacheHits();
        const auto result = settled(view, clip, 30, CanvasMode::Fit, nullptr, 120, {edge, cap, false, max});
        if ((view.cacheHits() > hits) != expectedHit) {
            qWarning() << "Unexpected paused cache reuse" << edge << cap << max << expectedHit;
            return QImage{};
        }
        return result;
    };
    const auto full = sample(320, 60, false, false);
    const auto half = sample(160, 60, false, false);
    if (full.size() != QSize(320, 180) || half.size() != QSize(160, 90)
        || sample(320, 60, false, true) != full || sample(0, 60, true, false).isNull()) return false;
    // Frame 30 at 120 fps is a different moment from frame 30 at 60 fps.
    const auto faster = sample(320, 120, false, false);
    if (faster.isNull() || faster == full || sample(320, 60, false, true) != full) return false;
    clip.speed = .5;
    const auto slow = sample(320, 60, false, false);
    clip.motionInterpolation = true;
    const auto flow = sample(320, 60, false, false);
    if (slow.isNull() || flow.isNull()) return false;
    clip.motionInterpolation = false;
    if (sample(320, 60, false, true) != slow) return false;
    clip.motionInterpolation = true;
    if (sample(320, 60, false, true) != flow) return false;
    // Two edit states share one budget. The older unretimed state has
    // been released and should be regenerated even at an identical size.
    clip.speed = 1.;
    clip.motionInterpolation = false;
    if (sample(320, 60, false, false) != full) return false;
    view.clear();
    if (view.cachedBytes()) return false;

    // Replacing a source under an inactive edit can never revive stale
    // pixels when toggling back. Vary file size as well as its color.
    clip.path = dir.filePath("switch.png");
    QImage still(320, 180, QImage::Format_RGB32);
    still.fill(Qt::red);
    if (!still.save(clip.path)) return false;
    const auto initial = sample(320, 60, false, false);
    if (initial.isNull() || initial.pixelColor(10, 10) != QColor(Qt::red)) return false;
    clip.transform.opacity = .5;
    if (sample(320, 60, false, false).isNull()) return false;
    clip.transform.opacity = 1.;
    QImage changed(640, 360, QImage::Format_RGB32);
    changed.fill(Qt::blue);
    if (!changed.save(clip.path)) return false;
    const auto replacement = sample(320, 60, false, false);
    return !replacement.isNull() && replacement.pixelColor(10, 10) == QColor(Qt::blue);
}

bool verifyCacheRelease(const QTemporaryDir& dir)
{
    if (!ffmpeg({"-f", "lavfi", "-i", "color=s=320x180", "-frames:v", "1", "-vf",
                 "hwupload_cuda,scale_cuda=160:90:format=nv12", "-c:v", "h264_nvenc", "-f", "null", "-"})) {
        qInfo() << "Skipping GPU cache lifecycle check, CUDA/NVENC unavailable";
        return true;
    }
    const auto file = dir.filePath("long-gop.mp4");
    if (!ffmpeg({"-f", "lavfi", "-i", "testsrc2=size=1920x1080:rate=60:duration=4", "-c:v", "h264_nvenc",
                 "-preset", "p1", "-rc", "constqp", "-qp", "14", "-g", "120", file})) return false;
    SeekCache cache;
    cache.setEnabled(true);
    cache.consider(PreviewFileStamp::read(QFileInfo(file)));
    QEventLoop wait;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
        if (!cache.snapshot().isEmpty()) wait.quit();
    });
    poll.start(25);
    QTimer::singleShot(20000, &wait, &QEventLoop::quit);
    wait.exec();
    // Keep only the path. Holding a snapshot here would pin the folder.
    const auto path = cache.snapshot().value(file).preview.path;
    if (!QFileInfo::exists(path)) return false;
    cache.setEnabled(false);
    const bool removed = cache.snapshot().isEmpty() && !QFileInfo::exists(path);
    qInfo() << "GPU seek cache released on disable" << removed;
    return removed;
}
}

int verifyInteractiveFrames()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    // CazyCreativeTest uses an isolated, temporary settings store.
    QSettings().setValue("storage/primary", dir.path());
    QSettings().setValue("storage/reserveBytes", 0);
    int failures = 0;
    if (!verifyCrop(dir)) failures |= 2;
    if (!verifyDisplayMetadata(dir)) failures |= 4;
    if (!verifyReorderedFrames(dir)) failures |= 8;
    if (!verifyCacheRelease(dir)) failures |= 16;
    if (!verifyOriginals(dir)) failures |= 32;
    if (!verifyStaticZoom(dir)) failures |= 64;
    if (!verifyPausedToggles(dir)) failures |= 128;
    return failures;
}

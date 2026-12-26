#include "paused_timeline.h"
#include "edit_commands.h"

#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QSettings>
#include <algorithm>

namespace {
// Keep the test harness usable against the pre-optimization checkout.
template<class Timeline>
quint64 reuses(const Timeline& timeline)
{
    if constexpr (requires { timeline.reusedOriginals(); }) return timeline.reusedOriginals();
    return 0;
}

template<class Timeline>
quint64 spatialCount(const Timeline& timeline)
{
    if constexpr (requires { timeline.spatialFrames(); }) return timeline.spatialFrames();
    return 0;
}

struct Capture {
    QImage first, final;
    qint64 firstUs = -1, finalUs = -1;
    int drafts = 0;
    bool usedOriginal = false;
};

Capture seek(PausedTimeline& view, const EditProject& project, qint64 at, const PreviewSettings& settings)
{
    Capture result;
    QEventLoop loop;
    bool ended = false;
    QElapsedTimer timer;
    QObject::connect(&view, &PausedTimeline::picture, &loop, [&](const QImage& image, qint64 time, bool draft) {
        if (time != at) {
            ended = true;
            loop.quit();
            return;
        }
        if (draft) ++result.drafts;
        if (result.firstUs < 0) {
            result.firstUs = timer.nsecsElapsed() / 1000;
            result.first = image;
        }
        if (!draft) {
            result.finalUs = timer.nsecsElapsed() / 1000;
            result.final = image;
            ended = true;
            loop.quit();
        }
    });
    QObject::connect(&view, &PausedTimeline::unavailable, &loop, [&](const QString& error) {
        qWarning() << error;
        ended = true;
        loop.quit();
    });
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    const auto before = reuses(view);
    timer.start();
    view.request(project, at, settings);
    if (!ended) loop.exec();
    result.usedOriginal = reuses(view) > before;
    return result;
}

template<class Timeline>
qint64 primeIndex(Timeline& timeline, const EditProject& project, const PreviewSettings& options)
{
    if constexpr (requires { timeline.hasSeekIndex(QString{}); }) {
        timeline.setSeekCacheEnabled(true);
        QElapsedTimer elapsed;
        elapsed.start();
        for (int percent : {50, 83, 39}) {
            const auto first = seek(timeline, project, project.durationMs() * percent / 100, options);
            if (first.finalUs < 0) return -1;
            if (first.firstUs > 45000) break;
        }
        const auto path = project.clips.first().path;
        QEventLoop wait;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
            if (timeline.hasSeekIndex(path)
                || (elapsed.elapsed() > 4000 && timeline.seekCacheSummary().isEmpty())) wait.quit();
        });
        poll.start(50);
        QTimer::singleShot(180000, &wait, &QEventLoop::quit);
        if (!timeline.hasSeekIndex(path)) wait.exec();
        if (timeline.hasSeekIndex(path)) return elapsed.elapsed();
    }
    return -1;
}

// Mimic the editor's "latest pointer" handoff. Move again on the next
// event turn after a draft. A preceding final must never be delivered
// after its request was superseded.
bool indexedDrag(PausedTimeline& view, const EditProject& project, const PreviewSettings& settings,
                 const QDir& out)
{
    const QList<qint64> points{731, 7265, 3528, 10429, 5126, 11768, 4827, 9637};
    QEventLoop wait;
    QElapsedTimer elapsed;
    QList<QImage> drafts;
    QJsonArray trace;
    QImage final;
    qsizetype index = 0;
    const auto request = [&] {
        elapsed.start();
        view.request(project, points.at(index), settings);
    };
    const auto before = view.acceleratedSeeks();
    QObject::connect(&view, &PausedTimeline::picture, &wait, [&](const QImage& image, qint64 at, bool draft) {
        if (points.at(index) != at || !draft || drafts.size() != index) {
            if (!draft && index == points.size() - 1 && points.last() == at && drafts.size() == points.size())
                final = image;
            wait.quit();
            return;
        }
        drafts.append(image);
        trace.append(QJsonObject{{"ms", at}, {"firstUs", elapsed.nsecsElapsed() / 1000}});
        if (drafts.size() < points.size()) {
            QTimer::singleShot(0, &wait, [&] {
                ++index;
                request();
            });
        }
    });
    QObject::connect(&view, &PausedTimeline::unavailable, &wait, &QEventLoop::quit);
    QTimer::singleShot(20000, &wait, &QEventLoop::quit);
    request();
    wait.exec();
    if (final.isNull() || view.acceleratedSeeks() != before + points.size()) return false;
    for (qsizetype i = 0; i < drafts.size(); ++i)
        if (!drafts.at(i).save(out.filePath(QString("drag-%1.png").arg(points.at(i))))) return false;
    QFile log(out.filePath("drag.json"));
    return final.save(out.filePath("drag-final.png")) && log.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        && log.write(QJsonDocument(trace).toJson()) > 0 && log.flush();
}

bool renderMovie(const EditProject& project, const QSize& size, const QString& output)
{
    ExportSettings options;
    options.width = size.width();
    options.height = size.height();
    options.canvas = project.canvas;
    options.preferHardware = false;
    options.fps = project.canvas.fps;
    options.quality = 14;
    VideoExport exportJob;
    QEventLoop loop;
    bool success = false;
    QObject::connect(&exportJob, &VideoExport::finished, &loop, [&](bool ok, const QString& detail) {
        if (!ok) qWarning() << detail;
        success = ok;
        loop.quit();
    });
    QTimer::singleShot(100000, &loop, &QEventLoop::quit);
    exportJob.start(project.clips, output, options);
    if (exportJob.isRunning()) loop.exec();
    return success;
}

// Exercise real paused interpolation on a reopened edit. The paired
// benchmark uses this identical harness on both production revisions.
int inspectFlow(const QString& path, const QDir& out, int fps, const QString& variant, qint64 length)
{
    if (length < 2000 || length > 55000) return 2;
    EditClip clip;
    clip.path = path;
    clip.sourceDurationMs = length;
    clip.endMs = 1877;
    clip.startMs = 109;
    clip.motionInterpolation = true;
    if (variant == "ramp" || variant == "trimmed" || variant == "phase") {
        clip.startMs = 0;
        clip.velocity = {{0, 1.25}, {333, .2}, {654, .2}, {968, 1.37}, {1700, .58}};
        if (variant != "ramp") {
            const auto offset = qRound64(clip.localTimeForSource(211));
            trimClip(clip, 211, 1447, variant == "phase" ? offset : 0);
        }
    } else if (variant == "variable" && length >= 4000) {
        clip.startMs = 931;
        clip.endMs = 3087;
        clip.velocity = {{800, .9}, {1230, .2}, {1840, .9}, {2999, 1.74}};
    } else if (variant == "sparse" && length >= 5400) {
        // The numbered VFR chart starts retaining only every seventh
        // source picture at 220/60 s. Cross into that interval.
        clip.startMs = 3325;
        clip.endMs = 5101;
        clip.velocity = {{3260, .9}, {3590, .2}, {4200, .9}, {5320, 1.74}};
    } else if (variant == "late" && length >= 4500) {
        // After trimming through a sparse interval, the first retained
        // sample lands beyond the entire 500 ms history at 0.10x.
        clip.startMs = 3734;
        clip.endMs = 4088;
        clip.speed = .1;
    } else if (variant == "slow") {
        clip.startMs = 84;
        clip.speed = .2;
        clip.endMs = 911;
    } else if (variant == "fast") {
        clip.speed = 1.35;
    } else if (variant == "shutter" || variant == "half" || variant == "cut") {
        clip.speed = .5;
        if (variant == "shutter") clip.motionBlurFrames = 3;
        if (variant == "cut") clip.startMs = 0;
    } else return 2;
    EditProject edit, project;
    edit.canvas = {192, 108, fps};
    edit.media = {path};
    edit.clips = {clip};
    const auto file = out.filePath("flow.cazyai");
    QString reason;
    if (!edit.save(file, reason) || !EditProject::load(file, project, reason) || edit.clips != project.clips) {
        qWarning() << "Flow project" << reason;
        return 4;
    }
    const auto index = [fps](qint64 ms) { return qRound64(ms * (fps / 1000.)); };
    const auto first = index(clip.timelineStartMs), stop = index(clip.timelineEndMs());
    QList<qint64> samples{first, first + 1, first + 2, first + fps/2 - 1, first + fps/2, first + fps/2 + 1,
                          first + fps + 3, (first + stop) / 2, stop - 3, stop - 2, stop - 1};
    if (variant == "cut") samples += {2 * fps - 3, 2 * fps - 1, 2 * fps, 2 * fps + 1};
    if (variant == "late" || variant == "slow") samples += {first + 4, first + 8};
    std::sort(samples.begin(), samples.end());
    samples.erase(std::unique(samples.begin(), samples.end()), samples.end());
    PausedTimeline view;
    PreviewSettings options;
    options.maxFps = options.longEdge = 0;
    QJsonArray rows;
    for (const auto sample : std::as_const(samples)) {
        if (sample >= stop) continue;
        const auto at = qRound64(sample * 1000. / fps);
        const auto frame = seek(view, project, at, options);
        if (frame.firstUs < 0 || frame.finalUs < 0 || frame.final.size() != QSize(192, 108)
            || !frame.first.save(out.filePath(QString("%1-first.png").arg(sample)))
            || !frame.final.save(out.filePath(QString("%1-final.png").arg(sample)))) {
            qWarning() << "Missing flow frame" << variant << sample;
            return 5;
        }
        rows.append(QJsonObject{{"frame", sample}, {"firstUs", frame.firstUs}, {"finalUs", frame.finalUs}});
    }
    QFile timings(out.filePath("timing.json"));
    if (!timings.open(QIODevice::WriteOnly | QIODevice::NewOnly) || timings.write(QJsonDocument(rows).toJson()) < 0
        || !timings.flush()) return 6;
    return renderMovie(project, {192, 108}, out.filePath("flow.mp4")) ? 0 : 7;
}

int inspectPausedEdits(const QString& path, const QDir& out, bool exportClips)
{
    struct Step { QString name; int edge; double scale; bool grade = false, slow = false, flow = false; };
    const QList<Step> steps{
        {"fit360", 640, 1.}, {"fit720", 1280, 1.},
        {"zoom360", 640, 4.}, {"zoom720", 1280, 2.},
        {"scale169", 640, 1.69}, {"scale101", 640, 1.01}, {"reset", 640, 1.},
        {"grade360", 640, 1., true}, {"grade720", 1280, 1., true},
        {"grade360back", 640, 1., true}, {"grade720back", 1280, 1., true},
        {"slow", 640, 1., false, true}, {"flow", 640, 1., false, true, true},
        {"slowback", 640, 1., false, true}, {"flowback", 640, 1., false, true, true},
    };
    EditProject project;
    project.canvas = {1920, 1080, 60};
    project.media = {path};
    PausedTimeline view;
    QJsonArray report;
    for (const auto& step : steps) {
        EditClip clip;
        clip.path = path;
        clip.sourceDurationMs = clip.endMs = 2000;
        clip.transform.scale = step.scale;
        if (step.grade) clip.effect = ClipEffect::Sharpen;
        if (step.slow) clip.speed = .5;
        clip.motionInterpolation = step.flow;
        project.clips = {clip};
        PreviewSettings settings;
        settings.maxFps = 0;
        settings.longEdge = step.edge;
        const auto hits = view.cacheHits();
        const auto filtered = spatialCount(view);
        const auto frame = seek(view, project, 1050, settings);
        if (frame.firstUs < 0 || frame.finalUs < 0 || frame.first.width() != step.edge
            || frame.final.width() != step.edge || !frame.first.save(out.filePath(step.name + "-first.png"))
            || !frame.final.save(out.filePath(step.name + "-final.png"))) return 9;
        report.append(QJsonObject{{"step", step.name}, {"firstUs", frame.firstUs}, {"finalUs", frame.finalUs},
                                  {"cache", view.cacheHits() > hits}, {"original", frame.usedOriginal},
                                  {"spatial", spatialCount(view) > filtered}, {"drafts", frame.drafts}});
    }
    if (exportClips) {
        for (int i = 0; i < steps.size(); ++i) {
            const auto& step = steps.at(i);
            if (step.scale <= 1) continue;
            EditClip clip;
            clip.path = path;
            clip.sourceDurationMs = clip.endMs = 2000;
            clip.transform.scale = step.scale;
            project.clips = {clip};
            QString error;
            if (!project.save(out.filePath(step.name + ".cazyai"), error)) return 11;
            QElapsedTimer timer;
            timer.start();
            const auto size = previewDimensions(project.canvas, step.edge);
            if (!renderMovie(project, size, out.filePath(step.name + ".mp4"))) return 12;
            auto row = report.at(i).toObject();
            row.insert("exportMs", timer.elapsed());
            report.replace(i, row);
        }
    }
    QFile log(out.filePath("timing.json"));
    return log.open(QIODevice::WriteOnly | QIODevice::NewOnly) && log.write(QJsonDocument(report).toJson()) > 0
        && log.flush() ? 0 : 10;
}
}

// Optional developer benchmark. The companion script generates a numbered
// source with known presentation timestamps and checks both captured images.
// Keep raw timings out of the pass/fail criteria on shared machines.
int measureSeeks(const QStringList& args)
{
    if (args.size() < 4 || args.size() > 6) return 1;
    const QFileInfo input(args.at(0));
    const auto mode = args.at(2);
    const auto rate = args.at(3).toInt();
    if (!input.isFile() || input.suffix() != "mp4" || !QList<int>{24, 30, 60, 120}.contains(rate)
        || !QStringList{"single", "grade", "layers", "rotated", "blur", "trim", "maximum", "inspect", "spatial", "flow", "keyed"}
                .contains(mode))
        return 2;
    QDir out(args.at(1));
    if (out.exists() || !QDir().mkpath(out.absolutePath())) return 3;
    QSettings().setValue("storage/primary", out.path());
    QSettings().setValue("storage/reserveBytes", 0);
    if (mode == "flow")
        return inspectFlow(input.absoluteFilePath(), out, rate, args.value(4), args.value(5).toLongLong());
    if (mode == "inspect")
        return rate == 60 ? inspectPausedEdits(input.absoluteFilePath(), out, args.value(4) == "export") : 2;
    EditClip clip;
    clip.path = input.absoluteFilePath();
    const auto duration = args.value(5, "14000").toLongLong();
    // Read-only long recording profiles sample across the whole clip.
    // Never accidentally export an entire multi-minute recording.
    const auto indexed = args.value(4) == "indexed";
    if (duration < 14000 || duration > 3'600'000 || (duration > 55000 && !indexed && args.value(4) != "profile"))
        return 2;
    clip.sourceDurationMs = clip.endMs = duration;
    if (mode == "trim") {
        clip.startMs = 109;
        clip.endMs -= 114;
    }
    const bool portrait = mode == "rotated";
    const bool maximum = mode == "maximum";
    EditProject original;
    original.canvas = portrait ? ProjectCanvas{1080, 1920, rate} : ProjectCanvas{1920, 1080, rate};
    original.media = {clip.path};
    if (mode != "single") {
        clip.look = ClipLook::Monochrome;
        clip.effect = ClipEffect::Sharpen;
    }
    const auto variant = args.value(4);
    if (mode == "keyed") {
        // An off-grid head, eased position / zoom, and an edit at the parked
        // position exercise both the first draft and the exact compositor.
        if (!QStringList{"still", "zoom", "hold", "crop", "rotate", "opacity", "dense"}.contains(variant)) return 2;
        clip.timelineStartMs = 79;
        clip.startMs = variant == "hold" ? 3809 : 109;
        clip.endMs = clip.startMs + 2553;
        clip.brightness = .07;
        clip.contrast = 1.05;
        clip.saturation = .92;
        if (variant != "still") {
            clip.effect = ClipEffect::None;
            clip.keyframes = {{0, {}, {.06, .95}}, {750, {.03, 0., 1.1}},
                              {1704, {-.21, .19, 2.23}, {.04, .55}}, {2414, {.02, -.1, .83}}};
        }
        if (variant == "crop" || variant == "hold") {
            clip.cropLeft = .073;
            clip.cropBottom = .111;
            clip.look = ClipLook::Warm;
            clip.effect = ClipEffect::Sharpen;
        }
        if (variant == "rotate") clip.keyframes[1].transform.rotation = 15;
        if (variant == "opacity") clip.keyframes[2].transform.opacity = .42;
        if (variant == "dense") {
            for (int i = 1; i <= 5; ++i)
                clip.keyframes.insert(i, TransformKeyframe{100 * i, {.01 * i, 0., 1.}});
        }
    }
    if (mode == "blur") clip.motionBlurFrames = 4;
    original.clips = {clip};
    if (mode == "layers" || mode == "grade" || maximum) {
        EditClip title;
        title.track = 1;
        title.title = "OFFLINE";
        title.titleSize = 135;
        title.endMs = clip.durationMs();
        title.transform.y = .18;
        original.clips.append(title);
    }
    if (mode == "layers") {
        original.videoTracks = 3;
        EditClip overlay = clip;
        overlay.track = 2;
        overlay.startMs = 830;
        overlay.transform.scale = .35;
        overlay.transform.x = .23;
        original.clips.append(overlay);
    }
    QString message;
    const auto projectFile = out.filePath("seek.cazyai");
    EditProject project;
    if (!original.save(projectFile, message) || !EditProject::load(projectFile, project, message)
        || project.clips != original.clips) {
        qWarning() << message;
        return 4;
    }
    PausedTimeline view;
    PreviewSettings settings;
    settings.longEdge = maximum ? 0 : 640;
    settings.maximum = maximum;
    settings.maxFps = 0;
    QJsonArray results;
    QList<qint64> positions{8151, 1090, 6201, 13236, 3908, 10810, 0, 9880, 12459, 4008, 4170, 1235, 8325};
    if (mode == "keyed")
        positions = {818, 81, 1143, 2099, 313, 1803, 445, 125, 1924, 2344, 2517, 1384, 2590};
    if (duration >= 55000) {
        positions = {54887, 3908, 43178, 30038, 47208, 873, 26388, 11849, 38450, 15428, 0, 5418, 51250};
        for (auto& at : positions) at = at * duration / 55000;
    }
    const auto indexMs = indexed ? primeIndex(view, project, settings) : 0;
    if (indexMs < 0) return 77;
    for (const auto at : std::as_const(positions)) {
        const auto before = view.acceleratedSeeks();
        const auto count = spatialCount(view);
        const auto frame = seek(view, project, at, settings);
        if (frame.firstUs < 0 || frame.finalUs < 0
            || !frame.first.save(out.filePath(QString("%1-first.png").arg(at)))
            || !frame.final.save(out.filePath(QString("%1-final.png").arg(at)))) return 5;
        QJsonObject sample{{"ms", at}, {"firstUs", frame.firstUs}, {"finalUs", frame.finalUs},
                           {"original", frame.usedOriginal}, {"spatial", spatialCount(view) > count}};
        if (indexed) {
            sample["indexMs"] = indexMs;
            sample["drafts"] = frame.drafts;
            sample["accelerated"] = view.acceleratedSeeks() > before;
        }
        if (mode == "blur" || mode == "spatial" || mode == "keyed") {
            auto edit = project;
            if (mode == "keyed") {
                auto& layer = edit.clips.first();
                layer.brightness = -.08;
                if (!layer.keyframes.isEmpty()) layer.keyframes[1].transform.x = -.08;
            } else if (mode == "blur") {
                edit.clips.first().brightness = .14;
            } else {
                auto& layer = edit.clips.first();
                layer.effect = ClipEffect::None;
                layer.look = ClipLook::Normal;
                layer.transform.scale = 1.69;
            }
            const auto filtered = spatialCount(view);
            const auto changed = seek(view, edit, at, settings);
            if (changed.finalUs < 0 || (mode == "blur" && changed.final == frame.final)
                || !changed.final.save(out.filePath(QString("%1-adjusted.png").arg(at)))) return 8;
            if (mode == "keyed") {
                if (changed.firstUs < 0 || changed.final == frame.final
                    || !changed.first.save(out.filePath(QString("%1-parked.png").arg(at)))) return 8;
                sample["parkedUs"] = changed.firstUs;
            }
            sample["adjustUs"] = changed.finalUs;
            sample["adjustOriginal"] = changed.usedOriginal;
            sample["adjustSpatial"] = spatialCount(view) > filtered;
        }
        results.append(sample);
    }
    if (indexed && mode == "spatial" && !indexedDrag(view, project, settings, out)) return 13;
    QFile report(out.filePath("timing.json"));
    if (!report.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        || report.write(QJsonDocument(results).toJson()) <= 0 || !report.flush()) return 6;
    if (args.value(4) == "export" || mode == "keyed") {
        const auto size = previewDimensions(project.canvas, settings.longEdge);
        if (!renderMovie(project, size, out.filePath("reference.mp4"))) return 7;
    }
    return 0;
}

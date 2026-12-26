#include "paused_timeline.h"

#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QSettings>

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
                                  {"spatial", spatialCount(view) > filtered}});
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
        || !QStringList{"single", "grade", "layers", "rotated", "blur", "trim", "maximum", "inspect", "spatial"}
                .contains(mode))
        return 2;
    QDir out(args.at(1));
    if (out.exists() || !QDir().mkpath(out.absolutePath())) return 3;
    QSettings().setValue("storage/primary", out.path());
    QSettings().setValue("storage/reserveBytes", 0);
    if (mode == "inspect")
        return rate == 60 ? inspectPausedEdits(input.absoluteFilePath(), out, args.value(4) == "export") : 2;
    EditClip clip;
    clip.path = input.absoluteFilePath();
    const auto duration = args.value(5, "14000").toLongLong();
    // Read-only long recording profiles sample across the whole clip.
    // Never accidentally export an entire multi-minute recording.
    if (duration < 14000 || duration > 3'600'000 || (duration > 55000 && args.value(4) != "profile")) return 2;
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
    if (duration >= 55000) {
        positions = {54887, 3908, 43178, 30038, 47208, 873, 26388, 11849, 38450, 15428, 0, 5418, 51250};
        for (auto& at : positions) at = at * duration / 55000;
    }
    for (const auto at : std::as_const(positions)) {
        const auto count = spatialCount(view);
        const auto frame = seek(view, project, at, settings);
        if (frame.firstUs < 0 || frame.finalUs < 0
            || !frame.first.save(out.filePath(QString("%1-first.png").arg(at)))
            || !frame.final.save(out.filePath(QString("%1-final.png").arg(at)))) return 5;
        QJsonObject sample{{"ms", at}, {"firstUs", frame.firstUs}, {"finalUs", frame.finalUs},
                           {"original", frame.usedOriginal}, {"spatial", spatialCount(view) > count}};
        if (mode == "blur" || mode == "spatial") {
            auto edit = project;
            if (mode == "blur") {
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
            sample["adjustUs"] = changed.finalUs;
            sample["adjustOriginal"] = changed.usedOriginal;
            sample["adjustSpatial"] = spatialCount(view) > filtered;
        }
        results.append(sample);
    }
    QFile report(out.filePath("timing.json"));
    if (!report.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        || report.write(QJsonDocument(results).toJson()) <= 0 || !report.flush()) return 6;
    if (args.value(4) == "export") {
        const auto size = previewDimensions(project.canvas, settings.longEdge);
        if (!renderMovie(project, size, out.filePath("reference.mp4"))) return 7;
    }
    return 0;
}

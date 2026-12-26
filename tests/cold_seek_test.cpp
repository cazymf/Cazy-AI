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
        || !QStringList{"single", "grade", "layers", "rotated", "blur", "trim", "maximum"}.contains(mode))
        return 2;
    QDir out(args.at(1));
    if (out.exists() || !QDir().mkpath(out.absolutePath())) return 3;
    QSettings().setValue("storage/primary", out.path());
    QSettings().setValue("storage/reserveBytes", 0);
    EditClip clip;
    clip.path = input.absoluteFilePath();
    const auto duration = args.value(5, "14000").toLongLong();
    if (duration < 14000 || duration > 55000) return 2;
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
    if (duration == 55000)
        positions = {54887, 3908, 43178, 30038, 47208, 873, 26388, 11849, 38450, 15428, 0, 5418, 51250};
    for (const auto at : std::as_const(positions)) {
        const auto frame = seek(view, project, at, settings);
        if (frame.firstUs < 0 || frame.finalUs < 0
            || !frame.first.save(out.filePath(QString("%1-first.png").arg(at)))
            || !frame.final.save(out.filePath(QString("%1-final.png").arg(at)))) return 5;
        QJsonObject sample{{"ms", at}, {"firstUs", frame.firstUs}, {"finalUs", frame.finalUs},
                           {"original", frame.usedOriginal}};
        if (mode == "blur") {
            auto edit = project;
            edit.clips.first().brightness = .14;
            const auto changed = seek(view, edit, at, settings);
            if (changed.finalUs < 0 || changed.final == frame.final
                || !changed.final.save(out.filePath(QString("%1-adjusted.png").arg(at)))) return 8;
            sample["adjustUs"] = changed.finalUs;
            sample["adjustOriginal"] = changed.usedOriginal;
        }
        results.append(sample);
    }
    QFile report(out.filePath("timing.json"));
    if (!report.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        || report.write(QJsonDocument(results).toJson()) <= 0 || !report.flush()) return 6;
    if (args.value(4) == "export") {
        ExportSettings options;
        options.width = maximum ? project.canvas.width : portrait ? 360 : 640;
        options.height = maximum ? project.canvas.height : portrait ? 640 : 360;
        options.canvas = project.canvas;
        options.preferHardware = false;
        options.fps = rate;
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
        exportJob.start(project.clips, out.filePath("reference.mp4"), options);
        if (exportJob.isRunning()) loop.exec();
        if (!success) return 7;
    }
    return 0;
}

#include "edit_commands.h"
#include "highlight_edit.h"
#include "creative_tools.h"
#include <QMouseEvent>
#include "timeline_view.h"
#include "video_export.h"

#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>
#include <cstdio>

namespace {
constexpr int width = 192, height = 108, bytes = width * height;
bool tool(QStringList args, QByteArray* result = nullptr)
{
    QProcess proc;
    proc.start(VideoExport::ffmpegExecutable(), QStringList{"-nostdin", "-v", "error", "-xerror"} + args);
    if (!proc.waitForFinished(15000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode()) {
        qWarning() << "Precision fixture" << proc.readAllStandardError();
        return false;
    }
    if (result) *result = proc.readAllStandardOutput();
    return true;
}

bool decode(const EditProject& project, const QString& filename, QByteArray& pixels)
{
    QEventLoop loop;
    VideoExport job;
    bool ok = false;
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool done, const QString& error) {
        if (!done) std::fprintf(stderr, "%s\n", qPrintable(error));
        ok = done;
        loop.quit();
    });
    ExportSettings settings{width, height, project.canvas.fps, 14, false};
    settings.canvas = project.canvas;
    QTimer::singleShot(18000, &job, &VideoExport::cancel);
    job.start(project.clips, filename, settings);
    if (job.isRunning()) loop.exec();
    return ok && tool({"-i", filename, "-an", "-fps_mode", "passthrough", "-pix_fmt", "gray", "-f", "rawvideo", "-"}, &pixels);
}

bool nudges(int fps, qint64 origin)
{
    TimelineView view;
    view.setAttribute(Qt::WA_DontShowOnScreen);
    EditClip clip;
    clip.title = "Nudge";
    clip.endMs = 200;
    clip.timelineStartMs = origin;
    view.setFrameRate(fps);
    view.setClips({clip});
    view.setSelectedClip(0);
    QObject::connect(&view, &TimelineView::clipPlacementRequested, &view,
        [&](int index, int track, qint64 position) {
            if (index == 0 && track == 0) {
                clip.timelineStartMs = position;
                view.setClips({clip});
            }
        });
    int misses = 0;
    const auto tick = [fps](qint64 ms) { return qRound64(ms * (fps / 1000.)); };
    for (int i = 1; i <= fps; ++i) {
        view.keyboardNavigation(Qt::Key_Right, Qt::AltModifier);
        misses += tick(clip.timelineStartMs) != tick(origin) + i;
    }
    const auto travel = clip.timelineStartMs - origin;
    for (int i = 1; i <= fps; ++i) view.keyboardNavigation(Qt::Key_Left, Qt::AltModifier);
    const auto back = clip.timelineStartMs;
    view.keyboardNavigation(Qt::Key_Right, Qt::AltModifier | Qt::ShiftModifier);
    if (misses || travel != 1000 || back != origin || clip.timelineStartMs != origin + 1000) {
        std::fprintf(stderr, "Alt nudge %d Hz, origin %lld, travel %lld ms, %d missed frame numbers, back %lld\n",
                     fps, (long long)origin, (long long)travel, misses, (long long)back);
        return false;
    }
    return true;
}

bool edgeDrag(EditClip clip, int fps, bool head)
{
    TimelineView view;
    view.setAttribute(Qt::WA_DontShowOnScreen);
    view.setTrackCounts(1, 0);
    view.setFrameRate(fps);
    view.resize(1100, 172);
    view.show();
    view.setClips({clip});
    view.setSelectedClip(0);
    view.setZoomPercent(0);
    QApplication::processEvents();
    EditClip result = clip;
    QObject::connect(&view, &TimelineView::clipTrimRequested, &view, [&](int, qint64 in, qint64 out, qint64 start) {
        trimClip(result, in, out, start);
    });
    const auto rect = view.viewportClipRect(0);
    auto* target = view.viewport();
    auto send = [&](QEvent::Type type, double x, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QPointF point(x, rect.center().y());
        QMouseEvent event(type, point, target->mapToGlobal(point), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(target, &event);
    };
    const double from = head ? rect.left() + 2 : rect.right() - 2;
    const double to = head ? rect.right() + 4 : rect.left() - 4;
    send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
    const EditFrameGrid grid{fps};
    if (grid.index(result.timelineEndMs()) - grid.index(result.timelineStartMs) != 1
        || (head ? result.timelineEndMs() != clip.timelineEndMs() : result.timelineStartMs != clip.timelineStartMs)) {
        std::fprintf(stderr, "Drag failed, %d fps %s at %.2fx. Actual [%lld,%lld)\n", fps, head ? "head" : "tail",
                     clip.speed, (long long)result.timelineStartMs, (long long)result.timelineEndMs());
        return false;
    }
    return true;
}

bool directorCuts(const EditProject& source)
{
    const int fps = source.canvas.fps;
    const auto step = qRound64(1000. / fps);
    const auto run = [](EditProject& p, QString id, QJsonObject params) {
        int target = 0;
        QString why;
        return applyCreativeBatch(p, target,
            QJsonArray{QJsonObject{{"tool", id}, {"parameters", params}}}, why);
    };
    auto project = source;
    if (!run(project, "clip.trimRange", {{"startMs",0},{"endMs",step}}) || project.durationMs() != step)
        return false;
    project = source;
    if (!run(project, "clip.split", {{"timelineMs",step}}) || project.clips.size() != 2) return false;
    project = source;
    if (!run(project, "clip.cutRange", {{"startMs",step},{"endMs",qRound64(2000. / fps)}})
        || project.clips.size() != 2 || project.clips.at(0).endMs != step) return false;
    project = source;
    return !run(project, "clip.trim", {{"inMs",0},{"outMs",1}}) && project == source;
}

bool sampleHighlights(const EditProject& uncut, const QTemporaryDir& dir, const QByteArray& full)
{
    const auto fps = uncut.canvas.fps;
    const int n = fps / 2, mid = n/2;
    const EditFrameGrid grid{fps};
    auto original = uncut;
    if (detachGameplayAudio(original, 0) != 1) return false;
    original.clips[1].audioGainKeys = {{10,.23}, {105,.75}, {400,.1}};
    original.markers = {{grid.time(1),grid.time(mid-1),"First"}, {grid.time(2),-1,"Impact",TimelineMarker::Contact},
                        {grid.time(mid+1),grid.time(n-1),"Second"}};
    const auto selection = QList<TimelineMarker>{original.markers.first(),original.markers.last()};
    const auto savedOriginal = original;
    EditProject cut, check;
    QString reason;
    const auto path = dir.filePath(QString("highlights-%1").arg(fps));
    if (!Highlights::assemble(original, selection, 1000, 500, cut, reason) || original != savedOriginal
        || !cut.save(path + ".cazyai", reason) || !EditProject::load(path + ".cazyai", check, reason) || check != cut
        || check.clips.size() != 4 || check.markers.size() != 3 || check.markers[1].at != grid.time(1)
        || check.clips[0].audioLink != check.clips[2].audioLink || check.clips[1].audioLink != check.clips[3].audioLink
        || check.clips[0].audioLink == check.clips[1].audioLink
        || check.clips[2].audioGainKeys != original.clips[1].audioGainKeys) {
        std::fprintf(stderr, "Highlight project %d failed %s\n", fps, qPrintable(reason));
        return false;
    }
    QByteArray pixels;
    if (!decode(check, path+".mp4", pixels) || pixels.size() != bytes * (n - 4)) {
        std::fprintf(stderr, "Highlight count %d Hz expected %d got %lld\n", fps, n - 4, (long long)pixels.size()/bytes);
        return false;
    }
    double worst = 0.;
    for (int frame = 0; frame < n - 4; ++frame) {
        const int source = frame < mid - 2 ? frame + 1 : frame + 3;
        qint64 diff = 0;
        for (int i = 0; i < bytes; ++i)
            diff += qAbs(int(uchar(pixels[frame*bytes+i])) - int(uchar(full[source*bytes+i])));
        const auto mae = diff / double(bytes);
        worst = qMax(worst, mae);
        if (mae > 3.) {
            std::fprintf(stderr, "Highlight %d Hz frame %d source %d error %.2f\n", fps, frame, source, mae);
            return false;
        }
    }
    if (const auto shots = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !shots.isEmpty()) {
        QFile::copy(path + ".mp4", QDir(shots).filePath(QString("highlights-%1.mp4").arg(fps)));
    }
    std::printf("Highlights %d Hz, %d retained frames. Maximum mean gray error %.3f.\n", fps, n-4, worst);
    return true;
}

bool sampleFrames(const EditProject& uncut, const QTemporaryDir& dir)
{
    const auto fps = uncut.canvas.fps;
    const auto path = [&](const QString& name) { return dir.filePath(QString::number(fps) + "-" + name); };
    auto split = uncut;
    const auto ms = [fps](int frame) { return qRound64(frame * 1000. / fps); };
    const auto n = fps / 2;
    // Isolate one picture at the head, in the middle and at the tail.
    for (const int frame : {n - 1, n / 2 + 1, n / 2, 1}) {
        if (!splitClip(split, 0, ms(frame))) {
            std::fprintf(stderr, "Could not split %d fps at frame %d (%lld ms)\n", fps, frame, (long long)ms(frame));
            return false;
        }
    }
    if (split.durationMs() != 500 || split.clips.size() != 5) return false;
    // A truly edited isolated frame forces distinct layers through the
    // production compositor. An unchanged split alone might be rejoined.
    for (int index : {0,2,4}) split.clips[index].transform.opacity = 0.;
    auto companion = split;
    if (splitClip(companion, 0, 1) || companion != split) return false;
    EditProject reopened;
    QString why;
    if (!split.save(path("edges.cazyai"), why) || !EditProject::load(path("edges.cazyai"), reopened, why)
        || reopened != split) return false;
    QByteArray before, after;
    if (!decode(uncut, path("before.mp4"), before) || !decode(reopened, path("after.mp4"), after)
        || before.size() != n * bytes || after.size() != before.size()) {
        std::fprintf(stderr, "%d fps. Frame counts %lld vs %lld expected %d\n", fps, (long long)before.size()/bytes,
                     (long long)after.size()/bytes, n);
        return false;
    }
    if (!sampleHighlights(uncut, dir, before)) return false;
    double largest = 0;
    for (int frame = 0; frame < n; ++frame) {
        const bool blank = frame == 0 || frame == n/2 || frame == n-1;
        qint64 diff = 0;
        for (int i = 0; i < bytes; ++i) {
            const auto ix = frame * bytes + i;
            diff += std::abs(int(uchar(after[ix])) - (blank ? 0 : int(uchar(before[ix]))));
        }
        const auto err = diff / double(bytes);
        largest = qMax(largest, err);
        if (err > 3.) {
            std::fprintf(stderr, "%d fps frame %d differs %.3f (%s)\n", fps, frame, err, blank ? "edited" : "neighbor");
            return false;
        }
    }
    std::printf("%d fps, %d frames. Three one-picture edits. Maximum mean gray error %.3f.\n", fps, n, largest);
    if (const auto shots = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !shots.isEmpty()) {
        for (auto key : {"before.mp4","after.mp4"})
            QFile::copy(path(key), QDir(shots).filePath(QString("edges-%1-%2").arg(fps).arg(key)));
    }
    return true;
}
}

int verifyFramePrecision()
{
    QTemporaryDir dir;
    if (VideoExport::ffmpegExecutable().isEmpty()) return 77;
    const auto input = dir.filePath("high-rate.mkv");
    if (!dir.isValid() || !tool({"-f", "lavfi", "-i", "nullsrc=size=192x108:r=120:d=0.5,"
        "geq=lum='if(mod(floor((X+N*7)/19)+floor(Y/29),2),195,68)':cb=128:cr=128",
        "-f","lavfi","-i","sine=frequency=240:sample_rate=48000:duration=0.5","-c:v","ffv1","-c:a","pcm_s16le",input})) return 1;
    int failures = 0;
    for (const int fps : {24,30,60,120}) {
        const EditFrameGrid grid{fps};
        for (qint64 start : {0,4,8,12,16,17,21,1203,10007}) {
            failures += !nudges(fps, start);
            for (qint64 edge = -1000; edge <= 1000; ++edge) {
                const auto first = grid.firstOffset(start, edge);
                const auto last = grid.lastOffset(start, edge);
                if (grid.moved(start, first) - start < edge || grid.moved(start, first - 1) - start >= edge
                    || grid.moved(start, last) - start > edge || grid.moved(start, last + 1) - start <= edge) {
                    std::fprintf(stderr, "Source handle limits %d Hz at %lld delta %lld\n", fps,
                                 (long long)start, (long long)edge);
                    ++failures;
                    break;
                }
            }
        }
        EditClip clip;
        clip.path = input;
        clip.endMs = clip.sourceDurationMs = 500;
        EditProject project;
        project.media = {input};
        project.clips = {clip};
        project.canvas = {width,height,fps};
        failures += !sampleFrames(project, dir);
        if (!directorCuts(project)) {
            std::fprintf(stderr, "AI Director failed frame edits at %d Hz\n", fps);
            ++failures;
        }
        for (const double rate : {.2,1.,2.}) {
            auto event = clip;
            event.speed = rate;
            failures += !edgeDrag(event, fps, false);
            failures += !edgeDrag(event, fps, true);
            auto sped = project;
            sped.clips = {event};
            if (!splitClip(sped, 0, qRound64(1000. / fps))
                || qRound64(sped.clips[0].durationMs() * fps / 1000.) != 1) ++failures;
        }
        auto linked = project;
        if (detachGameplayAudio(linked, 0) != 1) return 1;
        QSet<int> children;
        const auto where = qRound64(1000. / fps);
        if (splitTimelineSelection(linked, {0}, where, 0, 0, children) < 0 || children.size() != 2
            || linked.clips.size() != 4 || linked.clips.at(0).timelineEndMs() != where
            || linked.clips.at(2).timelineEndMs() != where || linked.clips.at(1).audioLink != linked.clips.at(3).audioLink) {
            std::fprintf(stderr, "Failed linked cut at %d Hz\n", fps);
            ++failures;
        }
    }
    std::printf("Frame precision suite, %d failures\n", failures);
    return failures ? 1 : 0;
}

#include "ripple_trim_test.inc"

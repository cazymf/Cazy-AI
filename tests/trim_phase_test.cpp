#include "edit_commands.h"
#include "retime.h"
#include "video_export.h"

#include <QDebug>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace {
constexpr int w = 320, h = 180, frameBytes = w * h * 3;

bool media(QStringList args, QByteArray* output = nullptr)
{
    QProcess tool;
    tool.start(VideoExport::ffmpegExecutable(), QStringList{"-nostdin", "-v", "error", "-xerror"} + args);
    if (!tool.waitForFinished(15000) || tool.exitStatus() != QProcess::NormalExit || tool.exitCode()) {
        qWarning() << "Trim phase media tool" << tool.readAllStandardError();
        return false;
    }
    if (output) *output = tool.readAllStandardOutput();
    return true;
}

bool source(const QString& file, int pitch)
{
    // Distinguish adjacent source frames and sub-millisecond audio slips.
    return media({"-f", "lavfi", "-i", "nullsrc=s=320x180:r=24:d=2,"
        "geq=lum='if(mod(floor((X+9*N)/17)+floor(Y/29),2),190,35)':cb=150:cr=110",
        "-f", "lavfi", "-i", QString("sine=frequency=%1:sample_rate=48000:duration=2").arg(pitch),
        "-c:v", "ffv1", "-c:a", "pcm_s16le", file});
}

struct Media { QByteArray rgb, pcm; };
bool render(const QString& file, const QList<EditClip>& clips, int fps, int startMs, Media& out)
{
    QEventLoop loop;
    VideoExport job;
    bool ok = false;
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool success, const QString& error) {
        if (!success) qWarning() << "Trim phase export" << error;
        ok = success;
        loop.quit();
    });
    ExportSettings settings{w, h, fps, 14, false};
    settings.canvas = {w, h, fps};
    settings.rangeStartMs = startMs;
    settings.studioEncodeProfile = "High";
    QTimer::singleShot(20000, &job, &VideoExport::cancel);
    job.start(clips, file, settings);
    if (job.isRunning()) loop.exec();
    return ok && media({"-i", file, "-an", "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"}, &out.rgb)
        && media({"-i", file, "-vn", "-ac", "1", "-ar", "48000", "-f", "s16le", "-"}, &out.pcm);
}

bool unityImpulses(const QTemporaryDir& dir, int channels, int startMs)
{
    const auto name = QString("impulses-%1").arg(channels);
    EditClip clip;
    clip.path = dir.filePath(name + ".wav");
    clip.track = -1;
    clip.endMs = clip.sourceDurationMs = 1000;
    if (!media({"-f", "lavfi", "-i",
        "aevalsrc='0.3*(eq(n,4800)+eq(n,23520)+eq(n,47424))':s=48000:d=1",
        "-ac", QString::number(channels), "-c:a", "pcm_s16le", clip.path})) return false;
    Media out;
    if (!render(dir.filePath(name + ".mp4"), {clip}, 24, startMs, out)) return false;
    const auto* pcm = reinterpret_cast<const qint16*>(out.pcm.constData());
    const int samples = (1000 - startMs) * 48;
    if (out.pcm.size() < samples * 2) return false;
    // Compare against the source sample, not another export with the same
    // potential fault. Include the last 12 ms to catch padded, lost tails.
    for (const int marker : {4800, 23520, 47424}) {
        const int target = marker - startMs * 48;
        if (target < 0) continue;
        int peak = qMax(0, target - 1600);
        for (int i = peak + 1; i < qMin(samples, target + 1600); ++i)
            if (std::abs(int(pcm[i])) > std::abs(int(pcm[peak]))) peak = i;
        if (peak != target || std::abs(int(pcm[peak])) < 1000) {
            qWarning() << name << "1x audio expected" << target << "got" << peak << pcm[peak];
            return false;
        }
    }
    return true;
}

bool compare(const QTemporaryDir& dir, const QString& name, const QList<EditClip>& reference,
             const QList<EditClip>& edited, int fps, int rangeStartMs = 0, bool exactPcm = false)
{
    Media a, b;
    if (!render(dir.filePath(name + "-reference.mp4"), reference, fps, 0, a)
        || !render(dir.filePath(name + "-trim.mp4"), edited, fps, rangeStartMs, b))
        return false;
    const auto frame = [fps](qint64 t) { return qRound64(t * (fps / 1000.)); };
    const auto offset = frame(rangeStartMs);
    const auto from = qMax(offset, frame(qMax(reference[1].timelineStartMs, edited[1].timelineStartMs)));
    const auto end = frame(reference.last().timelineEndMs());
    if (end <= from || a.rgb.size() != end * frameBytes || b.rgb.size() != (end - offset) * frameBytes)
        return false;
    double peak = 0;
    for (auto f = from; f < end; ++f) {
        const auto* x = reinterpret_cast<const uchar*>(a.rgb.constData()) + f * frameBytes;
        const auto* y = reinterpret_cast<const uchar*>(b.rgb.constData()) + (f - offset) * frameBytes;
        qint64 sum = 0;
        for (int i = 0; i < frameBytes; ++i) sum += std::abs(int(x[i]) - int(y[i]));
        peak = qMax(peak, sum / double(frameBytes));
    }

    // Allow the lossy encoder's edges to settle. The nearest audio match
    // must be at the same sample, not one sample before or after.
    const auto step = 48000 / fps;
    if (a.pcm.size() < 2 * end * step || b.pcm.size() < 2 * (end - offset) * step)
        return false;
    const auto* x = reinterpret_cast<const qint16*>(a.pcm.constData());
    const auto* y = reinterpret_cast<const qint16*>(b.pcm.constData());
    qint64 level = 0, before = 0, at = 0, after = 0;
    for (auto i = from * step + 2400; i < end * step - 2400; ++i) {
        const auto j = i - offset * step;
        level += std::abs(int(x[i]));
        before += std::abs(int(x[i]) - int(y[j - 1]));
        at += std::abs(int(x[i]) - int(y[j]));
        after += std::abs(int(x[i]) - int(y[j + 1]));
    }
    qInfo() << "Trim phase" << name << "peak RGB MAE" << peak
            << "relative PCM error" << at / double(qMax(1LL, level));
    return peak < 4 && level > 0 && at < before && at < after && at < level * .08
        && (!exactPcm || a.pcm == b.pcm);
}

bool linkedSplit(const QTemporaryDir& dir, EditProject original)
{
    auto& incoming = original.clips[1];
    incoming.timelineStartMs = 1000;
    incoming.transitionStyle.clear();
    incoming.transitionMs = 0;
    if (detachGameplayAudio(original, 0) < 0 || detachGameplayAudio(original, 1) < 0) return false;
    int focus = 1;
    QString error;
    if (!editTransition(original, focus, 1, {"fade", 400, true}, error)) return false;

    // Match Studio's descending linked split, including a new UUID for
    // the right-hand pair. At 24 fps a fresh seek can insert 25 ms of
    // silence during the crossfade even if the video looks unchanged.
    for (double speed : {1., .5, 2.}) {
        auto split = original;
        if (speed != 1 && !retimeClip(split, 1, speed, {}, 600, FollowMode::RippleTrack, error)) return false;
        auto group = linkedClipGroup(split, 1);
        if (group.size() != 2) return false;
        std::sort(group.begin(), group.end(), std::greater<int>());
        const auto id = QUuid::createUuid().toString(QUuid::Id128);
        for (int index : group) {
            if (!splitClip(split, index, 700)) return false;
            split.clips[index + 1].audioLink = id;
        }
        const auto right = linkedClipGroup(split, 2);
        const auto outgoing = linkedClipGroup(split, 0);
        if (split.clips[1].audioLink == id || right.size() != 2 || outgoing.size() != 2) return false;
        if (speed == 1 && !compare(dir, "linked-split", original.clips, split.clips, 24, 0, true)) return false;

        // Isolate the incoming tone and mute only its right fragment.
        // It must still be audible just before frame 17 (708.33 ms),
        // then silent. A merge over the mute would fail the second check.
        if (split.clips[right.last()].track >= 0 || split.clips[outgoing.last()].track >= 0) return false;
        split.clips[outgoing.last()].volume = split.clips[right.last()].volume = 0;
        Media muted;
        if (!render(dir.filePath(QString("linked-mute-%1.mp4").arg(speed)), split.clips, 24, 0, muted)
            || muted.pcm.size() < 2 * 1050 * 48) return false;
        const auto* pcm = reinterpret_cast<const qint16*>(muted.pcm.constData());
        qint64 level = 0;
        for (int i = 687 * 48; i < 701 * 48; ++i) level += std::abs(int(pcm[i]));
        qInfo() << "Split gain" << speed << "pre-cut level" << level / (14 * 48);
        if (level < 300 * 14 * 48 || !std::all_of(pcm + 765 * 48, pcm + 1050 * 48,
                [](qint16 v) { return std::abs(int(v)) < 20; })) return false;
    }
    return true;
}

bool fractionalSplits(const QTemporaryDir& dir, const QString& sourcePath)
{
    EditClip tail;
    tail.path = sourcePath;
    tail.endMs = tail.sourceDurationMs = 900;
    tail.speed = .8;
    tail.timelineStartMs = EditProject::maxTimelineMs - tail.durationMs();
    EditProject limit;
    limit.media = {sourcePath};
    limit.clips = {tail};
    // Separate rounding would overrun by a millisecond. Reject atomically.
    if (splitClip(limit, 0, tail.timelineStartMs + 102) || limit.clips != QList<EditClip>{tail}) return false;
    // At 56% the old calculation rounded (901 / .56 - 152 / .56)
    // to 1338 ms, but the right clip itself lasts round(749 / .56)
    // = 1337 ms. The extra millisecond made a project with a synthesized
    // end key impossible to save. Exercise both sides of the rounding edge.
    struct Case { double speed; qint64 length, local; bool ramp = false; };
    const Case cases[] = {{.56, 901, 271}, {1.12, 901, 317}, {1.36, 901, 250},
        {2.16, 900, 304}, {2.24, 902, 290}, {2.72, 904, 270},
        {.2137, 1000, 437}, {3.719, 1000, 201}, {1., 1000, 476, true}};
    for (const auto& test : cases) {
        EditClip clip;
        clip.path = sourcePath;
        clip.startMs = 200;
        clip.endMs = clip.startMs + test.length;
        clip.sourceDurationMs = 2000;
        clip.speed = test.speed;
        if (test.ramp) clip.velocity = {{200, .35}, {550, 1.37}, {1200, .2}};
        clip.timelineStartMs = 80;
        clip.keyframes = {{0, {}, {0, 1}}, {clip.durationMs(), {.5, .1, 1.2, 30, 1}}};
        clip.fadeInMs = clip.audioFadeOutMs = clip.durationMs();
        const auto cut = qRound64(clip.sourceForLocalTime(test.local));
        const auto advance = qRound64(clip.localTimeForSource(cut));
        EditProject split;
        split.media = {sourcePath};
        split.clips = {clip};
        if (!splitClip(split, 0, clip.timelineStartMs + test.local)) return false;
        const auto& left = split.clips.at(0);
        const auto& right = split.clips.at(1);
        if (left.endMs != cut || right.startMs != cut || right.endMs != clip.endMs
            || right.timelineStartMs != clip.timelineStartMs + advance || right.sampleOffsetMs != advance
            || left.keyframes.last().transform != right.keyframes.first().transform
            || left.keyframes.last().timeMs != left.durationMs() || right.keyframes.last().timeMs != right.durationMs()
            || left.audioOutFade.offsetMs != right.durationMs() || right.videoInFade.offsetMs != left.durationMs()) {
            qWarning() << "Fractional split" << test.speed << "right duration" << right.durationMs()
                       << "end key" << right.keyframes.last().timeMs << "fade offset" << left.audioOutFade.offsetMs;
            return false;
        }
        QString error;
        EditProject copy;
        const auto file = dir.filePath("fractional.cazy");
        if (!split.save(file, error) || !EditProject::load(file, copy, error) || copy != split) {
            qWarning() << "Fractional split persistence" << test.speed << error;
            return false;
        }
    }
    return true;
}

bool persistentTiming(const QTemporaryDir& dir, const EditProject& trimmed)
{
    QString error;
    EditProject copy;
    const auto file = dir.filePath("trim.cazy");
    if (!trimmed.save(file, error) || !EditProject::load(file, copy, error) || copy != trimmed)
        return false;
    if (!splitClip(copy, 1, 850) || copy.clips[1].sampleOffsetMs != 100 || copy.clips[2].sampleOffsetMs != 250)
        return false;
    copy = trimmed;
    const auto audio = detachGameplayAudio(copy, 1);
    if (audio < 0 || copy.clips[audio].sampleOffsetMs != 100) return false;
    if (!retimeClip(copy, 1, .8, {}, 700, FollowMode::KeepPositions, error)
        || copy.clips[1].sampleOffsetMs || copy.clips[audio].sampleOffsetMs)
        return false;
    copy = trimmed;
    auto changed = copy.clips[1];
    changed.startMs += 40;
    if (!applyInspectorTiming(copy, 1, changed, error) || copy.clips[1].sampleOffsetMs) return false;
    copy.clips[1].sampleOffsetMs = EditProject::maxTimelineMs + 1;
    return !copy.save(file, error);
}
}

int verifyTrimPhase()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    if (!unityImpulses(dir, 1, 0) || !unityImpulses(dir, 2, 250)) return 17;
    EditClip a;
    a.path = dir.filePath("a.mkv");
    a.endMs = 1000;
    a.sourceDurationMs = 2000;
    auto b = a;
    b.path = dir.filePath("b.mkv");
    b.startMs = 200;
    b.endMs = 1200;
    b.timelineStartMs = 600;
    b.transitionStyle = "fade";
    b.transitionMs = 400;
    if (!source(a.path, 499) || !source(b.path, 733)) return 2;
    if (!fractionalSplits(dir, a.path)) return 16;

    // 600→700 ms advances three frames, not two. Extending to 500 ms
    // instead moves back two. The common part of B must stay put.
    EditProject p;
    p.media = {a.path, b.path};
    p.clips = {a, b};
    trimClip(p.clips[1], 300, 1200, 700);
    if (p.clips[1].sampleOffsetMs != 100 || !persistentTiming(dir, p)) return 3;
    if (!compare(dir, "later", {a, b}, p.clips, 24)) return 4;
    trimClip(p.clips[1], 100, 1200, 500);
    if (p.clips[1].sampleOffsetMs != -100 || !compare(dir, "earlier", {a, b}, p.clips, 24)) return 5;
    trimClip(p.clips[1], 200, 1200, 600);
    if (p.clips[1] != b) return 6;
    if (!linkedSplit(dir, p)) return 15;

    // Legacy projects have no sampleOffsetMs. An unedited split can still
    // recover the original grid from both neighboring clips.
    auto legacy = p;
    if (!splitClip(legacy, 1, 700)) return 11;
    legacy.clips[2].sampleOffsetMs = 0;
    if (!compare(dir, "legacy-split", {a, b}, legacy.clips, 24)) return 12;
    // Edits invalidate coalescing. The surviving fragments still retain
    // the original sample clock.
    auto changed = p;
    if (!splitClip(changed, 1, 700) || !splitClip(changed, 2, 850)) return 13;
    changed.clips[2].volume = .999;
    if (!compare(dir, "changed-split", {a, b}, changed.clips, 24)) return 14;

    // A deliberate slip still changes the source by the requested amount.
    auto moved = b;
    trimClip(moved, 280, 1200, 680);
    auto slipped = b;
    for (auto* c : {&moved, &slipped}) { c->startMs += 17; c->endMs += 17; }
    if (!compare(dir, "mixed-rate-slip", {a, slipped}, {a, moved}, 60)) return 7;

    auto keyed = b;
    keyed.keyframes = {{0, {}}, {400, {.55, 0, 1, 0, 1}, {0, 1}}, {1000, {.1, .1, 1, 0, 1}}};
    moved = keyed;
    trimClip(moved, 300, 1200, 700);
    if (!compare(dir, "animated-range", {a, keyed}, {a, moved}, 24, 1075)) return 8;

    b.timelineStartMs = 1000;
    b.transitionStyle.clear();
    b.transitionMs = 0;
    b.fadeInMs = a.fadeOutMs = 400;
    moved = b;
    trimClip(moved, 300, 1200, 1100);
    if (!compare(dir, "dip", {a, b}, {a, moved}, 24)) return 9;
    // Frame 19 (791.667 ms) now falls slightly before source zero.
    // A clamped seek alone shifts every remaining audio sample.
    moved = b;
    trimClip(moved, 0, 1200, 800);
    if (!compare(dir, "source-zero", {a, b}, {a, moved}, 24)) return 10;
    return 0;
}

// Share frame_precision_test's FFmpeg, render and raw frame helpers.
#include "ripple_trim.h"
#include <QElapsedTimer>
#include <QtEndian>

namespace {
#define CHECK_RIPPLE(test) do { if (!(test)) { std::fprintf(stderr, "Ripple failure %d: %s\n", __LINE__, #test); return false; } } while (false)

EditProject rippleFixture(const QString& input, int fps)
{
    EditClip a;
    a.path = input;
    a.startMs = 100;
    a.endMs = 1100;
    a.sourceDurationMs = 1200;
    a.audioGainKeys = {{110, .75}, {470, .9}, {850, .55}, {1000, .6}};
    a.audioFadeInMs = 250;
    a.audioFadeOutMs = 150;
    auto b = a;
    b.timelineStartMs = 1000;
    b.startMs = 200;
    b.endMs = 700;
    EditProject p;
    p.canvas = {width, height, fps};
    p.media = {input};
    p.clips = {a, b};
    detachGameplayAudio(p, 0);
    detachGameplayAudio(p, 1);
    return p;
}

bool rippleSafety()
{
    const auto before = rippleFixture("source.mkv", 60);
    auto p = before;
    EditClip title;
    title.title = "Independent title";
    title.track = 1;
    title.endMs = 1300;
    title.titleStyle.revealMs = 700;
    auto music = p.clips[2];
    music.track = -1;
    music.audioLink.clear();
    p.clips.append(title);
    p.clips.append(music);
    const auto layers = p;
    auto r = rippleToPlayhead(p, {}, 0, 350, RippleEdge::Head);
    CHECK_RIPPLE(r && r.frames == 21 && r.channels == 2 && r.shifted == 2);
    CHECK_RIPPLE(p.clips[4] == title && p.clips[5] == music && p.clips[2].audioGainKeys == before.clips[2].audioGainKeys);
    p = layers;
    r = rippleToPlayhead(p, {0, 2, 4}, 0, 350, RippleEdge::Head);
    CHECK_RIPPLE(r && r.channels == 3 && p.clips[4].revealAdvanceMs == 350 && p.clips[5] == music);
    const auto rejected = [](EditProject change, QSet<int> selected, qint64 at = 350,
                             RippleEdge edge = RippleEdge::Head) {
        const auto original = change;
        const auto result = rippleToPlayhead(change, selected, 0, at, edge);
        return !result && !result.error.isEmpty() && change == original;
    };
    CHECK_RIPPLE(rejected(layers, {0, 2, 4}, 500, RippleEdge::Tail));
    CHECK_RIPPLE(rejected(before, {1}) && rejected(before, {0}, 1) && rejected(before, {0}, 998));
    p = layers;
    p.clips[4].timelineStartMs += 100;
    CHECK_RIPPLE(rejected(p, {0, 4}));
    p = before;
    p.clips[0].transitionStyle = "fade";
    p.clips[0].transitionMs = 100;
    CHECK_RIPPLE(rejected(p, {0}));
    p = before;
    p.clips[1].timelineStartMs = p.clips[3].timelineStartMs = 790;
    CHECK_RIPPLE(rejected(p, {0}, 600, RippleEdge::Tail));
    p = before;
    p.clips[3].track = -1;
    CHECK_RIPPLE(rejected(p, {0}) && rejected(p, {2}));
    p = before;
    p.clips[2].speed = .5;
    CHECK_RIPPLE(rejected(p, {0}));
    p = before;
    p.clips[2].timelineStartMs = 2;
    CHECK_RIPPLE(rejected(p, {0}));
    p = before;
    p.clips.append(p.clips.at(2));
    CHECK_RIPPLE(rejected(p, {2}) && rejected(p, {0}));
    p = before;
    p.clips.append(p.clips.at(0));
    CHECK_RIPPLE(rejected(p, {}));
    p = before;
    p.clips[1].timelineStartMs += 67;
    p.clips[3].timelineStartMs += 67;
    CHECK_RIPPLE(rippleToPlayhead(p, {2}, 1, 350, RippleEdge::Tail));
    CHECK_RIPPLE(p.clips[1].timelineStartMs - p.clips[0].timelineEndMs() == 67);
    return true;
}

bool rippleClocks()
{
    int tested = 0;
    for (int fps : {24, 25, 30, 48, 50, 60, 120}) {
        const EditFrameGrid grid{fps};
        for (double rate : {.2, .5, 1., 1.5, 2., 4., 0.}) {
            auto p = rippleFixture("source.mkv", fps);
            auto clip = p.clips[0];
            clip.audioLink.clear();
            clip.speed = rate ? rate : 1.;
            if (!rate) clip.velocity = {{100, 1.}, {450, .5}, {770, 1.5}, {1100, 1.}};
            auto pose = clip.transform;
            pose.x = .85;
            clip.keyframes = {{0, clip.transform, {.2, .7}}, {clip.durationMs(), pose}};
            CreativeEffect shake;
            shake.id = "camera.shake";
            clip.creativeEffects.append(shake);
            p.clips = {clip};
            CHECK_RIPPLE(detachGameplayAudio(p, 0) == 1);
            const auto count = grid.index(clip.durationMs());
            for (qint64 frame : QList<qint64>{1, count / 2, count - 1}) {
                for (auto side : {RippleEdge::Head, RippleEdge::Tail}) {
                    auto edit = p;
                    const auto r = rippleToPlayhead(edit, {1}, 0, grid.time(frame), side);
                    if (!r) std::fprintf(stderr, "Clock rejected %d Hz at %.2fx frame %lld, head %d: %s\n",
                                         fps, rate, static_cast<long long>(frame), side == RippleEdge::Head, qPrintable(r.error));
                    CHECK_RIPPLE(r);
                    const auto& retained = edit.clips.at(0);
                    const auto& sound = edit.clips.at(1);
                    const auto offset = qRound64(clip.localTimeForSource(retained.startMs));
                    CHECK_RIPPLE(retained.startMs == sound.startMs && retained.endMs == sound.endMs);
                    CHECK_RIPPLE(retained.velocity == clip.velocity && sound.velocity == clip.velocity);
                    CHECK_RIPPLE(sound.audioGainKeys == clip.audioGainKeys && sound.sampleOffsetMs == retained.sampleOffsetMs);
                    CHECK_RIPPLE(grid.index(retained.timelineEndMs()) == count - r.frames && retained.durationMs() > 0);
                    CHECK_RIPPLE(retained.creativeEffects.first().keyOffsetMs == offset);
                    CHECK_RIPPLE(qAbs(transformAt(retained, 0).x - transformAt(clip, offset).x) < 1e-8);
                    ++tested;
                }
            }
        }
    }
    std::printf("Ripple checked %d first, middle and last frame trims across seven frame rates and seven speed maps.\n", tested);
    return true;
}

bool rippleLoad()
{
    auto dense = rippleFixture("source.mkv", 60);
    dense.clips.clear();
    const auto original = rippleFixture("source.mkv", 60);
    for (int i = 0; i < 4000; ++i) {
        for (int item : {0, 2}) {
            auto event = original.clips.at(item);
            event.timelineStartMs = qint64(i) * 1000;
            dense.clips.append(event);
        }
    }
    QElapsedTimer time;
    time.start();
    const auto r = rippleToPlayhead(dense, {0}, 0, 350, RippleEdge::Head);
    const auto ms = time.nsecsElapsed() / 1.e6;
    std::fprintf(stderr, "Ripple 8,000 linked events, %d shifted in %.2f ms\n", r.shifted, ms);
    CHECK_RIPPLE(r && r.shifted == 7998 && dense.clips.last().timelineStartMs == 3'998'650);
    return true;
}

bool rippleRetime(const QString& input, const QTemporaryDir& dir)
{
    constexpr int fps = 60;
    const EditFrameGrid grid{fps};
    bool exact = true;
    for (int mode : {0, 1, 2}) {
        auto p = rippleFixture(input, fps);
        auto clip = p.clips.first();
        clip.audioLink.clear();
        clip.volume = 0.; // The optional pitch stretcher is independent of picture phase.
        if (mode == 0) clip.speed = .5;
        if (mode == 1) clip.velocity = {{100, 1.}, {420, .6}, {700, .85}, {1100, 1.}};
        clip.timelineStartMs = 17;
        const auto advanced = qRound64(clip.localTimeForSource(245));
        trimClip(clip, 245, clip.endMs, clip.timelineStartMs + advanced);
        p.clips = {clip};
        CHECK_RIPPLE(clip.sampleOffsetMs == advanced);
        const auto path = [&](const QString& label) {
            return dir.filePath(QString("retime-%1-%2.mp4").arg(mode).arg(label));
        };
        const auto first = grid.index(clip.timelineStartMs), last = grid.index(clip.timelineEndMs());
        const auto point = first + 21;
        QByteArray uncut;
        CHECK_RIPPLE(decode(p, path("uncut"), uncut) && uncut.size() == last * bytes);
        for (auto side : {RippleEdge::Head, RippleEdge::Tail}) {
            auto edit = p;
            const auto r = rippleToPlayhead(edit, {0}, 0, grid.time(point), side);
            CHECK_RIPPLE(r);
            QByteArray after;
            const auto name = side == RippleEdge::Head ? "Q" : "W";
            CHECK_RIPPLE(decode(edit, path(name), after) && after.size() == (last - r.frames) * bytes);
            int different = 0;
            for (qint64 frame = first; frame < last - r.frames; ++frame) {
                const auto old = frame + (side == RippleEdge::Head ? r.frames : 0);
                for (int bit = 0; bit < 8; ++bit) {
                    const int at = width * 30 + 24 * bit + 12;
                    if (qAbs(uchar(after.at(frame * bytes + at)) - uchar(uncut.at(old * bytes + at))) > 90) {
                        ++different;
                        break;
                    }
                }
            }
            std::fprintf(stderr, "%s speed map %d, %d retained, %d different source frames, source in %lld ms\n",
                         name, mode, int(last - first - r.frames), different,
                         static_cast<long long>(edit.clips.first().startMs));
            exact &= different == 0;
        }
    }
    return exact;
}

bool rippleDecode(const QString& input, int fps, const QTemporaryDir& dir)
{
    const auto path = [&](const QString& label) { return dir.filePath(QString("ripple-%1-%2.mp4").arg(fps).arg(label)); };
    const auto audio = [&](const QString& label, QByteArray& pcm) {
        const auto file = path(label);
        if (const auto dest = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !dest.isEmpty())
            QFile::copy(file, QDir(dest).filePath(QFileInfo(file).fileName()));
        return tool({"-i", file, "-map", "0:a:0", "-ac", "2", "-ar", "48000", "-f", "s16le", "-"}, &pcm);
    };
    const auto frames = fps * 3 / 2;
    const auto fixture = rippleFixture(input, fps);
    QByteArray picture, pulses;
    CHECK_RIPPLE(decode(fixture, path("uncut"), picture) && audio("uncut", pulses));
    CHECK_RIPPLE(picture.size() == frames * bytes);
    const auto code = [](const QByteArray& image, int frame) {
        int value = 0;
        for (int bit = 0; bit < 8; ++bit)
            if (uchar(image.at(frame * bytes + width * 30 + 24 * bit + 12)) > 128) value |= (1 << bit);
        return value;
    };
    CHECK_RIPPLE(code(picture, 0) != code(picture, 2));
    const auto level = [](const QByteArray& data, int at, int channel) {
        double sum = 0;
        if (at < 96 || (at + 96) * 4 > data.size()) return -1.;
        for (int i = at - 96; i < at + 96; ++i) {
            const auto v = qFromLittleEndian<qint16>(data.constData() + i * 4 + channel * 2) / 32768.;
            sum += v * v;
        }
        return std::sqrt(sum / 192.);
    };
    const int point = qRound(fps * .37);
    for (const auto side : {RippleEdge::Head, RippleEdge::Tail}) {
        auto p = fixture;
        const auto r = rippleToPlayhead(p, {2}, 0, EditFrameGrid{fps}.time(point), side);
        CHECK_RIPPLE(r && r.channels == 2 && r.shifted == 2);
        auto label = side == RippleEdge::Head ? "Q" : "W";
        QString reason;
        EditProject reopened;
        const auto stored = path(label) + ".cazyai";
        CHECK_RIPPLE(p.save(stored, reason) && EditProject::load(stored, reopened, reason) && reopened == p);
        QByteArray video, pcm;
        CHECK_RIPPLE(decode(reopened, path(label), video) && audio(label, pcm));
        CHECK_RIPPLE(video.size() == (frames - r.frames) * bytes);
        int misses = 0, sounding = 0;
        double peakDelta = 0;
        for (int i = 0; i < frames - r.frames; ++i) {
            const int old = side == RippleEdge::Head || i >= point ? i + int(r.frames) : i;
            if (code(video, i) != code(picture, old)) ++misses;
            for (int c : {0, 1}) {
                const auto after = level(pcm, (2 * i + 1) * 24000 / fps, c);
                const auto prior = level(pulses, (2 * old + 1) * 24000 / fps, c);
                CHECK_RIPPLE(prior >= 0. && after >= 0.);
                if (prior > .03) ++sounding;
                peakDelta = qMax(peakDelta, qAbs(prior - after));
            }
        }
        std::fprintf(stderr, "%s %d fps, %d retained, %d incorrect frame codes, %d pulse windows, RMS error %.6f\n",
                     label, fps, frames - int(r.frames), misses, sounding, peakDelta);
        CHECK_RIPPLE(!misses && sounding > 0 && peakDelta < .015);
    }
    return true;
}
#undef CHECK_RIPPLE
}

int verifyRippleTrim()
{
    const bool safe = rippleSafety();
    const bool clocks = rippleClocks();
    if (!safe || !clocks || !rippleLoad()) return 1;
    if (VideoExport::ffmpegExecutable().isEmpty()) return 77;
    QTemporaryDir dir;
    const auto input = dir.filePath("ripple.mkv");
    if (!dir.isValid() || !tool({"-f", "lavfi", "-i", "nullsrc=size=192x108:r=120:d=1.2,"
        "geq=lum='if(bitand(N,pow(2,floor(X/24))),215,45)':cb=128:cr=128", "-f", "lavfi", "-i",
        "aevalsrc='0.2*sin(2*PI*1000*t)*(between(t,0.24,0.32)+between(t,0.70,0.77))|"
        "0.2*sin(2*PI*1500*t)*(between(t,0.36,0.43)+between(t,0.84,0.91))':s=48000:d=1.2",
        "-c:v", "ffv1", "-threads:v", "1", "-c:a", "pcm_s16le", input})) return 2;
    bool ok = true;
    for (int fps : {24, 30, 60, 120}) ok &= rippleDecode(input, fps, dir);
    ok &= rippleRetime(input, dir);
    return ok ? 0 : 3;
}

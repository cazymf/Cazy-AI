#include "clip_inspector.h"

#include <QApplication>
#include <QDoubleSpinBox>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>

#include <cmath>
#include <cstdio>

namespace {
int failures = 0;

void check(bool condition, const char* description)
{
    if (!condition) {
        std::fprintf(stderr, "FAILED %s\n", description);
        ++failures;
    }
}

void checkTimelineAndExport(const QList<VelocityKey>& keys, qint64 seek)
{
    const double base = velocityPosition(keys, 1., seek);
    double previous = -1;
    for (int i = 0; i < 250; ++i) {
        const auto source = seek + i * 10;
        const double position = velocityPosition(keys, 1., source);
        if (position - base <= previous || std::abs(velocitySource(keys, 1., position) - source) > 1e-5) {
            check(false, "source and timeline positions round trip across all ramp segments");
            return;
        }
        previous = position - base;
    }
    const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
    if (ffmpeg.isEmpty()) {
        std::fprintf(stderr, "FFmpeg unavailable, skipping export timestamp comparison.\n");
        return;
    }
    // Inspect raw timestamps before output FPS conversion can hide rounding
    // errors or negative timestamps at the start of a trimmed export.
    QProcess process;
    process.start(ffmpeg, {"-v", "error", "-nostdin", "-f", "lavfi", "-i", "testsrc2=s=32x32:r=100:d=2.5",
        "-vf", "settb=AVTB," + velocityFilter(keys, seek), "-fps_mode", "passthrough", "-enc_time_base", "1:1000000",
        "-f", "framecrc", "-"});
    if (!process.waitForFinished(15000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        std::fprintf(stderr, "%s\n", process.readAllStandardError().constData());
        check(false, "FFmpeg accepts the exported curve");
        return;
    }
    int count = 0;
    double worst = 0;
    for (const auto& line : process.readAllStandardOutput().split('\n')) {
        if (!line.startsWith("0,")) continue;
        bool ok = false;
        const auto pts = line.split(',').value(2).trimmed().toLongLong(&ok);
        check(ok, "parse frame timestamp");
        const auto expected = (velocityPosition(keys, 1., seek + count * 10) - base) * 1000.;
        worst = qMax(worst, std::abs(expected - pts));
        ++count;
    }
    std::printf("Velocity comparison, %lld keys, %d frames, worst error %.3f microseconds\n",
                static_cast<long long>(keys.size()), count, worst);
    check(count == 250 && worst <= 1.01, "FFmpeg timestamps match the editor within one microsecond");
}

void checkInspector()
{
    ClipInspector inspector;
    auto* add = inspector.findChild<QPushButton*>("addTransformKeyframe");
    auto* in = inspector.findChild<QDoubleSpinBox*>("sourceIn");
    auto* out = inspector.findChild<QDoubleSpinBox*>("sourceOut");
    auto* speed = inspector.findChild<QDoubleSpinBox*>("clipSpeed");
    auto* ramp = inspector.findChild<QPushButton*>("clipSpeedRamp");
    QPushButton* apply = nullptr;
    for (auto* button : inspector.findChildren<QPushButton*>())
        if (button->property("primary").toBool()) apply = button;
    if (!add || !in || !out || !speed || !apply || !ramp) {
        check(false, "inspector controls exist");
        return;
    }
    int applied = 0;
    EditClip result;
    QObject::connect(&inspector, &ClipInspector::settingsApplied, [&](const EditClip& edit) {
        ++applied;
        result = edit;
    });
    int rampRequests = 0;
    QObject::connect(&inspector, &ClipInspector::speedRampRequested, [&] { ++rampRequests; });

    EditClip clip;
    clip.path = "fixture.mp4";
    clip.startMs = 500;
    clip.endMs = 1500;
    clip.sourceDurationMs = 2000;
    clip.velocity = {{500, .2}, {700, .2}, {800, 1}, {1500, 1}};
    check(clip.durationMs() == 1901, "20% hold, ramp to 100% and normal tail");
    inspector.setClip(clip, clip.sourceDurationMs);
    ramp->click();
    check(!ramp->isHidden() && rampRequests == 1 && applied == 0, "open the current ramp without applying settings");
    inspector.setLocalPlayhead(1800);
    check(!speed->isEnabled() && add->isEnabled(), "a slowed tail accepts a transform key");
    add->click();
    ramp->click();
    check(rampRequests == 1 && applied == 0, "opening a ramp preserves unapplied transform edits");
    apply->click();
    check(applied == 1 && result.keyframes.size() == 1 && result.keyframes.first().timeMs == 1800
        && result.velocity == clip.velocity, "key time survives applying a trimmed ramp");

    inspector.setClip(clip, clip.sourceDurationMs);
    in->setValue(.7);
    ramp->click();
    check(rampRequests == 1 && in->value() == .7, "speed editor does not discard pending trims");
    inspector.setLocalPlayhead(900);
    check(add->isEnabled(), "pending trim retains the last millisecond of the ramp");
    inspector.setLocalPlayhead(901);
    check(!add->isEnabled(), "ramp end is exclusive");
    in->setValue(.5);
    out->setValue(.7);
    inspector.setLocalPlayhead(999);
    check(add->isEnabled(), "pending out point uses source time");
    inspector.setLocalPlayhead(-1);
    check(!add->isEnabled(), "no key before clip");

    clip.velocity = {{500, 2}, {1500, 2}};
    inspector.setClip(clip, clip.sourceDurationMs);
    inspector.setLocalPlayhead(500);
    check(!add->isEnabled(), "a fast ramp rejects keys past its actual end");
    inspector.setLocalPlayhead(499);
    check(add->isEnabled(), "last millisecond before a fast cut remains editable");

    clip.velocity.clear();
    clip.speed = .4004;
    clip.pan = -.21025;
    clip.volume = 1.27525;
    clip.maskWidth = .712345;
    clip.saturation = 1.23456;
    inspector.setClip(clip, clip.sourceDurationMs);
    inspector.setLocalPlayhead(clip.durationMs());
    check(!add->isEnabled(), "duration respects the full precision of the source rate");
    applied = 0;
    apply->click();
    check(applied == 1 && result == clip, "inspector round trip preserves untouched numeric precision and gain");
    ramp->click();
    check(rampRequests == 2, "display rounding must not block the speed editor");
    speed->setValue(.25);
    apply->click();
    clip.speed = .25;
    check(applied == 2 && result == clip, "a speed edit preserves unrelated settings");

    clip.cropLeft = .55;
    clip.cropRight = .4;
    inspector.setClip(clip, clip.sourceDurationMs);
    applied = 0;
    apply->click();
    check(applied == 1 && result == clip, "project-valid 95% combined crop remains editable");

    EditClip longClip;
    longClip.path = "long.mp4";
    longClip.sourceDurationMs = longClip.endMs = 20'000'000;
    longClip.velocity = {{0, .2}, {longClip.endMs, .2}};
    longClip.fadeInMs = longClip.audioFadeInMs = 90'000'000;
    inspector.setClip(longClip, longClip.sourceDurationMs);
    applied = 0;
    apply->click();
    check(applied == 1 && result == longClip && inspector.canEditSpeedRamp(),
        "fades may exceed the source duration limit on a slowed timeline");

    clip = {};
    clip.path = "fixture.mp4";
    clip.sourceDurationMs = clip.endMs = 1000;
    clip.keyframes = {{0, {}, {0, .32}}, {1000, {1}}};
    inspector.setClip(clip, clip.sourceDurationMs);
    inspector.setLocalPlayhead(400);
    add->click();
    add->click();
    applied = 0;
    apply->click();
    check(applied == 1 && result.keyframes.size() == 3, "inserting twice at one time selects the existing key");
    if (result.keyframes.size() == 3) {
        double worst = 0;
        for (int t = 0; t <= 1000; ++t) {
            const int i = t < 400 ? 0 : 1;
            const auto& a = result.keyframes.at(i);
            const auto& b = result.keyframes.at(i + 1);
            const double w = a.ease.value(double(t - a.timeMs) / (b.timeMs - a.timeMs));
            const double x = std::lerp(a.transform.x, b.transform.x, w);
            worst = qMax(worst, std::abs(x - clip.keyframes.first().ease.value(t / 1000.)));
        }
        check(worst < 1e-10, "inserting a transform key preserves the existing easing on both sides");
    }

    inspector.setClip(clip, clip.sourceDurationMs);
    applied = 0;
    speed->setValue(2.);
    apply->click();
    check(applied == 1 && result.speed == 2. && result.keyframes == clip.keyframes,
        "existing key times reach the editor for a constant speed remap");
    in->setValue(.1);
    apply->click();
    check(applied == 2 && result.keyframes == clip.keyframes, "a trim passes original keys to the editor for remapping");
    inspector.setClip(clip, clip.sourceDurationMs);
    inspector.setLocalPlayhead(750);
    add->click();
    speed->setValue(2.);
    apply->click();
    check(applied == 2, "a newly inserted key past the sped-up end is rejected");

    EditClip title;
    title.endMs = 2000;
    title.title = QString(320, QLatin1Char('T'));
    inspector.setClip(title, 0);
    check(ramp->isHidden() && !inspector.canEditSpeedRamp(), "titles cannot open a speed ramp");
    applied = 0;
    apply->click();
    check(applied == 1 && result == title, "an unrelated inspector edit does not truncate an existing title");
    title.keyframes = {{1500, {}}};
    inspector.setClip(title, 0);
    speed->setValue(2.);
    apply->click();
    check(applied == 1, "titles do not use the media remapper for out-of-range keys");
    inspector.clear();
    check(!inspector.canEditSpeedRamp() && !add->isEnabled(), "clearing a selection disables editing");
}
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    checkInspector();
    QList<VelocityKey> keys;
    constexpr double rates[] = {.1, .2, 1., 4., .2, .2, .8, 1.7};
    for (int i = 0; i < 24; ++i) keys.append({7'200'400 + 100 * i, rates[i % 8]});
    checkTimelineAndExport(keys, 7'200'340);
    checkTimelineAndExport({{0, .2}, {86'400'000, .200000011}}, 21'601'234);
    checkTimelineAndExport({{0, 4.}, {86'400'000, 3.99999998}}, 21'601'234);
    return failures ? 1 : 0;
}

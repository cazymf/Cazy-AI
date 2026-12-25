#include "clip_inspector.h"

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTimer>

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

void checkResets()
{
    ClipInspector panel;
    const auto button = [&](const char* name) { return panel.findChild<QPushButton*>(name); };
    auto* resetMotion = button("resetMotion");
    auto* resetAll = button("resetAllClipSettings");
    auto* revert = button("revertClipSettings");
    auto* scale = panel.findChild<QDoubleSpinBox*>("clipScale");
    auto* keyScale = panel.findChild<QDoubleSpinBox*>("keyframeScale");
    auto* speed = panel.findChild<QDoubleSpinBox*>("clipSpeed");
    auto* keys = panel.findChild<QComboBox*>("transformKeyframes");
    auto* color = panel.findChild<QLineEdit*>("titleColor");
    auto* heading = panel.findChild<QLabel*>("clipTimingSummary");
    for (const auto* name : {"resetClip", "resetAudio", "resetVisual", "resetMotion", "resetAllClipSettings",
             "resetTiming", "resetTitleAppearance", "resetMix", "resetAudioFades", "resetCompositing", "resetCrop",
             "resetColor", "resetEffects", "resetCurrentKey", "revertClipSettings", "applyClipSettings",
             "addTransformKeyframe", "removeTransformKey"}) {
        if (!button(name)) { check(false, name); return; }
    }
    if (!scale || !keyScale || !speed || !keys || !color || !heading) {
        check(false, "inspector reset fields exist");
        return;
    }
    int previews = 0, applied = 0;
    EditClip seen;
    QObject::connect(&panel, &ClipInspector::previewChanged, [&] {
        ++previews;
        check(panel.readDraft(seen, false), "preview event has a complete draft");
    });
    QObject::connect(&panel, &ClipInspector::settingsApplied, [&](const EditClip&) { ++applied; });
    const auto confirm = [&](QPushButton* action, bool accept, const QString& warning) {
        bool prompted = false;
        QObject lifetime;
        QTimer::singleShot(0, &lifetime, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            prompted = box->objectName() == "confirmInspectorReset" && box->informativeText().contains(warning)
                && box->defaultButton() == box->button(QMessageBox::Cancel);
            for (auto* choice : box->buttons()) {
                if (accept ? box->buttonRole(choice) == QMessageBox::AcceptRole
                           : box->standardButton(choice) == QMessageBox::Cancel) {
                    choice->click();
                    return;
                }
            }
            box->reject();
        });
        action->click();
        check(prompted, "removal is explicit and Cancel is the default");
    };
    EditClip plain;
    plain.path = "clip.mp4";
    plain.startMs = 500;
    plain.endMs = 2500;
    plain.sourceDurationMs = 8000;
    plain.timelineStartMs = 2600;
    plain.audioLink = "shared";
    panel.setClip(plain, plain.sourceDurationMs);
    panel.setLocalPlayhead(500);
    check(!resetAll->isEnabled() && !resetMotion->isEnabled() && previews == 0, "clean inspector has no reset or preview");
    scale->setValue(110);
    scale->setValue(145);
    check(previews == 2 && seen.transform.scale == 1.45, "repeated scale edits preview while still pending");
    scale->setValue(100);
    check(previews == 3 && seen == plain && !panel.hasDraft(), "return to the starting scale also previews");
    button("addTransformKeyframe")->click();
    button("addTransformKeyframe")->click();
    check(previews == 4 && seen.keyframes.size() == 1, "add one key, selecting it is silent");
    keyScale->setValue(135);
    button("removeTransformKey")->click();
    check(previews == 6 && seen == plain && !panel.hasDraft(), "remove restores base placement");

    auto clip = plain;
    clip.transform = {.65, -.3, 1.00004, 28., .8};
    clip.volume = .82015;
    clip.pan = -.3452;
    clip.audioFadeInMs = 200;
    clip.audioInFade = {200, 0, true};
    clip.audioFadeOutMs = 450;
    clip.audioGainKeys = {{1000, .7}};
    clip.fadeInMs = 150;
    clip.mask = MaskShape::Rectangle;
    clip.maskWidth = .72314;
    clip.blend = BlendMode::Screen;
    clip.cropLeft = .21;
    clip.brightness = -.1;
    clip.saturation = 1.00001;
    clip.effect = ClipEffect::Sharpen;
    clip.motionBlurFrames = 5;
    clip.creativeEffects = {{"blur.gaussian", 5}};
    panel.setClip(clip, clip.sourceDurationMs);
    resetMotion->click();
    auto expected = clip;
    expected.transform = {};
    check(previews == 7 && panel.hasDraft() && seen == expected && !resetMotion->isEnabled(),
          "reset motion to exact defaults without touching visual, timing or mix");
    button("resetCrop")->click();
    expected.cropLeft = 0.;
    check(previews == 8 && seen == expected, "reset crop leaves masks and colors alone");
    button("resetVisual")->click();
    expected.fadeInMs = 0;
    expected.mask = MaskShape::None;
    expected.maskWidth = 1.;
    expected.blend = BlendMode::Normal;
    expected.brightness = 0.;
    expected.saturation = 1.;
    expected.effect = ClipEffect::None;
    expected.motionBlurFrames = 1;
    check(previews == 9 && seen == expected, "reset visual restores exact defaults and preserves separate FX");
    button("resetAudio")->click();
    expected.volume = 1.;
    expected.pan = 0.;
    expected.audioFadeOutMs = 0;
    EditClip draft;
    check(previews == 9 && panel.readDraft(draft, false) && draft == expected,
          "reset audio retains transition anchors and gain keys without rendering video");
    revert->click();
    check(previews == 10 && seen == clip && !panel.hasDraft(), "revert restores the exact saved clip");

    clip.velocity = {{500, .5}, {2500, .5}};
    clip.motionInterpolation = clip.rifeInterpolation = true;
    clip.velocityShutter = 150;
    clip.keyframes = {{0, {0., .1, .9}, {.1, .5}}, {3000, {.5, .1, 1.42}, {.2, .7}}};
    panel.setClip(clip, clip.sourceDurationMs);
    keys->setCurrentIndex(1);
    check(previews == 10 && !speed->isEnabled(), "loading and navigating authored keys never previews");
    button("resetCurrentKey")->click();
    auto selected = clip;
    selected.keyframes[1].transform = {};
    check(previews == 11 && seen == selected, "reset current key preserves easing, timing and other keys");
    confirm(resetMotion, false, "2 transform keys");
    check(previews == 11 && panel.readDraft(draft, false) && draft == selected, "cancel retains the earlier draft");
    confirm(resetMotion, true, "2 transform keys");
    selected.keyframes.clear();
    selected.transform = {};
    check(previews == 12 && seen == selected && keys->count() == 0, "remove keys and reset motion together");
    revert->click();
    confirm(button("resetClip"), true, "speed curve");
    selected = clip;
    selected.velocity.clear();
    selected.motionInterpolation = selected.rifeInterpolation = false;
    selected.velocityShutter = 0;
    check(previews == 14 && seen == selected && speed->isEnabled() && heading->text().contains("Native frames"),
          "reset timing preserves keys for the project remapper, enables constant speed and refreshes summary");
    panel.setLocalPlayhead(2100);
    check(!button("addTransformKeyframe")->isEnabled(), "restored duration governs key placement");
    revert->click();
    confirm(resetAll, true, "speed curve");
    check(previews == 16 && seen == expected && applied == 0, "reset all is one previewable unapplied draft");
    button("applyClipSettings")->click();
    check(applied == 1 && panel.editing(clip), "only applying publishes the draft");

    EditClip title;
    title.title = "Keep these words";
    title.endMs = 1800;
    title.titleColor = "#f68a1b";
    title.titleSize = 132;
    title.titleStyle.family = "Custom";
    panel.setClip(title, 0);
    color->setText("#12");
    check(previews == 16 && !panel.readDraft(draft, false), "partial input never produces a broken picture");
    button("resetTitleAppearance")->click();
    title.titleColor = EditClip{}.titleColor;
    title.titleSize = EditClip{}.titleSize;
    check(previews == 17 && seen == title, "restore title color and size without losing authored text or font");
    panel.clear();
    check(!resetAll->isEnabled() && previews == 17, "clearing selection does not trigger a preview");

    const auto resetValue = [&](QDoubleSpinBox* field) {
        for (auto* label : panel.findChildren<QLabel*>()) {
            if (label->buddy() != field) continue;
            QMouseEvent event(QEvent::MouseButtonDblClick, QPointF(3, 3), QPointF(3, 3),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(label, &event);
            return;
        }
        check(false, "numeric field has a reset label");
    };
    clip.keyframes.clear();
    panel.setClip(clip, clip.sourceDurationMs);
    resetValue(scale);
    clip.transform.scale = 1.;
    check(previews == 18 && seen == clip, "reset a rounded 100% scale alone at full precision");
    auto* in = panel.findChild<QDoubleSpinBox*>("sourceIn");
    in->setValue(.7);
    resetValue(in);
    check(previews == 20 && seen == clip, "restoring the saved in point keeps speed points and other edits");
    panel.setLocalPlayhead(0);
    button("addTransformKeyframe")->click();
    keyScale->setValue(165);
    resetValue(keyScale);
    check(previews == 23 && seen.keyframes.size() == 1 && seen.keyframes[0].transform == clip.transform,
          "double-click resets only the selected key's scale");
}
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    checkInspector();
    checkResets();
    QList<VelocityKey> keys;
    constexpr double rates[] = {.1, .2, 1., 4., .2, .2, .8, 1.7};
    for (int i = 0; i < 24; ++i) keys.append({7'200'400 + 100 * i, rates[i % 8]});
    checkTimelineAndExport(keys, 7'200'340);
    checkTimelineAndExport({{0, .2}, {86'400'000, .200000011}}, 21'601'234);
    checkTimelineAndExport({{0, 4.}, {86'400'000, 3.99999998}}, 21'601'234);
    return failures ? 1 : 0;
}

#include "creative_tools.h"
#include "catalog_search.h"
#include "edit_commands.h"
#include "local_edit_planner.h"
#include "retime.h"
#include "speed_ramp.h"
#include "timeline_index.h"
#include "video_export.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <cmath>
#include <cstdio>

#define CHECK_EDIT(value) do { if (!(value)) { \
    std::fprintf(stderr, "Retiming regression at %d: %s\n", __LINE__, #value); return 1; \
} } while (false)

static int verifyTimelineIndex()
{
    EditClip clip;
    clip.path = "cuts.mp4";
    clip.audioLink = QString(32, 'a');
    clip.endMs = 1000;
    clip.sourceDurationMs = 2000;
    EditProject ambiguous;
    ambiguous.clips = QList<EditClip>(10, clip);
    ambiguous.clips[2].track = -1;
    ambiguous.clips[3].track = -2;
    for (int i = 4; i <= 8; ++i) ambiguous.clips[i].track = -1;
    ambiguous.clips[4].audioUnlinked = true;
    ambiguous.clips[5].path = "CUTS.mp4";
    ambiguous.clips[6].startMs = 100;
    ambiguous.clips[7].endMs = 900;
    ambiguous.clips[8].timelineStartMs = 1000;
    ambiguous.clips[9].timelineStartMs = 1000;
    TimelineIndex snapshot(ambiguous);
    for (int i = -1; i <= ambiguous.clips.size(); ++i) {
        CHECK_EDIT(snapshot.group(i) == linkedClipGroup(ambiguous, i));
        CHECK_EDIT(snapshot.preceding(i) == precedingClip(ambiguous, i));
    }
    CHECK_EDIT(snapshot.group(0) == QList<int>({0, 2, 3}) && snapshot.preceding(9) == 0);
    // Expanding clip 0 must not select clip 1 indirectly via shared audio.
    CHECK_EDIT(expandedClipSelection(ambiguous, {0, 9, -1, 99}, 1) == QList<int>({9, 8, 3, 2, 0}));
    CHECK_EDIT(expandedClipSelection(ambiguous, {-1, 99}, 2) == QList<int>({2, 1, 0}));
    ambiguous.clips[2].audioUnlinked = true;
    CHECK_EDIT(snapshot.group(0) == QList<int>({0, 2, 3}));
    CHECK_EDIT(expandedClipSelection(ambiguous, {0, 9}, -1) == QList<int>({9, 8, 3, 0}));

    // A short, non-overlapping interval must not hide the earlier long clip.
    EditProject layers;
    clip.audioLink.clear();
    clip.sourceDurationMs = clip.endMs = 4000;
    layers.clips.append(clip);
    clip.timelineStartMs = 1000;
    clip.endMs = 200;
    layers.clips.append(clip);
    clip.timelineStartMs = 2000;
    clip.endMs = 400;
    layers.clips.append(clip);
    const auto untouched = layers;
    QString error;
    CHECK_EDIT(!retimeClip(layers, 2, .5, {}, 2000, FollowMode::RequireSpace, error) && layers == untouched);
    CHECK_EDIT(retimeClip(layers, 2, 2., {}, 2000, FollowMode::RequireSpace, error));

    constexpr int pairs = 4000;
    EditProject cuts;
    QSet<int> videoOnly;
    clip.audioLink = QString(32, 'a');
    clip.sourceDurationMs = pairs * 1000;
    cuts.clips.reserve(2 * pairs);
    for (int i = 0; i < pairs; ++i) {
        videoOnly.insert(2 * i);
        clip.startMs = clip.timelineStartMs = i * 1000;
        clip.endMs = clip.startMs + 1000;
        clip.track = 0;
        cuts.clips.append(clip);
        clip.track = -1;
        cuts.clips.append(clip);
    }
    const auto all = expandedClipSelection(cuts, videoOnly, 0);
    CHECK_EDIT(all.size() == 2 * pairs);
    for (int i = 0; i < all.size(); ++i) CHECK_EDIT(all.at(i) == all.size() - 1 - i);
    CHECK_EDIT(retimeClip(cuts, 0, .5, {}, 0, FollowMode::RippleTrack, error));
    int focus = 2;
    CHECK_EDIT(editTransition(cuts, focus, 2, {"fade", 200}, error));
    CHECK_EDIT(cuts.clips[2].timelineStartMs == 1800 && cuts.clips[1].audioOutFade.fromTransition);
    removeTimelineClips(cuts, {2, 3}, true);
    CHECK_EDIT(!cuts.clips[1].audioOutFade.fromTransition && cuts.durationMs() == pairs * 1000);
    for (int i = 2; i < cuts.clips.size(); i += 2) {
        const auto& video = cuts.clips.at(i);
        const auto& audio = cuts.clips.at(i + 1);
        CHECK_EDIT(video.timelineStartMs == video.startMs && audio.timelineStartMs == video.startMs);
    }
    return 0;
}

static int verifyRampSelection()
{
    EditProject p;
    EditClip clip;
    clip.path = "keys.mp4";
    clip.startMs = 200;
    clip.endMs = clip.sourceDurationMs = 1200;
    clip.velocity = {{200, 1.}, {700, .2}, {1200, 1.}};
    p.clips = {clip};
    const auto tryDelete = [](SpeedRampDialog& dialog) {
        auto* graph = dialog.findChild<QWidget*>("speedGraph");
        if (!graph) return false;
        QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
        QApplication::sendEvent(graph, &event);
        return true;
    };
    // Opening between keys must not relocate or delete the nearest point.
    SpeedRampDialog between(p, 0, 150, false);
    auto* rate = between.findChild<QDoubleSpinBox*>("rampRate");
    CHECK_EDIT(rate && !rate->isEnabled() && tryDelete(between) && between.resultProject() == p);
    auto* add = between.findChild<QPushButton*>("rampKeyHere");
    CHECK_EDIT(add);
    add->click();
    CHECK_EDIT(rate->isEnabled());
    rate->setValue(35.);
    auto keys = between.resultProject().clips[0].velocity;
    CHECK_EDIT(keys.size() == 4 && keys[1].sourceMs == qRound64(clip.sourceForLocalTime(150)) && keys[1].rate == .35);
    keys.removeAt(1);
    CHECK_EDIT(keys == clip.velocity);
    CHECK_EDIT(tryDelete(between) && between.resultProject() == p);
    // A split can leave the nearest key outside this trim, invisible on the graph.
    p.clips[0].startMs = 320;
    SpeedRampDialog trimmed(p, 0, 0, false);
    CHECK_EDIT(tryDelete(trimmed) && trimmed.resultProject() == p);
    p.clips[0].sourceDurationMs = 1400;
    p.clips[0].endMs = 950;
    p.clips[0].velocity.append({1300, .7});
    SpeedRampDialog exact(p, 0, qRound64(p.clips[0].localTimeForSource(700)), false);
    CHECK_EDIT(tryDelete(exact));
    auto expected = p.clips[0].velocity;
    expected.removeAt(1);
    CHECK_EDIT(exact.resultProject().clips[0].velocity == expected);
    // After removing the only visible point, the next key is beyond the out point.
    CHECK_EDIT(tryDelete(exact) && exact.resultProject().clips[0].velocity == expected);
    return 0;
}

static int verifySourceStepClock()
{
    for (int fps : {60, 24, 25, 30, 50, 120}) {
        EditProject edit;
        edit.canvas.fps = fps;
        EditClip clip;
        clip.path = "source-step.mp4";
        clip.startMs = 203;
        clip.endMs = clip.sourceDurationMs = 4203;
        clip.velocity = {{203, 1.}, {1203, 1.}, {4203, 1.}};
        edit.clips = {clip};
        SpeedRampDialog dialog(edit, 0, 1000, false);
        auto* graph = dialog.findChild<QWidget*>("speedGraph");
        auto* time = dialog.findChild<QDoubleSpinBox*>("rampTime");
        CHECK_EDIT(graph && time && time->value() == 1.203);
        const auto step = [&](int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            QKeyEvent press(QEvent::KeyPress, key, modifiers);
            QApplication::sendEvent(graph, &press);
        };
        for (int i = 0; i < fps; ++i) step(Qt::Key_Right);
        if (time->value() != 2.203)
            std::fprintf(stderr, "%d frame steps ended at %.3f instead of 2.203 s\n", fps, time->value());
        CHECK_EDIT(time->value() == 2.203);
        for (int i = 0; i < fps; ++i) step(Qt::Key_Left);
        CHECK_EDIT(dialog.resultProject() == edit);
        step(Qt::Key_Right, Qt::ShiftModifier);
        CHECK_EDIT(time->value() == 1.204);
        for (int i = 0; i < fps; ++i) time->stepUp();
        CHECK_EDIT(time->value() == 2.204);
        for (int i = 0; i < fps; ++i) time->stepDown();
        CHECK_EDIT(time->value() == 1.204);
    }
    return 0;
}

static int verifySectionMath()
{
    EditClip clip;
    clip.path = "section.mp4";
    clip.startMs = 250;
    clip.endMs = 3600;
    clip.sourceDurationMs = 4300;
    clip.velocity = {{0, .7}, {490, .83}, {1000, 1.25}, {1850, 1.6},
                     {2250, .18}, {3300, 1.6}, {4250, 1.}};
    const auto original = clip;
    QString error;
    QList<VelocityKey> next;
    const SpeedSection section{1250, 1750, 180, .2};
    CHECK_EDIT(insertSpeedSection(clip, section, next, error) && error.isEmpty());
    CHECK_EDIT(clip == original && next.size() <= 24 && next.first() == clip.velocity.first()
               && next.last() == clip.velocity.last());
    auto revised = clip;
    revised.velocity = next;
    CHECK_EDIT(qAbs(revised.sourceSpan(1250, 1750) - 2500.) < .0001);
    for (int t = 0; t <= clip.sourceDurationMs; ++t) {
        if (t > 1070 && t < 1930) continue;
        const auto before = sourceRateAt(clip.velocity, clip.speed, t);
        const auto after = sourceRateAt(next, revised.speed, t);
        CHECK_EDIT(qAbs(before - after) < 1.e-10);
    }
    // A second local slow section must keep the first plateau and any hidden trim keys.
    QList<VelocityKey> second;
    CHECK_EDIT(insertSpeedSection(revised, {2650, 2850, 120, .35}, second, error));
    CHECK_EDIT(sourceRateAt(second, 1., 2700) == .35 && sourceRateAt(second, 1., 1550) == .2);
    CHECK_EDIT(second.first() == original.velocity.first() && second.last() == original.velocity.last());
    auto crowded = clip;
    crowded.velocity.clear();
    for (int i = 0; i < 24; ++i) crowded.velocity.append({i * 20, 1.});
    auto untouched = next;
    CHECK_EDIT(!insertSpeedSection(crowded, section, next, error) && !error.isEmpty() && next == untouched);
    CHECK_EDIT(!insertSpeedSection(clip, {500, 499, 80, .2}, next, error) && next == untouched);
    CHECK_EDIT(!insertSpeedSection(clip, {50, 880, 150, .2}, next, error) && next == untouched);
    CHECK_EDIT(!insertSpeedSection(clip, {400, 500, 150, 4.1}, next, error) && next == untouched);
    auto badTrim = clip;
    badTrim.endMs = EditProject::maxMediaMs + 1;
    CHECK_EDIT(!insertSpeedSection(badTrim, section, next, error) && next == untouched);
    clip.velocity.clear();
    clip.speed = .65;
    CHECK_EDIT(insertSpeedSection(clip, {251, 3598, 220, .15}, next, error));
    CHECK_EDIT(next.size() == 5 && next.first().rate == .65 && next.last().rate == .65);
    CHECK_EDIT(insertSpeedSection(clip, {250, 3600, 1, .2}, next, error));
    CHECK_EDIT(next.size() == 2 && next.first().rate == .2 && next.last().rate == .2);
    return 0;
}

static int verifySelectionAndSectionUi(const EditProject& linked)
{
    auto mixed = linked;
    mixed.clips[0].motionInterpolation = true;
    mixed.clips[0].rifeInterpolation = true;
    mixed.clips[0].velocityShutter = 120;
    mixed.clips[2].motionInterpolation = true; // Unselected, adjacent video.
    mixed.clips[2].velocityShutter = 270;
    const QList<VelocityKey> keys{{500, 1.}, {1000, .2}, {1500, 1.}};
    mixed.clips[1].velocity = mixed.clips[4].velocity = keys;
    EditClip title;
    title.title = "Retain";
    title.track = 1;
    title.endMs = 600;
    mixed.clips.append(title);
    EditClip image = title;
    image.title.clear();
    image.path = "framing.PNG";
    mixed.clips.append(image);
    const auto selection = expandedClipSelection(mixed, {0, 4, 6, 7}, 6);
    FrameInterpolationDialog dialog(mixed, selection);
    auto* combo = dialog.findChild<QComboBox*>("frameMethod");
    auto* apply = dialog.findChild<QPushButton*>("applyFrameMethod");
    auto* skipped = dialog.findChild<QLabel*>("frameSkipped");
    CHECK_EDIT(combo && apply && skipped && combo->currentIndex() == -1 && !apply->isEnabled());
    CHECK_EDIT(skipped->text().contains("Audio 2") && skipped->text().contains("Stills 1")
               && skipped->text().contains("Titles 1"));
    CHECK_EDIT(dialog.resultProject() == mixed);
    combo->setCurrentIndex(2);
    if (combo->currentText().contains("Setup needed")) {
        CHECK_EDIT(!apply->isEnabled() && dialog.resultProject() == mixed);
    } else {
        auto withRife = mixed;
        withRife.clips[1].motionInterpolation = withRife.clips[1].rifeInterpolation = true;
        CHECK_EDIT(apply->isEnabled() && dialog.resultProject() == withRife);
    }
    combo->setCurrentIndex(1);
    auto expected = mixed;
    expected.clips[0].rifeInterpolation = false;
    expected.clips[1].motionInterpolation = true;
    CHECK_EDIT(apply->isEnabled() && dialog.resultProject() == expected);
    combo->setCurrentIndex(0);
    expected.clips[0].motionInterpolation = expected.clips[1].motionInterpolation = false;
    CHECK_EDIT(dialog.resultProject() == expected);
    dialog.reject();
    CHECK_EDIT(mixed.clips[0].rifeInterpolation && !mixed.clips[1].motionInterpolation);
    FrameInterpolationDialog none(mixed, {3, 6, 7});
    CHECK_EDIT(!none.findChild<QComboBox*>("frameMethod")->isEnabled()
               && !none.findChild<QPushButton*>("applyFrameMethod")->isEnabled());
    SpeedRampDialog ramp(linked, 4, 1500, true);
    auto* open = ramp.findChild<QPushButton*>("rampSection");
    CHECK_EDIT(open);
    bool confirmed = false;
    QTimer::singleShot(0, &ramp, [&] {
        auto* editor = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!editor) return;
        auto* in = editor->findChild<QDoubleSpinBox*>("sectionFrom");
        auto* out = editor->findChild<QDoubleSpinBox*>("sectionTo");
        auto* ease = editor->findChild<QSpinBox*>("sectionEase");
        auto* accept = editor->findChild<QPushButton*>("insertSection");
        auto* summary = editor->findChild<QLabel*>("sectionSummary");
        auto* flow = editor->findChild<QCheckBox*>("sectionFlow");
        if (!in || !out || !ease || !accept || !summary || !flow) { editor->reject(); return; }
        in->setValue(.75);
        out->setValue(.6);
        if (accept->isEnabled()) { editor->reject(); return; }
        out->setValue(1.25);
        ease->setValue(150);
        confirmed = accept->isEnabled() && flow->isChecked() && summary->text().contains("2.500 s");
        if (const auto dir = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !dir.isEmpty())
            editor->grab().save(QDir(dir).filePath("slow-section.png"));
        if (confirmed) accept->click();
        else editor->reject();
    });
    open->click();
    auto* commit = ramp.findChild<QPushButton*>("applyRamp");
    auto* ripple = ramp.findChild<QCheckBox*>("rampRipple");
    auto* flow = ramp.findChild<QCheckBox*>("rampInterpolation");
    auto* undo = ramp.findChild<QPushButton*>("rampUndo");
    auto* redo = ramp.findChild<QPushButton*>("rampRedo");
    CHECK_EDIT(confirmed && commit && ripple && flow && undo && redo && flow->isChecked());
    CHECK_EDIT(!commit->isEnabled()); // Next video touches this clip.
    undo->click();
    CHECK_EDIT(!flow->isChecked() && ramp.resultProject() == linked && !undo->isEnabled());
    redo->click();
    ripple->setChecked(true);
    const auto changed = ramp.resultProject();
    CHECK_EDIT(commit->isEnabled() && changed.clips[1].motionInterpolation
               && !changed.clips[4].motionInterpolation && changed.clips[1].velocity == changed.clips[4].velocity);
    CHECK_EDIT(qAbs(changed.clips[1].sourceSpan(750, 1250) - 2500.) < .0001);
    CHECK_EDIT(changed.clips[2].timelineStartMs == changed.clips[1].timelineEndMs()
               && changed.clips[5].timelineStartMs == changed.clips[4].timelineEndMs());
    CHECK_EDIT(changed.clips[0] == linked.clips[0] && changed.clips[3] == linked.clips[3]);
    return 0;
}

static int verifyRampSource(const QTemporaryDir& scratch)
{
    // Removing sample 7 makes the white sample at 250 ms last until 333 ms.
    // Black neighbors make either directional error visible in the decoded pixels.
    const auto file = scratch.filePath("source-clock.mkv");
    QProcess generate;
    generate.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-f", "lavfi", "-i",
        "nullsrc=s=160x90:r=24:d=2,geq=lum='if(eq(N,0)+eq(N,6)+eq(N,47),235,16)':cb=128:cr=128,"
        "setsar=2,select='not(eq(n,7))'", "-an", "-fps_mode", "passthrough", "-c:v", "ffv1", file});
    CHECK_EDIT(generate.waitForFinished(10000) && generate.exitCode() == 0);
    const auto coarse = scratch.filePath("source-clock.mp4");
    generate.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-i", file, "-an",
        "-fps_mode", "passthrough", "-c:v", "libopenh264", "-g", "1", "-video_track_timescale", "24", coarse});
    CHECK_EDIT(generate.waitForFinished(10000) && generate.exitCode() == 0);
    EditProject p;
    EditClip clip;
    clip.path = file;
    clip.endMs = clip.sourceDurationMs = 2000;
    p.clips = {clip};
    struct Sample { int ms, fps; bool white; bool coarseTimebase = false; };
    const Sample cases[] = {{0, 60, true}, {41, 60, true}, {42, 60, false}, {310, 60, true},
        {340, 60, false}, {1999, 60, true}, {1999, 10, true}, {1957, 60, false, true}, {1959, 60, true, true}};
    for (const auto& point : cases) {
        p.canvas.fps = point.fps;
        p.clips[0].path = point.coarseTimebase ? coarse : file;
        SpeedRampDialog dialog(p, 0, point.ms, true);
        auto* frame = dialog.findChild<QLabel*>("rampSource");
        CHECK_EDIT(frame);
        const auto pending = frame->text();
        QElapsedTimer wait;
        wait.start();
        while (frame->pixmap().isNull() && frame->text() == pending && wait.elapsed() < 5000) {
            QApplication::processEvents();
            QThread::msleep(10);
        }
        const auto image = frame->pixmap().toImage();
        CHECK_EDIT(image.width() == 208 && (point.coarseTimebase || qAbs(image.height() - 59) <= 1));
        const int level = image.pixelColor(image.rect().center()).red();
        CHECK_EDIT(point.white ? level > 230 : level < 25);
        if (point.ms == 0) {
            dialog.findChild<QPushButton*>("rampKeyHere")->click();
            auto* clock = dialog.findChild<QDoubleSpinBox*>("rampTime");
            clock->setValue(.042);
            CHECK_EDIT(frame->pixmap().isNull());
            clock->setValue(0.);
            CHECK_EDIT(frame->pixmap().toImage() == image);
            // A changed source at the same path must invalidate this cache.
            QFile fixture(file);
            CHECK_EDIT(fixture.open(QIODevice::ReadWrite));
            CHECK_EDIT(fixture.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-120),
                                           QFileDevice::FileModificationTime));
            fixture.close();
            clock->setValue(.042);
            clock->setValue(0.);
            CHECK_EDIT(frame->pixmap().isNull());
        }
    }
    return 0;
}

int verifyRetimeEditing()
{
    CHECK_EDIT(verifyTimelineIndex() == 0);
    CHECK_EDIT(verifySourceStepClock() == 0);
    CHECK_EDIT(verifySectionMath() == 0);
    QTemporaryDir scratch;
    CHECK_EDIT(scratch.isValid());
    CHECK_EDIT(verifyRampSelection() == 0);
    CHECK_EDIT(verifyRampSource(scratch) == 0);
    const auto file = scratch.filePath("fixture.mp4");
    QProcess generate;
    generate.start(VideoExport::ffmpegExecutable(), {"-y", "-v", "error", "-f", "lavfi", "-i",
        "testsrc2=s=320x180:r=60:d=2", "-an", "-c:v", "libopenh264", file});
    CHECK_EDIT(generate.waitForFinished(15000) && generate.exitCode() == 0);
    auto makeClip = [&](qint64 start) {
        EditClip clip;
        clip.timelineStartMs = start;
        clip.startMs = 500;
        clip.endMs = 1500;
        clip.sourceDurationMs = 2000;
        clip.path = file;
        return clip;
    };
    EditProject base;
    base.canvas = {320, 180, 60};
    base.media = {file};
    base.clips = {makeClip(0), makeClip(1000), makeClip(2000)};
    for (int i = 0; i < 3; ++i) CHECK_EDIT(detachGameplayAudio(base, i) >= 0);
    CHECK_EDIT(verifySelectionAndSectionUi(base) == 0);
    QString error;
    const auto roundTrip = [&](const EditProject& p) {
        const auto destination = scratch.filePath("edited.cazyai");
        EditProject saved;
        return p.save(destination, error) && EditProject::load(destination, saved, error) && p == saved;
    };
    CHECK_EDIT(roundTrip(base));
    auto aiMotion = base;
    int focusMotion = 0;
    auto command = [&](const QString& words) {
        return applyCreativeBatch(aiMotion, focusMotion, directCopilotCommand(words, {}), error);
    };
    CHECK_EDIT(command("Use RIFE interpolation") && aiMotion.clips[0].motionInterpolation
        && aiMotion.clips[0].rifeInterpolation && roundTrip(aiMotion));
    CHECK_EDIT(command("Enable optical flow") && aiMotion.clips[0].motionInterpolation
        && !aiMotion.clips[0].rifeInterpolation && roundTrip(aiMotion));
    CHECK_EDIT(command("Disable interpolation") && aiMotion == base);
    aiMotion.clips[0].rifeInterpolation = true;
    CHECK_EDIT(!roundTrip(aiMotion));
    error.clear();
    auto presetSource = base.clips.first();
    CreativeEffect layer{"blur.gaussian", 3};
    for (int i = 0; i < 128; ++i) layer.keys.append({qint64(i) * 5, 1.0 + i / 10., "smoothstep"});
    for (int i = 0; i < 32; ++i) presetSource.creativeEffects.append(layer);
    const auto presetFile = scratch.filePath("large.cazyfx.json");
    CHECK_EDIT(writeEffectPreset(presetFile, presetSource, error) && QFileInfo(presetFile).size() > 65536);
    auto copy = base.clips.first();
    CHECK_EDIT(applyCreativePreset(copy, readEffectPreset(presetFile, error), error) && copy == presetSource);
    auto p = base;
    // A key only 1ms after its predecessor must not collapse into it.
    auto& b = p.clips[1];
    b.keyframes = {{0, {}}, {1, {}}, {500, {}}, {1000, {}}};
    b.creativeEffects = {{"blur.gaussian", 4, {{0, 4}, {1, 5}, {150, 7}}, 50}};
    b.fadeInMs = 60;
    b.videoInFade = {100, 40};
    const auto old = p;
    auto inspector = b;
    inspector.speed = 4.;
    CHECK_EDIT(applyInspectorTiming(p, 1, inspector, error));
    CHECK_EDIT(p.clips[1].durationMs() == 250 && p.clips[4].durationMs() == 250);
    CHECK_EDIT(p.clips[1].keyframes[1].timeMs == 1 && p.clips[1].keyframes.last().timeMs == 250);
    CHECK_EDIT(p.clips[1].fadeInMs == 15 && p.clips[1].videoInFade.offsetMs == 10);
    CHECK_EDIT(roundTrip(p));

    p = old;
    const QList<VelocityKey> ramp{{500, .2}, {700, .2}, {800, 1.}, {1500, 1.}};
    CHECK_EDIT(!retimeClip(p, 1, 1., ramp, 1000, FollowMode::RequireSpace, error) && p == old);
    CHECK_EDIT(retimeClip(p, 1, 1., ramp, 1000, FollowMode::RippleTrack, error));
    CHECK_EDIT(p.clips[1].durationMs() == 1901 && p.clips[4].velocity == ramp);
    CHECK_EDIT(p.clips[2].timelineStartMs == 2901 && p.clips[5].timelineStartMs == 2901);
    CHECK_EDIT(p.clips[1].keyframes[2].timeMs == 1401);
    for (int i = 500; i <= 1500; ++i)
        CHECK_EDIT(std::abs(p.clips[1].sourceForLocalTime(p.clips[1].localTimeForSource(i)) - i) < .001);
    CHECK_EDIT(roundTrip(p));
    // Inspector Reset Clip clears a ramp even if the constant fallback was
    // already 1×. Keep the detached audio and animation on the same clock.
    for (int target : {1, 4}) {
        auto reset = p;
        auto edit = p.clips.at(target);
        edit.velocity.clear();
        CHECK_EDIT(applyInspectorTiming(reset, target, edit, error));
        CHECK_EDIT(reset.clips[1].velocity.isEmpty() && reset.clips[4].velocity.isEmpty());
        CHECK_EDIT(reset.clips[1].durationMs() == 1000 && reset.clips[4].durationMs() == 1000);
        CHECK_EDIT(reset.clips[1].keyframes == old.clips[1].keyframes);
        CHECK_EDIT(reset.clips[1].fadeInMs == old.clips[1].fadeInMs
            && reset.clips[1].videoInFade == old.clips[1].videoInFade);
        CHECK_EDIT(reset.clips[1].creativeEffects == old.clips[1].creativeEffects);
        CHECK_EDIT(reset.clips[2] == p.clips[2] && reset.clips[5] == p.clips[5]);
        CHECK_EDIT(linkedClipGroup(reset, target).size() == 2 && roundTrip(reset));
    }
    {
        auto reset = p;
        auto edit = reset.clips[1];
        edit.velocity.clear();
        edit.keyframes.clear();
        edit.fadeInMs = 0;
        CHECK_EDIT(applyInspectorTiming(reset, 1, edit, error));
        CHECK_EDIT(reset.clips[1].keyframes.isEmpty() && !reset.clips[1].videoInFade.active());
        CHECK_EDIT(reset.clips[4].velocity.isEmpty() && roundTrip(reset));
    }
    {
        EditClip slowed;
        slowed.path = file;
        slowed.endMs = slowed.sourceDurationMs = 100;
        slowed.speed = .1;
        for (int i = 0; i < 110; ++i) slowed.keyframes.append(TransformKeyframe{i * 8});
        EditProject reset;
        reset.media = {file};
        reset.clips.append(slowed);
        auto edit = slowed;
        edit.speed = 1.;
        CHECK_EDIT(!applyInspectorTiming(reset, 0, edit, error) && reset.clips.first() == slowed);
        edit.keyframes.clear();
        CHECK_EDIT(applyInspectorTiming(reset, 0, edit, error));
        CHECK_EDIT(reset.clips.first() == edit);
        CHECK_EDIT(roundTrip(reset));
    }
    CHECK_EDIT(retimeClip(p, 1, 1., {}, 1000, FollowMode::RippleTrack, error));
    CHECK_EDIT(p.clips[2].timelineStartMs == 2000 && p.clips[1].keyframes == old.clips[1].keyframes);
    CHECK_EDIT(roundTrip(p));

    p = base;
    int focus = 1;
    auto addWipe = [&](qint64 duration) {
        return applyCreativeBatch(p, focus, {QJsonObject{{"tool", "transition.library"},
             {"parameters", QJsonObject{{"style", "wipeleft"}, {"durationMs", duration}}}}}, error);
    };
    CHECK_EDIT(addWipe(400));
    CHECK_EDIT(p.clips[1].timelineStartMs == 600 && p.clips[4].timelineStartMs == 600);
    CHECK_EDIT(p.clips[2].timelineStartMs == 1600 && p.clips[5].timelineStartMs == 1600);
    CHECK_EDIT(p.clips[3].audioFadeOutMs == 400 && p.clips[4].audioFadeInMs == 400);
    {
        auto split = p;
        int item = 1;
        CopilotContext context;
        context.playheadMs = 800;
        CHECK_EDIT(applyCreativeBatch(split, item, directCopilotCommand("Split here", context), error));
        CHECK_EDIT(split.clips.size() == 8 && item == 1 && split.clips[2].transitionOffsetMs == 200);
        CHECK_EDIT(linkedClipGroup(split, 1).size() == 2 && linkedClipGroup(split, 2).size() == 2);
        CHECK_EDIT(split.clips[1].audioLink != split.clips[2].audioLink);
        item = 0;
        CHECK_EDIT(applyCreativeBatch(split, item, directCopilotCommand("Duplicate this clip", context), error));
        CHECK_EDIT(split.clips.size() == 10 && item == 1 && split.clips[item].timelineStartMs == 1000);
        CHECK_EDIT(split.clips[3].timelineStartMs == 1600 && split.clips[4].timelineStartMs == 1800);
        CHECK_EDIT(split.clips[5].timelineStartMs == 2600 && split.clips[0].audioLink != split.clips[item].audioLink);
        for (int i = 0; i < split.clips.size(); ++i) CHECK_EDIT(linkedClipGroup(split, i).size() == 2);
        CHECK_EDIT(roundTrip(split));
        const QJsonArray cut{QJsonObject{{"tool", "clip.cutRange"},
            {"parameters", QJsonObject{{"startMs", 1200}, {"endMs", 1300}}}}};
        CHECK_EDIT(applyCreativeBatch(split, item, cut, error) && split.clips.size() == 12);
        for (int i = 0; i < split.clips.size(); ++i) CHECK_EDIT(linkedClipGroup(split, i).size() == 2);
        CHECK_EDIT(roundTrip(split));
        auto afterTransition = p;
        item = 1;
        context.playheadMs = 1250;
        CHECK_EDIT(applyCreativeBatch(afterTransition, item, directCopilotCommand("Split here", context), error));
        CHECK_EDIT(retimeClip(afterTransition, 1, 1.1, {}, 600, FollowMode::RequireSpace, error));
        CHECK_EDIT(roundTrip(afterTransition));
    }
    CHECK_EDIT(addWipe(150));
    CHECK_EDIT(p.clips[1].timelineStartMs == 850 && p.clips[2].timelineStartMs == 1850);
    CHECK_EDIT(p.clips[5].timelineStartMs == 1850 && p.clips[3].audioFadeOutMs == 150);
    CHECK_EDIT(addWipe(100) && retimeClip(p, 1, 4., {}, 900, FollowMode::RippleTrack, error));
    CHECK_EDIT(p.clips[1].transitionMs == 100 && p.clips[2].timelineStartMs == 1150);
    CHECK_EDIT(roundTrip(p));
    p = base;
    p.clips[1].endMs = p.clips[4].endMs = 700;
    CHECK_EDIT(maximumTransition(p, 1) == 100 && addWipe(100));
    const auto prior = p;
    CHECK_EDIT(!retimeClip(p, 1, 4., {}, 900, FollowMode::RippleTrack, error) && p == prior);

    SpeedRampDialog dialog(base, 1, 1500, true);
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();
    QApplication::processEvents();
    const auto button = [&](const char* id) { return dialog.findChild<QPushButton*>(id); };
    auto* graph = dialog.findChild<QWidget*>("speedGraph");
    auto* frame = dialog.findChild<QLabel*>("rampSource");
    auto* ripple = dialog.findChild<QCheckBox*>("rampRipple");
    auto* flow = dialog.findChild<QCheckBox*>("rampInterpolation");
    auto* method = dialog.findChild<QComboBox*>("rampMethod");
    CHECK_EDIT(method && !method->isEnabled());
    auto* rate = dialog.findChild<QDoubleSpinBox*>("rampRate");
    CHECK_EDIT(graph && frame && ripple && flow && rate && button("burst20") && button("applyRamp"));
    button("burst20")->click();
    CHECK_EDIT(!button("applyRamp")->isEnabled());
    ripple->setChecked(true);
    flow->setChecked(true);
    CHECK_EDIT(method->isEnabled());
    method->setCurrentIndex(1);
    CHECK_EDIT(dialog.resultProject().clips[1].rifeInterpolation && !dialog.resultProject().clips[4].rifeInterpolation);
    method->setCurrentIndex(0);
    CHECK_EDIT(button("applyRamp")->isEnabled());
    const auto preset = dialog.resultProject();
    CHECK_EDIT(preset.clips[1].velocity.size() >= 6 && preset.clips[1].velocity == preset.clips[4].velocity);
    CHECK_EDIT(preset.clips[1].motionInterpolation && !preset.clips[4].motionInterpolation);
    CHECK_EDIT(preset.clips[1].velocity.last().rate == 1. && rate->value() == 20.);
    {
        // Start with an authored, linked ramp. Reset only processing settings
        // and ripple, preserving the exact keys and clip positions on both tracks.
        auto custom = preset;
        custom.clips[1].rifeInterpolation = true;
        custom.clips[1].velocityShutter = 165;
        SpeedRampDialog editor(custom, 4, 1500, true);
        auto* defaults = editor.findChild<QPushButton*>("rampResetDefaults");
        auto* spacing = editor.findChild<QCheckBox*>("rampRipple");
        auto* frameMode = editor.findChild<QComboBox*>("rampMethod");
        auto* shutter = editor.findChild<QSpinBox*>("rampShutter");
        auto* back = editor.findChild<QPushButton*>("rampUndo");
        auto* forward = editor.findChild<QPushButton*>("rampRedo");
        CHECK_EDIT(defaults && spacing && frameMode && shutter && back && forward);
        CHECK_EDIT(defaults->isEnabled() && shutter->value() == 165 && frameMode->currentIndex() == 1);
        spacing->setChecked(true);
        defaults->click();
        auto restored = preset;
        restored.clips[1].motionInterpolation = false;
        CHECK_EDIT(editor.resultProject() == restored && !spacing->isChecked() && !defaults->isEnabled());
        CHECK_EDIT(!frameMode->isEnabled() && frameMode->currentIndex() == 0 && shutter->value() == 0);
        back->click();
        CHECK_EDIT(editor.resultProject() == custom && spacing->isChecked() && frameMode->isEnabled());
        CHECK_EDIT(frameMode->currentIndex() == 1 && shutter->value() == 165);
        forward->click();
        CHECK_EDIT(editor.resultProject() == restored && roundTrip(restored));
        editor.reject();
        CHECK_EDIT(custom.clips[1].velocityShutter == 165 && custom.clips[1].rifeInterpolation);
    }
    QElapsedTimer wait;
    wait.start();
    while (frame->pixmap().isNull() && wait.elapsed() < 7000) {
        QApplication::processEvents();
        QThread::msleep(10);
    }
    CHECK_EDIT(!frame->pixmap().isNull());
    if (const auto folder = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !folder.isEmpty())
        CHECK_EDIT(dialog.grab().save(QDir(folder).filePath("speed.png")));
    rate->setValue(35.);
    CHECK_EDIT(dialog.resultProject().clips[1].velocity != preset.clips[1].velocity);
    button("rampUndo")->click();
    CHECK_EDIT(dialog.resultProject() == preset);
    button("rampRedo")->click();
    CHECK_EDIT(rate->value() == 35.);
    button("rampReset")->click();
    CHECK_EDIT(dialog.resultProject().clips[1].velocity.isEmpty());
    CHECK_EDIT(flow->isChecked() && ripple->isChecked() && dialog.resultProject().clips[1].motionInterpolation);
    const QPointF pos(graph->width() * .4, graph->height() * .75);
    auto input = [&](QEvent::Type type, QPointF point) {
        const bool move = type == QEvent::MouseMove;
        QMouseEvent e(type, point, graph->mapToGlobal(point),
            move ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
            Qt::NoModifier);
        QApplication::sendEvent(graph, &e);
    };
    input(QEvent::MouseButtonPress, pos);
    input(QEvent::MouseMove, pos + QPointF(20., -15.));
    input(QEvent::MouseButtonRelease, pos + QPointF(20., -15.));
    CHECK_EDIT(dialog.resultProject().clips[1].velocity.size() == 3);
    button("rampUndo")->click();
    CHECK_EDIT(dialog.resultProject().clips[1].velocity.isEmpty());
    button("return100")->click();
    auto result = dialog.resultProject();
    CHECK_EDIT(result.clips[1].velocity.first().rate == .2 && result.clips[1].velocity.last().rate == 1.);
    CHECK_EDIT(roundTrip(result));
    button("applyRamp")->click();
    CHECK_EDIT(dialog.result() == QDialog::Accepted && base.clips[1].velocity.isEmpty());
    return 0;
}

#include "creative_tools.h"
#include "catalog_search.h"
#include "edit_commands.h"
#include "local_edit_planner.h"
#include "retime.h"
#include "speed_ramp.h"
#include "video_export.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QTemporaryDir>
#include <QThread>
#include <cmath>
#include <cstdio>

#define CHECK_EDIT(value) do { if (!(value)) { \
    std::fprintf(stderr, "Retiming regression at %d: %s\n", __LINE__, #value); return 1; \
} } while (false)

int verifyRetimeEditing()
{
    QTemporaryDir scratch;
    CHECK_EDIT(scratch.isValid());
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
        CHECK_EDIT(split.clips.size() == 10 && item == 8 && split.clips[item].timelineStartMs == 1000);
        CHECK_EDIT(split.clips[1].timelineStartMs == 1600 && split.clips[2].timelineStartMs == 1800);
        CHECK_EDIT(split.clips[3].timelineStartMs == 2600 && split.clips[0].audioLink != split.clips[item].audioLink);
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

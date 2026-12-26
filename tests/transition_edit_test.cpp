#include "transition_dialog.h"
#include "creative_tools.h"
#include "edit_commands.h"
#include "local_edit_planner.h"
#include "video_export.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QThread>

#define CHECK_CUT(v) do { if (!(v)) { qWarning("Transition regression at %d: %s", __LINE__, #v); return 1; } } while (false)

namespace {
constexpr int testWidth = 320, testHeight = 180, frameBytes = testWidth * testHeight * 3;

bool renderPictures(const QString& file, const QList<EditClip>& clips, const ExportSettings& settings,
                    QByteArray* pixels, QImage* still = nullptr)
{
    VideoExport job;
    QEventLoop wait;
    bool ok = false;
    QObject::connect(&job, &VideoExport::finished, &wait, [&](bool success, const QString& error) {
        if (!success && (pixels || still)) qWarning() << "Transition render" << error;
        ok = success;
        wait.quit();
    });
    QTimer::singleShot(12000, &job, &VideoExport::cancel);
    if (still) job.startPausedFrame(clips, settings);
    else job.start(clips, file, settings);
    if (job.isRunning()) wait.exec();
    if (!ok) return false;
    if (still) {
        *still = job.pausedFrame();
        return still->size() == QSize(testWidth, testHeight);
    }
    if (!pixels) return true;
    QProcess decode;
    decode.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-xerror", "-i", file,
        "-an", "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"});
    if (!decode.waitForFinished(12000) || decode.exitStatus() != QProcess::NormalExit || decode.exitCode())
        return false;
    *pixels = decode.readAllStandardOutput();
    return !pixels->isEmpty();
}

int verifyTransitionPictures(const QTemporaryDir& dir)
{
    auto shot = [&](const QString& name, QColor color, int w, int h, int at, int length, int track) {
        QImage image(w, h, QImage::Format_RGBA8888);
        image.fill(color);
        EditClip result;
        result.path = dir.filePath(name + ".png");
        if (!image.save(result.path)) result.path.clear();
        result.endMs = result.sourceDurationMs = length;
        result.timelineStartMs = at;
        result.track = track;
        return result;
    };
    const auto green = shot("floor", QColor("#18c843"), 320, 180, 0, 1600, 0);
    auto red = shot("from", QColor("#da2216"), 320, 180, 0, 1000, 1);
    auto blue = shot("to", QColor("#1543d7"), 180, 320, 600, 1000, 1);
    CHECK_CUT(!green.path.isEmpty() && !red.path.isEmpty() && !blue.path.isEmpty());
    blue.transitionStyle = "fade";
    blue.transitionMs = 400;
    ExportSettings full{testWidth, testHeight, 30, 10, false};
    full.canvas = {testWidth, testHeight, 30};
    const auto out = dir.filePath("checked.mp4");
    auto sample = [](const QByteArray& data, int frame, int x) {
        const auto at = frameBytes * frame + 3 * ((testHeight / 2) * testWidth + x);
        return QColor(uchar(data[at]), uchar(data[at + 1]), uchar(data[at + 2]));
    };
    auto withinTolerance = [](QColor a, QColor b) {
        return qAbs(a.red() - b.red()) <= 16 && qAbs(a.green() - b.green()) <= 16
            && qAbs(a.blue() - b.blue()) <= 16;
    };
    QByteArray pixels, excerpt;
    const QList<EditClip> scene{green, red, blue};
    CHECK_CUT(renderPictures(out, scene, full, &pixels) && pixels.size() == 48 * frameBytes);
    // Outside the incoming portrait, the outgoing red must dissolve to the
    // lower green layer over the same 12 frames as the blue center.
    CHECK_CUT(withinTolerance(sample(pixels, 0, 24), QColor(218, 34, 22)));
    CHECK_CUT(withinTolerance(sample(pixels, 18, 24), QColor(218, 34, 22)));
    CHECK_CUT(withinTolerance(sample(pixels, 24, 24), QColor(121, 117, 44)));
    CHECK_CUT(withinTolerance(sample(pixels, 24, 160), QColor(120, 51, 119)));
    CHECK_CUT(withinTolerance(sample(pixels, 29, 24), QColor(40, 186, 62)));
    CHECK_CUT(withinTolerance(sample(pixels, 30, 24), QColor(24, 200, 67)));
    CHECK_CUT(withinTolerance(sample(pixels, 47, 160), QColor(21, 67, 215)));
    // Insertion order is also the stable z order. A future shot can sit
    // between the outgoing and incoming layers and must survive the wipe.
    auto later = green;
    later.track = 1;
    later.timelineStartMs = 1600;
    later.endMs = later.sourceDurationMs = 700;
    CHECK_CUT(renderPictures(out, {red, later, blue}, full, &excerpt) && excerpt.size() == 69 * frameBytes);
    CHECK_CUT(withinTolerance(sample(excerpt, 24, 24), QColor(109, 17, 11)));
    CHECK_CUT(withinTolerance(sample(excerpt, 48, 24), QColor(24, 200, 67)));
    CHECK_CUT(withinTolerance(sample(excerpt, 68, 160), QColor(24, 200, 67)));
    auto crop = full;
    crop.setTimelineRange(700, 1167);
    CHECK_CUT(renderPictures(out, scene, crop, &excerpt) && excerpt.size() == 14 * frameBytes);
    for (int i = 0; i < 14; ++i)
        for (const int x : {24, 160, 292})
            CHECK_CUT(withinTolerance(sample(pixels, 21 + i, x), sample(excerpt, i, x)));
    auto transparent = shot("straight-alpha", QColor(20, 70, 215, 128), 320, 180, 600, 1000, 1);
    transparent.transitionStyle = "fade";
    transparent.transitionMs = 400;
    CHECK_CUT(renderPictures(out, {green, red, transparent}, full, &pixels) && pixels.size() == 48 * frameBytes);
    CHECK_CUT(withinTolerance(sample(pixels, 24, 160), QColor(120, 84, 82)));
    CHECK_CUT(withinTolerance(sample(pixels, 30, 160), QColor(22, 135, 141)));
    QImage stopped;
    crop.setTimelineRange(800, 950);
    CHECK_CUT(renderPictures({}, {green, red, transparent}, crop, nullptr, &stopped)
        && withinTolerance(stopped.pixelColor(160, 90), sample(pixels, 24, 160)));
    blue.transitionStyle = "cai.DipToBlack";
    CHECK_CUT(renderPictures(out, {red, blue}, full, &pixels) && pixels.size() == 48 * frameBytes);
    CHECK_CUT(sample(pixels, 27, 24).value() < 12 && sample(pixels, 29, 24).value() < 12);
    // A plain layered overlap must keep the old backdrop.
    blue.transitionStyle.clear();
    blue.transitionMs = 0;
    CHECK_CUT(renderPictures(out, {red, blue}, full, &pixels) && pixels.size() == 48 * frameBytes);
    CHECK_CUT(withinTolerance(sample(pixels, 29, 24), QColor(218, 34, 22)));

    // At 24 fps two 9-picture marked intervals round in opposite directions
    // if the duration is rounded independently from the absolute start.
    full.fps = full.canvas.fps = 24;
    red.endMs = red.sourceDurationMs = blue.timelineStartMs = 1020;
    auto marked = full;
    marked.setTimelineRange(620, 1020);
    CHECK_CUT(renderPictures(out, {red, blue}, marked, &pixels) && pixels.size() == 9 * frameBytes);
    CHECK_CUT(withinTolerance(sample(pixels, 8, 160), QColor(218, 34, 22)));
    auto requested = full;
    requested.rangeStartMs = 620;
    requested.rangeDurationMs = 400;
    CHECK_CUT(renderPictures(out, {red, blue}, requested, &pixels) && pixels.size() == 10 * frameBytes);
    CHECK_CUT(withinTolerance(sample(pixels, 9, 160), QColor(21, 67, 215)));
    red.endMs = red.sourceDurationMs = blue.timelineStartMs = 1030;
    marked.setTimelineRange(680, 1030);
    CHECK_CUT(renderPictures(out, {red, blue}, marked, &pixels) && pixels.size() == 9 * frameBytes);
    blue.timelineStartMs = 680;
    blue.transitionStyle = "fade";
    blue.transitionMs = 350;
    CHECK_CUT(renderPictures(out, {red, blue}, marked, &pixels) && pixels.size() == 9 * frameBytes);
    CHECK_CUT(withinTolerance(sample(pixels, 8, 160), QColor(43, 63, 193)));
    marked.setTimelineRange(680, 681);
    CHECK_CUT(!renderPictures(out, {red, blue}, marked, nullptr));
    auto tiny = red;
    tiny.endMs = tiny.sourceDurationMs = 1;
    marked.setTimelineRange(0, 1);
    CHECK_CUT(renderPictures(out, {tiny}, marked, &pixels) && pixels.size() == frameBytes);
    CHECK_CUT(withinTolerance(sample(pixels, 0, 160), QColor(218, 34, 22)));
    requested.rangeStartMs = 3000;
    CHECK_CUT(!renderPictures(out, {red, blue}, requested, nullptr));
    CHECK_CUT(renderPictures({}, {red, blue}, requested, nullptr, &stopped)
        && withinTolerance(stopped.pixelColor(160, 90), QColor(21, 67, 215)));
    blue.transitionStyle = "invalid";
    marked.setTimelineRange(1200, 1500);
    CHECK_CUT(!renderPictures(out, {red, blue}, marked, nullptr));
    red.creativeEffects = {{"camera.zoom", -8}};
    CHECK_CUT(!renderPictures(out, {red}, full, nullptr));
    return 0;
}
}

int verifyTransitionEdit()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir scratch;
    CHECK_CUT(scratch.isValid());
    CHECK_CUT(verifyTransitionPictures(scratch) == 0);
    EditProject base;
    base.canvas = {320, 180, 60};
    for (int i = 0; i < 3; ++i) {
        QImage frame(480, 270, QImage::Format_RGB32);
        frame.fill(QColor(i ? "#1e6ecc" : "#db5616"));
        QPainter paint(&frame);
        paint.setRenderHint(QPainter::Antialiasing);
        paint.setPen(QPen(Qt::white, 5));
        paint.drawEllipse(QPointF(i ? 332 : 124, 135), 80, 80);
        paint.end();
        EditClip clip;
        clip.path = scratch.filePath(QString("Shot %1.png").arg(i + 1));
        CHECK_CUT(frame.save(clip.path));
        clip.endMs = clip.sourceDurationMs = 1000;
        clip.timelineStartMs = i * 1000;
        base.media.append(clip.path);
        base.clips.append(clip);
    }
    for (int i = 0; i < 3; ++i) CHECK_CUT(detachGameplayAudio(base, i) >= 0);
    auto& b = base.clips[1];
    b.keyframes = {{0, {}}, {150, {.05, .04, 1.05}}, {450, {0, 0, 1.2}}};
    b.creativeEffects = {{"blur.gaussian", .2}};
    auto p = base;
    QString error;
    int focus = 1;
    const auto changes = [&](const QString& style, int duration, bool audio = true, bool clear = false) {
        return editTransition(p, focus, focus, {style, duration, audio, clear}, error);
    };
    CHECK_CUT(changes("fadeblack", 350));
    CHECK_CUT(p.clips[0].fadeOutMs == 0 && p.clips[1].fadeInMs == 0);
    CHECK_CUT(p.clips[1].timelineStartMs == 650 && p.clips[4].timelineStartMs == 650
        && p.clips[5].timelineStartMs == 1650 && p.clips[3].audioFadeOutMs == 350);
    CHECK_CUT(changes("slideleft", 200, false));
    CHECK_CUT(p.clips[1].keyframes == b.keyframes && p.clips[1].creativeEffects == b.creativeEffects);
    CHECK_CUT(p.clips[1].timelineStartMs == 800 && !p.clips[3].audioFadeOutMs && !p.clips[4].audioFadeInMs);
    CHECK_CUT(changes("gpu.CrossWarp", 400));
    CHECK_CUT(p.clips[0].audioOutFade.fromTransition && p.clips[4].audioInFade.fromTransition);
    const auto path = scratch.filePath("wipe.cazyai");
    EditProject saved;
    CHECK_CUT(p.save(path, error) && EditProject::load(path, saved, error) && saved == p);
    auto blocked = p;
    CHECK_CUT(splitClip(blocked, 1, 800));
    const auto snapshot = blocked;
    CHECK_CUT(!editTransition(blocked, focus, 1, {}, error) && blocked == snapshot);
    CHECK_CUT(!changes("fade", 550) && p == saved && focus == 1);
    CHECK_CUT(!changes("not-a-style", 110) && p == saved);
    auto remove = directCopilotCommand("Remove this transition", {});
    CHECK_CUT(validateCopilotPlan(p, focus, remove, error));
    CHECK_CUT(applyCreativeBatch(p, focus, remove, error) && p == base);
    p.clips[0].fadeOutMs = 400;
    p.clips[1].fadeInMs = 400;
    p.clips[3].audioFadeOutMs = 240;
    p.clips[4].audioFadeInMs = 120;
    const auto legacy = p;
    {
        TransitionDialog restore(legacy, 1, {});
        auto* defaults = restore.findChild<QPushButton*>("transitionResetDefaults");
        auto* fades = restore.findChild<QCheckBox*>("transitionReplace");
        CHECK_CUT(defaults && fades);
        fades->setChecked(true);
        restore.findChild<QSpinBox*>("transitionDuration")->setValue(250);
        restore.findChild<QCheckBox*>("transitionAudio")->setChecked(false);
        defaults->click();
        auto expected = legacy;
        int selected = 1;
        CHECK_CUT(editTransition(expected, selected, 1, {"fade", 400, true, false}, error));
        CHECK_CUT(!fades->isChecked() && restore.editedProject() == expected);
        restore.reject();
        CHECK_CUT(p == legacy);
    }
    CHECK_CUT(changes("fade", 200));
    CHECK_CUT(p.clips[0].fadeOutMs == 400 && p.clips[1].fadeInMs == 400
        && p.clips[3].audioFadeOutMs == 240 && p.clips[4].audioFadeInMs == 120);
    CHECK_CUT(changes({}, 0) && p == legacy);
    CHECK_CUT(changes("fade", 300, true, true) && !p.clips[0].fadeOutMs && !p.clips[1].fadeInMs
        && p.clips[3].audioFadeOutMs == 300 && p.clips[4].audioFadeInMs == 300);
    auto custom = p.clips[3];
    custom.audioFadeOutMs = 65;
    CHECK_CUT(applyInspectorTiming(p, 3, custom, error));
    CHECK_CUT(changes({}, 0) && p.clips[3].audioFadeOutMs == 65 && !p.clips[3].audioOutFade.fromTransition);
    p = base;
    p.clips.swapItemsAt(0, 1);
    focus = 0;
    CHECK_CUT(changes("fade", 200) && focus == 1 && p.clips[focus].path == b.path);
    CHECK_CUT(changes({}, 0) && p == base);
    p = base;
    CHECK_CUT(changes("fade", 400));
    for (const auto speed : {.5, 2.}) {
        auto sped = p;
        CHECK_CUT(retimeClip(sped, 1, speed, {}, 600, FollowMode::RippleTrack, error));
        CHECK_CUT(sped.clips[4].audioFadeInMs == 400 && sped.clips[4].audioInFade.fromTransition
            && intactTransition(sped, 1) && maximumTransition(sped, 1) >= 400);
        TransitionDialog unchanged(sped, 1, {});
        CHECK_CUT(unchanged.editedProject() == sped);
        sped = p;
        CHECK_CUT(retimeClip(sped, 0, speed, {}, 0, FollowMode::RippleTrack, error));
        CHECK_CUT(sped.clips[3].audioFadeOutMs == 400 && intactTransition(sped, 1));
    }
    {
        auto relink = p;
        auto audio = relink.clips[4];
        audio.audioFadeInMs = 65;
        CHECK_CUT(applyInspectorTiming(relink, 4, audio, error));
        audio = relink.clips[3];
        audio.audioFadeOutMs = 75;
        CHECK_CUT(applyInspectorTiming(relink, 3, audio, error));
        CHECK_CUT(!hasAutomaticCrossfade(relink, 1));
        CHECK_CUT(editTransition(relink, focus, 1, {}, error));
        CHECK_CUT(relinkGameplayAudio(relink, 1) == 1 && relink.clips[1].audioFadeInMs == 65);
        CHECK_CUT(relinkGameplayAudio(relink, 0) == 0 && relink.clips[0].audioFadeOutMs == 75);
    }
    {
        auto split = p;
        const QJsonArray splitPlan{QJsonObject{{"tool", "clip.split"},
            {"parameters", QJsonObject{{"timelineMs", 1125}}}}};
        CHECK_CUT(applyCreativeBatch(split, focus, splitPlan, error) && split.clips[2].transitionOffsetMs == 525);
        CHECK_CUT(editTransition(split, focus, 1, {}, error) && split.clips[2].transitionStyle.isEmpty());
        for (const auto& c : std::as_const(split.clips)) CHECK_CUT(!c.audioInFade.fromTransition);
    }
    {
        auto dup = p;
        QSet<int> ids;
        CHECK_CUT(duplicateTimelineGroup(dup, {0}, ids, error) && ids.contains(1) && ids.size() == 2);
        CHECK_CUT(dup.clips[3].timelineStartMs == 1600 && intactTransition(dup, 3));
        CHECK_CUT(!dup.clips[0].audioFadeOutMs && !dup.clips[5].audioFadeOutMs
            && dup.clips[1].audioFadeOutMs == 400 && dup.clips[2].audioFadeOutMs == 400);
        dup = p;
        CHECK_CUT(duplicateTimelineGroup(dup, {1}, ids, error) && ids.size() == 2);
        for (const int i : ids)
            CHECK_CUT(dup.clips[i].transitionStyle.isEmpty() && !dup.clips[i].audioFadeInMs);
        dup = p;
        CHECK_CUT(duplicateTimelineGroup(dup, {0, 1}, ids, error) && ids.size() == 4);
        CHECK_CUT(intactTransition(dup, 1) && intactTransition(dup, 7));
    }
    {
        auto cut = p;
        removeTimelineClips(cut, {0, 3}, true);
        CHECK_CUT(cut.clips[0].timelineStartMs == 0 && cut.clips[2].timelineStartMs == 0
            && cut.clips[0].transitionStyle.isEmpty() && !cut.clips[2].audioFadeInMs);
        cut = p;
        removeTimelineClips(cut, {0, 2, 3, 5}, false);
        CHECK_CUT(cut.clips.size() == 2 && cut.clips[0].timelineStartMs == 600
            && cut.clips[0].transitionStyle.isEmpty() && !cut.clips[1].audioFadeInMs);
        cut = p;
        CHECK_CUT(editTransition(cut, focus, 2, {"slideleft", 300}, error));
        CHECK_CUT(cut.clips[2].timelineStartMs == 1300);
        removeTimelineClips(cut, {1, 4}, true);
        CHECK_CUT(cut.clips.size() == 4 && cut.clips[1].timelineStartMs == 1000
            && cut.clips[3].timelineStartMs == 1000 && cut.clips[1].transitionStyle.isEmpty()
            && !cut.clips[2].audioFadeOutMs && !cut.clips[3].audioFadeInMs);
    }
    p = base;
    CHECK_CUT(changes("wipeleft", 250));
    TransitionDialog dialog(p, 1, {"cai.DipToBlack"});
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();
    auto* list = dialog.findChild<QListWidget*>("transitionList");
    auto* duration = dialog.findChild<QSpinBox*>("transitionDuration");
    auto* frames = dialog.findChild<QSpinBox*>("transitionFrames");
    auto* query = dialog.findChild<QLineEdit*>("transitionQuery");
    auto* category = dialog.findChild<QComboBox*>("transitionGroup");
    auto* cut = dialog.findChild<QPushButton*>("transitionCut");
    auto* accept = dialog.findChild<QPushButton*>("applyTransition");
    auto* audio = dialog.findChild<QCheckBox*>("transitionAudio");
    auto* play = dialog.findChild<QPushButton*>("transitionPlay");
    auto* timeline = dialog.findChild<QSlider*>("transitionPosition");
    auto* picture = dialog.findChild<QLabel*>("transitionMonitor");
    auto* defaults = dialog.findChild<QPushButton*>("transitionResetDefaults");
    CHECK_CUT(list && duration && query && frames && category && cut && accept && audio && timeline && play && picture);
    CHECK_CUT(duration->value() == 250 && frames->value() == 15 && dialog.editedProject() == p);
    query->setText("no such transition 99123");
    CHECK_CUT(defaults && !accept->isEnabled() && !list->currentItem());
    defaults->click();
    CHECK_CUT(accept->isEnabled() && list->currentItem() && query->text().isEmpty());
    CHECK_CUT(duration->value() == 400 && frames->value() == 24 && audio->isChecked());
    query->clear();
    category->setCurrentIndex(1);
    CHECK_CUT(dialog.editedProject().clips[1].transitionStyle == "cai.DipToBlack");
    query->setText("cross zoom");
    CHECK_CUT(!accept->isEnabled());
    category->setCurrentIndex(0);
    CHECK_CUT(accept->isEnabled() && list->currentItem()->text().contains("Zoom", Qt::CaseInsensitive));
    query->setText("dip to black");
    frames->setValue(24);
    QKeyEvent finishNumber(QEvent::KeyPress, Qt::Key_Enter, Qt::KeypadModifier);
    QApplication::sendEvent(frames, &finishNumber);
    CHECK_CUT(finishNumber.isAccepted() && dialog.isVisible());
    CHECK_CUT(duration->value() == 400 && dialog.editedProject().clips[1].transitionStyle == "cai.DipToBlack");
    audio->click();
    CHECK_CUT(!hasAutomaticCrossfade(dialog.editedProject(), 1));
    QElapsedTimer elapsed;
    elapsed.start();
    while (!play->isEnabled() && elapsed.elapsed() < 16000) {
        QApplication::processEvents();
        QThread::msleep(10);
    }
    CHECK_CUT(play->isEnabled() && !picture->pixmap().isNull() && timeline->maximum() >= 20);
    play->click();
    timeline->setValue(0);
    const auto before = picture->pixmap().toImage();
    timeline->setValue(12);
    const auto middle = picture->pixmap().toImage();
    timeline->setValue(timeline->maximum());
    const auto after = picture->pixmap().toImage();
    const auto center = [](const QImage& f){ return f.pixelColor(f.width()/2, f.height()/2); };
    qInfo() << "Dip samples" << center(before) << center(middle) << center(after)
            << "frames" << timeline->maximum() + 1;
    if (const auto dest = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !dest.isEmpty())
        dialog.grab().save(QDir(dest).filePath("transition-editor.png"));
    CHECK_CUT(center(before).red() > 150 && center(after).blue() > 135 && center(middle).value() < 45);
    cut->click();
    CHECK_CUT(dialog.straightCut() && dialog.editedProject() == base && !duration->isEnabled());
    defaults->click();
    CHECK_CUT(!dialog.straightCut() && duration->isEnabled() && audio->isChecked());
    CHECK_CUT(dialog.editedProject().clips[1].transitionStyle == "cai.DipToBlack");
    CHECK_CUT(dialog.editedProject().clips[1].keyframes == b.keyframes);
    cut->click();
    accept->click();
    CHECK_CUT(dialog.result() == QDialog::Accepted && p.clips[1].transitionMs == 250);
    return 0;
}

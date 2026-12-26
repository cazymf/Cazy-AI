#include "impact_dialog.h"
#include "storage_paths.h"
#include "video_export.h"
#include "impact_fx.h"
#include "creative_tools.h"
#include "edit_commands.h"
#include "edit_project.h"
#include "local_edit_planner.h"
#include "radial_fx.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QKeyEvent>
#include <QTimer>
#include <QThread>

namespace {
constexpr int width = 320, height = 180, bytes = width * height * 3;
#define CHECK_HIT(t) do { if (!(t)) { qWarning("Impact regression %d: %s", __LINE__, #t); return 1; } } while (false)

bool renderSet(const QList<EditClip>& clips, const QString& path, QByteArray& rgb, qint64 from, int count)
{
    VideoExport exportJob;
    QEventLoop loop;
    bool success = false;
    QObject::connect(&exportJob, &VideoExport::finished, &loop, [&](bool ok, const QString& detail) {
        if (!ok) qWarning() << detail;
        success = ok;
        loop.quit();
    });
    QTimer::singleShot(15000, &exportJob, &VideoExport::cancel);
    ExportSettings output{width, height, 30, 12, false};
    output.canvas = {width, height, 30};
    output.studioEncodeProfile = "High";
    output.rangeStartMs = from;
    output.rangeDurationMs = qRound64(count * 1000. / 30);
    exportJob.start(clips, path, output);
    if (exportJob.isRunning()) loop.exec();
    if (!success) return false;
    QProcess decode;
    decode.start(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-i", path, "-an",
        "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"});
    if (!decode.waitForFinished(10000) || decode.exitCode()) return false;
    rgb = decode.readAllStandardOutput();
    return rgb.size() == count * bytes;
}

bool render(const EditClip& clip, const QString& path, QByteArray& rgb, qint64 from = 0, int count = 36)
{
    return renderSet({clip}, path, rgb, from, count);
}

double difference(const QByteArray& a, int frame, const QByteArray& b, int other)
{
    qint64 sum = 0;
    for (int i = 0; i < bytes; ++i)
        sum += qAbs(int(uchar(a.at(frame * bytes + i))) - int(uchar(b.at(other * bytes + i))));
    return sum / double(bytes);
}
}

int verifyImpactSync()
{
    QTemporaryDir dir;
    CHECK_HIT(dir.isValid());
    EditClip video, sound;
    video.path = dir.filePath("plate.png");
    video.timelineStartMs = 333;
    video.sourceDurationMs = video.endMs = 1300;
    QImage image(640, 360, QImage::Format_RGB32);
    image.fill(QColor("#1c3351"));
    {
        QPainter p(&image);
        p.setPen(QPen(QColor("#f6e59d"), 9));
        for (int x = 0; x < 630; x += 47) p.drawLine(x, 0, x + 45, 360);
        p.drawEllipse(QPoint(320,180), 136, 136);
    }
    CHECK_HIT(image.save(video.path));
    sound.track = -1;
    sound.path = dir.filePath("pulse.wav");
    sound.timelineStartMs = 180;
    sound.startMs = 200;
    sound.sourceDurationMs = sound.endMs = 3400;
    sound.speed = 2.;
    sound.music.beats = {100, 200, 500, 900, 1200, 1600, 2350, 3200, 3400};
    sound.music.bassHits = {900, 1600};
    sound.music.transients = {900, 921, 925, 1600};
    ImpactSchedule hits;
    QString error;
    // Timeline times [530,680,880,1255] align to project frames [32,41,53,75].
    // The shot starts at frame 20. 330 and 1680 lie outside the video.
    CHECK_HIT(impactSchedule(video, sound, 60, {}, hits, error));
    CHECK_HIT(hits.localPeaks == QList<qint64>({200, 350, 550, 917}));
    CHECK_HIT(impactSchedule(video, sound, 60, {RhythmSource::Beat, 2, 1}, hits, error));
    CHECK_HIT(hits.localPeaks == QList<qint64>({350, 917}));
    CHECK_HIT(impactSchedule(video, sound, 60, {RhythmSource::Transient}, hits, error));
    CHECK_HIT(hits.localPeaks == QList<qint64>({200, 550}) && hits.merged == 2);
    CHECK_HIT(!impactSchedule(video, sound, 60, {RhythmSource::Bass, 2, 2}, hits, error));
    auto cropped = video;
    cropped.sampleOffsetMs = 110;
    CHECK_HIT(impactSchedule(cropped, sound, 60, {RhythmSource::Bass}, hits, error));
    CHECK_HIT(hits.localPeaks == QList<qint64>({207, 557}));
    auto ramp = sound;
    ramp.velocity = {{200, .5}, {1400, 2.}, {2290, 1.}};
    CHECK_HIT(impactSchedule(video, ramp, 60, {}, hits, error));
    for (auto m : hits.localPeaks)
        CHECK_HIT(std::any_of(ramp.music.beats.cbegin(), ramp.music.beats.cend(), [&](auto src) {
            return src >= ramp.startMs && src < ramp.endMs
                && qAbs(333 + m - (ramp.timelineStartMs + ramp.localTimeForSource(src))) <= 9;
        }));
    EditProject scene;
    scene.clips = {video, sound};
    scene.canvas = {320, 180, 60};
    scene.media = {video.path, sound.path};
    const auto original = scene;
    int cursor = 0;
    // Timeline events are independent of source speed, soundtrack and
    // terminology in the marker name. Ranges fire on the in point only.
    EditProject tagged;
    tagged.canvas = scene.canvas;
    tagged.media = {video.path};
    tagged.clips = {video};
    tagged.markers = {{0,-1,"Outside",TimelineMarker::Block},
        {530,-1,"A",TimelineMarker::Contact},{550,-1,"Dodged",TimelineMarker::Note},
        {680,-1,"Guard",TimelineMarker::Block},{750,-1,"Hit",TimelineMarker::Camera},
        {880,-1,"B",TimelineMarker::Contact},{1255,-1,"Shield",TimelineMarker::Block},
        {1290,-1,"Turn",TimelineMarker::Counter},{1310,1400,"Peak",TimelineMarker::Highlight},
        {1633,-1,"At the exclusive end",TimelineMarker::Block}};
    CHECK_HIT(markerImpactSchedule(video,tagged.markers,60,{RhythmSource::Contacts},hits,error));
    CHECK_HIT(hits.markers == 4 && hits.localPeaks == QList<qint64>({200,350,550,917}));
    CHECK_HIT(markerImpactSchedule(cropped,tagged.markers,60,{RhythmSource::Hits},hits,error));
    CHECK_HIT(hits.localPeaks == QList<qint64>({207,557}));
    CHECK_HIT(markerImpactSchedule(video,tagged.markers,60,{RhythmSource::Blocks,2,1},hits,error));
    CHECK_HIT(hits.localPeaks == QList<qint64>({917}));
    CHECK_HIT(markerImpactSchedule(video,tagged.markers,60,{RhythmSource::Highlights},hits,error));
    CHECK_HIT(hits.localPeaks == QList<qint64>({983}));
    CHECK_HIT(markerImpactSchedule(video,tagged.markers,60,{RhythmSource::Counters},hits,error));
    CHECK_HIT(hits.localPeaks == QList<qint64>({950}));
    CHECK_HIT(!markerImpactSchedule(video,tagged.markers,60,{RhythmSource::Bass},hits,error));
    auto ramped = video;
    ramped.endMs = ramped.sourceDurationMs = 8000;
    ramped.timelineStartMs = 0;
    ramped.velocity = {{0,1.},{3000,1.5},{6000,1.}};
    for (const int rate : {24,30,60}) {
        const QList<TimelineMarker> events{{0,-1,"",TimelineMarker::Block},{3000,-1,"",TimelineMarker::Contact},
            {3001,-1,"",TimelineMarker::Block},{ramped.timelineEndMs(),-1,"",TimelineMarker::Block}};
        CHECK_HIT(markerImpactSchedule(ramped,events,rate,{RhythmSource::Contacts},hits,error));
        CHECK_HIT(hits.localPeaks==QList<qint64>({0,3000}) && hits.merged==1 && hits.markers==3);
    }
    auto commands = directCopilotCommand("Camera shake on every contact", {});
    CHECK_HIT(commands.size()==1 && validateCopilotPlan(tagged,cursor,commands,error));
    auto testMarks=tagged;
    CHECK_HIT(applyCreativeBatch(testMarks,cursor,commands,error) && testMarks.markers==tagged.markers);
    CHECK_HIT(!testMarks.clips[0].creativeEffects.isEmpty());
    for (const auto& fx : testMarks.clips[0].creativeEffects) CHECK_HIT(fx.id!="color.exposure");
    const auto guards=directCopilotCommand("Anime impact on every other block without flash", {});
    bool groupIntent = false;
    const auto request = QStringLiteral("Anime impact on every other block without flash across all selected clips.");
    CHECK_HIT(directCopilotCommand(request, {}, &groupIntent) == guards && groupIntent);
    CHECK_HIT(directCopilotCommand(request, {}).isEmpty());
    CHECK_HIT(!directCopilotCommand("Camera shake on every hit", {}, &groupIntent).isEmpty() && !groupIntent);
    CHECK_HIT(guards.size()==1 && guards.first().toObject()["parameters"].toObject()["rhythm"].toInt()==6
        && guards.first().toObject()["parameters"].toObject()["every"].toInt()==2);
    auto noMarks=tagged;
    noMarks.markers.clear();
    const auto untouched=noMarks;
    CHECK_HIT(!applyCreativeBatch(noMarks,cursor,guards,error) && noMarks==untouched && !error.isEmpty());
    auto actions = directCopilotCommand("Add impacts on every other beat", {});
    CHECK_HIT(actions.size() == 1 && validateCopilotPlan(scene, cursor, actions, error));
    CHECK_HIT(applyCreativeBatch(scene, cursor, actions, error) && scene.clips[1] == sound);
    const auto& layers = scene.clips.at(0).creativeEffects;
    // The two 360 ms pulses are 350 ms apart. Their tails meet at
    // one shared zero at 480 ms. The shorter shake keeps both zero keys.
    CHECK_HIT(layers.size() == 2 && layers.first().keys.size() == 5 && layers.last().keys.size() == 6);
    CHECK_HIT(creativeValueAt(layers.first(), 480) == 0);
    for (const auto& layer : layers) {
        CHECK_HIT(layer.id != "color.exposure" && creativeValueAt(layer, 200) == layer.value
            && creativeValueAt(layer, 550) == layer.value && creativeValueAt(layer, 915) == 0);
    }
    auto alt = directCopilotCommand("Camera shake on every 3rd bass hit with flash", {});
    CHECK_HIT(alt.first().toObject().value("tool") == "impact.recoil.sync"
        && alt.first().toObject().value("parameters").toObject().value("every").toInt() == 3
        && alt.first().toObject().value("parameters").toObject().value("rhythm").toInt() == 2);
    const auto copy = scene;
    const auto anime = directCopilotCommand("Add a manga rush here without flash", {});
    CHECK_HIT(anime.size() == 1 && anime.first().toObject().value("tool") == "impact.manga"
              && !anime.first().toObject().value("parameters").toObject().value("flash").toBool(true));
    const auto rings = directCopilotCommand("Shockwaves on every other beat", {});
    CHECK_HIT(rings.size() == 1 && rings.first().toObject().value("tool") == "impact.wave.sync");
    auto timed = original;
    QJsonObject wave = rings.first().toObject();
    auto where = wave["parameters"].toObject();
    where.insert("centerX",.18);
    where.insert("centerY",.84);
    wave.insert("parameters",where);
    CHECK_HIT(applyCreativeBatch(timed,cursor,{wave},error) && timed.clips.at(1) == sound);
    int radialCount = 0;
    for (const auto& layer : timed.clips.at(0).creativeEffects) {
        if (!isRadialEffect(layer)) continue;
        ++radialCount;
        CHECK_HIT(layer.centerX == .18 && layer.centerY == .84);
    }
    CHECK_HIT(radialCount == 2);
    const auto accepted = timed;
    where.insert("centerX",1.01);
    wave.insert("parameters",where);
    CHECK_HIT(!applyCreativeBatch(timed,cursor,{wave},error) && timed == accepted);
    // A reached endpoint is visually clear. Interpolating back to zero
    // between hits would create a second, backwards-moving ring.
    auto two = video;
    CHECK_HIT(applyImpactSeries(two,"impact.wave",{130,900},300,100,false,error));
    bool foundRing = false;
    for (const auto& layer : std::as_const(two.creativeEffects)) {
        if (layer.id != "distort.shockwave") continue;
        foundRing = true;
        CHECK_HIT(creativeValueAt(layer,130) == 24 && creativeValueAt(layer,900) == 24);
        for (int t=370;t<872;++t) CHECK_HIT(creativeValueAt(layer,t) == 100);
        for (int t=873;t<1160;++t) CHECK_HIT(creativeValueAt(layer,t) >= creativeValueAt(layer,t-1));
    }
    CHECK_HIT(foundRing);
    auto bad = actions[0].toObject();
    bad.insert("parameters", QJsonObject{{"sourceIndex", 98}});
    CHECK_HIT(!applyCreativeBatch(scene, cursor, {bad}, error) && scene == copy);
    auto longVideo = video;
    longVideo.timelineStartMs = 0;
    longVideo.sourceDurationMs = longVideo.endMs = 45000;
    QList<qint64> many;
    for (int i = 0; i < 90; ++i) many.append(100 + 492 * i);
    CHECK_HIT(applyImpactSeries(longVideo, "impact.burst", many, 470, 85, false, error));
    CHECK_HIT(longVideo.creativeEffects.size() == 12);
    for (const auto& fx : longVideo.creativeEffects) CHECK_HIT(fx.keys.size() <= 128 && validCreativeEffect(fx));
    auto replay = longVideo;
    replay.creativeEffects.clear();
    CHECK_HIT(applyCreativePreset(replay, creativePreset(longVideo), error) && replay == longVideo);
    const auto clone = replay;
    CHECK_HIT(!applyImpactSeries(replay, "impact.burst", {100, 101}, 300, 100, true, error) && replay == clone);
    for (int i = 0; i < 300; ++i) many.append(44100 + i * 30);
    replay.sourceDurationMs = replay.endMs = 70000;
    const auto beforeOverflow = replay;
    CHECK_HIT(!applyImpactSeries(replay, "impact.burst", many, 470, 85, true, error) && replay == beforeOverflow);
    for (const auto& style : impactStyles()) {
        auto dense = video;
        CHECK_HIT(applyImpactSeries(dense, style.id, {0, 130, 385, 940, 1299}, style.durationMs, 100, true, error));
        for (const auto& layer : dense.creativeEffects) {
            CHECK_HIT(validCreativeEffect(layer));
            if (layer.id == "camera.zoom")
                for (const int t : {0, 130, 385, 940, 1299}) CHECK_HIT(creativeValueAt(layer, t) == layer.value);
        }
    }
    auto base = video;
    base.timelineStartMs = 0;
    base.endMs = base.sourceDurationMs = 1200;
    auto pattern = base;
    const QList<TimelineMarker> marks{{200,-1,"",TimelineMarker::Contact},{400,-1,"Miss",TimelineMarker::Note},
        {600,-1,"",TimelineMarker::Block},{1000,-1,"",TimelineMarker::Contact}};
    CHECK_HIT(markerImpactSchedule(base,marks,30,{RhythmSource::Contacts},hits,error));
    CHECK_HIT(applyImpactSeries(pattern,"impact.strike",hits.localPeaks,180,100,false,error));
    QByteArray a, b, c;
    CHECK_HIT(render(base, dir.filePath("base.mp4"), a) && render(pattern, dir.filePath("pattern.mp4"), b));
    CHECK_HIT(render(pattern, dir.filePath("excerpt.mp4"), c, 400, 12));
    for (int i : {6, 18, 30}) {
        const double peak = difference(b, i, a, i);
        const double tail = difference(b, i+5, a, i+5);
        qInfo() << "Accent" << i << "mean RGB change" << peak << "tail" << tail;
        CHECK_HIT(peak > 8. && tail < 4.);
    }
    for (int i = 0; i < 12; ++i) CHECK_HIT(difference(c, i, b, i+12) < 6.);
    // A window spanning two layer groups, with many offscreen markers.
    CHECK_HIT(render(longVideo, dir.filePath("long.mp4"), c, 20400, 24));
    EditProject reopened;
    const auto file = dir.filePath("pattern.cazyai");
    scene.clips[0] = longVideo;
    CHECK_HIT(scene.save(file, error) && EditProject::load(file, reopened, error) && reopened == scene);
    const auto wait = [](auto ready, int timeout) {
        QElapsedTimer elapsed;
        elapsed.start();
        while (!ready() && elapsed.elapsed() < timeout) { QApplication::processEvents(); QThread::msleep(8); }
        return ready();
    };
    // The selection can include a bed, an overlay and a title. Cadence
    // counts one event per time in the union of selected picture ranges.
    {
        EditProject p;
        p.canvas = {320, 180, 25};
        p.videoTracks = 3;
        auto shot = base;
        shot.endMs = shot.sourceDurationMs = 800;
        for (int t : {0, 800, 1800, 400}) {
            shot.timelineStartMs = t;
            p.clips.append(shot);
        }
        p.clips[3].track = 1;
        p.clips.append(sound);
        EditClip title;
        title.title = "Leave alone";
        title.track = 2;
        title.endMs = 2600;
        p.clips.append(title);
        const QSet<int> selected{5, 1, 4, 0, 3, 2};
        for (int t : {120,400,800,840,1200,1600,1760,1840,2080,2600})
            p.markers.append(TimelineMarker{t,-1,"",TimelineMarker::Contact});
        ImpactBatch accents;
        CHECK_HIT(impactSchedule(p, selected, -1, {RhythmSource::Contacts,2,0,80}, accents,error));
        CHECK_HIT(accents.markers == 7 && accents.used == 4 && accents.peaks.size() == 4
            && accents.peaks.value(0) == QList<qint64>{120}
            && accents.peaks.value(1) == QList<qint64>({0,400})
            && accents.peaks.value(2) == QList<qint64>{280}
            && accents.peaks.value(3) == QList<qint64>{400});
        CHECK_HIT(impactSchedule(p, selected, -1, {RhythmSource::Contacts,1,0,80}, accents,error));
        CHECK_HIT(accents.markers == 7 && accents.used == 6 && accents.merged == 1);
        auto trimmed = p;
        auto& sped = trimmed.clips[2];
        sped.sampleOffsetMs = 103;
        sped.velocity = {{0, 1.}, {300,.6}, {790,1.}};
        CHECK_HIT(impactSchedule(trimmed, selected, -1, {RhythmSource::Contacts,2,0,80}, accents,error));
        CHECK_HIT(accents.peaks[2].first() == 297);
        auto bedOnly = p;
        bedOnly.clips[4].timelineStartMs = 1800;
        CHECK_HIT(!impactSources(bedOnly, 0).contains(4) && impactSources(bedOnly, selected).contains(4));
        CHECK_HIT(impactSchedule(bedOnly, selected, 4, {RhythmSource::Bass}, accents,error));
        CHECK_HIT(accents.peaks.keys() == QList<int>{2});
        CHECK_HIT(!impactSchedule(p, {1,22}, -1, {RhythmSource::Contacts}, accents,error));
        CHECK_HIT(accents.peaks.isEmpty() && !error.isEmpty());

        // No partial change, even on an earlier layer, when a later clip is full.
        auto full = p;
        for (int j = 0; j < 32; ++j) full.clips[2].creativeEffects.append(pattern.creativeEffects.first());
        ImpactDialog locked(full, 0, 120, nullptr, selected);
        locked.selectRhythm("impact.strike", RhythmSource::Contacts, 2, false);
        auto* group = locked.findChild<QCheckBox*>("impactAcrossClips");
        auto* apply = locked.findChild<QPushButton*>("applyImpact");
        CHECK_HIT(group && apply && !group->isChecked() && apply->isEnabled());
        group->click();
        CHECK_HIT(!apply->isEnabled() && locked.resultProject() == full);
        group->click();
        CHECK_HIT(apply->isEnabled() && locked.resultProject().clips[2] == full.clips.at(2));
        locked.reject();
    }
    {
        // A cut must not restart every-other-hit selection. The middle
        // picture stays clean, even when this is the initially focused clip.
        EditProject p;
        p.canvas = {320,180,30};
        p.markers = marks;
        auto shot = base;
        shot.endMs = shot.sourceDurationMs = 400;
        for (int t : {0,400,800}) {
            shot.timelineStartMs = t;
            p.clips.append(shot);
        }
        ImpactDialog group(p, 1, 200, nullptr, {1,2,0});
        group.selectRhythm("impact.strike", RhythmSource::Contacts, 2, false, true);
        auto* include = group.findChild<QCheckBox*>("impactAcrossClips");
        auto* focus = group.findChild<QComboBox*>("impactInspectClip");
        auto* defaults = group.findChild<QPushButton*>("impactResetDefaults");
        CHECK_HIT(include && focus && defaults);
        CHECK_HIT(include->isChecked());
        CHECK_HIT(group.grouped() && focus->count() == 2 && group.previewIndex() == 0);
        focus->setCurrentIndex(1);
        CHECK_HIT(group.previewIndex() == 2 && group.localPeak() == 200);
        const auto result = group.resultProject();
        CHECK_HIT(result.clips.at(1) == p.clips.at(1) && !result.clips.at(0).creativeEffects.isEmpty()
                  && !result.clips.at(2).creativeEffects.isEmpty() && result.markers == marks);
        defaults->click();
        CHECK_HIT(!group.grouped() && group.previewIndex() == 1);
        group.reject();
        QByteArray reference, processed;
        CHECK_HIT(renderSet(p.clips, dir.filePath("before.mp4"),reference,0,36));
        CHECK_HIT(renderSet(result.clips, dir.filePath("after.mp4"),processed,0,36));
        for (int i : {6,18,30}) {
            const auto shift = difference(processed,i,reference,i);
            qInfo() << "Group impact frame" << i << "mean RGB change" << shift;
            CHECK_HIT(i == 18 ? shift < 4. : shift > 8.);
        }
    }
    ImpactDialog editor(original, 0, 180);
    editor.setAttribute(Qt::WA_DontShowOnScreen);
    editor.show();
    editor.selectRhythm("impact.strike", RhythmSource::Beat, 2, false);
    auto* strip = editor.findChild<QSlider*>("impactStrip");
    auto* play = editor.findChild<QPushButton*>("impactPlay");
    auto* add = editor.findChild<QPushButton*>("applyImpact");
    auto* first = editor.findChild<QSpinBox*>("impactPhase");
    auto* flash = editor.findChild<QCheckBox*>("impactFlash");
    CHECK_HIT(strip && first && flash && play && add && !flash->isChecked());
    CHECK_HIT(add->isEnabled() && strip->maximum() == 1 && editor.localPeak() == 200);
    strip->setValue(1);
    CHECK_HIT(editor.localPeak() == 550 && editor.resultProject() == copy);
    first->setValue(2);
    CHECK_HIT(editor.localPeak() == 350);
    CHECK_HIT(wait([&] { return play->isEnabled(); }, 12000));
    if (const auto folder = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !folder.isEmpty())
        editor.grab().save(QDir(folder).filePath("beat-designer.png"));
    editor.resize(570, 418);
    QApplication::processEvents();
    CHECK_HIT(editor.rect().contains(add->mapTo(&editor, add->rect().bottomRight())));
    auto* defaults = editor.findChild<QPushButton*>("impactResetDefaults");
    auto* soundtrack = editor.findChild<QComboBox*>("impactSource");
    auto* gap = editor.findChild<QSpinBox*>("impactGap");
    CHECK_HIT(defaults && soundtrack && gap && editor.rect().contains(defaults->mapTo(&editor, defaults->rect().center())));
    const auto selectedAudio = soundtrack->currentData();
    gap->setValue(500);
    flash->setChecked(true);
    defaults->click();
    CHECK_HIT(editor.isVisible() && soundtrack->currentData() == selectedAudio && !flash->isChecked());
    CHECK_HIT(gap->value() == 150 && first->maximum() == 1 && first->value() == 1);
    CHECK_HIT(editor.findChild<QSpinBox*>("impactEvery")->value() == 1 && strip->maximum() == 3);
    CHECK_HIT(editor.resultProject().clips.at(1) == sound);
    editor.reject();
    CHECK_HIT(original.clips.at(0).creativeEffects.isEmpty());
    const auto primary = qEnvironmentVariable("CAZY_TEST_PRIMARY");
    if (primary.isEmpty() || !QFileInfo::exists(QDir(primary).filePath("Dependencies/CopilotAudio/Scripts/python.exe")))
        return 0;

    CHECK_HIT(saveCazyStorageConfig({primary, {}, 0}, error));
    QProcess source;
    source.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-f", "lavfi",
        "-i", "aevalsrc=if(lt(mod(t+0.25\\,0.50)\\,0.050)\\,0.8*sin(603*t)*exp(-65*mod(t+0.25\\,0.50))\\,0):s=44100:d=10",
        "-c:a", "pcm_s16le", sound.path});
    CHECK_HIT(source.waitForFinished(15000) && !source.exitCode());
    auto test = original;
    sound.timelineStartMs = sound.startMs = 0;
    sound.speed = 1.;
    sound.music = {};
    sound.endMs = sound.sourceDurationMs = 10000;
    test.clips = {base, sound};
    test.clips[0].sourceDurationMs = test.clips[0].endMs = 10000;
    ImpactDialog measured(test, 0, 0);
    measured.setAttribute(Qt::WA_DontShowOnScreen);
    measured.show();
    measured.selectRhythm("impact.strike", RhythmSource::Beat, 2, false);
    const auto* sourceBox = measured.findChild<QComboBox*>("impactSource");
    auto* accept = measured.findChild<QPushButton*>("applyImpact");
    CHECK_HIT(accept && sourceBox && wait([&] { return sourceBox->isEnabled(); }, 65000));
    auto updated = measured.resultProject();
    const auto& observed = updated.clips.at(1).music;
    qInfo() << "Audio analysis" << observed.bpm << "BPM" << observed.beats.size() << "beats"
            << observed.transients.size() << "onsets" << observed.bassHits.size() << "bass hits";
    if (!accept->isEnabled()) qWarning() << measured.findChild<QLabel*>("impactStatus")->text();
    CHECK_HIT(accept->isEnabled() && observed.bpm > 115 && observed.bpm < 125
        && observed.beats.size() >= 18 && observed.beats.size() <= 22);
    CHECK_HIT(test.clips.at(1).music == ClipMusic{} && test.clips.at(0).creativeEffects.isEmpty());
    CHECK_HIT(updated.save(file, error) && EditProject::load(file, reopened, error) && reopened == updated);
    return 0;
}

int verifyImpacts()
{
    QTemporaryDir scratch;
    CHECK_HIT(scratch.isValid());
    const auto directory = qEnvironmentVariable("CAZY_IMPACT_ARTIFACTS", scratch.path());
    CHECK_HIT(QDir().mkpath(directory));
    const auto file = [directory](const QString& name) { return QDir(directory).filePath(name); };
    QImage backdrop(640, 360, QImage::Format_RGB32);
    backdrop.fill(QColor("#172649"));
    {
        QPainter paint(&backdrop);
        paint.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < 24; ++i) {
            paint.setPen(QPen(i % 2 ? QColor("#e55f9b") : QColor("#35acdd"), 3));
            paint.drawLine(30 * i, 0, 30 * i - 75, 360);
        }
        paint.setBrush(QColor("#ffe596"));
        paint.setPen(QPen(Qt::white, 10));
        paint.drawEllipse(QPoint(320, 180), 67, 67);
        paint.setBrush(QColor("#1c253b"));
        paint.setPen(Qt::NoPen);
        paint.drawEllipse(QPoint(320, 180), 39, 39);
    }
    EditClip source;
    source.path = scratch.filePath("fixture.png");
    source.sourceDurationMs = source.endMs = 1200;
    CHECK_HIT(backdrop.save(source.path));
    const auto untouched = source;
    QString error;
    QByteArray base;
    CHECK_HIT(render(source, file("without.mp4"), base));
    extern int radialTestDevice();
    const int device = radialTestDevice();
    CHECK_HIT(device == 0 || device == 77);
    for (const auto& style : impactStyles()) {
        auto edited = source;
        CHECK_HIT(applyImpact(edited, style.id, 500, style.durationMs, 100, true, error));
        CHECK_HIT(edited.creativeEffects.size() >= 2 && edited.keyframes.isEmpty());
        EditProject project;
        project.media = {source.path};
        project.clips = {edited};
        EditProject restored;
        const auto saved = scratch.filePath("effect.cazyai");
        CHECK_HIT(project.save(saved, error) && EditProject::load(saved, restored, error) && project == restored);
        auto replay = source;
        CHECK_HIT(applyCreativePreset(replay, creativePreset(edited), error) && replay == edited);
        if (style.hasCenter && device == 77) {
            qInfo() << "No GPU for" << style.name << "render. Project and timing checks active.";
            continue;
        }
        QByteArray with;
        CHECK_HIT(render(replay, file(style.id + ".mp4"), with));
        const auto change = difference(with, 15, base, 15);
        const auto after = difference(with, 35, base, 35);
        qInfo() << style.id << "peak mean RGB change" << change << "after recovery" << after;
        CHECK_HIT(change > 2. && after < 5.);
        for (const auto ms : {0, 1199}) {
            auto test = source;
            CHECK_HIT(applyImpact(test, style.id, ms, 120, 200, false, error));
            for (const auto& layer : test.creativeEffects)
                CHECK_HIT(layer.id != "color.exposure" && validCreativeEffect(layer));
        }
        if (style.id == "impact.burst") {
            QByteArray crop;
            CHECK_HIT(render(replay, file("crop.mp4"), crop, 400, 9));
            for (int f = 0; f < 9; ++f) CHECK_HIT(difference(crop, f, with, 12 + f) < 6.);
        }
    }
    auto full = source;
    for (int i = 0; i < 31; ++i) full.creativeEffects.append({"style.flip", 0});
    const auto prior = full;
    CHECK_HIT(!applyImpact(full, "impact.burst", 500, 500, 100, true, error) && full == prior);
    auto shake = source;
    shake.creativeEffects = {{"camera.shake", 1.5}};
    QByteArray moving, trimmed;
    CHECK_HIT(render(shake, file("shake.mp4"), moving));
    trimClip(shake, 400, 1200, 0);
    CHECK_HIT(shake.creativeEffects.first().keyOffsetMs == 400);
    auto reload = shake;
    reload.creativeEffects.clear();
    CHECK_HIT(applyCreativePreset(reload, creativePreset(shake), error) && reload == shake);
    CHECK_HIT(render(reload, file("shaketrim.mp4"), trimmed, 0, 24));
    for (int i = 0; i < 24; ++i) CHECK_HIT(difference(moving, i+12, trimmed, i) < 6.);
    auto edge = source;
    edge.path = scratch.filePath("flat.png");
    backdrop.fill(QColor("#a0a0a0"));
    CHECK_HIT(backdrop.save(edge.path));
    edge.creativeEffects = {{"camera.shake", .1}};
    QByteArray flat;
    CHECK_HIT(render(edge, file("subpixel.mp4"), flat));
    for (const auto sample : std::as_const(flat)) CHECK_HIT(uchar(sample) > 120);

    EditProject plan;
    plan.clips = {source};
    plan.clips[0].timelineStartMs = 750;
    CopilotContext context;
    context.playheadMs = 1250;
    auto actions = directCopilotCommand("Add a prismatic burst here without flash", context);
    int selection = 0;
    CHECK_HIT(!actions.isEmpty() && validateCopilotPlan(plan, 0, actions, error));
    CHECK_HIT(applyCreativeBatch(plan, selection, actions, error));
    CHECK_HIT(plan.clips[0].creativeEffects.size() == 4);
    for (const auto& effect : plan.clips[0].creativeEffects) {
        CHECK_HIT(effect.id != "color.exposure" && creativeValueAt(effect, 500) > 0);
    }
    EditProject preview;
    preview.clips = {source};
    preview.canvas = {320, 180, 30};
    ImpactDialog dialog(preview, 0, 500);
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();
    auto* style = dialog.findChild<QComboBox*>("impactStyle");
    auto* flash = dialog.findChild<QCheckBox*>("impactFlash");
    auto* value = dialog.findChild<QSpinBox*>("impactStrength");
    auto* compare = dialog.findChild<QPushButton*>("impactCompare");
    auto* apply = dialog.findChild<QPushButton*>("applyImpact");
    auto* play = dialog.findChild<QPushButton*>("impactPlay");
    auto* pos = dialog.findChild<QSlider*>("impactPosition");
    auto* monitor = dialog.findChild<QLabel*>("impactMonitor");
    CHECK_HIT(style && flash && value && compare && apply && play && pos && monitor);
    auto* cx = dialog.findChild<QDoubleSpinBox*>("impactCenterX");
    auto* cy = dialog.findChild<QDoubleSpinBox*>("impactCenterY");
    auto* home = dialog.findChild<QPushButton*>("impactRecenter");
    auto* pick = dialog.findChild<QPushButton*>("impactPickCenter");
    CHECK_HIT(cx && cy && home && pick && !cx->isVisible() && !pick->isVisible());
    style->setCurrentIndex(style->findData("impact.manga"));
    CHECK_HIT(cx->isVisible() && cy->isVisible());
    cx->setValue(27);
    cy->setValue(75);
    const auto custom = dialog.resultClip();
    CHECK_HIT(custom.creativeEffects.at(2).centerX == .27 && custom.creativeEffects.at(3).centerY == .75);
    QKeyEvent confirm(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(value, &confirm);
    CHECK_HIT(dialog.isVisible() && confirm.isAccepted() && pick->isEnabled());
    bool opened = false;
    QTimer::singleShot(0, &dialog, [&] {
        auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        opened = modal && modal->objectName() == "fxInputDialog";
        if (modal) modal->reject();
    });
    pick->click();
    CHECK_HIT(opened && dialog.resultClip() == custom);
    home->click();
    CHECK_HIT(dialog.resultClip().creativeEffects.at(2).centerX == .5 && cy->value() == 50);
    auto* defaults = dialog.findChild<QPushButton*>("impactResetDefaults");
    auto* duration = dialog.findChild<QSpinBox*>("impactDuration");
    CHECK_HIT(defaults && duration);
    const auto unmodified = dialog.resultClip();
    cx->setValue(15);
    cy->setValue(14);
    value->setValue(55);
    duration->setValue(570);
    flash->setChecked(false);
    compare->click();
    defaults->click();
    CHECK_HIT(dialog.isVisible() && apply->isEnabled() && !compare->isChecked());
    CHECK_HIT(value->value() == 100 && duration->value() == 420 && flash->isChecked());
    CHECK_HIT(style->currentData() == "impact.manga" && cx->value() == 50 && cy->value() == 50);
    CHECK_HIT(dialog.resultClip() == unmodified && dialog.localPeak() == 500);
    const auto ready = [&] {
        QElapsedTimer timer;
        timer.start();
        while (!play->isEnabled() && timer.elapsed() < 12000) {
            QApplication::processEvents();
            QThread::msleep(10);
        }
        return play->isEnabled() && !monitor->pixmap().isNull() && pos->maximum() > 8;
    };
    style->setCurrentIndex(style->findData("impact.burst"));
    flash->setChecked(false);
    value->setValue(175);
    value->setValue(150);
    CHECK_HIT(ready() && dialog.resultClip().creativeEffects.size() == 4);
    play->click();
    pos->setValue(10);
    const auto burst = monitor->pixmap().toImage();
    if (directory != scratch.path()) dialog.grab().save(file("designer.png"));
    compare->click();
    CHECK_HIT(!apply->isEnabled() && ready());
    play->click();
    pos->setValue(10);
    CHECK_HIT(monitor->pixmap().toImage() != burst);
    compare->click();
    CHECK_HIT(apply->isEnabled());
    apply->click();
    CHECK_HIT(dialog.result() == QDialog::Accepted && source == untouched);
    return 0;
}

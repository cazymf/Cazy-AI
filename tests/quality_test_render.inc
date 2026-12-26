// This test goes through the Studio callbacks, both renders and a decoded
// MP4. Keep every source, preference and failure probe in the test folder.
#include <QDoubleSpinBox>
#include <QThread>

bool Studio::verifyQualityTest(const QDir& scratch)
{
    using Placement = QualityTest::Placement;
    using Range = QualityTest::Range;
    QLabel* message = nullptr;
#define CHECK_TRIAL(expr) do { if (!(expr)) { \
    qWarning().noquote() << "Test render" << __LINE__ << #expr << (message ? message->text() : QString{}); \
    return false; } } while (false)
    const auto tool = [&](QStringList args, QByteArray* captured = nullptr) {
        QProcess process;
        process.start(VideoExport::ffmpegExecutable(), QStringList{"-v", "error", "-nostdin", "-n", "-xerror"} + args);
        if (!process.waitForFinished(20000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
            qWarning() << process.readAllStandardError();
            return false;
        }
        if (captured) *captured = process.readAllStandardOutput();
        return true;
    };
    const auto input = scratch.filePath("numbered.mp4");
    // A binary stripe identifies every 24 fps source frame. Hold frame
    // 14 until 23 to exercise marks on either side of a VFR gap.
    CHECK_TRIAL(tool({"-f", "lavfi", "-i",
        "nullsrc=s=320x180:r=24:d=10,geq=lum='if(lt(Y,32),if(bitand(floor(N/pow(2,floor(X/40))),1),230,20),94)'"
        ":cb='if(lt(Y,16),128,91)':cr='if(lt(Y,16),128,206)',select='not(between(n,15,22))'",
        "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=10", "-c:a", "aac",
        "-pix_fmt", "yuv420p", "-c:v", "libopenh264", "-g", "48", "-video_track_timescale", "24000",
        "-fps_mode", "passthrough", input}));
    EditClip a, b, title;
    a.path = input;
    a.endMs = 6000;
    a.sourceDurationMs = 10000;
    b = a;
    b.startMs = b.timelineStartMs = 5500;
    b.endMs = 10000;
    b.transitionStyle = "fade";
    b.transitionMs = 500;
    b.look = ClipLook::Monochrome;
    b.effect = ClipEffect::Sharpen;
    title.title = "TEST";
    title.titleSize = 110;
    title.track = 1;
    title.timelineStartMs = 5250;
    title.endMs = 1500;
    EditProject fixture;
    fixture.canvas = {320, 180, 24};
    fixture.media = {input};
    fixture.clips = {a, b, title};
    QString detail;
    CHECK_TRIAL(fixture.save(scratch.filePath("timeline.cazyai"), detail));

    const Range all{0, 10000}, markA{620, 1020}, markB{680, 1030};
    const QualityTest::Source edit{fixture.clips, all, 24, 1200};
    const auto suggested = QualityTest::choose(edit, Placement::Recommended, 4);
    CHECK_TRIAL(suggested.valid() && suggested.frames == 96 && suggested.range.first <= 5500
        && suggested.range.second >= 6000 && suggested.reasons.contains("Transition"));
    CHECK_TRIAL((QualityTest::choose(edit, Placement::Manual, 5, 9800).range == Range{5000, 10000}));
    CHECK_TRIAL((QualityTest::choose(edit, Placement::Playhead, 3).range == Range{0, 3000}));
    CHECK_TRIAL(!QualityTest::choose({fixture.clips, {10, 11}, 24}, Placement::Manual, 4).valid());
    auto weighted = edit;
    weighted.clips.first().velocity = {{0, 1.}, {900, .25}, {1500, 1.}};
    weighted.clips.first().motionInterpolation = weighted.clips.first().rifeInterpolation = true;
    weighted.clips.first().endMs = 2600;
    const auto ai = QualityTest::choose(weighted, Placement::Recommended, 3);
    CHECK_TRIAL(ai.valid() && ai.range.first < 2000 && ai.reasons.contains("RIFE")
        && ai.reasons.contains("Speed ramp"));
    auto sound = a;
    sound.track = -1;
    CHECK_TRIAL(!QualityTest::choose({{sound}, all, 24}, Placement::Recommended, 4).valid());

    const auto sentinel = scratch.filePath("previous.mp4");
    CHECK_TRIAL(QFile::copy(input, sentinel));
    QSettings store;
    store.setValue("qualityLab/lastOutput", sentinel);
    const QJsonObject recipe{{"preset", "Clean"}, {"fps", 0}, {"quality", "Maximum"},
        {"frame_method", "Native / Duplicate"}, {"upscale", "Lanczos"}, {"sharpen", 0}, {"denoise", 0},
        {"restoration_model", "Off"}, {"motion_blur", 0}, {"motion_blur_mode", "Temporal mix"},
        {"contrast", 100}, {"saturation", 100}, {"encoder", "Auto / NVIDIA NVENC"}};
    store.setValue("qualityLab/lastRecipe", QJsonDocument(recipe).toJson());
    open(fixture, {});
    selectClip(0);
    openQualityLab();
    CHECK_TRIAL(qualityLab);
    const auto child = [&](const QString& name) { return qualityLab->findChild<QPushButton*>(name); };
    auto* sample = child("qualitySample");
    auto* retry = child("qualityRetryTest");
    auto* result = child("qualityOpenTest");
    auto* scope = qualityLab->findChild<QComboBox*>("qualityTimelineScope");
    auto* rate = qualityLab->findChild<QComboBox*>("qualityLab_fps");
    message = qualityLab->findChild<QLabel*>("qualityLabStatus");
    CHECK_TRIAL(sample && retry && result && scope && rate && message && sample->text().contains("Test"));
    QTimer dismiss;
    int confirmations = 0;
    connect(&dismiss, &QTimer::timeout, this, [&] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            ++confirmations;
            qInfo() << "Quality confirmation" << box->text();
            box->reject();
        }
    });
    dismiss.start(50);
    const auto wait = [&] {
        QElapsedTimer clock;
        clock.start();
        while (qualityLab->busy() && clock.elapsed() < 60000) {
            QApplication::processEvents();
            QThread::msleep(2);
        }
        return !qualityLab->busy();
    };
    const auto request = [&](Placement mode, int length, double at, bool again = false) {
        QTimer click;
        click.setSingleShot(true);
        bool clicked = false;
        connect(&click, &QTimer::timeout, this, [&] {
            auto* dlg = qualityLab->findChild<QDialog*>("qualityTestDialog");
            if (!dlg) return;
            auto* position = dlg->findChild<QComboBox*>("qualityTestPlacement");
            auto* seconds = dlg->findChild<QSpinBox*>("qualityTestLength");
            auto* start = dlg->findChild<QDoubleSpinBox*>("qualityTestStart");
            auto* go = dlg->findChild<QPushButton*>("qualityTestRender");
            if (!position || !seconds || !start || !go) { dlg->reject(); return; }
            position->setCurrentIndex(position->findData(int(mode)));
            seconds->setValue(length);
            if (mode == Placement::Manual) start->setValue(at);
            if (mode == Placement::Recommended) dlg->grab().save(scratch.filePath("recommendation.png"));
            clicked = go->isEnabled();
            if (clicked) go->click();
            else dlg->reject();
        });
        click.start(0);
        (again ? retry : sample)->click();
        return clicked && qualityLab->busy();
    };
    const auto currentTest = [&] { return QDir::fromNativeSeparators(result->toolTip()); };
    const auto decode = [&](const QString& path, int frameCount, int origin, int fps = 24) {
        QByteArray rgb;
        CHECK_TRIAL(tool({"-threads", "2", "-i", path, "-an", "-fps_mode", "passthrough",
                         "-f", "rawvideo", "-pix_fmt", "rgb24", "-"}, &rgb));
        constexpr int stride = 320 * 180 * 3;
        CHECK_TRIAL(rgb.size() == frameCount * stride);
        for (int i = 0; i < frameCount; ++i) {
            const auto* pixels = reinterpret_cast<const uchar*>(rgb.constData()) + i * stride;
            int marker = 0;
            for (int bit = 0; bit < 8; ++bit)
                marker |= int(pixels[3 * (16 * 320 + 20 + 40 * bit)] > 128) << bit;
            // The last source before the sample's upper edge, excluding
            // a picture exactly on that edge. Native 24 to 60 duplicates
            // frames in an exact 3, 2 cadence.
            const auto frame = origin + ((2 * i + 1) * 24 - 1) / (2 * fps);
            const auto expected = frame >= 15 && frame < 23 ? 14 : frame;
            if (marker != expected) {
                qWarning() << "Source marker" << i << marker << expected;
                return false;
            }
            // Check an actual title and graded tail, in addition to timing.
            if (frame == 144) {
                int white = 0;
                for (int y = 60; y < 120; ++y)
                    for (int x = 100; x < 220; ++x)
                        if (pixels[3 * (y * 320 + x) + 1] > 200) ++white;
                CHECK_TRIAL(white > 30);
            }
            if (frame == 165) {
                const auto* patch = pixels + 3 * (140 * 320 + 90);
                CHECK_TRIAL(qAbs(int(patch[0]) - patch[2]) < 15);
            }
        }
        return true;
    };
    const auto completed = [&] {
        return wait() && !result->isHidden() && retry->isHidden() && message->text().startsWith("Test complete")
            && !confirmations && qualityLab->renderRange(all) == all && project == fixture
            && QSettings().value("qualityLab/lastOutput").toString() == sentinel;
    };

    CHECK_TRIAL(request(Placement::Recommended, 4, 0));
    CHECK_TRIAL(qualityLab->renderRange(all) == suggested.range);
    CHECK_TRIAL(completed());
    const auto saved = currentTest();
    CHECK_TRIAL(decode(saved, 96, int(EditFrameGrid{24}.index(suggested.range.first))));
    qualityLab->grab().save(scratch.filePath("completed.png"));

    // The sample must not shorten a three-second 60 fps test by one frame.
    rate->setCurrentText("60");
    CHECK_TRIAL(request(Placement::Manual, 3, 2.5) && completed());
    CHECK_TRIAL(rate->currentText() == "60" && decode(currentTest(), 180, 60, 60));
    rate->setCurrentText("Source");
    CHECK_TRIAL(QFileInfo(saved).isFile() && saved != currentTest());
    scope->setCurrentIndex(1);
    for (const auto marked : {markA, markB}) {
        copilotContext.rangeStartMs = marked.first;
        copilotContext.rangeEndMs = marked.second;
        CHECK_TRIAL(request(Placement::Playhead, 4, 0));
        CHECK_TRIAL(qualityLab->renderRange(marked) == marked);
        CHECK_TRIAL(completed());
        CHECK_TRIAL(decode(currentTest(), 9, int(EditFrameGrid{24}.index(marked.first))));
    }
    scope->setCurrentIndex(0);
    CHECK_TRIAL(request(Placement::Beginning, 3, 0));
    auto* preparation = qualityLab->findChild<QProgressDialog*>();
    CHECK_TRIAL(preparation && preparation->findChild<QPushButton*>());
    preparation->findChild<QPushButton*>()->click();
    CHECK_TRIAL(wait() && !retry->isHidden() && qualityLab->renderRange(all) == all);
    // An unrelated file arrives while the master is being prepared.
    // No worker is allowed to treat this as overwrite consent.
    const QDir tests(QDir(cazyExportsDirectory()).filePath("Quality Tests"));
    const auto folders = [&] { return tests.entryList(QDir::Dirs | QDir::NoDotAndDotDot); };
    const auto old = folders();
    CHECK_TRIAL(request(Placement::Beginning, 3, 0));
    auto created = folders();
    for (const auto& entry : old) created.removeAll(entry);
    CHECK_TRIAL(created.size() == 1);
    QFile arrived(tests.filePath(created.first() + "/Test 0-3000 ms.mp4"));
    CHECK_TRIAL(arrived.open(QIODevice::NewOnly | QIODevice::WriteOnly) && arrived.write("keep") == 4);
    arrived.close();
    CHECK_TRIAL(wait() && !retry->isHidden() && message->text().contains("already exists"));
    CHECK_TRIAL(arrived.open(QIODevice::ReadOnly) && arrived.readAll() == "keep");
    arrived.close();
    CHECK_TRIAL(QFile::rename(arrived.fileName(), tests.filePath(created.first() + "/kept.txt")));

    // Exercise the second cancellation path, after the edited master has
    // completed and the independent Quality Lab process has started.
    auto* stop = child("qualityCancel");
    CHECK_TRIAL(stop && request(Placement::Beginning, 3, 0, true));
    QElapsedTimer elapsed;
    elapsed.start();
    while (qualityLab->busy() && !stop->isEnabled() && elapsed.elapsed() < 15000) {
        QApplication::processEvents();
        QThread::msleep(2);
    }
    CHECK_TRIAL(stop->isEnabled());
    stop->click();
    CHECK_TRIAL(wait() && !retry->isHidden() && message->text().contains("cancel", Qt::CaseInsensitive));

    // A damaged master cannot fall back to the original video. Restore
    // the real Studio provider and retry from the same Lab afterwards.
    const auto damaged = scratch.filePath("damaged.mp4");
    QFile damagedFile(damaged);
    CHECK_TRIAL(damagedFile.open(QIODevice::NewOnly | QIODevice::WriteOnly)
                && damagedFile.write("broken") == 6);
    damagedFile.close();
    qualityLab->setTimelineProvider([&](auto done) { done(true, damaged); },
        [] { return QString("Invalid test master"); }, [] {
            return QJsonObject{{"width", 320}, {"height", 180}, {"durationMs", 3000}};
        }, [] { return 24; });
    CHECK_TRIAL(request(Placement::Beginning, 3, 0, true));
    CHECK_TRIAL(wait() && !retry->isHidden() && !message->text().contains("Test complete"));
    openQualityLab();
    CHECK_TRIAL(request(Placement::Beginning, 3, 0, true) && completed());
    CHECK_TRIAL(decode(currentTest(), 72, 0));
    CHECK_TRIAL(decode(saved, 96, int(EditFrameGrid{24}.index(suggested.range.first))));
    // Render the full project again using the ordinary two-stage path.
    const auto full = scratch.filePath("full.mp4");
    CHECK_TRIAL(qualityLab->verifyEditorTimelineRender(full));
    CHECK_TRIAL(decode(full, 240, 0));
    CHECK_TRIAL(QFileInfo(sentinel).size() == QFileInfo(input).size() && project == fixture);
    return true;
#undef CHECK_TRIAL
}

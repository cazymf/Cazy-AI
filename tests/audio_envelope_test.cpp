#include "audio_waveform.h"
#include "audio_envelope.h"
#include "edit_project.h"
#include "edit_commands.h"
#include "editor_style.h"
#include "gain_dialog.h"
#include "mixer_dialog.h"
#include "relink_media.h"
#include "retime.h"
#include "video_export.h"
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QMouseEvent>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QtEndian>
#include <cmath>
#include <cstdio>

namespace {
#define VERIFY_GAIN(test) do { if (!(test)) { std::fprintf(stderr, "Audio regression at %d %s\n", __LINE__, #test); return false; } } while (false)

bool verifyTools(const EditClip& original)
{
    auto clip = original;
    clip.timelineStartMs = 500;
    clip.speed = .5;
    clip.audioGainKeys = {{10, .3}, {150, 1.}, {1320, .95}, {1750, .4}};
    const auto before = clip;
    QString error;
    VERIFY_GAIN(AudioEnvelope::insert(clip, {800, 120, 180, 220, .25}, error));
    VERIFY_GAIN(error.isEmpty() && clip.audioGainKeys.size() == 8);
    VERIFY_GAIN(clip.audioGainKeys.at(2).sourceMs == 440 && clip.audioGainKeys.at(3).sourceMs == 500
              && clip.audioGainKeys.at(4).sourceMs == 590 && clip.audioGainKeys.at(5).sourceMs == 700);
    for (int t = -120; t <= 3300; ++t) {
        if (t >= 800 && t <= 980) VERIFY_GAIN(AudioEnvelope::gainAt(clip, t) == .25);
        if (t <= 680 || t >= 1200)
            VERIFY_GAIN(qAbs(AudioEnvelope::gainAt(clip, t) - AudioEnvelope::gainAt(before, t)) < 1e-9);
    }
    auto invalid = before;
    VERIFY_GAIN(!AudioEnvelope::insert(invalid, {3200, 40, 200, 200, .2}, error) && invalid == before);
    invalid.audioGainKeys.clear();
    for (int i = 0; i < 32; ++i) invalid.audioGainKeys.append({i * 5, 1.});
    const auto full = invalid;
    VERIFY_GAIN(!AudioEnvelope::insert(invalid, {2800, 40, 200, 200, 1.5}, error) && invalid == full);
    invalid = before;
    invalid.speed = .1;
    const auto slow = invalid;
    VERIFY_GAIN(!AudioEnvelope::insert(invalid, {600, 150, 1, 150, 1.1}, error) && invalid == slow);
    VERIFY_GAIN(AudioEnvelope::insert(invalid, {0, 60, 200, 180, 0.}, error));
    VERIFY_GAIN(invalid.audioGainKeys.at(0) == before.audioGainKeys.at(0) && AudioEnvelope::gainAt(invalid, 0) == 0.);
    VERIFY_GAIN(AudioEnvelope::filter(invalid, .5, 0, 960, 48000) == "volume=0");

    GainDialog editor(before, 1300, false);
    editor.show();
    const auto button = [&](const char* name) { return editor.findChild<QPushButton*>(name); };
    auto* source = editor.findChild<QSpinBox*>("gainSource");
    auto* level = editor.findChild<QDoubleSpinBox*>("gainLevel");
    auto* status = editor.findChild<QLabel*>("gainStatus");
    auto* plot = editor.findChild<QWidget*>("gainPlot");
    VERIFY_GAIN(source && source->value() == 500 && level && !level->isEnabled() && plot && status);
    for (const auto* id : {"gainInsert", "applyGain", "restoreDefaults", "undoGain", "redoGain",
                           "gainZoomIn", "gainZoomOut", "gainFit", "gainHome", "allGainPoints",
                           "gainAdd", "gainRemove", "gainDeselect"}) VERIFY_GAIN(button(id));
    VERIFY_GAIN(!button("applyGain")->isEnabled() && !button("undoGain")->isEnabled());
    editor.findChild<QSpinBox*>("gainLead")->setValue(120);
    editor.findChild<QSpinBox*>("gainRelease")->setValue(220);
    button("gainInsert")->click();
    VERIFY_GAIN(editor.points() == clip.audioGainKeys && level->value() == 25 && level->isEnabled());
    button("undoGain")->click();
    VERIFY_GAIN(editor.points() == before.audioGainKeys);
    button("redoGain")->click();
    VERIFY_GAIN(editor.points() == clip.audioGainKeys);
    button("gainZoomIn")->click();
    button("gainFit")->click();
    QElapsedTimer wait;
    wait.start();
    while (!status->text().contains("Source peaks") && wait.elapsed() < 5000) {
        QApplication::processEvents();
        QThread::msleep(8);
    }
    VERIFY_GAIN(status->text().contains("Source peaks") && !button("gainFit")->isEnabled());
    if (const auto dir = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !dir.isEmpty())
        editor.grab().save(QDir(dir).filePath("gain-editor.png"));
    const auto wide = editor.size();
    editor.resize(490, 440);
    QApplication::processEvents();
    auto* viewport = editor.findChild<QScrollArea*>("editorViewport");
    VERIFY_GAIN(viewport && viewport->horizontalScrollBar()->maximum() == 0);
    if (const auto dir = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !dir.isEmpty()) {
        editor.grab().save(QDir(dir).filePath("gain-editor-narrow.png"));
        viewport->ensureWidgetVisible(button("gainInsert"));
        editor.grab().save(QDir(dir).filePath("gain-editor-narrow-actions.png"));
    }
    editor.resize(wide);
    QApplication::processEvents();
    source->setValue(1050);
    VERIFY_GAIN(source->value() == 589 && editor.points().at(3).sourceMs == 589);
    button("undoGain")->click();
    level->setValue(160);
    VERIFY_GAIN(editor.points().at(3).gain == 1.6);
    button("undoGain")->click();
    // Drag a hold point. A single local undo must restore all drag events.
    const QPointF start(54. + (plot->width() - 78.) * .25, 14. + (plot->height() - 44.) * .875);
    const auto mouse = [&](QEvent::Type type, QPointF point) {
        const auto key = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
        const auto pressed = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(type, point, plot->mapToGlobal(point), key, pressed, Qt::NoModifier);
        QApplication::sendEvent(plot, &event);
    };
    mouse(QEvent::MouseButtonPress, start);
    mouse(QEvent::MouseMove, start + QPointF(3, -5));
    mouse(QEvent::MouseMove, start + QPointF(6, -9));
    mouse(QEvent::MouseButtonRelease, start + QPointF(6, -9));
    VERIFY_GAIN(editor.points().size() == 8 && editor.points().at(3).gain > .25);
    button("undoGain")->click();
    VERIFY_GAIN(editor.points() == clip.audioGainKeys);
    button("gainDeselect")->click();
    source->setValue(1210);
    VERIFY_GAIN(editor.points() == clip.audioGainKeys && !level->isEnabled());
    button("gainAdd")->click();
    VERIFY_GAIN(editor.points().size() == 9 && editor.points().at(6).sourceMs == 1210);
    button("gainRemove")->click();
    VERIFY_GAIN(editor.points() == clip.audioGainKeys);
    button("gainHome")->click();
    button("restoreDefaults")->click();
    VERIFY_GAIN(editor.points().isEmpty());
    button("undoGain")->click();
    VERIFY_GAIN(editor.points() == clip.audioGainKeys);
    bool noDuplicate = false;
    QTimer::singleShot(0, &editor, [&] {
        auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!modal) return;
        auto* table = modal->findChild<QTableWidget*>();
        if (table && table->rowCount() == 8) {
            for (auto* action : modal->findChildren<QPushButton*>())
                if (action->text() == "Add point") { action->click(); action->click(); action->click(); }
            QSet<qint64> times;
            for (int i = 0; i < table->rowCount(); ++i) times.insert(table->item(i, 0)->text().toLongLong());
            noDuplicate = table->rowCount() == 11 && times.size() == 11;
        }
        modal->reject();
    });
    button("allGainPoints")->click();
    VERIFY_GAIN(noDuplicate && editor.points() == clip.audioGainKeys);
    editor.reject();
    VERIFY_GAIN(before.audioGainKeys.size() == 4);
    return true;
}
bool ffmpeg(const QStringList& args, QByteArray* decoded = nullptr)
{
    QProcess tool;
    tool.start(VideoExport::ffmpegExecutable(),
               QStringList{"-v", "error", "-nostdin", "-threads", "2", "-filter_threads", "1"} + args);
    if (!tool.waitForFinished(10000) || tool.exitCode() || tool.exitStatus() != QProcess::NormalExit) {
        std::fprintf(stderr, "Audio fixture failed %s\n", tool.readAllStandardError().constData());
        return false;
    }
    if (decoded) *decoded = tool.readAllStandardOutput();
    return true;
}

QByteArray renderSequence(const QList<EditClip>& clips, const QString& file, int firstMs = 0, int lengthMs = 0,
                          double trackGain = 1., double masterGain = 1., const EditProject* mix = nullptr)
{
    VideoExport job;
    QEventLoop loop;
    bool ok = false;
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool success, const QString& message) {
        if (!success) std::fprintf(stderr, "Audio export failed %s\n", qPrintable(message));
        ok = success;
        loop.quit();
    });
    QTimer::singleShot(20000, &job, &VideoExport::cancel);
    ExportSettings settings{192, 108, 60, 16, false};
    settings.canvas = {192, 108, 60};
    settings.preview = lengthMs > 0;
    settings.rangeStartMs = firstMs;
    settings.rangeDurationMs = lengthMs;
    settings.masterVolume = masterGain;
    settings.trackVolumes.insert(clips.first().track, trackGain);
    if (mix) {
        settings.masterVolume = mix->masterVolume;
        settings.trackVolumes = mix->trackVolumes;
        settings.trackAudioEffects = mix->trackAudioEffects;
    }
    job.start(clips, file, settings);
    if (job.isRunning()) loop.exec();
    QByteArray pcm;
    if (!ok || !ffmpeg({"-i", file, "-map", "0:a:0", "-ac", "2", "-ar", "48000", "-f", "s16le", "-"}, &pcm))
        return {};
    if (const auto destination = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !destination.isEmpty())
        QFile::copy(file, QDir(destination).filePath(QFileInfo(file).fileName()));
    return pcm;
}

QByteArray render(const EditClip& clip, const QString& file, int firstMs = 0, int lengthMs = 0,
                  double trackGain = 1.)
{
    return renderSequence({clip}, file, firstMs, lengthMs, trackGain);
}

double rms(const QByteArray& stereo, int centerMs, int radiusMs = 3, int channel = 0)
{
    const int first = (centerMs - radiusMs) * 48, last = (centerMs + radiusMs) * 48;
    if (first < 0 || last * 4 > stereo.size()) return -1.;
    double power = 0.;
    for (int i = first; i < last; ++i) {
        const double sample = qFromLittleEndian<qint16>(stereo.constData() + i * 4 + channel * 2) / 32768.;
        power += sample * sample;
    }
    return std::sqrt(power / (last - first));
}

bool verifyWaveform(const QTemporaryDir& dir)
{
    // Isolated anti-phase stereo and high-frequency pulses. Neither should
    // disappear from the timeline when a mono fold-down cancels it.
    const auto file = dir.filePath("phase.wav");
    const auto low = QStringLiteral("0.60*sin(2*PI*250*t)*between(t,0.15,0.21)");
    const auto high = QStringLiteral("0.40*sin(2*PI*7200*t)*between(t,1.22,1.27)");
    if (!ffmpeg({"-f", "lavfi", "-i", QString("aevalsrc='%1+%2|-%1+%2':s=48000:d=2").arg(low, high),
                 "-c:a", "pcm_s16le", file})) return false;
    const auto full = readAudioWaveform(file, 0, 2000);
    const auto trim = readAudioWaveform(file, 1100, 1550);
    VERIFY_GAIN(readAudioWaveform(file, 0, 2000, 300, [] { return true; }).isEmpty());
    VERIFY_GAIN(readAudioWaveform(file, 2200, 1500).isEmpty());
    if (full.size() != 180 || trim.size() != 180) return false;
    std::fprintf(stderr, "Waveform anti-phase %.4f, high-frequency %.4f, trimmed %.4f\n",
                 full.at(16), full.at(112), trim.at(60));
    VERIFY_GAIN(full.at(16) > .55 && full.at(112) > .36 && trim.at(60) > .36
               && full.at(39) < .002 && trim.at(110) < .002);
    // Keep the original silent lead-in test alongside the channel cases.
    const auto delayed = dir.filePath("delayed.wav");
    VERIFY_GAIN(ffmpeg({"-f", "lavfi", "-i",
                        "aevalsrc='0.25*sin(2*PI*250*t)*between(t,0.02,0.15)':s=48000:d=0.5",
                        "-af", "adelay=500:all=1", "-c:a", "pcm_s16le", delayed}));
    const auto lead = readAudioWaveform(delayed, 0, 1000);
    const auto body = readAudioWaveform(delayed, 500, 1000);
    VERIFY_GAIN(lead.size() == 180 && body.size() == 180 && lead.at(20) < .001 && lead.at(100) > .2
               && body.at(20) > .2);
    return true;
}

bool verifySampleClock()
{
    // Exercise all 32 keys as a short train of rectangular stereo pulses.
    // Compare the raw filter output directly, independent of AAC edges.
    EditClip clip;
    clip.startMs = 160;
    clip.endMs = 2250;
    clip.speed = 2.;
    for (int i = 0; i < 32; ++i) clip.audioGainKeys.append({200 + i * 62, (i % 5) * .4});
    constexpr int samples = 48000, start = 845;
    auto filter = AudioEnvelope::filter(clip, .75, start, samples, 48000);
    QByteArray pcm;
    QElapsedTimer timer;
    timer.start();
    VERIFY_GAIN(ffmpeg({"-f", "lavfi", "-i", "aevalsrc='0.25*lt(mod(n,29),26)|-0.125*lt(mod(n,29),26)':s=48000:d=1",
                        "-af", filter, "-f", "s16le", "-"}, &pcm));
    const auto elapsed = timer.elapsed();
    VERIFY_GAIN(pcm.size() == 4 * samples);
    double worst = 0.;
    for (int i = 0; i < samples; ++i) {
        const double source = 160 + (start + i) * 2. / 48.;
        const double segment = qBound(0., (source - 200) / 62., 31.);
        const int a = int(segment);
        const double level = .75 * .4 * ((a % 5) * (1 - (segment - a)) + ((a + 1) % 5) * (segment - a));
        for (int c : {0, 1}) {
            const auto observed = qFromLittleEndian<qint16>(pcm.constData() + i * 4 + 2 * c);
            const double target = i % 29 < 26 ? level * (c == 0 ? 8192 : -4096) : 0.;
            worst = qMax(worst, qAbs(observed - target));
        }
    }
    std::fprintf(stderr, "32-key filter %lld ms including startup, 96000 values, worst PCM error %.5f\n",
                 static_cast<long long>(elapsed), worst);
    VERIFY_GAIN(worst <= 1.);
    if (const auto directory = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !directory.isEmpty()) {
        QFile diagnostic(QDir(directory).filePath("gain-filter.txt"));
        if (diagnostic.open(QIODevice::WriteOnly | QIODevice::NewOnly)) diagnostic.write(filter.toUtf8());
    }
    return true;
}

bool verifyChangedSpeed(EditClip clip, const QTemporaryDir& dir, bool variable)
{
    // Integrate a 1x -> 0.5x -> 1x curve independently of the renderer.
    // Source knots 400..500 ms and 900..1050 ms bound its linear slopes.
    const auto position = [variable](double t) {
        if (!variable) return (t - 100.) * 2.;
        if (t <= 400.) return t - 100.;
        double local = 300. - std::log1p(-.005 * (qMin(500., t) - 400.)) / .005;
        if (t <= 500.) return local;
        local += 2. * (qMin(900., t) - 500.);
        if (t <= 900.) return local;
        local += 300. * std::log1p((qMin(1050., t) - 900.) / 150.);
        return local + qMax(0., t - 1050.);
    };
    if (variable)
        clip.velocity = {{100, 1.}, {400, 1.}, {500, .5}, {900, .5}, {1050, 1.}, {1700, 1.}};
    else clip.speed = .5;
    const auto mode = variable ? QString("ramp") : QString("half");
    const auto full = render(clip, dir.filePath("gain-" + mode + ".mp4"));
    const int start = variable ? 200 : 400;
    const int span = variable ? 1600 : 2000;
    const auto range = render(clip, dir.filePath("gain-" + mode + "-preview.mp4"), start, span);
    VERIFY_GAIN(!full.isEmpty() && !range.isEmpty());
    for (const int t : {475, 810, 1138}) {
        const int pre = qRound(position(t - 25)), middle = qRound(position(t)), post = qRound(position(t + 25));
        std::fprintf(stderr, "%s at %d ms, full %.4f %.4f %.4f, preview %.4f %.4f %.4f\n",
                     qPrintable(mode), middle, rms(full, pre), rms(full, middle), rms(full, post),
                     rms(range, pre - start), rms(range, middle - start), rms(range, post - start));
        for (const int channel : {0, 1}) {
            VERIFY_GAIN(rms(full, pre, 3, channel) > .060 && rms(full, post, 3, channel) > .060);
            VERIFY_GAIN(rms(range, pre - start, 3, channel) > .060 && rms(range, post - start, 3, channel) > .060);
            VERIFY_GAIN(rms(full, middle, 3, channel) < .015 && rms(range, middle - start, 3, channel) < .015);
        }
    }
    return true;
}

bool verifyRelink(const EditClip& original, const QTemporaryDir& dir)
{
    // The source file is missing in normal relink use. Analyze the exact
    // replacement streams available to the editor, including Matroska tags.
    const auto silent = dir.filePath("silent.mkv"), brief = dir.filePath("short-audio.mkv");
    VERIFY_GAIN(ffmpeg({"-i", original.path, "-map", "0:v:0", "-c:v", "copy", "-an", silent}));
    VERIFY_GAIN(ffmpeg({"-i", original.path, "-map", "0:v:0", "-map", "0:a:0", "-c:v", "copy",
                        "-af", "atrim=end=0.4", "-c:a", "pcm_s16le", brief}));
    const auto inspect = [](const QString& file) {
        QProcess probe;
        probe.start(VideoExport::ffprobeExecutable(),
                    {"-v", "error", "-protocol_whitelist", "file", "-show_entries",
                     "stream=codec_type,duration:stream_disposition=attached_pic:stream_tags=DURATION:format=format_name,duration",
                     "-of", "json", file});
        if (!probe.waitForFinished(8000) || probe.exitCode()) return QJsonObject{};
        return QJsonDocument::fromJson(probe.readAllStandardOutput()).object();
    };
    const auto full = inspect(original.path), shortSound = inspect(brief), picture = inspect(silent);
    VERIFY_GAIN(!full.isEmpty() && !shortSound.isEmpty() && !picture.isEmpty());
    auto edited = original;
    edited.audioGainKeys = {{120, .5}, {600, 1.}};
    edited.audioFadeInMs = 80;
    edited.pan = .3;
    RelinkUse embedded;
    embedded.include(edited);
    const auto missing = reviewRelink(embedded, false, false, picture);
    const auto shortReview = reviewRelink(embedded, false, false, shortSound);
    std::fprintf(stderr, "Embedded sound warnings, absent %d and short %d\n",
                 !missing.warning.isEmpty(), !shortReview.warning.isEmpty());
    VERIFY_GAIN(missing.error.isEmpty() && !missing.warning.isEmpty());
    VERIFY_GAIN(shortReview.error.isEmpty() && !shortReview.warning.isEmpty() && shortReview.audioMs == 400);
    auto kept = edited;
    missing.apply(kept, silent);
    VERIFY_GAIN(kept.path == silent && kept.audioGainKeys == edited.audioGainKeys
                && kept.audioFadeInMs == 80 && kept.pan == .3 && kept.endMs == edited.endMs);
    const auto valid = reviewRelink(embedded, false, false, full);
    VERIFY_GAIN(valid.error.isEmpty() && valid.warning.isEmpty());
    RelinkUse unknown;
    unknown.include(original);
    const auto optional = reviewRelink(unknown, false, false, picture);
    VERIFY_GAIN(optional.error.isEmpty() && optional.warning.contains("If the missing video had sound"));
    auto detached = original;
    detached.audioLink = "linked-audio";
    RelinkUse pictureOnly;
    pictureOnly.include(detached);
    VERIFY_GAIN(reviewRelink(pictureOnly, false, false, picture).warning.isEmpty());
    RelinkUse intentional;
    auto muted = original;
    muted.volume = 0;
    intentional.include(muted);
    const auto quiet = reviewRelink(intentional, false, false, picture);
    VERIFY_GAIN(quiet.error.isEmpty() && quiet.warning.isEmpty());
    auto audio = edited;
    audio.track = -1;
    audio.endMs = 300;
    embedded.include(audio);
    VERIFY_GAIN(!reviewRelink(embedded, false, false, picture).error.isEmpty());
    VERIFY_GAIN(!reviewRelink(embedded, false, false, shortSound).warning.isEmpty());
    return true;
}

bool verifyMutedRamp(EditClip clip, const QTemporaryDir& dir)
{
    // Hide the optional stretcher from this process only. A master mute
    // must be sufficient for the same visual-only result as a track mute.
    const auto oldPath = qgetenv("PATH");
    const auto restore = qScopeGuard([&] { qputenv("PATH", oldPath); });
    auto paths = qEnvironmentVariable("PATH").split(QDir::listSeparator());
    paths.removeIf([](const QString& path) {
        return QFileInfo(QDir(path).filePath("rubberband.exe")).isFile();
    });
    qputenv("PATH", paths.join(QDir::listSeparator()).toLocal8Bit());
    clip.velocity = {{100, 1.}, {550, .4}, {1100, 1.}};
    const auto track = renderSequence({clip}, dir.filePath("gain-track-muted-ramp.mp4"), 0, 0, 0.);
    const auto master = renderSequence({clip}, dir.filePath("gain-master-muted-ramp.mp4"), 0, 0, 1., 0.);
    std::fprintf(stderr, "Muted ramp PCM frames, track %lld and master %lld\n",
                 static_cast<long long>(track.size() / 4), static_cast<long long>(master.size() / 4));
    VERIFY_GAIN(track.size() > 48000 * 4 && master == track);
    VERIFY_GAIN(std::all_of(master.cbegin(), master.cend(), [](char sample) { return sample == 0; }));
    QByteArray trackVideo, masterVideo;
    for (const auto& name : {QString("track"), QString("master")}) {
        const auto file = dir.filePath("gain-" + name + "-muted-ramp.mp4");
        VERIFY_GAIN(ffmpeg({"-i", file, "-map", "0:v:0", "-pix_fmt", "gray", "-f", "rawvideo", "-"},
                           name == "track" ? &trackVideo : &masterVideo));
    }
    constexpr int stride = 192 * 108;
    const auto frames = masterVideo.size() / stride;
    VERIFY_GAIN(masterVideo == trackVideo && frames > 60 && masterVideo.size() % stride == 0);
    const auto marker = [&](int index) {
        const auto* row = reinterpret_cast<const uchar*>(masterVideo.constData()) + index * stride + 54 * 192;
        for (int x = 0; x < 192; ++x) if (row[x] > 180) return x;
        return -1;
    };
    std::fprintf(stderr, "Muted ramp matching video %lld frames, marker %d to %d\n",
                 static_cast<long long>(frames), marker(0), marker(int(frames - 1)));
    VERIFY_GAIN(marker(0) >= 0 && marker(int(frames - 1)) - marker(0) > 100);
    return true;
}

bool verifyMixer(EditProject project, const QTemporaryDir& dir)
{
    // Simultaneous left and right pulses. Mix a trimmed, retimed video's
    // embedded audio against another video's detached lane. The latter
    // must be heard once, even with its picture's fader at 200%.
    project.clips[0].speed = .8;
    project.clips[0].pan = .2;
    project.clips[0].audioGainKeys = {{100, .9}, {790, 1.}, {900, .4}, {1100, .7}};
    project.clips[1].track = 1;
    project.clips[1].timelineStartMs = 600;
    VERIFY_GAIN(detachGameplayAudio(project, 1) == 2);
    auto& audio = project.clips[2];
    const auto lane = audio.track;
    audio.audioFadeInMs = 160;
    project.masterVolume = .99991;
    project.setTrackGain(1, 2.);
    project.setTrackGain(lane, .4237);
    project.setTrackGain(-1, .7631);
    project.setTrackGain(-1, 0.);
    VERIFY_GAIN(lane == -2 && project.mutedTrackGains.value(-1) == .7631);
    project.clips[0].rifeInterpolation = project.clips[0].motionInterpolation = true;
    project.clips[0].velocityShutter = 165;
    const auto baseline = project;
    bool current = true;
    int attempts = 0, ready = 0;
    qint64 playhead = 350, start = -1, length = -1;
    QString preview;
    // QAudioBufferOutput only. Exercise Qt decoding and the peak meter
    // without opening speakers or changing the user's system volume.
    MixerDialog dialog(project, [&] { return current; }, [&] { ++attempts; return playhead; }, nullptr);
    QObject::connect(&dialog, &MixerDialog::auditionReady, &dialog, [&](const QString& file, qint64 at, qint64 span) {
        ++ready;
        preview = file;
        start = at;
        length = span;
    });
    dialog.show();
    QApplication::processEvents();
    const auto button = [&](const char* id) { return dialog.findChild<QPushButton*>(id); };
    auto* master = dialog.findChild<QDoubleSpinBox*>("mixMaster");
    auto* video = dialog.findChild<QDoubleSpinBox*>("mixTrack0");
    auto* detached = dialog.findChild<QDoubleSpinBox*>("mixTrack-2");
    auto* voice = dialog.findChild<QComboBox*>("mixEffect-2");
    auto* mixed = dialog.findChild<QProgressBar*>("mixMasterPeak");
    auto* peak = dialog.findChild<QProgressBar*>("mixTrack-2Peak");
    auto* status = dialog.findChild<QLabel*>("mixStatus");
    auto* hear = button("hearMix");
    auto* revert = button("revertMix");
    auto* reset = button("restoreDefaults");
    auto* apply = button("applyMix");
    auto* monitor = button("playMonitor");
    VERIFY_GAIN(hear && revert && reset && apply && monitor && master && video && detached && voice && status && mixed && peak);
    VERIFY_GAIN(dialog.draft() == baseline && !apply->isEnabled() && !revert->isEnabled());
    auto* viewport = dialog.findChild<QScrollArea*>("editorViewport");
    const auto normal = dialog.size();
    dialog.resize(466, 336);
    QApplication::processEvents();
    if (const auto destination = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !destination.isEmpty())
        dialog.grab().save(QDir(destination).filePath("mixer-compact.png"));
    VERIFY_GAIN(viewport && !viewport->horizontalScrollBar()->maximum() && dialog.width() <= 482);
    dialog.resize(normal);
    QApplication::processEvents();
    dialog.updateMeters(true, .69f, {{lane, .41f}});
    VERIFY_GAIN(peak->value() == 41 && peak->isEnabled() && !mixed->isEnabled());
    dialog.updateMeters(false, .69f, {});
    VERIFY_GAIN(mixed->value() == 69 && mixed->isEnabled() && !peak->isEnabled());
    voice->setCurrentIndex(int(TrackAudioEffect::VoiceClarity));
    VERIFY_GAIN(dialog.draft().trackVolumes == project.trackVolumes && apply->isEnabled()
                && dialog.draft().masterVolume == .99991);
    reset->click();
    VERIFY_GAIN(dialog.draft().masterVolume == 1. && dialog.draft().trackVolumes.isEmpty()
                && dialog.draft().mutedTrackGains.isEmpty() && dialog.draft().trackAudioEffects.isEmpty());
    revert->click();
    VERIFY_GAIN(dialog.draft() == baseline && !revert->isEnabled());
    master->setValue(0.);
    hear->click();
    VERIFY_GAIN(!attempts && status->text().contains("muted"));
    master->setValue(72.);
    video->setValue(64.);
    detached->setValue(118.);
    voice->setCurrentIndex(int(TrackAudioEffect::VoiceClarity));
    const auto pending = dialog.draft();
    VERIFY_GAIN(pending.trackVolumes.value(lane) == 1.18 && pending.trackVolumes.value(0) == .64);
    const auto waitFor = [&](const auto& done, int deadline = 5000) {
        QElapsedTimer timer;
        timer.start();
        while (!done() && timer.elapsed() < deadline) {
            QApplication::processEvents();
            dialog.updateMeters(false, 0, {});
            QThread::msleep(5);
        }
        if (!done()) std::fprintf(stderr, "Mixer wait failed. %s\n", qPrintable(status->text()));
        return done();
    };
    hear->click();
    VERIFY_GAIN(attempts == 1 && !ready);
    video->setValue(65.);
    VERIFY_GAIN(waitFor([&] { return hear->isEnabled(); }) && !ready);
    video->setValue(64.);
    hear->click();
    hear->click();
    VERIFY_GAIN(waitFor([&] { return hear->isEnabled(); }) && !ready);
    hear->click();
    current = false;
    dialog.updateMeters(false, 0, {});
    VERIFY_GAIN(waitFor([&] { return hear->isEnabled(); }) && !ready && status->text().contains("changed"));
    current = true;
    QElapsedTimer timer;
    timer.start();
    hear->click();
    VERIFY_GAIN(waitFor([&] { return ready == 1; }, 15000));
    const auto delay = timer.elapsed();
    VERIFY_GAIN(start == 350 && length == 1250 && QFileInfo::exists(preview) && dialog.draft() == pending);
    VERIFY_GAIN(waitFor([&] { return mixed->value() > 3; }));
    const int decodedPeak = mixed->value();
    if (const auto dirName = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !dirName.isEmpty()) {
        dialog.grab().save(QDir(dirName).filePath("mixer.png"));
        QFile::copy(preview, QDir(dirName).filePath("draft-mix.mp4"));
    }
    const auto cached = preview;
    hear->click();
    hear->click();
    VERIFY_GAIN(ready == 2 && preview == cached);
    bool requested = false;
    QObject::connect(&dialog, &MixerDialog::monitorRequested, &dialog, [&] { requested = true; });
    monitor->click();
    VERIFY_GAIN(requested && dialog.draft() == pending && !status->text().contains("Preparing"));
    QByteArray audition;
    VERIFY_GAIN(ffmpeg({"-i", preview, "-map", "0:a:0", "-ac", "2", "-ar", "48000", "-f", "s16le", "-"}, &audition));
    auto source = pending.clips;
    source[0].rifeInterpolation = source[0].motionInterpolation = false;
    source[0].velocityShutter = 0;
    const auto movie = renderSequence(source, dir.filePath("movie-mix.mp4"), int(start), int(length), 1., 1., &pending);
    const auto saved = renderSequence(source, dir.filePath("saved-mix.mp4"), int(start), int(length), 1., 1., &baseline);
    VERIFY_GAIN(movie.size() == audition.size() && saved.size() == movie.size() && movie.size() >= length * 48 * 4);
    double difference = 0., changed = 0.;
    for (int at = 50; at < length - 15; at += 5) {
        for (int c : {0, 1}) {
            const double level = rms(audition, at, 3, c);
            difference = qMax(difference, qAbs(level - rms(movie, at, 3, c)));
            changed = qMax(changed, qAbs(level - rms(saved, at, 3, c)));
        }
    }
    std::fprintf(stderr, "Mixer ready %lld ms, Qt output peak %d%%, PCM %lld frames, movie delta %.7f, saved delta %.7f\n",
                 static_cast<long long>(delay), decodedPeak, static_cast<long long>(audition.size() / 4), difference, changed);
    VERIFY_GAIN(difference < .003 && changed > .03 && rms(audition, 490, 3, 0) > .03
                && rms(audition, 490, 3, 1) > .07);
    QFile tamper(preview);
    VERIFY_GAIN(tamper.open(QIODevice::Append) && tamper.write("untrusted") == 9);
    tamper.close();
    hear->click();
    VERIFY_GAIN(ready == 2 && waitFor([&] { return ready == 3; }, 15000) && preview != cached);
    revert->click();
    VERIFY_GAIN(dialog.draft() == baseline && project == baseline && !apply->isEnabled());
    current = false;
    hear->click();
    VERIFY_GAIN(status->text().contains("changed") && ready == 3);
    current = true;
    playhead = 1600;
    hear->click();
    VERIFY_GAIN(waitFor([&] { return ready == 4; }, 15000) && start == 1100 && length == 500);
    VERIFY_GAIN(waitFor([&] { return status->text().startsWith("Preview complete"); }));
    QFile replacement(project.clips[0].path);
    VERIFY_GAIN(replacement.open(QIODevice::ReadWrite)
                && replacement.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-5), QFileDevice::FileModificationTime));
    replacement.close();
    hear->click();
    VERIFY_GAIN(ready == 4); // A changed file must invalidate a completed audition.
    dialog.reject();
    EditProject longEdit;
    longEdit.audioTracks = longEdit.videoTracks = EditProject::maxTracks;
    auto slow = project.clips[0];
    slow.track = longEdit.videoTracks - 1;
    slow.speed = .2;
    longEdit.clips = {slow};
    longEdit.canvas = project.canvas;
    MixerDialog longMixer(longEdit, [] { return true; }, [] { return 500; }, nullptr);
    QObject::connect(&longMixer, &MixerDialog::auditionReady, &longMixer, [&](const QString&, qint64 at, qint64 span) {
        ++ready;
        start = at;
        length = span;
    });
    longMixer.show();
    QApplication::processEvents();
    auto* scroll = longMixer.findChild<QScrollArea*>("editorViewport");
    auto* listen = longMixer.findChild<QPushButton*>("hearMix");
    VERIFY_GAIN(scroll && listen && scroll->verticalScrollBar()->maximum() && !scroll->horizontalScrollBar()->maximum());
    listen->click();
    VERIFY_GAIN(waitFor([&] { return ready == 5; }, 15000) && start == 500 && length == 4000);
    longMixer.reject();
    return true;
}

bool verifyCrossfade(const QTemporaryDir& dir)
{
    EditProject project;
    project.canvas = {192, 108, 60};
    for (int i = 0; i < 2; ++i) {
        EditClip clip;
        clip.sourceDurationMs = 1200;
        clip.startMs = 100;
        clip.endMs = 1100;
        clip.timelineStartMs = i * 1000;
        clip.path = dir.filePath(i ? "incoming.mkv" : "outgoing.mkv");
        const QString pulse = i ? "0|0.2*sin(2*PI*1000*t)*between(t,0.10,0.58)"
                                : "0.2*sin(2*PI*1000*t)*between(t,0.62,1.10)|0";
        VERIFY_GAIN(ffmpeg({"-f", "lavfi", "-i", "nullsrc=s=192x108:r=60:d=1.2,"
                            "geq=lum='if(lte(abs(X-18-2*N),6),225,45)':cb=128:cr=128", "-f", "lavfi", "-i",
                            "aevalsrc='" + pulse + "':s=48000:d=1.2", "-c:v", "ffv1", "-threads:v", "1",
                            "-c:a", "pcm_s16le", clip.path}));
        project.clips.append(clip);
        project.media.append(clip.path);
    }
    const bool relink = verifyRelink(project.clips.first(), dir);
    const bool muted = verifyMutedRamp(project.clips.first(), dir);
    const bool mixer = verifyMixer(project, dir);
    VERIFY_GAIN(detachGameplayAudio(project, 0) == 2 && detachGameplayAudio(project, 1) == 3);
    QString error;
    int focus = 1;
    VERIFY_GAIN(editTransition(project, focus, 1, {"fade", 400, true}, error));
    auto& incoming = project.clips[3];
    VERIFY_GAIN(incoming.timelineStartMs == 600 && incoming.audioInFade.fromTransition);
    VERIFY_GAIN(AudioEnvelope::insert(incoming, {182., 2, 36, 2, 0.}, error));
    const auto full = renderSequence(project.clips, dir.filePath("gain-crossfade.mp4"));
    const auto range = renderSequence(project.clips, dir.filePath("gain-crossfade-preview.mp4"), 650, 400);
    VERIFY_GAIN(!full.isEmpty() && !range.isEmpty());
    double worst = 0., difference = 0.;
    for (int t = 675; t <= 975; t += 25) {
        const auto u = (t - 600.) / 400.;
        for (int c : {0, 1}) {
            const auto expected = std::sqrt(.5) * .2 * (c == 0 ? 1. - u : t == 800 ? 0. : u);
            const auto measured = rms(full, t, 3, c), cropped = rms(range, t - 650, 3, c);
            worst = qMax(worst, qMax(qAbs(expected - measured), qAbs(expected - cropped)));
            difference = qMax(difference, qAbs(measured - cropped));
        }
    }
    std::fprintf(stderr, "Linked transition worst RMS error %.6f, range difference %.6f\n", worst, difference);
    return relink && muted && mixer && worst < .012 && difference < .01;
}

bool verifyGain(const QTemporaryDir& dir)
{
    EditClip clip;
    clip.path = dir.filePath("markers.wav");
    clip.track = -1;
    clip.sourceDurationMs = 1800;
    clip.startMs = 100;
    clip.endMs = 1700;
    // Three independent bursts. A narrow gain change must hit the center
    // with normal volume immediately before and after.
    const QString pulse = "(between(t,0.40,0.55)+between(t,0.73,0.88)+between(t,1.07,1.22))";
    if (!ffmpeg({"-f", "lavfi", "-i", QString("aevalsrc='0.25*sin(2*PI*1000*t)*%1|"
                                              "0.18*sin(2*PI*1500*t)*%1':s=48000:d=1.8").arg(pulse),
                 "-c:a", "pcm_s16le", clip.path})) return false;
    VERIFY_GAIN(verifyTools(clip));
    const QList<int> centers{375, 710, 1038};
    for (const int center : centers) {
        const auto at = clip.startMs + center;
        clip.audioGainKeys.append({{at - 10, 1.}, {at - 8, 0.}, {at + 8, 0.}, {at + 10, 1.}});
    }
    EditProject project, reopened;
    project.media = {clip.path};
    project.clips = {clip};
    QString error;
    const auto saved = dir.filePath("gain.cazyai");
    if (!project.save(saved, error) || !EditProject::load(saved, reopened, error) || project != reopened)
        return false;
    const auto full = render(reopened.clips.first(), dir.filePath("gain-full.mp4"));
    const auto range = render(reopened.clips.first(), dir.filePath("gain-range.mp4"), 200, 1200);
    if (full.size() < 1600 * 48 * 4 || range.size() < 1200 * 48 * 4) return false;
    bool accurate = true;
    for (const int center : centers) {
        std::fprintf(stderr, "Gain at %d ms, full %.4f %.4f %.4f, preview %.4f %.4f %.4f\n",
                     center, rms(full, center - 17), rms(full, center), rms(full, center + 17),
                     rms(range, center - 217), rms(range, center - 200), rms(range, center - 183));
        for (int channel : {0, 1}) {
            const auto level = [&](const QByteArray& pcm, int t) {
                return rms(pcm, t - 17, 3, channel) > .10 && rms(pcm, t + 17, 3, channel) > .10
                    && rms(pcm, t, 3, channel) < .015;
            };
            accurate &= level(full, center) && level(range, center - 200);
        }
    }
    VERIFY_GAIN(accurate && rms(full, 356, 3, 0) > 1.25 * rms(full, 356, 3, 1));
    VERIFY_GAIN(verifyChangedSpeed(clip, dir, false));
    if (!QStandardPaths::findExecutable("rubberband").isEmpty())
        VERIFY_GAIN(verifyChangedSpeed(clip, dir, true));
    else std::fprintf(stderr, "Variable-speed portion requires Rubber Band on PATH\n");

    EditProject mix = reopened;
    mix.setTrackGain(-1, .423);
    mix.setTrackGain(-1, 0.);
    VERIFY_GAIN(mix.mutedTrackGains.value(-1) == .423);
    const auto muted = render(clip, dir.filePath("gain-muted.mp4"), 0, 0, mix.trackVolumes.value(-1));
    VERIFY_GAIN(!muted.isEmpty() && rms(muted, 356) < .001 && rms(muted, 692, 3, 1) < .001);
    mix.setTrackGain(-1, mix.mutedTrackGains.value(-1));
    const auto restored = render(clip, dir.filePath("gain-restored.mp4"), 0, 0, mix.trackVolumes.value(-1));
    VERIFY_GAIN(qAbs(rms(restored, 356) / rms(full, 356) - .423) < .04);
    mix.setTrackGain(-1, 1.);
    VERIFY_GAIN(mix.mutedTrackGains.isEmpty() && mix.trackVolumes.isEmpty());
    return true;
}
}

int verifyAudioAutomation()
{
    EditorStyle::apply(*qApp);
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    const bool waveform = verifyWaveform(dir);
    const bool clock = verifySampleClock();
    const bool gain = verifyGain(dir);
    const bool crossfade = verifyCrossfade(dir);
    return waveform && gain && clock && crossfade ? 0 : 2;
}

#include "creative_tools.h"
#include "radial_fx.h"
#include "audio_waveform.h"
#include "edit_project.h"
#include "edit_commands.h"
#include "local_edit_planner.h"
#include "preview_monitor.h"
#include "music_analysis.h"
#include "sequence_preview.h"
#include "storage_paths.h"
#include "studio_import.h"
#include "studio_fx.h"
#include "studio_template.h"
#include "reference_style.h"
#include "lyrics_analysis.h"
#include <QFile>
#include <QDataStream>
#include <QSettings>
#include <QDir>
#include "video_export.h"

#include <QApplication>
#include <QAudioBuffer>
#include <QAudioBufferOutput>
#include <QEventLoop>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QVideoSink>
#include <QVideoFrame>
#include <QtEndian>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>
#include <cstdio>
#include <functional>

namespace {
bool render(const QList<EditClip>& clips, const QString& path, ExportSettings settings, int timeoutMs = 25000)
{
    VideoExport exporter;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &exporter, &VideoExport::cancel);
    bool success = false;
    QObject::connect(&exporter, &VideoExport::finished, &loop, [&](bool ok, const QString& detail) {
        success = ok;
        if (!ok)
            std::fprintf(stderr, "%s\n", qPrintable(detail));
        loop.quit();
    });
    timer.start(timeoutMs);
    exporter.start(clips, path, settings);
    if (exporter.isRunning())
        loop.exec();
    return success;
}

#include "preview_remix_test.inc"
#include "preview_reentry_test.inc"
#include "preview_swap_test.inc"

bool verifyAudioGainEnvelope(const QString& directory)
{
    const auto fixture = QDir(directory).filePath("gain-source.wav");
    QProcess source;
    source.start(VideoExport::ffmpegExecutable(), {"-y", "-v", "error", "-f", "lavfi",
        "-i", "sine=frequency=440:sample_rate=48000:duration=2", fixture});
    if (!source.waitForFinished(10000) || source.exitCode() != 0) {
        qWarning().noquote() << "Gain fixture" << source.readAllStandardError();
        return false;
    }

    EditClip clip;
    clip.path = fixture;
    clip.track = -1;
    clip.endMs = clip.sourceDurationMs = 2000;
    clip.audioGainKeys = {{0, 1.0}, {1000, 0.0}, {2000, 1.0}};
    EditProject project, reopened;
    project.clips = {clip};
    project.media = {fixture};
    QString detail;
    const auto projectFile = QDir(directory).filePath("gain.cazyai");
    if (!project.save(projectFile, detail) || !EditProject::load(projectFile, reopened, detail)
        || project != reopened) {
        qWarning().noquote() << "Gain project round-trip" << detail;
        return false;
    }

    const auto path = QDir(directory).filePath("gain-range.mp4");
    ExportSettings settings{320, 180, 30, 20, false};
    settings.rangeStartMs = 500;
    settings.rangeDurationMs = 1000;
    if (!render(reopened.clips, path, settings)) return false;
    QProcess decoder;
    decoder.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-i", path,
        "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "s16le", "pipe:1"});
    if (!decoder.waitForFinished(10000) || decoder.exitCode() != 0) return false;
    const auto pcm = decoder.readAllStandardOutput();
    if (pcm.size() < 46'000 * 2) return false;
    const auto peak = [&](int first, int last) {
        int value = 0;
        for (int i = first; i < last; ++i)
            value = qMax(value, std::abs(int(qFromLittleEndian<qint16>(pcm.constData() + i * 2))));
        return value;
    };
    const auto early = peak(2400, 4800);
    const auto middle = peak(23280, 24720);
    const auto late = peak(43200, 45600);
    std::printf("Gain range peaks: %d %d %d\n", early, middle, late);
    return early > 400 && late > 400 && middle * 4 < qMin(early, late);
}

bool verifyStereoNormalization(const QString& directory)
{
    const auto fixture = QDir(directory).filePath("speaker-labels.wav");
    QFile wav(fixture);
    if (!wav.open(QIODevice::WriteOnly)) return false;
    QDataStream bytes(&wav);
    bytes.setByteOrder(QDataStream::LittleEndian);
    constexpr int frames = 48000;
    constexpr double pi = 3.14159265358979323846;
    wav.write("RIFF", 4); bytes << quint32(60 + frames * 4);
    wav.write("WAVEfmt ", 8);
    bytes << quint32(40) << quint16(0xfffe) << quint16(2) << quint32(48000)
          << quint32(192000) << quint16(4) << quint16(16) << quint16(22) << quint16(16)
          << quint32(0x0c); // Two physical channels, labeled FC + LFE.
    wav.write(QByteArray::fromHex("0100000000001000800000aa00389b71"));
    wav.write("data", 4); bytes << quint32(frames * 4);
    for (int i = 0; i < frames; ++i)
        bytes << qint16(10000 * std::sin(2 * pi * 440 * i / 48000.))
              << qint16(7000 * std::sin(2 * pi * 880 * i / 48000.));
    wav.close();
    EditClip sound;
    sound.path = fixture;
    sound.track = -1;
    sound.endMs = sound.sourceDurationMs = 1000;
    const auto output = QDir(directory).filePath("speaker-labels.mp4");
    if (!render({sound}, output, ExportSettings{320, 180, 30, 20, false})) return false;
    QProcess decoder;
    decoder.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-i", output,
        "-map", "0:a:0", "-ac", "2", "-ar", "48000", "-f", "s16le", "pipe:1"});
    if (!decoder.waitForFinished(15000) || decoder.exitCode() != 0) return false;
    const auto pcm = decoder.readAllStandardOutput();
    const auto count = pcm.size() / 4;
    if (qAbs(count - frames) > 1024) return false;
    const auto level = [&](int channel, double frequency) {
        double real = 0, imaginary = 0;
        for (int i = 1024; i < qMin<qsizetype>(count, frames - 1024); ++i) {
            const auto sample = qFromLittleEndian<qint16>(pcm.constData() + i * 4 + channel * 2);
            const auto phase = 2 * pi * frequency * i / 48000.;
            real += sample * std::cos(phase);
            imaginary += sample * std::sin(phase);
        }
        return std::hypot(real, imaginary);
    };
    return level(0, 440) > level(0, 880) * 8
        && level(1, 880) > level(1, 440) * 8;
}

QImage frame(const QString& path, const QString& png, const QString& position);
double error(const QImage& a, const QImage& b);

bool verifyReferenceLyrics(const QString& directory)
{
    if (!requestsReferenceLyrics("Put synced lyrics on my song like this example video")
        || !requestsReferenceLyrics("Add lyrics like this reference; keep my cuts and effects")
        || requestsReferenceLyrics("Explain what lyrics mean")
        || requestsReferenceLyrics("Make my cuts match the attached video")) return false;
    QJsonObject style{{"font", "Times New Roman"}, {"uppercase", true}, {"blend", "difference"}, {"animation", "none"},
        {"layouts", QJsonArray{QJsonObject{{"x", 0}, {"y", 0}, {"size", 240}},
            QJsonObject{{"x", .08}, {"y", -.05}, {"size", 140}}}}};
    QString message;
    if (!validateLyricReferenceStyle(style, message)) return false;
    auto invalid = style;
    invalid.insert("uppercase", "yes");
    if (validateLyricReferenceStyle(invalid, message)) return false;
    invalid = style;
    invalid.insert("layouts", QJsonArray{QJsonObject{{"x", 2}, {"y", 0}, {"size", 80}}});
    if (validateLyricReferenceStyle(invalid, message)) return false;

    const auto imagePath = QDir(directory).filePath("reference-background.png");
    QImage background(320, 180, QImage::Format_RGB32);
    background.fill(QColor(40, 100, 180));
    if (!background.save(imagePath)) return false;
    EditClip first;
    first.path = imagePath;
    first.endMs = first.sourceDurationMs = 500;
    first.speed = .5;
    first.volume = 0;
    EditClip second = first;
    second.timelineStartMs = 1000;
    second.speed = 1;
    second.endMs = second.sourceDurationMs = 1000;
    EditProject before;
    before.media = {imagePath};
    before.clips = {first, second};
    const auto words = QJsonArray{QJsonObject{{"text", "Sample"}, {"startMs", 100}, {"endMs", 450}},
        QJsonObject{{"text", "test"}, {"startMs", 500}, {"endMs", 900}}};
    QJsonArray actions{QJsonObject{{"tool", "text.placeLyrics"}, {"clipIndex", 0},
        {"parameters", QJsonObject{{"words", words}, {"referenceStyle", style}}}}};
    auto edited = before;
    int selection = 0;
    if (!applyCreativeBatch(edited, selection, actions, message) || edited.clips.size() != 4
        || edited.clips.at(0) != first || edited.clips.at(1) != second || edited.videoTracks != 2
        || edited.clips.at(2).title != "SAMPLE" || edited.clips.at(2).blend != BlendMode::Difference
        || !edited.clips.at(2).keyframes.isEmpty() || edited.clips.at(3).titleSize != 140
        || qAbs(edited.clips.at(3).transform.x - .08) > .0001) return false;
    const auto saved = QDir(directory).filePath("reference-lyrics.cazyai");
    EditProject reopened;
    if (!edited.save(saved, message) || !EditProject::load(saved, reopened, message) || reopened != edited) return false;
    auto failed = before;
    auto badAction = actions.first().toObject();
    auto parameters = badAction.value("parameters").toObject();
    parameters.insert("referenceStyle", invalid);
    badAction.insert("parameters", parameters);
    if (applyCreativeBatch(failed, selection, {badAction}, message) || failed != before) return false;

    const auto fullPath = QDir(directory).filePath("reference-export.mp4");
    const auto rangePath = QDir(directory).filePath("reference-preview.mp4");
    const ExportSettings full{320, 180, 30, 18, false};
    auto range = full;
    range.rangeStartMs = 200;
    range.rangeDurationMs = 200;
    if (!render(edited.clips, fullPath, full) || !render(edited.clips, rangePath, range)) return false;
    const auto original = frame(fullPath, QDir(directory).filePath("reference-export.png"), "0.200");
    const auto preview = frame(rangePath, QDir(directory).filePath("reference-preview.png"), "0");
    if (original.isNull() || preview.isNull() || error(original, preview) > 6) return false;
    int inverted = 0, unchanged = 0;
    for (int y = 0; y < original.height(); ++y) for (int x = 0; x < original.width(); ++x) {
        const auto pixel = original.pixelColor(x, y);
        if (qAbs(pixel.red() - 215) < 22 && qAbs(pixel.green() - 155) < 22 && qAbs(pixel.blue() - 75) < 22) ++inverted;
        if (qAbs(pixel.red() - 40) < 15 && qAbs(pixel.green() - 100) < 15 && qAbs(pixel.blue() - 180) < 15) ++unchanged;
    }
    std::printf("Reference lyrics: unchanged cuts/retiming, editable style persistence, %d inverted text pixels, %d unchanged background pixels\n",
        inverted, unchanged);
    return inverted > 250 && unchanged > 40000;
}

QImage frame(const QString& path, const QString& png, const QString& position = "0")
{
    if (QProcess::execute(VideoExport::ffmpegExecutable(),
        {"-v", "error", "-y", "-ss", position, "-i", path, "-frames:v", "1", "-update", "1", png}) != 0)
        return {};
    return QImage(png).convertToFormat(QImage::Format_RGB32);
}

double error(const QImage& a, const QImage& b)
{
    if (a.isNull() || a.size() != b.size())
        return 255;
    qint64 total = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const auto p = a.pixel(x, y);
            const auto q = b.pixel(x, y);
            total += qAbs(qRed(p) - qRed(q)) + qAbs(qGreen(p) - qGreen(q)) + qAbs(qBlue(p) - qBlue(q));
        }
    return total / (3.0 * a.width() * a.height());
}

QJsonArray probeStreams(const QString& path)
{
    QProcess probe;
    probe.start(VideoExport::ffprobeExecutable(),
        {"-v", "error", "-show_streams", "-of", "json", path});
    if (!probe.waitForFinished(15000) || probe.exitCode() != 0)
        return {};
    return QJsonDocument::fromJson(probe.readAllStandardOutput()).object().value("streams").toArray();
}

bool plays(PreviewMonitor& monitor, const QSize& expectedSize, const std::function<void()>& start, int timeoutMs = 20000)
{
    QEventLoop loop;
    auto* player = monitor.transport();
    bool decoded = false;
    QObject::connect(player->videoSink(), &QVideoSink::videoFrameChanged, &loop, [&](const QVideoFrame& frame) {
        decoded |= frame.isValid() && frame.size() == expectedSize;
        if (decoded && player->position() >= 250 && player->isPlaying())
            loop.quit();
    });
    QObject::connect(player, &QMediaPlayer::positionChanged, &loop, [&](qint64 position) {
        if (decoded && position >= 250 && player->isPlaying())
            loop.quit();
    });
    QObject::connect(player, &QMediaPlayer::errorOccurred, &loop, &QEventLoop::quit);
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    QTimer::singleShot(0, &loop, start);
    loop.exec();
    const bool played = decoded && player->position() >= 250;
    monitor.clear();
    return played;
}

int verifyContinuousPlayback(const QString& video, const QString& music, bool layered = false)
{
    auto gameplay = EditClip{};
    gameplay.path = video;
    gameplay.endMs = gameplay.sourceDurationMs = 31'000;
    gameplay.volume = 0;
    auto repeat = gameplay;
    repeat.timelineStartMs = 31'000;
    auto sound = EditClip{};
    sound.path = music;
    sound.track = -1;
    sound.endMs = sound.sourceDurationMs = 62'000;

    PreviewMonitor monitor;
    monitor.show();
    auto* player = monitor.transport();
    QAudioBufferOutput audio;
    player->setAudioBufferOutput(&audio);
    SequencePreview preview(cazyCacheDirectory());
    QEventLoop wait;
    QElapsedTimer clock;
    qint64 firstFrame = -1, lastFrame = -1, maxFrameGap = 0, maxAudioGap = 0;
    qint64 firstAudioWall = -1, lastAudioWall = -1, videoTime = -1, audioTime = -1;
    qint64 maxReportedSkew = 0;
    int loads = 0;
    bool ended = false;
    QObject::connect(&preview, &SequencePreview::ready, &wait,
        [&](const QString& path, qint64 start, qint64 length, qint64 position, bool play) {
            ++loads;
            if (start != 0 || length != 62'000 || !play) {
                wait.quit();
                return;
            }
            monitor.load(path, position, 1, 0, ClipLook::Normal, play);
        });
    QObject::connect(&preview, &SequencePreview::unavailable, &wait, [&](const QString& reason) {
        std::fprintf(stderr, "Continuous preview unavailable: %s\n", qPrintable(reason));
        wait.quit();
    });
    QObject::connect(player, &QMediaPlayer::mediaStatusChanged, &wait,
        [&](QMediaPlayer::MediaStatus status) {
            if (status == QMediaPlayer::EndOfMedia || status == QMediaPlayer::InvalidMedia) {
                ended = status == QMediaPlayer::EndOfMedia;
                wait.quit();
            }
        });
    QObject::connect(player->videoSink(), &QVideoSink::videoFrameChanged, &wait, [&](const QVideoFrame& frame) {
        if (!frame.isValid())
            return;
        const auto now = clock.elapsed();
        if (firstFrame < 0)
            firstFrame = now;
        if (lastFrame >= 0)
            maxFrameGap = qMax(maxFrameGap, now - lastFrame);
        lastFrame = now;
        videoTime = frame.startTime() / 1000;
        if (audioTime >= 0 && videoTime > 1000 && videoTime < 61'000)
            maxReportedSkew = qMax(maxReportedSkew, qAbs(videoTime - audioTime));
    });
    QObject::connect(&audio, &QAudioBufferOutput::audioBufferReceived, &wait, [&](const QAudioBuffer& buffer) {
        if (!buffer.isValid())
            return;
        const auto now = clock.elapsed();
        if (firstAudioWall < 0)
            firstAudioWall = now;
        if (lastAudioWall >= 0)
            maxAudioGap = qMax(maxAudioGap, now - lastAudioWall);
        lastAudioWall = now;
        audioTime = buffer.startTime() / 1000;
    });
    PreviewSettings settings;
    settings.continuous = true;
    QList<EditClip> clips{gameplay, repeat, sound};
    if (layered) {
        clips[0].speed = .8;
        clips[0].endMs = 24'800;
        clips[1].effect = ClipEffect::Vignette;
        for (int i = 0; i < 36; ++i) {
            EditClip title;
            title.track = 1;
            title.title = QString("Timing %1").arg(i + 1);
            title.blend = BlendMode::Difference;
            title.timelineStartMs = 22'000 + i * 360;
            title.endMs = 330;
            clips.append(std::move(title));
        }
    }
    clock.start();
    QTimer::singleShot(0, &wait, [&] {
        preview.request(clips, 62'000, 1, 0, true, 1, {}, {2560, 1440, 120}, {}, settings);
    });
    QTimer::singleShot(180'000, &wait, &QEventLoop::quit);
    wait.exec();
    player->setAudioBufferOutput(nullptr);
    const auto videoSpan = lastFrame - firstFrame;
    const auto audioSpan = lastAudioWall - firstAudioWall;
    std::printf("Continuous preview: loads=%d startup=%lld ms video=%lld ms audio=%lld ms max frame gap=%lld ms "
                "max audio callback gap=%lld ms max reported A/V timestamp difference=%lld ms\n",
        loads, firstFrame, videoSpan, audioSpan, maxFrameGap, maxAudioGap, maxReportedSkew);
    return ended && loads == 1 && videoSpan >= 60'000 && audioSpan >= 60'000 && maxFrameGap < 250 && maxAudioGap < 250 ? 0 : 79;
}

int verifyGameplay(const QString& source, const QTemporaryDir& output)
{
    const auto input = probeStreams(source);
    if (input.isEmpty())
        return 21;
    const auto sourceVideo = input.at(0).toObject();
    if (sourceVideo.value("width").toInt() != 2560 || sourceVideo.value("height").toInt() != 1440)
        return 21;

    PreviewMonitor monitor;
    monitor.show();
    if (!plays(monitor, {2560, 1440}, [&] { monitor.load(source, 0, 1, 0, ClipLook::Normal, true); }))
        return 22;

    EditProject project;
    project.media = {source};
    project.canvas = {1080, 1920, 60, CanvasMode::Blurred, 50, 85};
    EditClip first;
    first.path = source;
    first.sourceDurationMs = 6000;
    first.endMs = 2400;
    first.speed = 1.25;
    auto second = first;
    second.startMs = 2000;
    second.endMs = 5700;
    second.speed = 1;
    second.timelineStartMs = first.durationMs();
    project.clips = {first, second};

    QString message;
    int selected = 0;
    const QJsonArray actions{
        QJsonObject{{"tool", "color.saturation"}, {"clipIndex", 0}, {"keyframes", QJsonArray{
            QJsonObject{{"timeMs", 0}, {"value", 1.0}},
            QJsonObject{{"timeMs", 1500}, {"value", 1.5}, {"easing", "smoothstep"}}}}},
        QJsonObject{{"tool", "transition.library"}, {"clipIndex", 1}, {"parameters",
            QJsonObject{{"style", "gpu.CrossWarp"}, {"durationMs", 400}}}}};
    if (!applyCreativeBatch(project, selected, actions, message)) {
        std::fprintf(stderr, "%s\n", qPrintable(message));
        return 23;
    }
    EditProject reopened;
    const auto saved = output.filePath("Gameplay Verification.cazyai");
    if (!project.save(saved, message) || !EditProject::load(saved, reopened, message) || reopened != project)
        return 24;

    SequencePreview preview(cazyCacheDirectory());
    const auto duration = reopened.clips.last().timelineEndMs();
    QObject::connect(&preview, &SequencePreview::ready, &monitor,
        [&](const QString& path, qint64 start, qint64, qint64 position, bool play) {
            monitor.load(path, position - start, 1, 0, ClipLook::Normal, play);
        });
    QObject::connect(&preview, &SequencePreview::unavailable, &monitor,
        [](const QString& reason) { std::fprintf(stderr, "%s\n", qPrintable(reason)); });
    if (!plays(monitor, {480, 854}, [&] { preview.request(reopened.clips, duration, 1, 0, true, 1, {}, reopened.canvas); }))
        return 25;
    if (!plays(monitor, {720, 1280}, [&] {
            preview.request(reopened.clips, duration, 1, 0, true, 2, {}, reopened.canvas, {}, {1280, 60});
        }))
        return 25;
    preview.cancel();
    SequencePreview inspection(cazyCacheDirectory());
    QEventLoop inspectionWait;
    bool nativeFrame = false;
    QObject::connect(&inspection, &SequencePreview::ready, &inspectionWait,
        [&](const QString& finished, qint64 start, qint64, qint64, bool playing) {
            const auto streams = probeStreams(finished);
            if (!streams.isEmpty()) {
                const auto stream = streams.first().toObject();
                nativeFrame = start == 800 && !playing && stream.value("width").toInt() == 1080
                    && stream.value("height").toInt() == 1920 && stream.value("nb_frames").toString() == "1";
            }
            inspectionWait.quit();
        });
    QObject::connect(&inspection, &SequencePreview::unavailable, &inspectionWait, &QEventLoop::quit);
    QTimer::singleShot(20000, &inspectionWait, &QEventLoop::quit);
    inspection.request(reopened.clips, duration, 1, 800, false, 1, {}, reopened.canvas, {}, {0, 0, false, true, true});
    inspectionWait.exec();
    if (!nativeFrame)
        return 25;

    ExportSettings settings;
    settings.width = 1080;
    settings.height = 1920;
    settings.fps = 60;
    settings.canvas = reopened.canvas;
    const auto full = output.filePath("Gameplay Vertical 1080x1920 60fps.mp4");
    if (!render(reopened.clips, full, settings))
        return 26;
    const auto streams = probeStreams(full);
    if (streams.size() < 2)
        return 27;
    const auto video = streams.at(0).toObject();
    const auto encoder = video.value("tags").toObject().value("encoder").toString();
    const auto audio = streams.at(1).toObject();
    if (video.value("width").toInt() != 1080 || video.value("height").toInt() != 1920
        || video.value("avg_frame_rate").toString() != "60/1" || video.value("codec_name").toString() != "h264"
        || audio.value("codec_name").toString() != "aac" || !encoder.contains("h264_nvenc")) {
        std::fprintf(stderr, "Unexpected output details or no NVENC encoder tag (%s)\n", qPrintable(encoder));
        return 27;
    }

    settings.rangeStartMs = 1700;
    settings.rangeDurationMs = 250;
    const auto subset = output.filePath("Vertical Preview Range.mp4");
    if (!render(reopened.clips, subset, settings))
        return 28;
    const auto difference = error(frame(full, output.filePath("export sample.png"), "1.700"),
        frame(subset, output.filePath("preview sample.png")));
    std::printf("2560x1440 source at %s fps and both portrait previews played; native 1080x1920 paused frame and 60 fps H.264/AAC export via %s\n",
        qPrintable(sourceVideo.value("avg_frame_rate").toString()), qPrintable(encoder));
    std::printf("Portrait preview range/export pixel mean difference: %.3f\n", difference);
    return difference < 6.0 ? 0 : 29;
}
}

#include "ramp_transport_test.inc"

int main(int argc, char** argv)
{
    const ProjectCanvas initial{1920, 1080, 30, CanvasMode::Blurred, 37, 62};
    if (matchCanvasToSource(initial, {1080, 1920}, 59.94) != ProjectCanvas{1080, 1920, 60, CanvasMode::Blurred, 37, 62}
        || matchCanvasToSource(initial, {2560, 1440}, 119.88) != ProjectCanvas{2560, 1440, 120, CanvasMode::Blurred, 37, 62}
        || matchCanvasToSource(initial, {1918, 816}, 0) != ProjectCanvas{1920, 1080, 60, CanvasMode::Blurred, 37, 62})
        return 1;
    if (automaticPreviewLongEdge(initial, {640, 360}) != 640
        || automaticPreviewLongEdge(ProjectCanvas{1080, 1920, 60}, {480, 320}) != 320
        || automaticPreviewLongEdge(initial, {3840, 2160}) != 1920)
        return 1;
    QApplication app(argc, argv);
    if (app.arguments().value(1) == "--frame-precision-regression") {
        extern int verifyFramePrecision();
        return verifyFramePrecision();
    }
    if (app.arguments().value(1) == "--ripple-trim-regression") {
        extern int verifyRippleTrim();
        return verifyRippleTrim();
    }
    if (app.arguments().value(1) == "--timeline-filmstrip-regression") {
        extern int verifyTimelineFilmstrip();
        return verifyTimelineFilmstrip();
    }
    if (app.arguments().value(1) == "--timeline-focus-regression") {
        extern int verifyTimelineFocus();
        return verifyTimelineFocus();
    }
    if (app.arguments().value(1) == "--project-schema-regression") {
        extern int verifyProjectSchema();
        return verifyProjectSchema();
    }
    if (app.arguments().value(1) == "--quality-preset-regression") {
        extern int verifyQualityPresets();
        return verifyQualityPresets();
    }
    if (!VideoExport::isAvailable())
        return 77;
    QTemporaryDir settingsDirectory;
    app.setOrganizationName("CazyCreativeTest");
    app.setApplicationName("CazyCreativeTest");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());
    if (app.arguments().value(1) == "--retime-editing-regression") {
        extern int verifyRetimeEditing();
        return verifyRetimeEditing();
    }
    if (app.arguments().value(1) == "--effect-stack-regression") {
        extern int verifyEffectStack();
        return verifyEffectStack();
    }
    if (app.arguments().value(1) == "--attribute-regression") {
        extern int verifyAttributePaste();
        return verifyAttributePaste();
    }
    if (app.arguments().value(1) == "--color-key-regression") {
        extern int verifyColorKey();
        return verifyColorKey();
    }
    if (app.arguments().value(1) == "--hdr-delivery-regression") {
        extern int verifyHdrDelivery();
        return verifyHdrDelivery();
    }
    if (app.arguments().value(1) == "--video-scopes-regression") {
        extern int verifyVideoScopes();
        return verifyVideoScopes();
    }
    if (app.arguments().value(1) == "--impact-regression") {
        extern int verifyImpacts();
        return verifyImpacts();
    }
    if (app.arguments().value(1) == "--rhythm-regression") {
        extern int verifyImpactSync();
        return verifyImpactSync();
    }
    if (app.arguments().value(1) == "--radial-regression") {
        extern int verifyRadialFx();
        return verifyRadialFx();
    }
    if (app.arguments().value(1) == "--gpu-stack-regression") {
        extern int verifyGpuStack();
        return verifyGpuStack();
    }
    if (app.arguments().value(1) == "--crop-clock-regression") {
        extern int verifyCropClock();
        return verifyCropClock();
    }
    if (app.arguments().value(1) == "--split-clock-regression") {
        extern int verifySplitClock();
        return verifySplitClock();
    }
    if (app.arguments().value(1) == "--title-editor-regression") {
        extern int verifyTitleEditor();
        return verifyTitleEditor();
    }
    if (app.arguments().value(1) == "--transition-edit-regression") {
        extern int verifyTransitionEdit();
        return verifyTransitionEdit();
    }
    if (app.arguments().value(1) == "--trim-phase-regression") {
        extern int verifyTrimPhase();
        return verifyTrimPhase();
    }
    if (app.arguments().value(1) == "--vector-clock-regression") {
        extern int verifyVectorClock();
        return verifyVectorClock();
    }
    if (app.arguments().value(1) == "--velocity-seek-regression") {
        extern int verifyVelocitySeek();
        return verifyVelocitySeek();
    }
    if (app.arguments().value(1) == "--ramp-transport-regression")
        return verifyRampTransport();
    if (app.arguments().value(1) == "--preview-source-swap-regression")
        return verifyPreviewSourceSwap();
    if (app.arguments().value(1) == "--preview-reentry-regression")
        return verifyPreviewReentry();
    if (app.arguments().value(1) == "--preview-remix-regression")
        return verifyPreviewRemix();
    if (app.arguments().value(1) == "--velocity-audio-regression") {
        extern int verifyVelocityAudio();
        return verifyVelocityAudio();
    }
    if (app.arguments().value(1) == "--audio-automation-regression") {
        extern int verifyAudioAutomation();
        return verifyAudioAutomation();
    }
    if (app.arguments().value(1) == "--light-pass-regression") {
        extern int verifyLightPass();
        return verifyLightPass();
    }
    if (app.arguments().value(1) == "--rife-retime-regression" || app.arguments().value(1) == "--rife-radial-regression") {
        extern int verifyClipRife(bool);
        return verifyClipRife(app.arguments().value(1) == "--rife-radial-regression");
    }
    if (app.arguments().value(1) == "--catalog-hover-regression") {
        extern int verifyCatalogHover();
        return verifyCatalogHover();
    }
    if (app.arguments().value(1) == "--preview-safety-regression") {
        extern int verifyPreviewSafety();
        return verifyPreviewSafety();
    }
    const auto primary = qEnvironmentVariable("CAZY_TEST_PRIMARY");
    QString storageError;
    if (!primary.isEmpty() && !saveCazyStorageConfig({primary, {}, 0}, storageError)) {
        std::fprintf(stderr, "%s\n", qPrintable(storageError));
        return 1;
    }
    const auto exportRoot = qEnvironmentVariable("CAZY_TEST_EXPORT_ROOT");
    QTemporaryDir output(exportRoot.isEmpty() ? QDir::tempPath() + "/CazyCreativeTest-XXXXXX"
        : QDir(exportRoot).filePath("CazyCreativeTest-XXXXXX"));
    if (qEnvironmentVariableIsSet("CAZY_KEEP_TEST_RENDERS")) {
        output.setAutoRemove(false);
        std::fprintf(stdout, "Test renders: %s\n", qPrintable(output.path()));
    }
    const auto path = [&](const QString& name) { return output.filePath(name); };
    if (!output.isValid())
        return 1;
    if (app.arguments().value(1) == "--reference-style-check") {
        QPromise<ReferenceStyleResult> job;
        job.start();
        const auto result = analyzeLyricReference(app.arguments().value(2), {}, 0, job);
        job.finish();
        const QJsonObject report{{"style", result.style}, {"model", result.model}, {"frames", result.frames},
            {"confidence", result.confidence}, {"evidence", result.evidence}, {"error", result.error},
            {"observations", result.observations}};
        QFile file(app.arguments().value(3));
        if (!file.open(QIODevice::WriteOnly)) return 109;
        file.write(QJsonDocument(report).toJson());
        std::printf("Reference: %s, %.0f%% confidence, %s\n", qPrintable(result.model), result.confidence * 100,
            qPrintable(result.error.isEmpty() ? describeLyricReferenceStyle(result.style) : result.error));
        return result.error.isEmpty() ? 0 : 109;
    }
    if (app.arguments().value(1) == "--import-thumbnails") {
        extern int mediaPickerTest();
        return mediaPickerTest();
    }
    if (app.arguments().value(1) == "--measure-seeks") {
        extern int measureSeeks(const QStringList& args);
        return measureSeeks(app.arguments().mid(2));
    }
    if (app.arguments().value(1) == "--interactive-frames") {
        extern int verifyInteractiveFrames();
        return verifyInteractiveFrames();
    }
    if (app.arguments().value(1) == "--paused-frame") {
        extern int verifyPausedFrame();
        return verifyPausedFrame();
    }
    if (app.arguments().value(1) == "--preview-cache-regression") {
        EditClip title;
        title.title = "Preview cache";
        title.endMs = 6000;
        SequencePreview preview(output.path());
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        QString readyPath;
        int renders = 0;
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        QObject::connect(&preview, &SequencePreview::rendering, &wait, [&] { ++renders; });
        QObject::connect(&preview, &SequencePreview::unavailable, &wait, [&](const QString& reason) {
            qWarning() << reason;
            wait.quit();
        });
        QObject::connect(&preview, &SequencePreview::ready, &wait, [&](const QString& path) {
            readyPath = path;
            wait.quit();
        });
        const auto request = [&](qint64 position, quint64 revision) {
            readyPath.clear();
            const auto before = renders;
            preview.request({title}, 6000, 1, position, true, revision, {}, {320, 180, 30});
            if (readyPath.isEmpty() && renders > before) {
                timeout.start(7000);
                wait.exec();
                timeout.stop();
            }
            preview.cancel();
            return readyPath;
        };
        const auto first = request(0, 1);
        const auto second = request(3000, 1);
        if (first.isEmpty() || second.isEmpty() || first == second || request(500, 1) != first || renders != 2)
            return 111;
        title.title = "Changed preview";
        const auto revised = request(500, 2);
        if (revised.isEmpty() || revised == first || renders != 3 || QFile::exists(second)) return 112;
        preview.warmOnPause = true;
        readyPath.clear();
        preview.request({title}, 6000, 1, 1000, false, 3, {}, {320, 180, 30});
        timeout.start(7000);
        wait.exec();
        if (readyPath.isEmpty()) return 115;
        const auto paused = readyPath;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
            if (preview.warmedCount) wait.quit();
        });
        poll.start(50);
        timeout.start(8000);
        wait.exec();
        poll.stop();
        if (preview.warmedCount != 1 || readyPath != paused) return 116;
        const auto warmed = request(1000, 3);
        if (warmed.isEmpty() || warmed == paused || renders != 4) return 117;
        PreviewMonitor monitor;
        monitor.setFraming(title, {}, {320, 180, 30});
        QImage pixels(960, 540, QImage::Format_RGB32);
        pixels.fill(Qt::red);
        for (int i = 0; i <= 70; ++i) {
            QVideoFrame frame(pixels);
            frame.setStartTime(qMin(i, 69) * 33333LL);
            monitor.transport()->videoSink()->setVideoFrame(frame);
        }
        if (monitor.cachedBytes() <= 0 || monitor.cachedBytes() > 128 * 1024 * 1024 || !monitor.cacheHits()) return 118;
        monitor.clear();
        return monitor.cachedBytes() == 0 ? 0 : 119;
    }
    if (app.arguments().value(1) == "--reference-lyrics-regression")
        return verifyReferenceLyrics(output.path()) ? 0 : 110;
    if (app.arguments().value(1) == "--lyric-alignment-regression") {
        const QList<LyricCue> cues{{"Go!", 1200}, {"missing", 1500}, {"Again", 1800}};
        const QJsonArray transcript{
            QJsonObject{{"text", "Go"}, {"startMs", 100}, {"endMs", 200}},
            QJsonObject{{"text", "go"}, {"startMs", 1250}, {"endMs", 1400}},
            QJsonObject{{"text", "again"}, {"startMs", 1820}, {"endMs", 1900}}
        };
        return matchLyricCues(cues, transcript) == QList<int>{1, -1, 2} ? 0 : 114;
    }
    if (app.arguments().value(1) == "--audio-gain-regression")
        return verifyAudioGainEnvelope(output.path()) ? 0 : 113;
    if (app.arguments().value(1) == "--audio-layout-check")
        return verifyStereoNormalization(output.path()) ? 0 : 108;
    const auto musicMode = app.arguments().indexOf("--music-release");
    if (musicMode >= 0) {
        EditClip music;
        music.path = app.arguments().value(musicMode + 1);
        music.endMs = music.sourceDurationMs = 10000;
        music.track = -1;
        QPromise<MusicAnalysisResult> job;
        job.start();
        const auto analysis = analyzeMusic(music, job);
        job.finish();
        if (!analysis.error.isEmpty() || analysis.music.bpm < 117 || analysis.music.bpm > 123
            || analysis.music.beats.size() < 14 || analysis.music.bassHits.size() < 10) {
            std::fprintf(stderr, "Music analysis %.2f BPM, %lld beats, %lld bass hits: %s\n", analysis.music.bpm,
                static_cast<long long>(analysis.music.beats.size()), static_cast<long long>(analysis.music.bassHits.size()),
                qPrintable(analysis.error));
            return 34;
        }
        music.music = analysis.music;
        EditClip picture;
        picture.title = "Beat-cut verification";
        picture.endMs = 10000;
        EditProject musicProject;
        musicProject.media = {music.path};
        musicProject.clips = {picture, music};
        int selection = 0;
        QString error;
        if (!applyCreativeBatch(musicProject, selection,
                directCopilotCommand("Cut this section on beat", {0, 500, 9000}), error)
            || musicProject.clips.size() < 10 || musicProject.clips.last() != music)
            return 35;
        EditProject reopened;
        const auto saved = path("music.cazyai");
        if (!musicProject.save(saved, error) || !EditProject::load(saved, reopened, error) || reopened != musicProject)
            return 36;
        const ExportSettings fullSettings{320, 180, 30, 20, false};
        auto rangeSettings = fullSettings;
        rangeSettings.rangeStartMs = 1000;
        rangeSettings.rangeDurationMs = 400;
        if (!render(reopened.clips, path("beats-export.mp4"), fullSettings)
            || !render(reopened.clips, path("beats-preview.mp4"), rangeSettings))
            return 37;
        const auto delta = ::error(frame(path("beats-export.mp4"), path("beats-export.png"), "1.000"),
            frame(path("beats-preview.mp4"), path("beats-preview.png")));
        std::printf("Detected %.2f BPM and applied %lld beat cuts; preview/export mean difference %.3f\n",
            analysis.music.bpm, static_cast<long long>(reopened.clips.size() - 2), delta);
        return delta < 6 ? 0 : 38;
    }
    const auto layeredMode = app.arguments().indexOf("--layered-playback");
    if (layeredMode >= 0)
        return verifyContinuousPlayback(app.arguments().value(layeredMode + 1), app.arguments().value(layeredMode + 2), true);
    const auto continuousMode = app.arguments().indexOf("--continuous-playback");
    if (continuousMode >= 0)
        return verifyContinuousPlayback(app.arguments().value(continuousMode + 1), app.arguments().value(continuousMode + 2));
    const auto gameplayMode = app.arguments().indexOf("--gameplay-release");
    if (gameplayMode >= 0)
        return verifyGameplay(app.arguments().value(gameplayMode + 1), output);
    const auto motionVelocity = app.arguments().contains("--velocity-motion-release");
    const auto velocityMode = app.arguments().indexOf(motionVelocity ? "--velocity-motion-release" : "--velocity-release");
    if (velocityMode >= 0) {
        EditClip gameplay;
        gameplay.path = app.arguments().value(velocityMode + 1);
        gameplay.startMs = motionVelocity ? 16500 : 15000;
        gameplay.endMs = gameplay.sourceDurationMs = motionVelocity ? 18800 : 19500;
        gameplay.timelineStartMs = 1000;
        EditClip music;
        music.path = app.arguments().value(velocityMode + 2);
        music.endMs = music.sourceDurationMs = 10000;
        music.track = -1;
        QPromise<MusicAnalysisResult> job;
        job.start();
        const auto analysis = analyzeMusic(music, job);
        job.finish();
        music.music = analysis.music;
        if (!analysis.error.isEmpty() || music.music.beats.size() < 3)
            return 61;
        EditProject project;
        project.media = {gameplay.path, music.path};
        project.canvas = {640, 360, 60};
        project.clips = {gameplay, music};
        auto focus = 0;
        QString detail;
        const auto impactRequest = gameplay.timelineStartMs + 17250 - gameplay.startMs;
        auto actions = directCopilotCommand("Slow this down on the beat", {impactRequest});
        if (!validateCopilotPlan(project, focus, actions, detail)
            || !applyCreativeBatch(project, focus, actions, detail)) {
            std::fprintf(stderr, "%s\n", qPrintable(detail));
            return 62;
        }
        const auto& ramp = project.clips.first();
        const auto impact = ramp.timelineStartMs + qRound64(ramp.localTimeForSource(17250));
        if (!timelineBeats(project).contains(impact) || project.clips.last() != music)
            return 63;
        const auto clean = project;
        if (motionVelocity) {
            const QJsonArray motion{directCopilotCommand("Use optical flow interpolation", {}).first(),
                directCopilotCommand("Add cinematic motion blur", {}).first()};
            if (!applyCreativeBatch(project, focus, motion, detail) || !project.clips.first().motionInterpolation
                || project.clips.first().velocityShutter != 180) {
                std::fprintf(stderr, "%s\n", qPrintable(detail));
                return 70;
            }
        }
        EditProject restored;
        if (!project.save(path("velocity.cazyai"), detail)
            || !EditProject::load(path("velocity.cazyai"), restored, detail) || restored != project)
            return 64;
        PreviewMonitor monitor;
        monitor.show();
        SequencePreview preview(cazyCacheDirectory());
        QObject::connect(&preview, &SequencePreview::ready, &monitor,
            [&](const QString& p, qint64 start, qint64, qint64 position, bool play) {
                monitor.load(p, position - start, 1, 0, ClipLook::Normal, play);
            });
        QObject::connect(&preview, &SequencePreview::unavailable, &monitor,
            [](const QString& reason) { std::fprintf(stderr, "%s\n", qPrintable(reason)); });
        if (!plays(monitor, {640, 360}, [&] {
                preview.request(restored.clips, restored.durationMs(), 1, impact - 350, true, 1, {}, restored.canvas, {}, {640, 60});
            }, motionVelocity ? 55'000 : 20'000))
            return 65;
        preview.cancel();
        ExportSettings settings{640, 360, 60, 20, true};
        if (!render(restored.clips, path("velocity-export.mp4"), settings, motionVelocity ? 55'000 : 25'000))
            return 66;
        settings.rangeStartMs = impact;
        settings.rangeDurationMs = 700;
        if (!render(restored.clips, path("velocity-range.mp4"), settings, motionVelocity ? 55'000 : 25'000))
            return 67;
        const auto difference = error(frame(path("velocity-export.mp4"), path("export.png"),
            QString::number(impact / 1000.0, 'f', 3)),
            frame(path("velocity-range.mp4"), path("range.png")));
        if (probeStreams(path("velocity-export.mp4")).size() < 2)
            return 68;
        if (motionVelocity) {
            if (!render(clean.clips, path("velocity-clean.mp4"), settings))
                return 71;
            const auto changed = error(frame(path("velocity-clean.mp4"), path("clean.png"), "0.22"),
                frame(path("velocity-range.mp4"), path("motion.png"), "0.22"));
            std::printf("Interpolated and vector-blurred range versus plain velocity curve: %.3f\n", changed);
            if (changed < 0.25)
                return 72;
        }
        std::printf("Detected %.2f BPM; impact aligned at %lld ms; 60 fps preview played; range/export pixel difference %.3f\n",
            analysis.music.bpm, static_cast<long long>(impact), difference);
        return difference < 8 ? 0 : 69;
    }
    if (QProcess::execute(VideoExport::ffmpegExecutable(),
        {"-v", "error", "-f", "lavfi", "-i", "testsrc2=s=320x180:r=30:d=1", "-c:v", "libopenh264", path("source.mp4")}) != 0)
        return 1;

    EditClip base;
    base.path = path("source.mp4");
    base.endMs = 1000;
    {
        auto motion = base;
        motion.motionInterpolation = true;
        motion.motionBlurFrames = 3;
        const auto result = path("flow-blur.mp4");
        if (!render({motion}, result, {320, 180, 30, 18, false})) return 120;
        QProcess check;
        check.start(VideoExport::ffprobeExecutable(), {"-v", "error", "-select_streams", "v:0",
            "-count_frames", "-show_entries", "stream=nb_read_frames", "-of", "csv=p=0", result});
        if (!check.waitForFinished(10000) || check.exitCode() || check.readAllStandardOutput().trimmed() != "30")
            return 121;
    }
    {
        EditClip title;
        title.title = QString::fromUtf8("\xd9\x84\xd9\x82\xd8\xb7\xd8\xa9") + " Velocity";
        title.endMs = 1000;
        EditProject titles;
        titles.clips = {title};
        int focus = 0;
        QString detail;
        auto actions = directCopilotCommand("Make the text more cinematic", {});
        actions.append(directCopilotCommand("Animate each character", {}).first());
        if (!validateCopilotPlan(titles, focus, actions, detail)
            || !applyCreativeBatch(titles, focus, actions, detail)) {
            std::fprintf(stderr, "%s\n", qPrintable(detail));
            return 73;
        }
        EditProject reopened;
        if (!titles.save(path("type.cazyai"), detail) || !EditProject::load(path("type.cazyai"), reopened, detail)
            || reopened != titles || reopened.clips.first().titleStyle.revealMs != 600)
            return 74;
        ExportSettings settings{320, 180, 30, 18, false};
        if (!render(reopened.clips, path("type-full.mp4"), settings))
            return 75;
        settings.rangeStartMs = 300;
        settings.rangeDurationMs = 250;
        if (!render(reopened.clips, path("type-preview.mp4"), settings))
            return 75;
        const auto first = frame(path("type-full.mp4"), path("type-first.png"), "0.1");
        const auto late = frame(path("type-full.mp4"), path("type-last.png"), "0.7");
        const auto full = frame(path("type-full.mp4"), path("type-full.png"), "0.3");
        const auto preview = frame(path("type-preview.mp4"), path("type-preview.png"));
        if (first.isNull() || late.isNull() || error(first, late) < .4 || error(full, preview) > 3.0)
            return 76;
    }
    {
        EditProject project;
        auto curve = base;
        curve.velocity = {{0, 1.5}, {300, .3}, {700, .8}, {1000, 1.5}};
        curve.gameplayMarkers = {{500, "Manually confirmed frame", 120}};
        const auto splitAt = qRound64(curve.localTimeForSource(500));
        for (const auto source : {0, 80, 300, 310, 499, 700, 999, 1000})
            if (std::abs(curve.sourceForLocalTime(curve.localTimeForSource(source)) - source) > 0.01)
                return 60;
        project.clips = {curve};
        project.media = {curve.path};
        QString markerError;
        EditProject reopened;
        if (!project.save(path("confirmed-marker.cazyai"), markerError)
            || !EditProject::load(path("confirmed-marker.cazyai"), reopened, markerError) || reopened != project)
            return 60;
        if (!splitClip(project, 0, splitAt) || project.clips.at(1).startMs != 500
            || qAbs(project.clips.last().timelineEndMs() - curve.durationMs()) > 1)
            return 60;
    }
    {
        EditProject editable;
        editable.clips = {base};
        editable.media = {base.path};
        const QJsonObject sourceTemplate{{"version", 1},
            {"format", QJsonObject{{"width", 1080}, {"height", 1920}, {"fps", 60}}},
            {"canvas", QJsonObject{{"mode", "blur"}, {"blur", 36}}},
            {"style", QJsonObject{{"foreground_x", .75}, {"foreground_scale", 2}, {"caption", "Editable wording"}}},
            {"effects", studioFxProfiles().value("Natural Clean")},
            {"vector_motion", studioMotionPresets().value("Smooth")},
            {"render", QJsonObject{{"quality", "TikTok Ultra"}, {"pipeline", "NVIDIA Fast"}, {"sampling", "Every output frame"}}}};
        QString failure;
        if (!applyStudioTemplate(editable, sourceTemplate, QDir(output.path()), failure)
            || editable.clips.size() != 2 || editable.clips[0].path != base.path || editable.clips[0].transform.x != .25
            || editable.clips[0].transform.scale != 2 || editable.clips[1].title != "Editable wording"
            || !activeStudioMotion(editable.studioMotion) || editable.studioFx.isEmpty()
            || studioTemplateQuality(editable.templateRender.value("quality").toString()) != 15)
            return 50;
        const auto captured = captureStudioTemplate(editable, 1, false);
        EditProject reapplied;
        if (!applyStudioTemplate(reapplied, captured, QDir(output.path()), failure)
            || reapplied.canvas != editable.canvas || reapplied.studioFx != editable.studioFx
            || reapplied.templateStyle.contains("caption") || templateTitleFor(reapplied, base))
            return 51;
        EditProject reopened;
        if (!editable.save(path("templated.cazyai"), failure)
            || !EditProject::load(path("templated.cazyai"), reopened, failure) || reopened != editable)
            return 52;
    }
    const auto motionMode = app.arguments().indexOf("--studio-motion");
    if (motionMode >= 0) {
        const auto gameplay = app.arguments().value(motionMode + 1);
        if (!gameplay.isEmpty())
            base.path = gameplay;
        auto title = base;
        title.path.clear();
        title.title = "Vector Motion";
        title.track = 1;
        EditProject edit;
        edit.clips = {base, title};
        edit.media = {base.path};
        edit.canvas = {320, 180, 30, CanvasMode::Blurred, 50, 85};
        ExportSettings motion;
        motion.width = edit.canvas.width;
        motion.height = edit.canvas.height;
        motion.canvas = edit.canvas;
        motion.rangeDurationMs = 600;
        if (!render(edit.clips, path("untouched.mp4"), motion))
            return 46;
        edit.studioMotion = studioMotionPresets().value("Extreme").toObject();
        if (!activeStudioMotion(edit.studioMotion))
            return 46;
        edit.studioMotion.insert("quality", "Fast");
        EditProject reopened;
        QString failure;
        if (!edit.save(path("vector.cazyai"), failure)
            || !EditProject::load(path("vector.cazyai"), reopened, failure) || reopened != edit)
            return 46;
        motion.studioMotion = reopened.studioMotion;
        if (!render(reopened.clips, path("vector.mp4"), motion))
            return 47;
        const auto original = frame(path("untouched.mp4"), path("unprocessed.png"), "0.400");
        const auto processed = frame(path("vector.mp4"), path("processed.png"), "0.400");
        if (original.isNull() || processed.isNull() || error(original, processed) < .01)
            return 48;
        motion.rangeStartMs = 333;
        motion.rangeDurationMs = 250;
        motion.preview = true;
        if (!render(reopened.clips, path("vector-seek.mp4"), motion))
            return 49;
        const auto preview = frame(path("vector-seek.mp4"), path("vector-preview.png"), "0.067");
        const auto difference = error(processed, preview);
        std::printf("Studio Vector Motion changed the moving source; preview/export mean error %.3f.\n", difference);
        return difference < 16.0 ? 0 : 49;
    }
    if (app.arguments().contains("--studio-fx")) {
        if (studioCompatibilityFFmpeg().isEmpty() || studioFxNames().size() != 22 || studioFxProfiles().size() != 12)
            return 40;
        QFile lut(path("portable lut.cube"));
        if (!lut.open(QIODevice::WriteOnly) || lut.write("LUT_3D_SIZE 2\n0 0 0\n0.8 0 0\n0 1 0\n0.8 1 0\n0 0 1\n0.8 0 1\n0 1 1\n0.8 1 1\n") < 0)
            return 40;
        lut.close();
        ExportSettings fx;
        fx.width = 320;
        fx.height = 180;
        fx.rangeDurationMs = 200;
        for (const auto& name : studioFxNames()) {
            fx.studioFx = {QJsonObject{{"name", name}, {"lut", lut.fileName()}}};
            const auto outputVideo = path("fx-" + QString::number(studioFxNames().indexOf(name)) + ".mp4");
            if (!render({base}, outputVideo, fx)) {
                std::fprintf(stderr, "Studio visual effect failed: %s\n", qPrintable(name));
                return 41;
            }
        }
        const auto profiles = studioFxProfiles();
        for (auto profile = profiles.constBegin(); profile != profiles.constEnd(); ++profile) {
            fx.studioFx = profile.value().toArray();
            const auto outputVideo = path("profile-" + QString::number(profiles.keys().indexOf(profile.key())) + ".mp4");
            if (!render({base}, outputVideo, fx)) {
                std::fprintf(stderr, "Studio profile failed: %s\n", qPrintable(profile.key()));
                return 42;
            }
        }
        EditProject saved;
        saved.clips = {base};
        saved.media = {base.path};
        saved.studioFx = profiles.value("Cinematic / Soft Glow").toArray();
        EditProject reopened;
        QString detail;
        if (!saved.save(path("fx-project.cazyai"), detail)
            || !EditProject::load(path("fx-project.cazyai"), reopened, detail) || reopened != saved)
            return 43;
        fx.studioFx = saved.studioFx;
        fx.rangeDurationMs = 0;
        if (!render(saved.clips, path("fx-full.mp4"), fx))
            return 44;
        fx.rangeDurationMs = 400;
        if (!render(saved.clips, path("fx-preview.mp4"), fx))
            return 44;
        const auto difference = error(frame(path("fx-full.mp4"), path("fx-full.png"), "0.067"),
            frame(path("fx-preview.mp4"), path("fx-preview.png"), "0.067"));
        auto transition = saved;
        auto incoming = base;
        incoming.timelineStartMs = 1000;
        incoming.look = ClipLook::Warm;
        transition.clips.append(incoming);
        int focus = 1;
        const QJsonArray actions{QJsonObject{{"tool", "transition.library"}, {"parameters",
            QJsonObject{{"style", "gpu.CrossWarp"}, {"durationMs", 400}}}}};
        if (!applyCreativeBatch(transition, focus, actions, detail))
            return 44;
        fx.rangeStartMs = 800;
        fx.rangeDurationMs = 500;
        if (!render(transition.clips, path("fx-shader.mp4"), fx))
            return 44;
        std::printf("Rendered 22 Studio effects and 12 profiles. Preview/export mean error %.3f.\n", difference);
        return difference < 6.0 ? 0 : 45;
    }
    if (qEnvironmentVariableIsSet("CAZY_TEST_STAGE_INPUT")) {
        const auto config = cazyStorageConfig();
        const auto staged = stageCazyAsset(base.path, config);
        if (!staged.error.isEmpty() || staged.file == base.path || resolveCazyAsset(base.path, config) != staged.file)
            return 17;
    }
    if (app.arguments().contains("--all-effect-prompts")) {
        int failures = 0;
        for (const auto& tool : creativeTools()) {
            EditProject project;
            project.clips = {base};
            LocalEditPlanner planner;
            QEventLoop loop;
            bool accepted = false;
            QString detail;
            QObject::connect(&planner, &LocalEditPlanner::planned, &loop, [&](const QJsonArray& actions, const QString&) {
                int selection = 0;
                accepted = applyCreativeBatch(project, selection, actions, detail)
                    && project.clips.first().creativeEffects.size() == 1
                    && project.clips.first().creativeEffects.first().id == tool.id
                    && project.clips.first().creativeEffects.first().value == tool.defaultValue;
                loop.quit();
            });
            QObject::connect(&planner, &LocalEditPlanner::failed, &loop, [&](const QString& error) {
                detail = error;
                loop.quit();
            });
            QTimer::singleShot(0, &loop, [&] {
                const auto name = QByteArray(tool.id) == "color.vignette"
                    ? QString("a cinematic vignette") : QString::fromUtf8(tool.description);
                planner.request(project, 0, "Apply " + name + " to the selected clip. Use the default strength.");
            });
            QTimer::singleShot(30'000, &loop, &QEventLoop::quit);
            loop.exec();
            std::printf("%s %s %s\n", accepted ? "PASS" : "FAIL", tool.id, qPrintable(detail));
            std::fflush(stdout);
            failures += !accepted;
        }
        return failures == 0 ? 0 : 39;
    }
    if (app.arguments().contains("--local-plan")) {
        EditProject project;
        project.clips = {base};
        LocalEditPlanner planner;
        QEventLoop loop;
        bool success = false;
        QString error;
        QObject::connect(&planner, &LocalEditPlanner::planned, &loop, [&](const QJsonArray& actions, const QString& model) {
            int selection = 0;
            success = applyCreativeBatch(project, selection, actions, error)
                && project.clips.first().creativeEffects.contains({"retro.grain", 12});
            std::fprintf(stdout, "Planner model: %s\n", qPrintable(model));
            loop.quit();
        });
        QObject::connect(&planner, &LocalEditPlanner::failed, &loop, [&](const QString& message) {
            error = message;
            loop.quit();
        });
        QTimer::singleShot(0, &loop, [&] {
            planner.request(project, 0, "Apply only film grain to clip 0, strength 12. Use tool retro.grain.");
        });
        QTimer::singleShot(100000, &loop, &QEventLoop::quit);
        loop.exec();
        if (!success)
            std::fprintf(stderr, "Local planning failed: %s\n", qPrintable(error));
        ExportSettings settings;
        settings.width = 320;
        settings.height = 180;
        settings.preferHardware = false;
        return success && render(project.clips, path("planned.mp4"), settings) ? 0 : 11;
    }
    const auto studioFile = path("legacy.cazy.json");
    const auto arabic = QString::fromUtf8("\xd9\x84\xd9\x82\xd8\xb7\xd8\xa9") + " 12";
    const QJsonObject legacyClip{{"path", "source.mp4"}, {"kind", "video"}, {"start", 0.1}, {"end", 0.4},
        {"speed", 0.1}, {"volume", 0.7}, {"caption", arabic}, {"caption_x", 0.4}, {"caption_y", 0.7},
        {"caption_scale", 1.05}, {"foreground_scale", 1.65}};
    const QJsonObject studio{{"format", "cazy-studio"}, {"version", 1}, {"width", 1080}, {"height", 1920},
        {"fps", 120}, {"canvas_mode", "blur"}, {"clips", QJsonArray{legacyClip}},
        {"cazy_audio_links", QJsonArray{"audio-link"}}, {"cazy_detached_audio", QJsonArray{
            QJsonObject{{"path", "source.mp4"}, {"start", 0.1}, {"position", 0}, {"duration", 3}, {"link", "audio-link"},
                {"speed", 0.1}, {"volume", .7}, {"fade_in", .1}}}}};
    const auto legacy = QJsonDocument(studio).toJson(QJsonDocument::Compact);
    QFile fixture(studioFile);
    if (!fixture.open(QIODevice::WriteOnly) || fixture.write(legacy) != legacy.size())
        return 47;
    fixture.close();
    EditProject migrated;
    QStringList importNotes;
    QString importError;
    if (!importStudioProject(studioFile, migrated, importNotes, importError)
        || migrated.clips.size() != 3 || migrated.clips[0].speed != .1 || migrated.clips[0].builtInAudioEnabled()
        || migrated.clips[0].audioLink != migrated.clips[2].audioLink
        || migrated.clips[1].title != arabic || migrated.clips[2].track != -2
        || migrated.canvas != ProjectCanvas{1080, 1920, 120, CanvasMode::Blurred, 50, 85})
        return 48;
    EditProject savedMigration;
    if (!migrated.save(path("imported.cazyai"), importError)
        || !EditProject::load(path("imported.cazyai"), savedMigration, importError) || savedMigration != migrated)
        return 49;
    const auto unchanged = fixture.open(QIODevice::ReadOnly) && fixture.readAll() == legacy;
    fixture.close();
    ExportSettings migratedSettings{180, 320, 30, 20, false};
    migratedSettings.canvas = migrated.canvas;
    if (!unchanged || !render(migrated.clips, path("studio-import.mp4"), migratedSettings))
        return 50;

    // Regression: a selected slow-motion timeline master must represent
    // timeline duration, not the original source trim's duration.
    EditClip slowMaster;
    slowMaster.path = path("source.mp4");
    slowMaster.startMs = 100;
    slowMaster.endMs = 500;
    slowMaster.speed = .25;
    slowMaster.timelineStartMs = 12000;
    EditProject delayedProject;
    delayedProject.clips = {slowMaster};
    ExportSettings masterSettings{320, 180, 30, 12, false};
    masterSettings.rangeStartMs = delayedProject.firstEventMs();
    masterSettings.rangeDurationMs = delayedProject.durationMs() - masterSettings.rangeStartMs;
    const auto masterVideo = path("slow-timeline-master.mp4");
    if (!render({slowMaster}, masterVideo, masterSettings)) return 105;
    QProcess masterProbe;
    masterProbe.start(VideoExport::ffprobeExecutable(), {"-v", "error", "-show_entries", "format=duration",
        "-of", "default=noprint_wrappers=1:nokey=1", masterVideo});
    if (!masterProbe.waitForFinished(15000) || masterProbe.exitCode() != 0) return 106;
    bool durationOk = false;
    const double masterDuration = masterProbe.readAllStandardOutput().trimmed().toDouble(&durationOk);
    if (!durationOk || qAbs(masterDuration - 1.6) > .12) {
        std::fprintf(stderr, "Slow-motion master duration mismatch: %.3f seconds\n", masterDuration);
        return 107;
    }

    QProcess firstFrame;
    firstFrame.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-i", masterVideo,
        "-frames:v", "1", "-vf", "scale=1:1", "-pix_fmt", "gray", "-f", "rawvideo", "pipe:1"});
    if (!firstFrame.waitForFinished(15000) || firstFrame.exitCode() != 0) return 107;
    const auto pixel = firstFrame.readAllStandardOutput();
    if (pixel.size() != 1 || static_cast<unsigned char>(pixel[0]) < 32) {
        std::fprintf(stderr, "Expected visible test pattern on the first frame of the delayed timeline export.\n");
        return 107;
    }

    if (!verifyStereoNormalization(output.path())) return 108;

    const auto highTone = path("track-effect-tone.wav");
    if (QProcess::execute(VideoExport::ffmpegExecutable(), {"-v", "error", "-f", "lavfi",
        "-i", "sine=frequency=6500:sample_rate=48000:duration=1", "-c:a", "pcm_s16le", highTone}) != 0)
        return 51;
    EditClip tone;
    tone.path = highTone;
    tone.track = -1;
    tone.endMs = 1000;
    ExportSettings mix{320, 180, 30, 20, false};
    if (!render({tone}, path("tone-original.mp4"), mix))
        return 52;
    mix.trackAudioEffects.insert(-1, TrackAudioEffect::LowPass);
    if (!render({tone}, path("tone-lowpass.mp4"), mix))
        return 53;
    const auto averageLevel = [](const QString& media) {
        QProcess decoder;
        decoder.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-i", media,
            "-map", "0:a", "-ac", "1", "-f", "s16le", "pipe:1"});
        if (!decoder.waitForFinished(15000) || decoder.exitCode() != 0)
            return -1.0;
        const auto samples = decoder.readAllStandardOutput();
        if (samples.size() < 48000)
            return -1.0;
        qint64 sum = 0;
        for (qsizetype i = 0; i + 1 < samples.size(); i += 2)
            sum += qAbs(int(qFromLittleEndian<qint16>(samples.constData() + i)));
        return sum / (samples.size() / 2.0);
    };
    const auto unfiltered = averageLevel(path("tone-original.mp4"));
    const auto filtered = averageLevel(path("tone-lowpass.mp4"));
    if (unfiltered <= 0 || filtered < 0 || filtered > unfiltered * .45)
        return 54;
    const auto waveFixture = path("waveform-tone.wav");
    if (QProcess::execute(VideoExport::ffmpegExecutable(), {"-v", "error", "-f", "lavfi",
        "-i", "sine=frequency=250:sample_rate=48000:duration=0.5", "-af", "adelay=500:all=1",
        "-c:a", "pcm_s16le", waveFixture}) != 0)
        return 55;
    const auto waveform = readAudioWaveform(waveFixture, 0, 1000);
    const auto trimmedWaveform = readAudioWaveform(waveFixture, 500, 1000);
    if (waveform.size() != 180 || waveform[20] > .001 || waveform[150] < .08
        || trimmedWaveform.size() != 180 || trimmedWaveform[20] < .08 || !readAudioWaveform(base.path, 0, 1000).isEmpty())
        return 55;
    const auto game = path("game-with-audio.mp4");
    if (QProcess::execute(VideoExport::ffmpegExecutable(), {"-v", "error", "-i", base.path,
        "-i", waveFixture, "-map", "0:v:0", "-map", "1:a:0", "-c:v", "copy", "-c:a", "aac", game}) != 0)
        return 56;
    EditProject originalGame;
    auto gameClip = base;
    gameClip.path = game;
    gameClip.volume = .7;
    originalGame.clips = {gameClip};
    originalGame.media = {game};
    auto detached = originalGame;
    const int audioIndex = detachGameplayAudio(detached, 0);
    if (audioIndex != 1 || detached.clips[0].builtInAudioEnabled() || detached.clips[1].track != -2
        || detached.clips[0].audioLink != detached.clips[1].audioLink || detached.clips[1].volume != .7)
        return 57;
    EditProject reopenedGame;
    QString gameError;
    if (!detached.save(path("detached.cazyai"), gameError)
        || !EditProject::load(path("detached.cazyai"), reopenedGame, gameError) || reopenedGame != detached)
        return 58;
    if (!render(originalGame.clips, path("attached.mp4"), ExportSettings{320, 180, 30, 20, false})
        || !render(reopenedGame.clips, path("detached.mp4"), ExportSettings{320, 180, 30, 20, false}))
        return 59;
    const auto attachedLevel = averageLevel(path("attached.mp4"));
    const auto detachedLevel = averageLevel(path("detached.mp4"));
    if (attachedLevel <= 1 || qAbs(attachedLevel - detachedLevel) > 1 || relinkGameplayAudio(reopenedGame, 1) != 0
        || reopenedGame != originalGame)
        return 60;
    if (!splitClip(detached, 0, 500) || !splitClip(detached, 2, 650)) return 61;
    const auto independentCuts = detached;
    if (!inspectGameplayAudio(detached, 3).needsReview()
        || relinkGameplayAudio(detached, 3) != -1 || detached != independentCuts
        || relinkGameplayAudio(detached, 3, AudioMergeMode::RestoreOriginal) != 0 || detached.clips.size() != 2
        || !detached.clips[0].builtInAudioEnabled() || !detached.clips[1].builtInAudioEnabled())
        return 61;
    EditProject correction;
    correction.clips = {base};
    for (const auto& tool : creativeTools()) {
        QJsonArray plan{QJsonObject{{"tool", tool.id}}};
        QString error;
        if (!validateCopilotPlan(correction, 0, plan, error)
            || (*tool.parameter && plan.first().toObject().value("parameters").toObject().value(tool.parameter).toDouble(-999)
                != tool.defaultValue) || !correction.clips.first().creativeEffects.isEmpty())
            return 40;
    }
    // Regression: literal overlay commands bypass the model even on dense timelines.
    EditProject dense;
    dense.clips = {base};
    for (int i = 1; i < 250; ++i) {
        auto clip = base;
        clip.timelineStartMs = i * 2000;
        dense.clips.append(clip);
    }
    CopilotContext overlayContext;
    overlayContext.playheadMs = 240000;
    auto overlayActions = directCopilotCommand(
        QStringLiteral("add a text on top of the clip says \"hutao back in 2022\""), overlayContext);
    QString overlayError;
    const auto selectedSource = dense.clips.at(120);
    const auto packed = localPlanningContext(dense, 120, overlayContext, "Use a cross warp transition");
    const auto packedObject = QJsonDocument::fromJson(packed).object();
    bool selectedVisible = false;
    for (const auto& entry : packedObject.value("timeline").toArray())
        selectedVisible |= entry.toObject().value("clipIndex").toInt(-1) == 120;
    if (packed.isEmpty() || packed.size() > 24000 || !selectedVisible || !packed.contains("gpu.CrossWarp")
        || !packedObject.value("timelineIsPartial").toBool()) {
        qWarning() << "Dense planning context invalid. Bytes" << packed.size() << "selected" << selectedVisible;
        return 67;
    }
    // Pressure the UTF-8 budget with real metadata, including an off-screen
    // selection. The model still needs the ranges and IDs it can actually use.
    {
        auto loaded = dense;
        auto& chosen = loaded.clips[247];
        chosen.path = QString(100, QChar(0x96EA)) + ".mp4";
        chosen.creativeEffects.append({"distort.shockwave", 37});
        chosen.rifeInterpolation = true;
        for (int i = 0; i < 24; ++i)
            chosen.velocity.append({chosen.startMs + 20 * i, i == 12 ? .2 : 1.});
        for (auto& clip : loaded.clips)
            clip.music.beats = {clip.startMs, clip.startMs + 100, clip.startMs + 200};
        auto state = overlayContext;
        state.rangeStartMs = 240000;
        state.rangeEndMs = 244000;
        state.conversation.append(QString(12000, QChar(0x96EA)));
        state.attachments = {chosen.path};
        const auto bytes = localPlanningContext(loaded, 247, state, "apply CAI Glass Prism");
        const auto input = QJsonDocument::fromJson(bytes).object();
        const auto visible = input.value("timeline").toArray();
        const auto target = visible.isEmpty() ? QJsonObject{} : visible.first().toObject();
        const auto tools = input.value("registry").toObject().value("tools").toArray();
        QJsonObject shock;
        for (const auto& item : tools)
            if (item.toObject().value("id") == QStringLiteral("distort.shockwave"))
                shock = item.toObject();
        const auto fields = shock.value("parameters").toObject();
        if (bytes.size() > 24000 || visible.size() < 3 || target.value("clipIndex").toInt(-1) != 247
            || target.value("asset").toString() != chosen.path || !target.value("rifeInterpolation").toBool()
            || target.value("velocity").toArray().size() != 24 || !input.contains("selectedRange")
            || !input.contains("detectedBeatTimesMs") || !bytes.contains("gpu.CAIGlassPrism")
            || tools.size() != creativeManifest().value("tools").toArray().size()
            || shock.value("keyframeParameter").toString() != "progress"
            || !fields.value("progress").toString().contains("[0,100]")
            || !fields.value("centerX").toString().contains("[0,1]")) {
            qWarning() << "Planner lost selected clip or tool metadata:" << bytes.size() << visible.size() << shock;
            return 67;
        }
    }
    if (!validateCopilotPlan(dense, 120, overlayActions, overlayError))
        return 68;
    int titleSelection = 120;
    if (!applyCreativeBatch(dense, titleSelection, overlayActions, overlayError)
        || dense.clips.size() != 251 || titleSelection != 250
        || dense.clips.at(120) != selectedSource)
        return 69;
    const auto title = dense.clips.last();
    if (!title.isTitle() || title.title != "hutao back in 2022"
        || title.timelineStartMs != selectedSource.timelineStartMs
        || title.durationMs() != selectedSource.durationMs() || title.track <= selectedSource.track
        || title.transform.y >= 0)
        return 70;
    auto preserved = directCopilotCommand(QStringLiteral("Add text \"Hu Tao  2022!\""), {});
    if (preserved.isEmpty() || preserved.first().toObject().value("parameters").toObject().value("text") != "Hu Tao  2022!")
        return 71;
    // Native title generator appearance is persisted and shares the export rasterizer.
    auto styledTitle = title;
    styledTitle.title = "CAZY";
    styledTitle.titleStyle.bold = false;
    styledTitle.titleStyle.italic = true;
    styledTitle.titleStyle.alignment = 0;
    styledTitle.titleStyle.textAlpha = 180;
    styledTitle.titleStyle.background = "#123456";
    styledTitle.titleStyle.backgroundAlpha = 90;
    styledTitle.titleStyle.leading = 1.25;
    styledTitle.titleStyle.shadowAlpha = 160;
    styledTitle.titleStyle.shadowX = 12;
    styledTitle.titleStyle.shadowFeather = 8;
    styledTitle.titleStyle.shearX = .2;
    EditProject titleRoundTrip;
    titleRoundTrip.clips = {styledTitle};
    titleRoundTrip.videoTracks = dense.videoTracks;
    EditProject reloadedTitle;
    if (!titleRoundTrip.save(path("generator.cazyai"), overlayError)
        || !EditProject::load(path("generator.cazyai"), reloadedTitle, overlayError)
        || titleRoundTrip != reloadedTitle)
        return 72;
    const auto generatorRaster = titleRasterPreview(styledTitle, 320, 180);
    if (generatorRaster.isNull() || generatorRaster.pixelColor(319,179).alpha() != 90
        || generatorRaster == titleRasterPreview(title, 320, 180))
        return 73;
    QString correctionError;
    QJsonArray alias{QJsonObject{{"tool", "color.vignette"},
        {"parameters", QJsonObject{{"intensity", 0.65}}}}};
    if (!validateCopilotPlan(correction, 0, alias, correctionError)
        || alias.first().toObject().value("parameters").toObject().value("radians").toDouble() != 0.65)
        return 41;
    QJsonArray bad{QJsonObject{{"tool", "color.vignette"}, {"parameters", QJsonObject{{"intensity", 9}}}}};
    if (validateCopilotPlan(correction, 0, bad, correctionError))
        return 42;

    ExportSettings canvasSettings{180, 320, 30, 20, false};
    canvasSettings.canvas = {180, 320, 30, CanvasMode::Blurred, 50, 85};
    if (!render({base}, path("portrait-blur.mp4"), canvasSettings))
        return 43;
    canvasSettings.canvas.mode = CanvasMode::Fit;
    if (!render({base}, path("portrait-fit.mp4"), canvasSettings))
        return 44;
    const auto blurred = frame(path("portrait-blur.mp4"), path("portrait-blur.png"));
    const auto fitted = frame(path("portrait-fit.mp4"), path("portrait-fit.png"));
    if (blurred.isNull() || fitted.isNull() || blurred.size() != QSize(180, 320)
        || error(blurred, fitted) < 14.0)
        return 45;
    canvasSettings.canvas.mode = CanvasMode::Fill;
    if (!render({base}, path("portrait-fill.mp4"), canvasSettings))
        return 46;
    auto edited = base;
    QString detail;
    // Test the new mutually exclusive looks on their own, rather than forcing them
    // into the legacy stack (e.g. monochrome followed by sepia and solarize).
    const QSet<QString> expandedLooks{"color.monochrome", "color.sepia", "color.warm", "color.cool", "color.highkey", "color.lowkey", "style.posterize", "style.solarize"};
    for (const auto& id : expandedLooks) {
        auto look = base;
        if (!executeCreativeAction(look, QJsonObject{{"tool", id}}, detail)
            || look.creativeEffects.size() != 1 || look.creativeEffects.first().id != id
            || !validCreativeEffect(look.creativeEffects.first())) {
            std::fprintf(stderr, "Creative look validation failed: %s\n", qPrintable(id));
            return 62;
        }
        auto presetRoundTrip = base;
        if (!applyCreativePreset(presetRoundTrip, creativePreset(look), detail) || presetRoundTrip != look)
            return 63;
        ExportSettings lookSettings{320, 180, 30, 20, false};
        const auto fullPath = path(id + "-full.mp4");
        const auto previewPath = path(id + "-preview.mp4");
        if (!render({look}, fullPath, lookSettings))
            return 64;
        lookSettings.rangeStartMs = 500;
        lookSettings.rangeDurationMs = 250;
        if (!render({look}, previewPath, lookSettings))
            return 65;
        const auto whole = frame(fullPath, path(id + "-full.png"), "0.5");
        const auto partial = frame(previewPath, path(id + "-preview.png"));
        if (whole.isNull() || partial.isNull() || error(whole, partial) > 5.0) {
            std::fprintf(stderr, "Creative look preview/export mismatch: %s\n", qPrintable(id));
            return 66;
        }
    }
    const QSet<QString> staticFilters{"retro.grain", "color.lift", "color.contrast"};
    // The GPU suite drives each radial operator with alpha masks and
    // independent keyframes. Keep the CPU export runnable without OpenCL.
    for (const auto& tool : creativeTools())
        if (!expandedLooks.contains(tool.id) && !isRadialEffect({tool.id})
            && !executeCreativeAction(edited, *tool.parameter && !staticFilters.contains(tool.id) ? QJsonObject{{"tool", tool.id},
                {"keyframes", QJsonArray{QJsonObject{{"timeMs", 0}, {"value", tool.defaultValue}},
                    QJsonObject{{"timeMs", 900}, {"value", tool.maximum}, {"easing", "smoothstep"}}}}} : QJsonObject{{"tool", tool.id}}, detail))
            return 2;
    QSet<QString> toolIds;
    for (const auto& entry : creativeManifest().value("tools").toArray()) {
        const auto id = entry.toObject().value("id").toString();
        if (id.isEmpty() || toolIds.contains(id))
            return 3;
        toolIds.insert(id);
    }
    if (executeCreativeAction(edited, QJsonObject{{"tool", "style.mosaic"},
        {"parameters", QJsonObject{{"pixels", 2.5}}}}, detail)
        || !toolIds.contains("clip.velocity") || !toolIds.contains("clip.beatRamp"))
        return 3;
    EditProject project;
    project.media = {base.path};
    project.clips = {edited};
    auto batchProject = project;
    int selection = 0;
    const QJsonObject move{{"tool", "clip.move"}, {"clipIndex", 0},
        {"parameters", QJsonObject{{"timelineMs", 100}, {"track", 1}}}};
    const QJsonObject trim{{"tool", "clip.trim"},
        {"parameters", QJsonObject{{"inMs", 100}, {"outMs", 800}}}};
    const QJsonObject split{{"tool", "clip.split"}, {"parameters", QJsonObject{{"timelineMs", 400}}}};
    const QJsonObject clear{{"tool", "effects.clear"}, {"clipIndex", 1}};
    const QJsonObject remove{{"tool", "clip.remove"}, {"clipIndex", 0},
        {"parameters", QJsonObject{{"ripple", true}}}};
    auto presetClip = base;
    auto badPreset = creativePreset(edited);
    badPreset.insert("actions", QJsonArray{QJsonObject{{"tool", "style.flip"}}, remove});
    if (applyCreativePreset(presetClip, badPreset, detail) || presetClip != base
        || !applyCreativePreset(presetClip, creativePreset(edited), detail) || presetClip != edited)
        return 12;
    if (applyCreativeBatch(batchProject, selection, {move, QJsonObject{{"tool", "clip.remove"}, {"clipIndex", 9}}}, detail)
        || batchProject != project || selection != 0)
        return 9;
    if (!applyCreativeBatch(batchProject, selection, {move, trim, split, clear, remove}, detail)
        || batchProject.clips.size() != 1 || !batchProject.clips.first().creativeEffects.isEmpty()
        || batchProject.clips.first().track != 1 || batchProject.clips.first().timelineStartMs != 100 || selection != -1)
        return 10;
    auto scoped = project;
    auto separate = base;
    separate.track = 1;
    scoped.clips.append(separate);
    int scopedSelection = 0;
    const QJsonObject setBlur{{"tool", "clip.motionBlur"}, {"targetTimelineMs", 500}, {"targetTrack", 0},
        {"parameters", QJsonObject{{"frames", 4}}}};
    auto ambiguous = setBlur;
    ambiguous.remove("targetTrack");
    const auto originalScoped = scoped;
    if (applyCreativeBatch(scoped, scopedSelection, {ambiguous}, detail) || scoped != originalScoped
        || !applyCreativeBatch(scoped, scopedSelection, {setBlur}, detail)
        || scoped.clips.first().motionBlurFrames != 4 || scoped.clips.last() != separate)
        return 31;
    const auto trimRange = directCopilotCommand("Keep only this section", {0, 200, 650});
    if (!applyCreativeBatch(scoped, scopedSelection, trimRange, detail)
        || scoped.clips.first().timelineStartMs != 200 || scoped.clips.first().startMs != 200
        || scoped.clips.first().endMs != 650 || scoped.clips.last() != separate)
        return 32;
    auto copies = originalScoped;
    auto following = base;
    following.timelineStartMs = 1000;
    copies.clips.append(following);
    auto expectedCopy = edited;
    expectedCopy.timelineStartMs = 1000;
    following.timelineStartMs = 2000;
    int copySelection = 0;
    if (!applyCreativeBatch(copies, copySelection, directCopilotCommand("Duplicate this clip", {}), detail)
        || copySelection != 1 || copies.clips != QList<EditClip>{edited, expectedCopy, separate, following})
        return 39;
    EditProject restored;
    if (!project.save(path("test.cazyai"), detail) || !EditProject::load(path("test.cazyai"), restored, detail)
        || restored != project)
        return 4;

    ExportSettings settings;
    settings.width = 320;
    settings.height = 180;
    settings.preferHardware = false;
    auto transitionProject = project;
    transitionProject.clips.append(base);
    transitionProject.clips[1].timelineStartMs = 1000;
    selection = 1;
    auto styles = app.arguments().contains("--transition-library") ? libraryTransitions()
        : QStringList{"wipeleft", "circleopen", "pixelize", "zoomin", "gl.crosswarp", "gl.swirl"};
    styles.removeIf([](const QString& style) { return style.startsWith("gpu."); });
    if (app.arguments().contains("--gpu-timeline"))
        styles = {"gpu.CrossWarp", "gpu.Cube", "gpu.Swirl"};
    for (const auto& style : styles) {
        auto edit = transitionProject;
        const auto command = QJsonObject{{"tool", "transition.library"}, {"parameters",
            QJsonObject{{"style", style}, {"durationMs", 400}}}};
        if (!applyCreativeBatch(edit, selection, {command}, detail)) {
            std::fprintf(stderr, "%s: %s\n", qPrintable(style), qPrintable(detail));
            return 13;
        }
        if (style == "wipeleft") {
            auto sped = edit;
            if (!applyCreativeBatch(sped, selection,
                    {QJsonObject{{"tool", "transition.duration"}, {"clipIndex", 1}, {"parameters", QJsonObject{{"durationMs", 250}}}}},
                    detail) || sped.clips[1].transitionMs != 250 || sped.clips[1].timelineStartMs != 750
                || !render(sped.clips, path("transition-shortened.mp4"), settings))
                return 33;
        }
        const auto name = "transition-" + style;
        if (!render(edit.clips, path(name + ".mp4"), settings)) {
            std::fprintf(stderr, "Failed transition %s\n", qPrintable(style));
            return 14;
        }
        if (style == "wipeleft" || style == "gl.crosswarp" || style == "gpu.CrossWarp") {
            auto subset = settings;
            subset.rangeStartMs = 800;
            subset.rangeDurationMs = 150;
            if (!render(edit.clips, path("transition-preview.mp4"), subset))
                return 15;
            const auto whole = frame(path(name + ".mp4"), path("transition-whole.png"), "0.8");
            const auto partial = frame(path("transition-preview.mp4"), path("transition-preview.png"));
            const auto difference = error(whole, partial);
            std::printf("Transition preview/export pixel mean difference: %.3f\n", difference);
            if (difference > 5.0)
                return 16;
        }
    }
    std::printf("Rendered %lld library styles\n", static_cast<long long>(styles.size()));
    if (!render({base}, path("base.mp4"), settings) || !render(restored.clips, path("full.mp4"), settings))
        return 5;
    settings.rangeDurationMs = 250;
    settings.rangeStartMs = 500;
    if (!render(restored.clips, path("preview.mp4"), settings))
        return 6;
    const auto full = frame(path("full.mp4"), path("full.png"), "0.5");
    const auto preview = frame(path("preview.mp4"), path("preview.png"));
    const auto original = frame(path("base.mp4"), path("base.png"));
    if (full.isNull() || preview.isNull() || original.isNull())
        return 7;
    const auto delta = error(full, preview);
    std::printf("Preview/export pixel mean difference: %.3f\n", delta);
    return delta < 5.0 && error(original, full) > 6.0 ? 0 : 8;
}

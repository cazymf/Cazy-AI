#include "sequence_preview.h"
#include <QAudioBufferOutput>
#include <QEventLoop>
#include <QFile>
#include <QMediaPlayer>
#include <QPainter>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtEndian>
#include <QDebug>

int verifyRampTransport()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir files;
    if (!files.isValid()) return 1;
    const auto movie = files.filePath("numbered.mp4"), tone = files.filePath("tone.wav");
    // Adjacent Gray codes differ in one cell. An interpolated frame can therefore
    // still identify its source interval. The digits are for visual inspection.
    QFile raw(files.filePath("numbered.rgb"));
    if (!raw.open(QIODevice::WriteOnly)) return 1;
    for (int n = 0; n < 216; ++n) {
        QImage image(256, 144, QImage::Format_RGB888);
        image.fill(QColor(28, 39, 55));
        QPainter paint(&image);
        // Draw three digits even when the offscreen Qt plugin has no fonts.
        constexpr int glyphs[] = {
            0b111'101'101'101'111, 0b010'110'010'010'111, 0b111'001'111'100'111, 0b111'001'111'001'111,
            0b101'101'111'001'001, 0b111'100'111'001'111, 0b111'100'111'101'111, 0b111'001'001'001'001,
            0b111'101'111'101'111, 0b111'101'111'001'111};
        int x = 100;
        for (int digit : {n / 100, n / 10 % 10, n % 10}) {
            for (int j = 0; j < 15; ++j)
                if (glyphs[digit] & (1 << (14 - j))) paint.fillRect(x + j % 3 * 5, 12 + j / 3 * 5, 5, 5, Qt::white);
            x += 20;
        }
        for (int b = 0; b < 8; ++b)
            paint.fillRect(32 + 24 * b, 52, 24, 40, ((n ^ (n >> 1)) >> b) & 1 ? Qt::white : Qt::black);
        paint.end();
        if (raw.write(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes()) != image.sizeInBytes())
            return 1;
    }
    raw.close();
    const auto ff = [](const QStringList& args, QByteArray* output = nullptr) {
        QProcess p;
        p.start(VideoExport::ffmpegExecutable(), QStringList{"-v", "error", "-nostdin"} + args);
        if (!p.waitForFinished(15000) || p.exitStatus() != QProcess::NormalExit || p.exitCode()) {
            qWarning() << "Ramp transport fixture" << p.errorString() << p.readAllStandardError();
            return false;
        }
        if (output) *output = p.readAllStandardOutput();
        return true;
    };
    if (!ff({"-f", "rawvideo", "-s", "256x144", "-pix_fmt", "rgb24", "-framerate", "120", "-i", raw.fileName(),
             "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=3",
             "-map", "0:v", "-pix_fmt", "yuv420p", "-c:v", "libopenh264", "-g", "30", "-b:v", "3M", movie,
             "-map", "1:a", "-c:a", "pcm_s16le", tone})) return 2;

    EditClip first;
    first.path = movie;
    first.endMs = 1500;
    first.sourceDurationMs = 1800;
    first.velocity = {{0, 1.}, {1500, .52}};
    first.motionInterpolation = true;
    auto second = first;
    second.startMs = first.endMs;
    second.endMs = first.sourceDurationMs;
    second.timelineStartMs = first.durationMs();
    second.velocity = {{1500, .1}, {1800, 1.}};
    second.effect = ClipEffect::Vignette;
    EditClip music;
    music.track = -1;
    music.path = tone;
    music.endMs = music.sourceDurationMs = 3000;
    constexpr qint64 in = 200, out = 2700, resume = 2000;
    const QList<EditClip> clips{first, second, music};
    // The 4-frame source tolerance covers half a 30 Hz output frame at 120 Hz,
    // plus predictor selection and cut rounding. The time checks use media PTS.
    const auto marker = [](auto gray) {
        int code = 0, id = 0;
        for (int b = 0; b < 8; ++b)
            if (gray(44 + 24 * b) > 128) code |= 1 << b;
        for (; code; code >>= 1) id ^= code;
        return id;
    };
    const auto sourceFrame = [&](double time) {
        const auto& shot = time < second.timelineStartMs ? first : second;
        return shot.sourceForLocalTime(time - shot.timelineStartMs) * 120. / 1000.;
    };
    SequencePreview preview(files.path());
    QString cached;
    int loads = 0, renders = 0;
    QObject::connect(&preview, &SequencePreview::rendering, &preview, [&] { ++renders; });
    // A cold request used to return just 1600 ms for this 2500 ms marked span.
    // Resume on the same revision, then change only the cap to invalidate it.
    for (int pass = 0; pass < 3; ++pass) {
        const qint64 from = pass == 1 ? resume : in;
        PreviewSettings settings;
        settings.longEdge = 256;
        settings.maxFps = pass == 2 ? 60 : 30;
        settings.continuous = true;
        QVideoSink sink;
        QAudioBufferOutput audio;
        QMediaPlayer player;
        player.setVideoSink(&sink);
        player.setAudioBufferOutput(&audio); // Decode without attaching a speaker or requiring a device.
        QEventLoop loop;
        QString path;
        bool loaded = false, ended = false;
        qint64 firstPts = -1, lastPts = -1, progress = 0;
        int delivered = 0, firstId = -1, lastId = -1;
        QObject::connect(&preview, &SequencePreview::unavailable, &loop, [&](const QString& why) {
            qWarning() << why;
            loop.quit();
        });
        QObject::connect(&preview, &SequencePreview::ready, &loop,
            [&](const QString& file, qint64 start, qint64 length, qint64 position, bool play) {
                if (++loads != pass + 1 || start != in || length != out - in || position != from || !play
                    || (pass && (file == cached) != (pass == 1))) {
                    qWarning() << "Unexpected ramp window" << pass << start << length << position << loads;
                    loop.quit();
                    return;
                }
                path = file;
                player.setSource(QUrl::fromLocalFile(file));
            });
        QObject::connect(&player, &QMediaPlayer::mediaStatusChanged, &loop, [&](QMediaPlayer::MediaStatus status) {
            if (!loaded && status == QMediaPlayer::LoadedMedia) {
                loaded = true;
                player.setPosition(from - in);
                player.play();
            } else if (status == QMediaPlayer::EndOfMedia || status == QMediaPlayer::InvalidMedia) {
                ended = status == QMediaPlayer::EndOfMedia;
                loop.quit();
            }
        });
        QObject::connect(&player, &QMediaPlayer::positionChanged, &loop, [&](qint64 ms) { progress = qMax(progress, ms); });
        QObject::connect(&sink, &QVideoSink::videoFrameChanged, &loop, [&](const QVideoFrame& frame) {
            if (!loaded || !frame.isValid() || frame.startTime() < 0) return;
            if (firstPts < 0) firstPts = frame.startTime() / 1000;
            lastPts = frame.startTime() / 1000;
            const auto image = frame.toImage();
            if (image.size() == QSize(256, 144)) {
                lastId = marker([&](int x) { return qGray(image.pixel(x, 72)); });
                if (firstId < 0) firstId = lastId;
            }
            ++delivered;
        });
        QTimer::singleShot(0, &loop, [&] { preview.request(clips, out, 1., from, true, 1, {}, {2560, 1440, 120}, {}, settings); });
        QTimer::singleShot(45000, &loop, &QEventLoop::quit);
        loop.exec();
        qInfo() << "Ramp transport" << pass << settings.maxFps << delivered << firstPts << lastPts
                << progress << firstId << lastId << loads << renders << preview.reuseCount << player.errorString();
        if (!ended || loads != pass + 1 || renders != (pass == 2 ? 2 : 1) || preview.reuseCount != (pass ? 1 : 0)
            || delivered < 3 || qAbs(firstPts - (from - in)) > 100 || lastPts < out - in - 100
            || progress < out - in - 150 || qAbs(firstId - sourceFrame(in + firstPts)) > 4.
            || qAbs(lastId - sourceFrame(in + lastPts)) > 4.) return 3;
        if (pass == 1) continue;
        cached = path;

        // Validate every cached frame independently of Qt's delivery rate under load.
        QByteArray bar, pcm;
        if (!ff({"-i", path, "-map", "0:v", "-vf", "crop=256:2:0:72,format=gray", "-fps_mode", "passthrough",
                 "-f", "rawvideo", "pipe:1"}, &bar)
            || bar.size() != (out - in) * settings.maxFps / 1000 * 512) return 4;
        for (int i = 0; i < bar.size() / 512; ++i) {
            const int id = marker([&](int x) { return uchar(bar.at(512 * i + x)); });
            const auto expected = sourceFrame(in + i * 1000. / settings.maxFps);
            if (qAbs(id - expected) > 4.) {
                qWarning() << "Wrong source frame" << i << id << expected;
                return 5;
            }
        }
        if (!ff({"-i", path, "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "s16le", "pipe:1"}, &pcm)
            || pcm.size() < 2400 * 96) return 6;
        int peak = 0;
        for (int i = 2250 * 96; i < 2400 * 96; i += 2)
            peak = qMax(peak, qAbs(int(qFromLittleEndian<qint16>(pcm.constData() + i))));
        if (peak < 100) return 7;
    }
    return 0;
}

#include "edit_commands.h"
#include "video_export.h"

#include <QDebug>
#include <QEventLoop>
#include <QTemporaryDir>
#include <cmath>

namespace {
constexpr int width = 320, height = 180, frameBytes = width * height * 3;

bool media(const QStringList& args, QByteArray* data = nullptr)
{
    QProcess process;
    process.start(VideoExport::ffmpegExecutable(), QStringList{"-nostdin", "-v", "error", "-xerror"} + args);
    if (!process.waitForFinished(15000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        qWarning() << "Split clock media tool" << process.readAllStandardError();
        return false;
    }
    if (data) *data = process.readAllStandardOutput();
    return true;
}

bool checker(const QString& path, int shift, int tone)
{
    const auto pattern = QString("nullsrc=s=320x180:r=24:d=2,"
        "geq=lum='if(mod(floor((X+%1*N)/17)+floor(Y/29),2),190,35)':cb='150':cr='110'").arg(shift);
    return media({"-f", "lavfi", "-i", pattern, "-f", "lavfi", "-i",
        QString("sine=frequency=%1:sample_rate=48000:duration=2").arg(tone),
        "-c:v", "ffv1", "-c:a", "pcm_s16le", path});
}

bool render(const QString& path, const QList<EditClip>& clips, int start, int duration,
            QByteArray& rgb, QByteArray& audio)
{
    VideoExport exporter;
    QEventLoop loop;
    bool success = false;
    QObject::connect(&exporter, &VideoExport::finished, &loop, [&](bool ok, const QString& reason) {
        if (!ok) qWarning() << "Split clock export" << reason;
        success = ok;
        loop.quit();
    });
    ExportSettings settings{width, height, 24, 14, false};
    settings.canvas = {width, height, 24};
    settings.studioEncodeProfile = "High";
    settings.rangeStartMs = start;
    settings.rangeDurationMs = duration;
    QTimer::singleShot(20000, &exporter, &VideoExport::cancel);
    exporter.start(clips, path, settings);
    if (exporter.isRunning()) loop.exec();
    return success
        && media({"-i", path, "-an", "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"}, &rgb)
        && media({"-i", path, "-vn", "-ar", "48000", "-ac", "1", "-f", "s16le", "-"}, &audio);
}

bool compare(const QTemporaryDir& dir, const QString& name, const QList<EditClip>& reference,
             const QList<EditClip>& split, int start = 0, int duration = 0)
{
    QByteArray rgb, actual, audio, samples;
    const auto frames = duration ? qRound(duration * .024) : 38;
    if (!render(dir.filePath(name + "-reference.mp4"), reference, start, duration, rgb, audio)
        || !render(dir.filePath(name + "-split.mp4"), split, start, duration, actual, samples)
        || actual.size() != frames * frameBytes || rgb.size() != actual.size())
        return false;
    double peak = 0;
    for (int f = 0; f < frames; ++f) {
        int sum = 0;
        for (int i = f * frameBytes; i < (f + 1) * frameBytes; ++i)
            sum += std::abs(int(uchar(rgb.at(i))) - int(uchar(actual.at(i))));
        peak = qMax(peak, double(sum) / frameBytes);
    }
    qInfo() << "Split clock" << name << "peak RGB MAE" << peak << "PCM equal" << (audio == samples);
    return peak < 2 && !audio.isEmpty() && audio == samples;
}

bool splitTwice(EditProject& project, const EditClip& a, const EditClip& b)
{
    project.clips = {a, b};
    return splitClip(project, 1, 700) && splitClip(project, 2, 850);
}
}

int verifySplitClock()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    EditClip a;
    a.path = dir.filePath("static.mkv");
    a.endMs = 1000;
    a.sourceDurationMs = 2000;
    auto b = a;
    b.startMs = 200;
    b.endMs = 1200;
    b.timelineStartMs = 600;
    b.transitionStyle = "fade";
    b.transitionMs = 400;
    const auto moving = dir.filePath("moving.mkv");
    if (!checker(a.path, 0, 499) || !checker(moving, 9, 733)) return 1;

    // The third timeline frame after 600 ms is 125 ms into B, even though
    // the edit after that second boundary was authored at a local 100 ms.
    EditProject edited;
    b.keyframes = {{0, {}}, {400, {.55, 0, 1, 0, 1}, {0, 1}}, {1000, {.1, .1, 1, 0, 1}}};
    if (!splitTwice(edited, a, b) || !compare(dir, "position", {a, b}, edited.clips)) return 2;

    b.keyframes = {{0, {}, {.1, .9}}, {700, {0, 0, .75, 180, .8}}, {1000, {}}};
    if (!splitTwice(edited, a, b) || !compare(dir, "curve", {a, b}, edited.clips)
        || !compare(dir, "range", {a, b}, edited.clips, 750, 250)) return 3;

    b.path = moving;
    b.keyframes = {{0, {}}, {1000, {}}};
    if (!splitTwice(edited, a, b) || !compare(dir, "identity", {a, b}, edited.clips)) return 4;

    // Intentional easing at a common pose must belong to the outgoing
    // interval on the right. An unrelated seam discontinuity must stay abrupt.
    b.path = a.path;
    b.keyframes = {{0, {}}, {250, {.15, 0, 1, 0, 1}}, {1000, {.6, 0, 1, 0, 1}}};
    if (!splitTwice(edited, a, b)) return 5;
    const TransformEase authored{.9, .92};
    edited.clips[3].keyframes.first().ease = authored;
    b.keyframes[1].ease = authored;
    if (!compare(dir, "authored-ease", {a, b}, edited.clips)) return 5;

    edited.clips[3].keyframes.first().transform.x = -.45;
    auto independent = edited.clips;
    // A distinct marker cannot change the image or sound. It forces the
    // control render to keep the last fragment physically separate.
    independent[3].music.beats = {100};
    if (!compare(dir, "authored-jump", independent, edited.clips)) return 6;
    return 0;
}

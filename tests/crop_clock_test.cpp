#include "gl_transition_renderer.h"
#include "video_export.h"

#include <QEventLoop>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

namespace {
constexpr int width = 320, height = 180, fps = 24;
constexpr int frameBytes = width * height * 3;

QByteArray exportFrames(const QList<EditClip>& clips, const QString& path, bool excerpt)
{
    ExportSettings settings;
    settings.width = width;
    settings.height = height;
    settings.fps = fps;
    settings.canvas = {width, height, fps};
    settings.preferHardware = false;
    settings.studioEncodeProfile = "High";
    settings.quality = 14;
    if (excerpt) {
        settings.rangeStartMs = 650;
        settings.rangeDurationMs = 300;
    }
    VideoExport job;
    QEventLoop loop;
    bool success = false;
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool ok, const QString& message) {
        if (!ok) qWarning() << "Transform clock export failed" << message;
        success = ok;
        loop.quit();
    });
    QTimer::singleShot(15000, &job, &VideoExport::cancel);
    job.start(clips, path, settings);
    if (job.isRunning()) loop.exec();
    if (!success) return {};

    QProcess ff;
    ff.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-xerror", "-i", path,
        "-an", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"});
    if (!ff.waitForFinished(12000) || ff.exitStatus() != QProcess::NormalExit || ff.exitCode()) {
        qWarning() << "Transform clock decode failed" << ff.readAllStandardError();
        return {};
    }
    return ff.readAllStandardOutput();
}

bool compare(const QTemporaryDir& dir, const QList<EditClip>& clips, const QString& name)
{
    // At 24 fps the layer starts at frame 14 and the range at frame 16.
    // Frame 20 must therefore use the same 6/24 s transform in both graphs.
    const auto whole = exportFrames(clips, dir.filePath(name + "-full.mp4"), false);
    const auto crop = exportFrames(clips, dir.filePath(name + "-range.mp4"), true);
    if (whole.size() != 38 * frameBytes || crop.size() != 7 * frameBytes) return false;
    const auto level = [&](int frame, int x, int y = 64) {
        return uchar(whole.at(frame * frameBytes + (y * width + x) * 3));
    };
    // Fail if the renderer quietly ignores the animation in both versions.
    if (name == "position" && (level(14, 105) < 170 || level(20, 105) > 30 || level(20, 118) < 170))
        return false;
    if (name == "scale" && (level(14, 45) < 170 || level(20, 45) > 70)) return false;

    // The top layer must be composited after the GPU pass, including in
    // the middle of the transition and during an excerpt that starts there.
    if (name == "gpu-stack" && (level(20, 51, 30) < 180 || level(29, 51, 30) < 180
        || uchar(crop.at(4 * frameBytes + (30 * width + 51) * 3)) < 180 || level(29, 51) > 30))
        return false;

    const auto* original = reinterpret_cast<const uchar*>(whole.constData()) + 16 * frameBytes;
    const auto* excerpt = reinterpret_cast<const uchar*>(crop.constData());
    double peak = 0;
    for (int f = 0; f < 7; ++f) {
        int error = 0;
        for (int i = 0; i < frameBytes; ++i) error += qAbs(int(*original++) - int(*excerpt++));
        peak = qMax(peak, error / double(frameBytes));
    }
    qInfo() << "Transform clock" << name << "peak frame RGB MAE" << peak;
    // Short and full H.264 encodes may differ slightly in rate control.
    return peak < 4;
}

// A future dissolve must not soften saturated edges on an earlier clip.
// Keep exactly the same overlays in the control, just omit their transitions.
bool checkAdjacentColor(const QTemporaryDir& dir)
{
    QList<EditClip> control;
    for (int i = 0; i < 2; ++i) {
        QImage bars(width, height, QImage::Format_RGB32);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                bars.setPixel(x, y, (x / 8 + y / 33 + i) % 2 ? qRgb(245, 60, 32) : qRgb(0, 175, 230));
        EditClip clip;
        clip.path = dir.filePath(QString("bars-%1.png").arg(i));
        clip.endMs = clip.sourceDurationMs = 1000;
        if (!bars.save(clip.path)) return false;
        control.append(clip);
    }
    for (int i = 2; i < 5; ++i) control.append(control.at(i % 2));
    for (int i = 0; i < control.size(); ++i) control[i].timelineStartMs = 600 * i;
    auto edited = control;
    const QStringList styles{"fade", "slideleft", "gl.crosswarp", "fade"};
    for (int i = 1; i < edited.size(); ++i) {
        edited[i].transitionStyle = styles.at(i - 1);
        edited[i].transitionMs = 400;
    }
    const auto original = exportFrames(control, dir.filePath("color-control.mp4"), false);
    const auto rendered = exportFrames(edited, dir.filePath("color-edited.mp4"), false);
    if (original.size() != 82 * frameBytes || rendered.size() != original.size()) return false;
    const auto difference = [&](int frame) {
        const auto* a = reinterpret_cast<const uchar*>(original.constData()) + frame * frameBytes;
        const auto* b = reinterpret_cast<const uchar*>(rendered.constData()) + frame * frameBytes;
        int sum = 0;
        for (int i = 0; i < frameBytes; ++i) sum += qAbs(int(a[i]) - int(b[i]));
        return sum / double(frameBytes);
    };
    double outside = 0;
    for (int i = 0; i < 82; ++i)
        if (i < 12 || i >= 72) outside = qMax(outside, difference(i));
    const auto middle = difference(19);
    qInfo() << "Adjacent transitions RGB MAE, outside and inside" << outside << middle;
    return outside < 4 && middle > 30;
}
} // namespace

int verifyCropClock()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    QImage plate(width, height, QImage::Format_RGB32);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int value = (x / 17 + y / 29) % 2 ? 35 : 222;
            plate.setPixel(x, y, qRgb(value, value, value));
        }
    }
    EditClip a, b;
    b.path = dir.filePath("checker.png");
    if (!plate.save(b.path)) return 2;
    a.path = dir.filePath("background.png");
    plate.fill(qRgb(55, 55, 55));
    if (!plate.save(a.path)) return 3;
    a.endMs = a.sourceDurationMs = 1000;
    b.timelineStartMs = 600;
    b.startMs = 200;
    b.endMs = b.sourceDurationMs = 1200;
    b.keyframes = {{0, {}}, {400, {.55, 0}}, {1000, {.1, .1}}};
    if (!compare(dir, {b}, "position")) return 4;
    auto zoom = b;
    zoom.keyframes = {{0, {}}, {400, {0, 0, 1.3}}, {1000, {}}};
    if (!compare(dir, {zoom}, "scale")) return 5;
    auto spun = b;
    spun.keyframes = {{0, {}}, {400, {0, 0, .9, 80, .5}}, {1000, {}}};
    spun.motionBlurFrames = 3;
    if (!compare(dir, {spun}, "rotation-opacity")) return 6;
    b.transitionMs = 400;
    b.transitionStyle = "fade";
    if (!compare(dir, {a, b}, "dissolve")) return 7;
    b.transitionStyle = "gl.crosswarp";
    if (!compare(dir, {a, b}, "warp")) return 8;

    if (!checkAdjacentColor(dir)) return 11;

    GlTransitionRenderer device;
    QString error;
    if (!device.initialize(error)) {
        qWarning() << "Skipping native GPU transform clock after CPU checks" << error;
        return 77;
    }
    b.transitionStyle = "gpu.CrossWarp";
    auto overlay = a;
    overlay.path = dir.filePath("overlay.png");
    plate.fill(qRgb(212, 212, 212));
    if (!plate.save(overlay.path)) return 9;
    overlay.track = 1;
    overlay.transform = {-.34, -.33, .16};
    overlay.endMs = overlay.sourceDurationMs = 1600;
    return compare(dir, {a, b, overlay}, "gpu-stack") ? 0 : 10;
}

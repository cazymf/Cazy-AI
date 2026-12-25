#include "edit_commands.h"
#include "video_export.h"

#include <QDebug>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>

namespace {
constexpr int width = 320, height = 180, luma = width * height, frameBytes = luma * 3 / 2;

bool tool(const QString& program, QStringList args, QByteArray* output = nullptr)
{
    QProcess job;
    job.start(program, QStringList{"-v", "error"} + args);
    if (!job.waitForFinished(12000) || job.exitStatus() != QProcess::NormalExit || job.exitCode()) {
        qWarning() << "Color key media tool" << job.readAllStandardError();
        return false;
    }
    if (output) *output = job.readAllStandardOutput();
    return true;
}

bool check(const QTemporaryDir& dir, const QString& name, const QList<EditClip>& clips,
           const ExportSettings& settings, int frames, int on, int off, int stride = 0)
{
    const auto file = dir.filePath(name + ".mp4");
    QEventLoop loop;
    VideoExport video;
    bool ok = false;
    QObject::connect(&video, &VideoExport::finished, &loop, [&](bool success, const QString& message) {
        if (!success) qWarning() << "Color key export" << name << message;
        ok = success;
        loop.quit();
    });
    QTimer::singleShot(20000, &video, &VideoExport::cancel);
    video.start(clips, file, settings);
    if (video.isRunning()) loop.exec();
    if (!ok) return false;

    QByteArray raw, keys, encoder;
    if ((on >= 0 && (!tool(VideoExport::ffmpegExecutable(), {"-nostdin", "-i", file, "-an", "-fps_mode", "passthrough",
              "-pix_fmt", "yuv420p", "-f", "rawvideo", "-"}, &raw)
        || raw.size() != frames * frameBytes))
        || !tool(VideoExport::ffprobeExecutable(), {"-select_streams", "v:0", "-show_entries", "stream_tags=encoder",
              "-of", "csv=p=0", file}, &encoder)
        || !tool(VideoExport::ffprobeExecutable(), {"-select_streams", "v:0", "-show_entries", "frame=key_frame",
              "-of", "csv=p=0", file}, &keys))
        return false;
    // The bundled CPU fallback skips low-luma-change P frames. Verify
    // what reached the MP4, including both edges of the short color hit.
    QList<int> intra;
    int n = 0;
    for (const auto& line : keys.split('\n')) {
        if (!line.startsWith('0') && !line.startsWith('1')) continue;
        if (line.startsWith('1')) intra.append(n);
        ++n;
    }
    qInfo() << "Color key" << name << encoder.trimmed() << "intra count" << intra.size() << intra.mid(0, 6);
    if (!encoder.contains("libopenh264") || n != frames) return false;
    if (on < 0) return intra == QList<int>{0};
    if (stride)
        for (int i = stride; i < frames; i += stride)
            if (!intra.contains(i)) return false;
    const auto change = [&](int frame) {
        const auto* bytes = reinterpret_cast<const uchar*>(raw.constData());
        const auto* a = bytes + (on - 1) * frameBytes;
        const auto* b = bytes + frame * frameBytes;
        qint64 distance = 0;
        for (int p = luma; p < frameBytes; ++p)
            distance += std::abs(int(a[p]) - int(b[p]));
        return distance / double(frameBytes - luma);
    };
    qInfo() << name << "chroma on, last, off" << change(on) << change(off - 1) << change(off);
    return intra.contains(on) && intra.contains(off) && change(on) > 3.2 && change(off - 1) > 3.2
        && change(off) < change(on) * .65;
}
}

int verifyColorKey()
{
    if (!VideoExport::isAvailable()) return 77;
    QByteArray encoders;
    if (!tool(VideoExport::ffmpegExecutable(), {"-encoders"}, &encoders)
        || encoders.contains("libx264") || !encoders.contains("libopenh264"))
        return 77; // Other builds use a different software path.
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    EditClip clip;
    clip.path = dir.filePath("pattern.mkv");
    clip.endMs = clip.sourceDurationMs = 1000;
    // A synthetic static target with saturated checker edges and mostly
    // constant luma. The changing channels are deliberately hard to encode.
    if (!tool(VideoExport::ffmpegExecutable(), {"-nostdin", "-f", "lavfi", "-i",
        "nullsrc=size=320x180:rate=24:duration=1,"
        "geq=lum='if(lt(Y,60),128,if(lt(Y,120),120+mod(X*43+Y*71,18),if(mod(floor(X/8)+floor(Y/8),2),92,156)))':"
        "cb='if(lt(Y,30),if(mod(X+Y,2),82,174),if(lt(Y,60),119+mod(X*47+Y*67,18),if(mod(floor(X/4)+floor(Y/4),2),88,168)))':"
        "cr='if(lt(Y,30),if(mod(X+Y,2),170,84),if(lt(Y,60),119+mod(X*31+Y*23,18),if(mod(floor(X/4)+floor(Y/4),2),166,90)))'",
        "-c:v", "ffv1", "-pix_fmt", "yuv420p", clip.path})) return 2;
    clip.creativeEffects = {{"color.saturation", 1, {{0, 1}, {375, 1.3, "hold"}, {667, 1, "hold"}}}};
    ExportSettings high{width, height, 24, 12, false};
    high.canvas = {width, height, 24};
    high.studioEncodeProfile = "High";
    if (!check(dir, "full", {clip}, high, 24, 9, 16)) return 3;

    auto cropped = clip;
    cropped.timelineStartMs = 600;
    trimClip(cropped, 100, 1000, 700);
    auto range = high;
    range.rangeStartMs = 775;
    range.rangeDurationMs = 600;
    if (!check(dir, "partial", {cropped}, range, 14, 4, 11)) return 4;

    auto slow = clip;
    slow.speed = .2;
    slow.endMs = 200;
    ExportSettings preview{width, height, 60, 25, false};
    preview.canvas = {width, height, 60};
    preview.preview = true;
    if (!check(dir, "preview", {slow}, preview, 60, 23, 40)) return 5;

    // A split inside the overlap causes multiple render windows. HQ
    // applies the refresh only when assembling their lossless segments.
    auto a = clip, b = clip;
    a.creativeEffects.clear();
    a.endMs = 500;
    b.timelineStartMs = b.transitionMs = 250;
    b.transitionStyle = "fade";
    EditProject p;
    p.clips = {a, b};
    if (!splitClip(p, 1, 375)) return 6;
    p.clips[2].volume = .75;
    if (!check(dir, "assembled", p.clips, high, 30, 15, 22)) return 7;

    auto constant = clip;
    constant.creativeEffects.first().keys[1].value = 1;
    if (!check(dir, "constant", {constant}, high, 24, -1, -1)) return 8;
    auto disabled = clip;
    disabled.creativeEffects.first().enabled = false;
    if (!check(dir, "bypassed", {disabled}, high, 24, -1, -1)) return 9;
    ExportSettings limited{1080, 1920, 60, 12, false};
    limited.canvas = {1080, 1920, 60};
    limited.studioEncodeProfile = "TikTok Optimized";
    if (!check(dir, "bitrate", {clip}, limited, 60, -1, -1)) return 10;
    auto dense = clip;
    auto& keys = dense.creativeEffects.first().keys;
    keys.clear();
    for (int i = 0; i < 10; ++i)
        keys.append({100 * i, i % 2 ? 1.3 : 1., "hold"});
    if (!check(dir, "dense", {dense}, high, 24, -1, -1)) return 11;

    // Exercise the file-backed refresh list, including a key on a
    // 600-frame render-window boundary.
    auto many = clip;
    many.path = dir.filePath("long.mkv");
    if (!tool(VideoExport::ffmpegExecutable(), {"-nostdin", "-stream_loop", "27", "-i", clip.path,
            "-c:v", "copy", many.path})) return 12;
    many.endMs = many.sourceDurationMs = 28000;
    auto& pulses = many.creativeEffects.first().keys;
    pulses.clear();
    for (int i = 0; i < 112; ++i)
        pulses.append({250 * i, i % 2 ? 1.3 : 1., "hold"});
    if (!check(dir, "long", {many}, high, 672, 6, 12, 6)) return 13;
    return 0;
}

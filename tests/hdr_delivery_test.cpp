#include "video_export.h"

#include <QDebug>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <cstdlib>

namespace {
constexpr int width = 360, height = 192, luma = width * height;
constexpr int frameBytes = luma * 3 / 2;

// Independent 10-bit BT.2100 inputs at 0, 18, 100, 203, 400, 1,000 cd/m²
// and three 100-nit BT.709 primaries mapped into BT.2020. HLG uses a
// 1,000-nit display and 1.2 system gamma. These are not FFmpeg outputs.
using Row = int[9][3];
constexpr Row pq = {{64,512,512},{369,512,512},{509,512,512},{573,512,512},{636,512,512},
    {723,512,512},{341,446,601},{468,430,476},{238,654,536}};
constexpr Row hlg = {{0,512,512},{332,512,512},{644,512,512},{767,512,512},{878,512,512},
    {1023,512,512},{301,405,714},{550,330,411},{150,812,530}};
// x = nits / 100, j = 0.3. For x > j apply the slope-continuous
// j + (x-j)/(1 + (x-j)*(1/(1-j) - 1/(100-j))) then inverse BT.1886.
constexpr Row expected = {{16,128,128},{123,128,128},{199,128,128},{216,128,128},{225,128,128},
    {231,128,128},{55,107,222},{147,56,43},{29,222,119}};

bool tool(const QString& executable, const QStringList& arguments, QByteArray* bytes = nullptr)
{
    QProcess process;
    process.start(executable, QStringList{"-v", "error"} + arguments);
    if (!process.waitForFinished(15000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        qWarning() << process.readAllStandardError();
        return false;
    }
    if (bytes) *bytes = process.readAllStandardOutput();
    return true;
}

bool chart(const QString& path, bool full, bool incompatible = false)
{
    const auto& values = full ? hlg : pq;
    QFile source(path + ".yuv");
    if (!source.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
    for (int reverse = 0; reverse < 2; ++reverse) {
        QByteArray frame(frameBytes * 2, Qt::Uninitialized);
        auto* dest = frame.data();
        for (int plane = 0; plane < 3; ++plane) {
            const int scale = plane ? 2 : 1;
            for (int y = 0; y < height / scale; ++y)
                for (int x = 0; x < width / scale; ++x) {
                    const int patch = x * scale / 40;
                    qToLittleEndian<quint16>(quint16(values[reverse ? 8 - patch : patch][plane]), dest);
                    dest += 2;
                }
        }
        for (int i = 0; i < 6; ++i)
            if (source.write(frame) != frame.size()) return false;
    }
    source.close();
    const QString trc = full ? "arib-std-b67" : "smpte2084";
    const QString range = full ? "pc" : "tv";
    const QString primaries = incompatible ? "bt709" : "bt2020";
    return tool(VideoExport::ffmpegExecutable(), {"-nostdin", "-f", "rawvideo", "-pix_fmt", "yuv420p10le",
        "-s", "360x192", "-framerate", "24", "-i", source.fileName(), "-vf",
        QString("setparams=range=%1:colorspace=bt2020nc:color_primaries=%2:color_trc=%3").arg(range, primaries, trc),
        "-c:v", "ffv1", "-level", "3", "-color_range", range, "-colorspace", "bt2020nc",
        "-color_primaries", primaries, "-color_trc", trc, path});
}

enum class Signal { Limited709, Full709, Automatic };

int target(int patch, int plane, Signal signal)
{
    const int limited = expected[patch][plane];
    if (signal != Signal::Full709) return limited;
    return plane ? 128 + qRound((limited - 128) * 255. / 224.) : qRound((limited - 16) * 255. / 219.);
}

bool sdrChart(const QString& path, Signal signal)
{
    QFile source(path + ".yuv");
    if (!source.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
    for (int frame = 0; frame < 12; ++frame) {
        QByteArray data;
        for (int plane = 0; plane < 3; ++plane) {
            const auto scale = plane ? 2 : 1;
            QByteArray row;
            for (int p = 0; p < 9; ++p)
                row += QByteArray(40 / scale, char(target(frame < 6 ? p : 8 - p, plane, signal)));
            data += row.repeated(height / scale);
        }
        if (source.write(data) != frameBytes) return false;
    }
    source.close();
    // A known matrix alone does not establish primaries or transfer.
    const QString range = signal == Signal::Full709 ? "pc" : "tv";
    auto tags = QString("setparams=range=%1:colorspace=bt709").arg(range);
    if (signal != Signal::Automatic) tags += ":color_primaries=bt709:color_trc=bt709";
    QStringList args{"-nostdin", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", "360x192",
                     "-framerate", "24", "-i", source.fileName(), "-vf", tags, "-c:v", "ffv1",
                     "-colorspace", "bt709", "-color_range", range};
    if (signal != Signal::Automatic) args += {"-color_primaries", "bt709", "-color_trc", "bt709"};
    return tool(VideoExport::ffmpegExecutable(), args << path);
}

bool check(const QString& path, const QList<EditClip>& clips, const ExportSettings& settings, int startFrame,
           int frames, Signal signal = Signal::Limited709)
{
    VideoExport renderer;
    QEventLoop loop;
    bool success = false, done = false;
    QString detail;
    QObject::connect(&renderer, &VideoExport::finished, &loop, [&](bool result, const QString& message) {
        success = result;
        done = true;
        detail = message;
        loop.quit();
    });
    QTimer::singleShot(20000, &loop, [&] { renderer.cancel(); loop.quit(); });
    renderer.start(clips, path, settings);
    if (!done) loop.exec();
    if (frames == 0)
        return done && !success && !QFile::exists(path) && detail.contains("SDR");
    if (!success) {
        qWarning() << detail;
        return false;
    }

    // FFprobe can report H.264 VUI values even when the MP4 has no colr
    // box. Check the literal nclx entry in these small generated files.
    const bool full = signal == Signal::Full709;
    const bool automatic = signal == Signal::Automatic;
    const auto nclx = QByteArray::fromHex("00000013636f6c726e636c78000100010001");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const auto bytes = file.readAll();
    if (automatic ? bytes.contains(nclx) : bytes.count(nclx + char(full ? 128 : 0)) != 1) {
        qWarning() << "Incorrect MP4 colr box" << path;
        return false;
    }

    QByteArray raw, meta;
    const auto signalMatches = [&](const QString& video) {
        if (!tool(VideoExport::ffprobeExecutable(), {"-select_streams", "v:0", "-show_entries",
                "stream=color_space,color_transfer,color_primaries,color_range:stream_tags=encoder", "-of", "default", video}, &meta))
            return false;
        const bool declared = meta.contains("color_transfer=bt709") && meta.contains("color_primaries=bt709");
        if (automatic) return !declared;
        return declared && meta.contains("color_space=bt709") && meta.contains(full ? "color_range=pc" : "color_range=tv");
    };
    if (!signalMatches(path)
        || (settings.preferHardware && !meta.contains("h264_nvenc"))
        || !tool(VideoExport::ffmpegExecutable(), {"-nostdin", "-i", path, "-an", "-fps_mode", "passthrough",
            "-pix_fmt", full ? "yuvj420p" : "yuv420p", "-f", "rawvideo", "-"}, &raw)
        || raw.size() != frames * frameBytes) {
        qWarning() << meta << raw.size() << frames;
        return false;
    }
    // Some players use the H.264 sequence header rather than the container.
    // Check the actual encoded VUI, even when the MP4 has a complete colr box.
    const auto annexB = path + ".h264";
    if (!tool(VideoExport::ffmpegExecutable(), {"-nostdin", "-i", path, "-map", "0:v:0", "-c:v", "copy",
            "-bsf:v", "h264_mp4toannexb", "-f", "h264", annexB})
        || !signalMatches(annexB)) {
        qWarning() << "Incomplete H.264 SDR signal" << meta;
        return false;
    }
    for (int i = 0; i < frames; ++i) {
        for (int plane = 0; plane < 3; ++plane) {
            const int scale = plane ? 2 : 1;
            const int base = i * frameBytes + (plane ? luma + (plane - 1) * luma / 4 : 0);
            for (int p = 0; p < 9; ++p) {
                const int patch = startFrame + i < 6 ? p : 8 - p;
                const int center = base + (height / 2 / scale) * (width / scale) + (40 * p + 20) / scale;
                const int code = static_cast<uchar>(raw.at(center));
                // Round-off near black in a saturated 10-bit primary is
                // magnified by the display transfer. Neutrals are much tighter.
                const int wanted = target(patch, plane, signal);
                if (std::abs(code - wanted) > (patch < 6 ? 3 : 15)) {
                    qWarning() << path << "frame" << i << "patch" << patch << "plane" << plane
                        << "got" << code << "expected" << wanted;
                    return false;
                }
            }
        }
    }
    return true;
}
}

int verifyHdrDelivery()
{
    if (!VideoExport::isAvailable()) return 77;
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    EditClip clip;
    clip.path = dir.filePath("pq.mkv");
    clip.endMs = clip.sourceDurationMs = 500;
    ExportSettings high{width, height, 24, 12, false};
    high.canvas = {width, height, 24};
    high.studioEncodeProfile = "High";
    if (!chart(clip.path, false) || !check(dir.filePath("pq.mp4"), {clip}, high, 0, 12)) return 2;

    // A second encode of the verified SDR master catches metadata dropped by
    // a plain overlay graph, where there is no tone mapper to restore it.
    auto sdr = clip;
    sdr.path = dir.filePath("pq.mp4");
    if (!check(dir.filePath("sdr.mp4"), {sdr}, high, 0, 12)) return 8;
    auto standard = high;
    standard.studioEncodeProfile.clear();
    auto full = sdr, partial = sdr;
    full.path = dir.filePath("sdr-full.mkv");
    partial.path = dir.filePath("matrix-only.mkv");
    if (!sdrChart(full.path, Signal::Full709) || !sdrChart(partial.path, Signal::Automatic)
        || !check(dir.filePath("native.mp4"), {sdr}, standard, 0, 12)
        || !check(dir.filePath("native-full.mp4"), {full}, standard, 0, 12, Signal::Full709)
        || !check(dir.filePath("partial.mp4"), {partial}, standard, 0, 12, Signal::Automatic)) return 11;
    auto playback = standard;
    playback.preview = true;
    if (!check(dir.filePath("playback.mp4"), {sdr}, playback, 0, 12)
        || !check(dir.filePath("playback-full.mp4"), {full}, playback, 0, 12, Signal::Full709)) return 17;
    auto firstSdr = sdr, next = partial;
    firstSdr.endMs = next.startMs = next.timelineStartMs = 250;
    if (!check(dir.filePath("mixed.mp4"), {firstSdr, next}, standard, 0, 12, Signal::Automatic)) return 12;
    // Scope is the exported pictures, even when the surrounding project
    // mixes known and incomplete source declarations.
    auto region = standard;
    region.setTimelineRange(0, 250);
    if (!check(dir.filePath("only-known.mp4"), {firstSdr, next}, region, 0, 6)) return 13;
    region.setTimelineRange(250, 500);
    if (!check(dir.filePath("only-partial.mp4"), {firstSdr, next}, region, 6, 6, Signal::Automatic)) return 14;
    if (tool(VideoExport::ffmpegExecutable(), {"-nostdin", "-f", "lavfi", "-i", "color=s=360x192:r=24",
            "-frames:v", "1", "-c:v", "h264_nvenc", "-preset", "p7", "-tune", "hq",
            "-bf", "3", "-b_ref_mode", "middle", "-f", "null", "-"})) {
        auto nvenc = high;
        nvenc.preferHardware = true;
        if (!check(dir.filePath("sdr-nvenc.mp4"), {sdr}, nvenc, 0, 12)) return 9;
        auto nativeGpu = standard;
        nativeGpu.preferHardware = true;
        if (!check(dir.filePath("native-nvenc.mp4"), {sdr}, nativeGpu, 0, 12)
            || !check(dir.filePath("native-nvenc-full.mp4"), {full}, nativeGpu, 0, 12, Signal::Full709)) return 15;
        nvenc.preview = true;
        if (!check(dir.filePath("pq-nvenc-preview.mp4"), {clip}, nvenc, 0, 12)
            || !check(dir.filePath("native-nvenc-preview.mp4"), {sdr}, nvenc, 0, 12)) return 10;
    } else {
        qInfo() << "Skipping hardware color delivery regression, NVENC HQ unavailable";
    }

    auto preview = high;
    preview.preview = true;
    clip.path = dir.filePath("hlg-full.mkv");
    if (!chart(clip.path, true) || !check(dir.filePath("preview.mp4"), {clip}, preview, 0, 12)) return 3;
    auto range = high;
    range.rangeStartMs = range.rangeDurationMs = 250;
    if (!check(dir.filePath("range.mp4"), {clip}, range, 6, 6)) return 4;
    auto first = clip, last = clip;
    first.endMs = last.timelineStartMs = last.startMs = 250;
    last.volume = .8; // Keep the two cuts distinct.
    if (!check(dir.filePath("segments.mp4"), {first, last}, high, 0, 12)) return 5;

    // Exceed the 24-input budget with non-adjacent source visits. Exercise
    // video copy from the MOV parts and final HQ encoding from the NUT parts.
    const auto splitRender = [&](const EditClip& source, const ExportSettings& settings, QString file,
                                 Signal signal) {
        QList<EditClip> cuts;
        const EditFrameGrid grid{settings.fps};
        for (int i = 0; i < 26; ++i) {
            auto fragment = source;
            fragment.timelineStartMs = grid.time(i);
            fragment.startMs = i < 6 ? 0 : 250;
            fragment.endMs = fragment.startMs + grid.time(i + 1) - grid.time(i);
            cuts.append(fragment);
        }
        return check(dir.filePath(file), cuts, settings, 0, int(cuts.size()), signal);
    };
    if (!splitRender(sdr, standard, "joined-tv.mp4", Signal::Limited709)
        || !splitRender(full, standard, "joined-full.mp4", Signal::Full709)
        || !splitRender(clip, high, "joined-hlg.mp4", Signal::Limited709)) return 16;
    clip.motionInterpolation = clip.rifeInterpolation = true;
    if (!check(dir.filePath("rife.mp4"), {clip}, high, 0, 0)) return 6;
    clip.motionInterpolation = clip.rifeInterpolation = false;
    clip.path = dir.filePath("unsupported.mkv");
    if (!chart(clip.path, false, true) || !check(dir.filePath("reject.mp4"), {clip}, high, 0, 0)) return 7;
    return 0;
}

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

bool check(const QString& path, const QList<EditClip>& clips, const ExportSettings& settings, int startFrame, int frames)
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

    QByteArray raw, meta;
    auto signal709 = [&](const QString& video) {
        return tool(VideoExport::ffprobeExecutable(), {"-select_streams", "v:0", "-show_entries",
                "stream=color_space,color_transfer,color_primaries,color_range:stream_tags=encoder", "-of", "default", video}, &meta)
            && meta.contains("color_space=bt709") && meta.contains("color_range=tv")
            && meta.contains("color_transfer=bt709") && meta.contains("color_primaries=bt709");
    };
    if (!signal709(path)
        || (settings.preferHardware && !meta.contains("h264_nvenc"))
        || !tool(VideoExport::ffmpegExecutable(), {"-nostdin", "-i", path, "-an", "-fps_mode", "passthrough",
            "-pix_fmt", "yuv420p", "-f", "rawvideo", "-"}, &raw)
        || raw.size() != frames * frameBytes) {
        qWarning() << meta << raw.size() << frames;
        return false;
    }
    // Some players use the H.264 sequence header rather than the container.
    // Check the actual encoded VUI, even when the MP4 has a complete colr box.
    const auto annexB = path + ".h264";
    if (!tool(VideoExport::ffmpegExecutable(), {"-nostdin", "-i", path, "-map", "0:v:0", "-c:v", "copy",
            "-bsf:v", "h264_mp4toannexb", "-f", "h264", annexB})
        || !signal709(annexB)) {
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
                if (std::abs(code - expected[patch][plane]) > (patch < 6 ? 3 : 15)) {
                    qWarning() << path << "frame" << i << "patch" << patch << "plane" << plane
                        << "got" << code << "expected" << expected[patch][plane];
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
    if (tool(VideoExport::ffmpegExecutable(), {"-nostdin", "-f", "lavfi", "-i", "color=s=360x192:r=24",
            "-frames:v", "1", "-c:v", "h264_nvenc", "-preset", "p7", "-tune", "hq",
            "-bf", "3", "-b_ref_mode", "middle", "-f", "null", "-"})) {
        auto nvenc = high;
        nvenc.preferHardware = true;
        if (!check(dir.filePath("sdr-nvenc.mp4"), {sdr}, nvenc, 0, 12)) return 9;
        nvenc.preview = true;
        if (!check(dir.filePath("pq-nvenc-preview.mp4"), {clip}, nvenc, 0, 12)) return 10;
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
    last.volume = .8; // Force distinct windows and the final assembly pass.
    if (!check(dir.filePath("segments.mp4"), {first, last}, high, 0, 12)) return 5;
    clip.motionInterpolation = clip.rifeInterpolation = true;
    if (!check(dir.filePath("rife.mp4"), {clip}, high, 0, 0)) return 6;
    clip.motionInterpolation = clip.rifeInterpolation = false;
    clip.path = dir.filePath("unsupported.mkv");
    if (!chart(clip.path, false, true) || !check(dir.filePath("reject.mp4"), {clip}, high, 0, 0)) return 7;
    return 0;
}

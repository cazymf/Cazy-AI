#include "video_export.h"
#include "audio_envelope.h"
#include "frame_reader.h"
#include "static_zoom.h"
#include "paused_spatial.h"
#include "edit_commands.h"
#include "storage_paths.h"
#include "impact_fx.h"
#include "radial_fx.h"
#include "studio_fx.h"
#include <QStorageInfo>
#include "creative_tools.h"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <QTransform>
#include <QGlyphRun>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <atomic>
#include <QTextBoundaryFinder>
#include <QTextLayout>
#include <QMap>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>
#include <QThread>
#include <QVersionNumber>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <limits>
#include <numeric>
#include <utility>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
constexpr int sampleRate = 48000;

QString trackAudioFilter(TrackAudioEffect effect)
{
    switch (effect) {
    case TrackAudioEffect::BassBoost: return "bass=g=6";
    case TrackAudioEffect::VoiceClarity: return "highpass=f=120,equalizer=f=2500:t=q:w=1:g=3";
    case TrackAudioEffect::LowPass: return "lowpass=f=3500";
    case TrackAudioEffect::Compressor: return "acompressor=threshold=0.125:ratio=3:attack=20:release=200";
    case TrackAudioEffect::None: return {};
    }
    return {};
}

QString number(double value)
{
    return QString::number(value, 'g', 12);
}

// Milliseconds times FPS keep the subframe residue exact. Trimming a
// clip forward by 100 ms at 24 fps may move its first timeline frame by
// two or three frames, depending on the original start.
qint64 samplePhase(const EditClip& clip, int fps)
{
    if (!clip.sampleOffsetMs) return 0;
    const double rate = fps / 1000.0;
    const auto frames = qRound64(clip.timelineStartMs * rate)
        - qRound64((clip.timelineStartMs - clip.sampleOffsetMs) * rate);
    return frames * 1000 - clip.sampleOffsetMs * fps;
}

double localAtFrame(const EditClip& clip, qint64 frame, int fps)
{
    return (frame * 1000 + samplePhase(clip, fps)) / double(fps);
}

double signedSourceAtFrame(const EditClip& clip, qint64 frame, int fps)
{
    return qMin(clip.endMs - 1., clip.sourceForLocalTime(localAtFrame(clip, frame, fps)));
}

double sourceAtFrame(const EditClip& clip, qint64 frame, int fps)
{
    return qMax(0., signedSourceAtFrame(clip, frame, fps));
}

double rampSeekRemainder(const EditClip& clip, double sourceMs, int tickMs)
{
    // Native ramp seeks start at fractional source times. A demuxer
    // rounds -ss to its clock, but velocityFilter uses the exact inverse
    // curve. Restore the remainder in filter time without altering
    // Optical flow's interpolation phase.
    if (clip.motionInterpolation) return 0.;
    return (sourceMs - std::floor(sourceMs / tickMs) * tickMs) / 1000.;
}

// An edited split needs separate passes. If the right gain changed,
// the snapped cut may be a fraction of a frame later than the source
// trim. Keep decoding audio through that frame only on a continuous
// source and sample clock. The mix still switches gain at the cut.
qint64 splitAudioHandle(const EditClip& left, const EditClip& right, int fps)
{
    if (left.path.isEmpty() || left.path != right.path || left.track != right.track
        || left.endMs != right.startMs || left.timelineEndMs() != right.timelineStartMs
        || !left.builtInAudioEnabled() || !right.builtInAudioEnabled()
        || left.speed != right.speed || left.velocity != right.velocity
        || left.sampleOffsetMs + left.durationMs() != right.sampleOffsetMs)
        return 0;
    // Time stretching blends analysis windows. Give the last window
    // context to avoid a short tail even on frame-aligned cuts.
    const auto contextMs = right.speed == 1 && right.velocity.isEmpty() ? 0 : 50;
    const auto extra = right.sourceForLocalTime(localAtFrame(right, 0, fps)) - right.startMs + contextMs;
    return qBound(0LL, qint64(std::ceil(extra)), right.endMs - right.startMs);
}

qint64 frameHistory(const EditClip& clip, qint64 position, int fps)
{
    const int timeHistory = clip.motionInterpolation ? qMax(4, fps / 2) : (!clip.velocity.isEmpty() ? 2 : 0);
    return qMin(position, qint64(qMax(timeHistory, clip.motionBlurFrames - 1)));
}

bool completeTransformSpan(const EditClip& clip)
{
    if (clip.keyframes.size() < 2 || clip.keyframes.constFirst().timeMs != 0
        || clip.keyframes.constLast().timeMs != clip.durationMs())
        return false;
    for (qsizetype i = 1; i < clip.keyframes.size(); ++i)
        if (clip.keyframes.at(i).timeMs <= clip.keyframes.at(i - 1).timeMs)
            return false;
    return true;
}

bool reproducesSplit(const EditClip& actual, EditClip expected)
{
    // trimClip computes a Bézier subcurve even for whole intervals.
    // Repeat that arithmetic for the comparison, without relaxing any
    // transform, timing or other property comparisons.
    for (qsizetype i = 0; i + 1 < expected.keyframes.size(); ++i) {
        auto& ease = expected.keyframes[i].ease;
        ease = ease.portion(0, 1);
    }
    return actual == expected;
}

// Re-seeking after a split rounds the source trim separately from the
// timeline. At 24 fps, 600 -> 700 ms spans frames 14 -> 17, while a
// fresh 100 ms source seek advances only two frames. Keep one sampling
// clock only when the editor can reproduce both fragments exactly.
bool joinUnchangedSplit(EditClip& left, const EditClip& right)
{
    if (left.path.isEmpty() || left.path != right.path || left.track != right.track
        || left.endMs != right.startMs || left.timelineEndMs() != right.timelineStartMs
        || left.speed != right.speed || left.velocity != right.velocity)
        return false;
    auto whole = left;
    whole.keyframes.clear();
    trimClip(whole, left.startMs, right.endMs, left.timelineStartMs);
    if (whole.timelineEndMs() != right.timelineEndMs())
        return false;
    if (!left.keyframes.isEmpty() || !right.keyframes.isEmpty()) {
        if (!completeTransformSpan(left) || !completeTransformSpan(right)
            || left.keyframes.constLast().transform != right.keyframes.constFirst().transform)
            return false;
        // Keep every authored key. At the shared pose the right side owns
        // the outgoing easing into its next key.
        whole.keyframes = left.keyframes;
        whole.keyframes.removeLast();
        const auto offset = right.timelineStartMs - left.timelineStartMs;
        for (auto key : right.keyframes) {
            key.timeMs += offset;
            whole.keyframes.append(key);
        }
    }
    EditClip firstPart, secondPart;
    if (!splitParts(whole, right.timelineStartMs, firstPart, secondPart))
        return false;
    // Older projects have no stored phase on either side. Reproduce the
    // old split in that case, retaining every authored property check.
    if (!left.sampleOffsetMs && !right.sampleOffsetMs)
        secondPart.sampleOffsetMs = 0;
    // Studio gives a split's right-hand A/V pair a fresh ID so it can be
    // edited independently. Its value has no effect on playback. Never
    // normalize an attached/detached boundary or an unlinked event.
    if (!left.audioLink.isEmpty() && !right.audioLink.isEmpty()
        && !left.audioUnlinked && !right.audioUnlinked)
        secondPart.audioLink = right.audioLink;
    if (!reproducesSplit(firstPart, left) || !reproducesSplit(secondPart, right))
        return false;
    left = std::move(whole);
    return true;
}

QString mediaSeconds(double seconds)
{
    // FFmpeg duration fields reject scientific notation. The inverse
    // velocity map can leave a tiny residue at the exact trim boundary.
    const auto text = number(seconds);
    return text.contains('e') ? QString::number(seconds, 'f', 12) : text;
}

QStringList velocityVideoFilters(const EditClip& clip, double startMs, double sourceLength, int fps,
    const QSize& processingSize, bool pausedHalfSecond = false, double extraHistory = 0.,
    bool blendPreview = false)
{
    // A slow ramp can hold the same source sample for many output frames.
    // Keep the preceding frame that -noaccurate_seek returns inside this
    // trim. Dropping it at zero advanced scrubs and blanked one-frame seeks.
    const double history = clip.velocity.isEmpty() ? -extraHistory : qMax(-.25, (clip.startMs - startMs) / 1000.);
    QStringList filters{QString("trim=start=%1:end=%2").arg(mediaSeconds(history), mediaSeconds(sourceLength)),
        "settb=AVTB",
        clip.velocity.isEmpty() ? QString("setpts=PTS/%1").arg(number(clip.speed))
            : velocityFilter(clip.velocity, startMs)};
    if (clip.motionInterpolation) {
        filters << QString("scale=%1:%2:flags=%3").arg(processingSize.width()).arg(processingSize.height())
                       .arg(blendPreview ? "fast_bilinear" : "lanczos")
            << "format=yuv420p" << "tpad=stop_mode=clone:stop_duration=1";
        if (pausedHalfSecond) {
            // Only the picture at 500 ms survives the final trim. Feed
            // all original samples to the same predictor and scene cut
            // detector, but synthesize just the two samples up to then.
            // A VFR gap or slow trim may put the first input *after*
            // 500 ms. In that case the full-rate fps filter holds the
            // first output, whose phase is round(STARTPTS * fps) / fps.
            // Preserve that phase using minterpolate's 1024 subdivisions
            // per AVTB tick. No shift occurs for ordinary preroll.
            constexpr int clock = 1024 * 1000000;
            filters << QString("settb=1/%1").arg(clock)
                    << QString("setpts='PTS-max(0,round(round(STARTPTS*%1/%2)*%2/%1)-%3)'")
                           .arg(fps).arg(clock).arg(clock / 2);
        }
        filters << QString(blendPreview
            ? "minterpolate=fps=%1:mi_mode=blend:scd=fdiff"
            : "minterpolate=fps=%1:mi_mode=mci:mc_mode=aobmc:me_mode=bidir:me=epzs:vsbmc=1:scd=fdiff")
                       .arg(pausedHalfSecond ? 2 : fps);
    }
    filters << "tpad=stop_mode=clone:stop=-1" << QString("fps=%1:start_time=0").arg(fps);
    return filters;
}

QStringList nativeVideoFilters(const EditClip& clip, double sourceLength, int fps)
{
    return {QStringLiteral("trim=end=%1").arg(mediaSeconds(sourceLength)),
        QStringLiteral("setpts=PTS/%1").arg(number(clip.speed)),
        QStringLiteral("tpad=stop_mode=clone:stop=-1"), QStringLiteral("fps=%1:start_time=0").arg(fps)};
}

// CAI's compositor, titles, looks and delivery encoder target SDR. A matrix
// or transfer tag alone cannot turn an HDR signal into that working space.
QString displayFilter(const QJsonObject& stream, QString& error)
{
    const auto transfer = stream.value("color_transfer").toString();
    const auto primaries = stream.value("color_primaries").toString();
    const auto matrix = stream.value("color_space").toString();
    const auto range = stream.value("color_range").toString();
    const auto codec = stream.value("codec_tag_string").toString().toLower();
    bool dynamic = codec == "dvhe" || codec == "dvh1" || codec == "dva1" || codec == "dvav" || codec == "dav1";
    bool mastering = false;
    for (const auto& entry : stream.value("side_data_list").toArray()) {
        const auto type = entry.toObject().value("side_data_type").toString().toLower();
        dynamic |= type.contains("dovi") || type.contains("dolby vision") || type.contains("hdr");
        mastering |= type.contains("mastering display") || type.contains("content light level");
    }
    const bool pq = transfer == "smpte2084";
    const bool hlg = transfer == "arib-std-b67";
    if (dynamic) {
        error = VideoExport::tr("Dynamic HDR or Dolby Vision requires a correctly converted SDR BT.709 copy.");
        return {};
    }
    if (!pq && !hlg) {
        if (mastering || primaries == "bt2020" || primaries == "smpte431" || primaries == "smpte432"
            || matrix.startsWith("bt2020") || matrix == "ictcp" || transfer.startsWith("bt2020") || transfer == "smpte428")
            error = VideoExport::tr("Unsupported or incomplete wide-gamut metadata. Supply an SDR BT.709 copy or fully tagged BT.2020 PQ/HLG.");
        return {};
    }
    const auto fmt = stream.value("pix_fmt").toString();
    const bool planar = fmt.startsWith("yuv420p") || fmt.startsWith("yuv422p") || fmt.startsWith("yuv444p");
    if (primaries != "bt2020" || matrix != "bt2020nc" || (range != "tv" && range != "pc")
        || !planar || (!fmt.endsWith("10le") && !fmt.endsWith("12le"))) {
        error = VideoExport::tr("HDR needs 10/12-bit planar YUV, BT.2020 non-constant luminance and a declared full or limited range. Convert to SDR BT.709 first.");
        return {};
    }
    // Linear-light BT.709 at 100 cd/m² per unit. Preserve the first 30 nits
    // and roll highlights toward 10,000 nits. Identical static curves for
    // PQ / HLG prevent per-frame gain changes at edits and transitions.
    return QStringLiteral("zscale=pin=2020:tin=%1:min=2020_ncl:rin=%2:p=709:t=linear:npl=100,"
        "format=gbrpf32le,tonemap=tonemap=mobius:param=0.30:desat=0:peak=100,"
        "zscale=p=709:t=709:m=709:r=limited:dither=ordered,format=yuv444p,"
        "sidedata=mode=delete:type=MASTERING_DISPLAY_METADATA,sidedata=mode=delete:type=CONTENT_LIGHT_LEVEL,"
        "sidedata=mode=delete:type=DYNAMIC_HDR_PLUS,sidedata=mode=delete:type=DYNAMIC_HDR_VIVID")
        .arg(pq ? QStringLiteral("smpte2084") : QStringLiteral("arib-std-b67"),
            range == "pc" ? QStringLiteral("full") : QStringLiteral("limited"));
}

void prepareSourceFilters(QStringList& filters, const QString& display, double remainder, int fps)
{
    // Both temporal builders begin with the source trim. Convert before
    // 8-bit optical flow, vector motion, blur, canvas copies or effects.
    if (!display.isEmpty())
        filters.insert(1, display);
    if (remainder == 0.) return;
    // A floating setpts shift can truncate by a tick at a 24-to-60 fps
    // duplicate boundary. Share the integer clock with Vector Motion.
    const auto clock = std::lcm(fps * 1000, sampleRate);
    filters.prepend(QStringLiteral("setpts=PTS-(%1)").arg(qRound64(remainder * clock)));
    filters.prepend(QStringLiteral("settb=1/%1").arg(clock));
}

QSize motionProcessingSize(int width, int height, const ExportSettings& settings)
{
    const auto scale = qMin(1.0, qMax(settings.width, settings.height) / double(qMax(width, height)));
    return {qMax(32, 2 * qRound(width * scale / 2)), qMax(32, 2 * qRound(height * scale / 2))};
}

QString findMediaTool(const QString& name)
{
    const auto appPath = QCoreApplication::applicationDirPath();
    const auto builtIn = QStandardPaths::findExecutable(name,
        {QDir(appPath).filePath(QStringLiteral("tools/ffmpeg")), appPath});
    return builtIn.isEmpty() ? QStandardPaths::findExecutable(name) : builtIn;
}

qint64 samplesFor(qint64 frames, int fps)
{
    return qRound64(frames * (sampleRate / double(fps)));
}

struct AudioSpan {
    qint64 firstMs;
    qint64 lastMs;
};

AudioSpan stretchSpan(const EditClip& clip, qint64 firstFrame, qint64 frames, qint64 history, int fps,
                      qint64 audioHandleMs)
{
    const auto limit = clip.endMs + audioHandleMs;
    if (!clip.velocity.isEmpty())
        return {clip.startMs, limit};
    // Give the stretcher context at both ends of a cropped render. The
    // bounds are in media time, independent of the length of the source.
    constexpr qint64 paddingMs = 125;
    const auto first = sourceAtFrame(clip, firstFrame - history, fps);
    const auto last = sourceAtFrame(clip, firstFrame + frames + 1, fps);
    const auto firstMs = qint64(std::floor(first));
    return {qMin(firstMs, qMax(clip.startMs, firstMs - paddingMs)),
            qMin(limit, qint64(std::ceil(last)) + paddingMs)};
}

QByteArray stretchMap(const EditClip& clip, bool alignAnalysis)
{
    constexpr qint64 perMs = sampleRate / 1000;
    const auto samples = (clip.endMs - clip.startMs) * perMs;
    const auto position = [&](qint64 sample) {
        return clip.localTimeForSource(clip.startMs + sample / double(perMs)) * perMs;
    };
    const auto total = position(samples);
    // Verified only for Rubber Band 4.0.0, offline R2 short windows at
    // 48 kHz. R2Stretcher chooses the input increment from the total
    // ratio. StretchCalculator floors input anchors to these chunks.
    // Align the analysis points and include the leading synthesis hop on
    // both clocks. Other versions receive ordinary sample-to-sample maps.
    qint64 hop = 0;
    if (alignAnalysis) {
        const auto ratio = total / samples;
        hop = ratio < 1 ? 256 : qint64(170 / ratio);
        while (hop > 1 && 4 * hop > samples)
            hop /= 2;
    }
    QByteArray map;
    qint64 lastInput = 0, lastOutput = 0;
    const auto append = [&](qint64 sample) {
        const auto aligned = hop ? qRound64(sample / double(hop)) * hop : sample;
        const auto in = aligned + hop;
        if (aligned <= 0 || in <= lastInput || in >= samples)
            return;
        const auto out = qRound64(position(aligned)) + hop;
        if (out <= lastOutput || out >= qRound64(total))
            return;
        map += QByteArray::number(in) + ' ' + QByteArray::number(out) + '\n';
        lastInput = in;
        lastOutput = out;
    };
    // Densify only curved spans where linear interpolation would miss
    // the integrated source clock by more than one millisecond.
    const auto segment = [&](auto&& self, qint64 a, qint64 b, double start, double end) -> void {
        if (b - a > 4 * perMs) {
            const auto middle = (a + b) / 2;
            const auto value = position(middle);
            if (std::abs(value - (start + end) / 2) > perMs) {
                self(self, a, middle, start, value);
                self(self, middle, b, value, end);
                return;
            }
        }
        append(b);
    };
    qint64 cursor = 0;
    const auto advance = [&](qint64 end) {
        while (cursor < end) {
            const auto next = qMin(end, cursor + sampleRate / 8);
            segment(segment, cursor, next, position(cursor), position(next));
            cursor = next;
        }
    };
    for (const auto& key : clip.velocity)
        if (key.sourceMs > clip.startMs && key.sourceMs < clip.endMs)
            advance((key.sourceMs - clip.startMs) * perMs);
    advance(samples);
    // The origin is implicit. Never emit a zero-to-zero first ratio.
    map += QByteArray::number(samples) + ' ' + QByteArray::number(qRound64(total)) + '\n';
    return map;
}

QString label(const QString& prefix, qsizetype index)
{
    return QStringLiteral("[%1%2]").arg(prefix).arg(index);
}

QString renderPartName(qsizetype index, bool lossless = false)
{
    return (lossless ? QStringLiteral("part-%1.nut") : QStringLiteral("part-%1.mov")).arg(index);
}

template<typename Getter>
QString ramp(const QList<TransformKeyframe>& keys, const QString& time, Getter get,
             qsizetype first, qsizetype last)
{
    if (last == first)
        return number(get(keys[first].transform));

    const auto middle = (first + last) / 2;
    if (last - first == 1) {
        const double a = get(keys[first].transform);
        const double b = get(keys[last].transform);
        const auto elapsed = keys[last].timeMs - keys[first].timeMs;
        if (a == b || elapsed <= 0)
            return number(b);
        const auto t = QStringLiteral("clip((%1-(%2))/%3,0,1)")
            .arg(time, number(keys[first].timeMs / 1000.0), number(elapsed / 1000.0));
        const auto ease = keys[first].ease;
        if (ease == TransformEase{}) return QStringLiteral("(%1+(%2)*%3)").arg(number(a), number(b-a), t);
        const auto progress = QStringLiteral("(%1*%2+%3*pow(%2,2)+%4*pow(%2,3))")
            .arg(number(3*ease.first), t, number(3*ease.second-6*ease.first), number(1+3*ease.first-3*ease.second));
        return QStringLiteral("(%1+(%2)*%3)").arg(number(a), number(b-a), progress);
    }

    return QStringLiteral("if(lt(%1,%2),%3,%4)")
        .arg(time, number(keys[middle].timeMs / 1000.0),
             ramp(keys, time, get, first, middle), ramp(keys, time, get, middle, last));
}

QString animated(const EditClip& clip, double ClipTransform::* member, const QString& time)
{
    if (clip.keyframes.isEmpty())
        return number(clip.transform.*member);
    const double value = clip.keyframes.first().transform.*member;
    if (std::all_of(clip.keyframes.cbegin(), clip.keyframes.cend(),
                    [member, value](const TransformKeyframe& key) { return key.transform.*member == value; }))
        return number(value);
    return ramp(clip.keyframes, time,
                [member](const ClipTransform& transform) { return transform.*member; },
                0, clip.keyframes.size() - 1);
}

qsizetype titleVisibleEnd(const EditClip& clip, double localMs, double revealDuration)
{
    qsizetype visible = clip.title.size();
    if (revealDuration > 0 && localMs < revealDuration) {
        QList<qsizetype> ends;
        QTextBoundaryFinder boundaries(QTextBoundaryFinder::Grapheme, clip.title);
        for (auto end = boundaries.toNextBoundary(); end >= 0; end = boundaries.toNextBoundary())
            ends.append(end);
        if (!ends.isEmpty())
            visible = ends.at(qBound<qsizetype>(0, qsizetype(localMs / revealDuration * ends.size()), ends.size() - 1));
    }
    return visible;
}

QPainterPath styledTitleShape(const EditClip& clip, QPainter& painter, const QFont& font, const QRect& rect,
    double localMs, double revealDuration)
{
    QPainterPath shape;
    shape.setFillRule(Qt::WindingFill);
    const auto visible = titleVisibleEnd(clip, localMs, revealDuration);
    double height = 0;
    qsizetype offset = 0;
    for (const auto& paragraph : clip.title.split('\n')) {
        if (paragraph.isEmpty()) {
            height += painter.fontMetrics().height() * clip.titleStyle.leading;
            ++offset;
            continue;
        }
        QTextLayout layout(paragraph, font, painter.device());
        QTextOption options(clip.titleStyle.alignment == 0 ? Qt::AlignLeft :
            clip.titleStyle.alignment == 2 ? Qt::AlignRight : Qt::AlignHCenter);
        options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(options);
        layout.beginLayout();
        for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(rect.width());
            line.setPosition(QPointF(0, height));
            height += line.height() * clip.titleStyle.leading;
        }
        layout.endLayout();
        const auto runs = layout.glyphRuns(-1, -1, QTextLayout::RetrieveGlyphIndexes
            | QTextLayout::RetrieveGlyphPositions | QTextLayout::RetrieveStringIndexes);
        for (const auto& run : runs) {
            const auto raw = run.rawFont();
            const auto glyphs = run.glyphIndexes();
            const auto positions = run.positions();
            const auto indices = run.stringIndexes();
            for (qsizetype i = 0; i < glyphs.size() && i < positions.size(); ++i) {
                if (i < indices.size() && offset + indices.at(i) >= visible)
                    continue;
                auto glyph = raw.pathForGlyph(glyphs.at(i));
                glyph.translate(positions.at(i));
                shape.addPath(glyph);
            }
        }
        offset += paragraph.size() + 1;
    }
    shape.translate(rect.left(), rect.top() + (rect.height() - height) * .5);
    return shape;
}

QImage rasterTitle(const EditClip& clip, const ExportSettings& settings, double localMs)
{
    QImage frame(settings.width, settings.height, QImage::Format_ARGB32_Premultiplied);
    if (frame.isNull())
        return {};
    auto background = QColor(clip.titleStyle.background);
    background.setAlpha(clip.titleStyle.backgroundAlpha);
    frame.fill(background);
    {
        QPainter painter(&frame);
        auto textColor = QColor(clip.titleColor);
        textColor.setAlpha(clip.titleStyle.textAlpha);
        painter.setPen(textColor);
        QFont font = painter.font();
        font.setWeight(clip.titleStyle.bold ? QFont::DemiBold : QFont::Normal);
        font.setItalic(clip.titleStyle.italic);
        const auto scale = settings.height / 1080.0;
        font.setPixelSize(qMax(1, qRound(clip.titleSize * scale)));
        const auto& style = clip.titleStyle;
        if (!style.family.isEmpty())
            font.setFamily(style.family);
        if (style.letterSpacing)
            font.setLetterSpacing(QFont::AbsoluteSpacing, style.letterSpacing * scale);
        painter.setFont(font);
        painter.setRenderHint(QPainter::TextAntialiasing);
        const auto margin = qRound(settings.width * .045);
        const auto rect = frame.rect().adjusted(margin, 0, -margin, 0);
        if (style.gradientEnd.isEmpty() && style.glowRadius == 0 && style.outlineWidth == 0 && style.revealMs == 0
            && style.leading == 1 && style.shadowAlpha == 0 && style.shearX == 0) {
            const auto align = style.alignment == 0 ? Qt::AlignLeft : style.alignment == 2 ? Qt::AlignRight : Qt::AlignHCenter;
            painter.drawText(rect, align | Qt::AlignVCenter | Qt::TextWordWrap, clip.title);
        } else {
            painter.setRenderHint(QPainter::Antialiasing);
            auto shape = styledTitleShape(clip, painter, font, rect,
                clip.revealTimeMs(localMs, settings.fps), clip.revealDurationMs());
            if (style.shearX != 0) {
                QTransform shear;
                shear.translate(rect.center().x(), rect.center().y());
                shear.shear(style.shearX, 0);
                shear.translate(-rect.center().x(), -rect.center().y());
                shape = shear.map(shape);
            }
            if (style.shadowAlpha > 0) {
                auto shadow = shape.translated(style.shadowX * scale, style.shadowY * scale);
                auto tint = QColor(style.shadowColor);
                tint.setAlpha(style.shadowAlpha);
                if (style.shadowFeather > 0) {
                    auto edge = tint;
                    edge.setAlpha(qRound(style.shadowAlpha * .20));
                    for (int i = 4; i > 0; --i)
                        painter.strokePath(shadow, QPen(edge, style.shadowFeather * scale * i / 2.0,
                            Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                }
                painter.fillPath(shadow, tint);
            }
            auto glow = QColor(style.glowColor);
            if (style.glowRadius > 0) {
                constexpr int rings = 8;
                for (int i = rings; i > 0; --i) {
                    const auto fraction = i / double(rings);
                    glow.setAlphaF(.04 + .18 * (1 - fraction) * (1 - fraction));
                    painter.strokePath(shape, QPen(glow, 2 * style.glowRadius * scale * fraction,
                        Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                }
            }
            if (style.outlineWidth > 0)
                painter.strokePath(shape, QPen(QColor(style.outlineColor), 2 * style.outlineWidth * scale,
                    Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const auto fill = textColor;
            if (style.gradientEnd.isEmpty()) {
                painter.fillPath(shape, fill);
            } else {
                QLinearGradient gradient(0, rect.center().y() - .5 * font.pixelSize(),
                    0, rect.center().y() + .5 * font.pixelSize());
                gradient.setColorAt(0, fill);
                auto endColor = QColor(style.gradientEnd);
                endColor.setAlpha(style.textAlpha);
                gradient.setColorAt(1, endColor);
                painter.fillPath(shape, gradient);
            }
        }
    }
    return frame;
}

struct TitleFrames {
    EditClip clip;
    QString stem;
    qint64 first, count;
    bool sequence;

    QString input() const { return stem + (sequence ? "-%04d.png" : ".png"); }
    QString file(qint64 n) const
    {
        return sequence ? stem + QString("-%1.png").arg(n, 4, 10, QChar('0')) : input();
    }
};

QStringList colorFilters(const EditClip& clip)
{
    QStringList filters;
    if (clip.look == ClipLook::Warm) {
        filters += {"format=gbrap", "colorchannelmixer=rr=1.08:bb=0.92"};
    }
    if (clip.brightness != 0.0 || clip.contrast != 1.0 || clip.saturation != 1.0
        || clip.look == ClipLook::Monochrome) {
        const auto saturation = number(clip.look == ClipLook::Monochrome ? 0.0 : clip.saturation);
        const auto brightness = number(219.0 * clip.brightness);
        const auto contrast = number(clip.contrast);
        filters += {"format=yuva444p", QStringLiteral("lutyuv=y='clip((val-128)*%1+128+(%2),16,235)'"
                       ":u='clip((val-128)*%3+128,16,240)':v='clip((val-128)*%3+128,16,240)'")
                                      .arg(contrast, brightness, saturation)};
    }
    return filters;
}

QString opacityFilter(const EditClip& clip, const QString& sourceTime)
{
    const auto fadeIn = clip.videoInFade.withDefault(clip.fadeInMs);
    const auto fadeOut = clip.videoOutFade.withDefault(clip.fadeOutMs);
    const auto opacity = animated(clip, &ClipTransform::opacity, sourceTime);
    if (!fadeIn.active() && !fadeOut.active() && clip.mask == MaskShape::None) {
        bool constant = false;
        opacity.toDouble(&constant);
        if (constant)
            return opacity == "1" ? QString() : QStringLiteral("colorchannelmixer=aa=%1").arg(opacity);
    }

    QString alpha = QStringLiteral("alpha(X,Y)*(%1)").arg(opacity);
    if (fadeIn.active())
        alpha += QStringLiteral("*clip(((%1)+(%2))/%3,0,1)")
                     .arg(sourceTime, number(fadeIn.offsetMs / 1000.0), number(fadeIn.spanMs / 1000.0));
    if (fadeOut.active())
        alpha += QStringLiteral("*clip((%1-(%2))/%3,0,1)")
                     .arg(number((clip.durationMs() + fadeOut.offsetMs) / 1000.0), sourceTime,
                          number(fadeOut.spanMs / 1000.0));
    if (clip.mask != MaskShape::None) {
        const QString x = QStringLiteral("abs(2*X/(W-1)-1)/%1").arg(number(clip.maskWidth));
        const QString y = QStringLiteral("abs(2*Y/(H-1)-1)/%1").arg(number(clip.maskHeight));
        const auto distance = clip.mask == MaskShape::Rectangle
            ? QStringLiteral("max(%1,%2)").arg(x, y)
            : QStringLiteral("hypot(%1,%2)").arg(x, y);
        if (clip.maskFeather > 0.0)
            alpha += QStringLiteral("*clip((1-(%1))/%2,0,1)").arg(distance, number(clip.maskFeather));
        else
            alpha += QStringLiteral("*lte(%1,1)").arg(distance);
    }
    return QStringLiteral("geq=r='r(X,Y)':g='g(X,Y)':b='b(X,Y)':a='%1':i=nearest").arg(alpha);
}

QStringList imageFilters(const EditClip& clip, const ExportSettings& settings, qint64 sourceFrame,
                         bool associateBeforeScaling, const QSize& zoomed)
{
    QStringList filters;
    if (clip.cropLeft + clip.cropRight > 0.0 || clip.cropTop + clip.cropBottom > 0.0) {
        filters << QStringLiteral("crop=w='max(2,iw*%1)':h='max(2,ih*%2)':x='iw*%3':y='ih*%4':exact=1")
                       .arg(number(1.0 - clip.cropLeft - clip.cropRight), number(1.0 - clip.cropTop - clip.cropBottom),
                            number(clip.cropLeft), number(clip.cropTop));
    }
    const bool fill = settings.canvas.mode == CanvasMode::Fill && !clip.isTitle();
    const bool hq = !settings.preview && !settings.studioEncodeProfile.isEmpty();
    // Weight before resizing so invisible colors cannot enter the source
    // seen by the radial sampler. The stack itself expects straight RGB.
    if (associateBeforeScaling)
        filters << "format=gbrap" << "premultiply=planes=7:inplace=1";
    if (zoomed.isValid()) {
        filters << QStringLiteral("scale=%1:%2:reset_sar=1:flags=%3")
                       .arg(zoomed.width()).arg(zoomed.height()).arg(hq ? "lanczos" : "bicubic");
    } else {
        filters << QStringLiteral("scale=%1:%2:force_original_aspect_ratio=%3:"
                                  "force_divisible_by=2:reset_sar=1:flags=%4")
                       .arg(settings.width).arg(settings.height).arg(fill ? "increase" : "decrease",
                                                                     fill || hq ? "lanczos" : "bicubic");
    }
    if (fill)
        filters << QStringLiteral("crop=%1:%2").arg(settings.width).arg(settings.height);
    if (associateBeforeScaling)
        filters << "format=gbrap" << "unpremultiply=planes=7:inplace=1";
    filters += colorFilters(clip);
    switch (clip.effect) {
    case ClipEffect::None: break;
    case ClipEffect::Vignette: filters << QStringLiteral("vignette=angle=PI/5"); break;
    case ClipEffect::Sharpen:
        filters += {"format=yuva444p", "unsharp=luma_amount=1.0"};
        break;
    case ClipEffect::EdgeGlow:
        // Keep the original matte when the edge filter processes only the color planes.
        break;
    }
    filters << QStringLiteral("format=gbrap");
    // geq sees the already trimmed constant-rate layer, starting at N=0.
    const auto opacity = opacityFilter(clip, QStringLiteral("((N*1000+(%1))/%2)")
        .arg(sourceFrame * 1000 + samplePhase(clip, settings.fps)).arg(settings.fps * 1000));
    if (!opacity.isEmpty())
        filters << opacity;
    return filters;
}

QStringList inputImageFilters(const EditClip& clip, const ExportSettings& settings, qint64 start,
                              bool resizeAlpha, const QRect& crop, QSize zoomed, bool limited709)
{
    QStringList filters;
    if (crop.isValid()) {
        filters << QStringLiteral("crop=%1:%2:%3:%4").arg(crop.width()).arg(crop.height())
                       .arg(crop.x()).arg(crop.y());
        zoomed = crop.size();
    }
    if (crop.isValid() && limited709 && opaqueZoom(clip) && !hasGrade(clip)) {
        // Avoid quantizing an unnecessary YUV/RGB round trip.
        filters << QStringLiteral("setsar=1");
    } else {
        filters += imageFilters(clip, settings, start, resizeAlpha, zoomed);
    }
    return filters;
}

// Resolve the window-local PTS back to an integer frame before adding the
// clip offset. At 24 fps, adding two rounded seconds can turn exactly 110 px
// into 109.999999 and a chroma-aligned crop then jumps to 108 px.
QString transformClock(const EditClip& clip, qint64 sourceFrame, int fps)
{
    return QStringLiteral("((round(t*%1)*1000+(%2))/%3)")
        .arg(fps).arg(sourceFrame * 1000 + samplePhase(clip, fps)).arg(fps * 1000);
}

QStringList transformFilters(const EditClip& clip, const ExportSettings& settings, qint64 sourceFrame)
{
    QStringList filters;
    const auto time = transformClock(clip, sourceFrame, settings.fps);
    const auto rotation = animated(clip, &ClipTransform::rotation, time);
    if (rotation != "0") {
        filters << QStringLiteral("rotate=angle='(%1)*PI/180':ow='ceil(hypot(iw,ih)/2)*2':"
                                  "oh='ceil(hypot(iw,ih)/2)*2':fillcolor=black@0").arg(rotation);
    }
    auto scale = animated(clip, &ClipTransform::scale, time);
    const auto camera = cameraMotion(clip, time);
    if (!camera.scale.isEmpty())
        scale = QString("min(4,(%1)*%2)").arg(scale, camera.scale);
    if (scale != "1") {
        filters << QStringLiteral("scale=w='max(2,2*trunc(iw*(%1)/2))':"
                                  "h='max(2,2*trunc(ih*(%1)/2))':eval=frame:flags=%2").arg(scale,
                                      !settings.preview && !settings.studioEncodeProfile.isEmpty() ? "lanczos" : "bicubic");
    }
    return filters;
}

QString positionOptions(const EditClip& clip, qint64 sourceFrame, int fps)
{
    const auto time = transformClock(clip, sourceFrame, fps);
    auto x = animated(clip, &ClipTransform::x, time);
    auto y = animated(clip, &ClipTransform::y, time);
    const auto camera = cameraMotion(clip, time);
    if (!camera.x.isEmpty()) {
        // Round to chroma-aligned coordinates and keep the shake inside
        // the real overscan after scaling. A .1% displacement may otherwise
        // round down to -2 when the scaled clip has no margin at all.
        const auto offset = [](const QString& extent, const QString& base, const QString& shake) {
            const auto size = extent.toLower();
            return QString("2*floor(%1*(%3)/2)+clip(2*floor((%1-%2)/4+(%1*(%4))/2),"
                           "if(gte(%2,%1),%1-%2,-%1),if(gte(%2,%1),0,%1))")
                .arg(extent, size, base, shake);
        };
        return QStringLiteral("x='%1':y='%2'").arg(offset("W", x, camera.x), offset("H", y, camera.y));
    }
    return QStringLiteral("x='2*floor((W*(0.5+(%1))-w/2)/2)':y='2*floor((H*(0.5+(%2))-h/2)/2)'")
        .arg(x, y);
}

QString normalOverlay(const QString& position, bool gpu)
{
    const auto format = gpu ? QString() : QStringLiteral(":format=yuv420:alpha=straight");
    return (gpu ? QStringLiteral("overlay_cuda=") : QStringLiteral("overlay="))
        + position + QStringLiteral(":eof_action=pass:repeatlast=0") + format;
}

bool fitsCudaFrame(const EditClip& clip)
{
    // A changing overscan changes the frame size. Avoid an unsuccessful
    // CUDA upload pass. Final encoding can still run on NVENC.
    // FFmpeg has a single filter device. OpenCL effects use CPU composition
    // in this pass, independently of hardware encoding.
    if (clip.blend != BlendMode::Normal
        || std::any_of(clip.creativeEffects.cbegin(), clip.creativeEffects.cend(),
                       [](const auto& fx) { return isCameraEffect(fx) || isRadialEffect(fx); }))
        return false;
    const auto scale = clip.keyframes.isEmpty() ? clip.transform.scale : clip.keyframes.first().transform.scale;
    const auto fits = [scale](const ClipTransform& t) {
        return t.rotation == 0.0 && t.scale == scale && scale <= 1.0
            && std::abs(t.x) <= (1.0 - scale) / 2.0 && std::abs(t.y) <= (1.0 - scale) / 2.0;
    };
    if (clip.keyframes.isEmpty())
        return fits(clip.transform);
    return std::all_of(clip.keyframes.cbegin(), clip.keyframes.cend(),
                       [&fits](const TransformKeyframe& key) { return fits(key.transform); });
}

QString blendName(BlendMode mode)
{
    switch (mode) {
    case BlendMode::Multiply: return QStringLiteral("multiply");
    case BlendMode::Screen: return QStringLiteral("screen");
    case BlendMode::Add: return QStringLiteral("addition");
    case BlendMode::Difference: return QStringLiteral("difference");
    default: return QStringLiteral("normal");
    }
}

int studioTargetMbps(const QString& profile)
{
    if (profile == "TikTok Optimized") return 12;
    if (profile == "TikTok Ultra") return 20;
    if (profile == "TikTok Maximum") return 35;
    return 0;
}

// Mirrors Studio v0.4.29 quality_engine.ultra_encode_args for NVENC and
// x264. The bundled LGPL build can fall back to OpenH264 on Windows.
QStringList encoderSettings(qsizetype encoder, const ExportSettings& settings)
{
    const auto quality = QString::number(settings.quality);
    if (!settings.studioEncodeProfile.isEmpty() && !settings.preview && encoder <= 1) {
        const auto& profile = settings.studioEncodeProfile;
        QStringList args;
        if (encoder == 0)
            args = {"-c:v", "h264_nvenc", "-preset", profile == "TikTok Optimized" ? "p6" : "p7",
                "-tune", "hq", "-rc", "vbr", "-multipass", "fullres", "-spatial_aq", "1",
                "-temporal_aq", "1", "-aq-strength", "8", "-rc-lookahead", "32", "-bf", "3",
                "-b_ref_mode", "middle"};
        else
            args = {"-c:v", "libx264", "-preset", "slow", "-bf", "3",
                "-x264-params", "aq-mode=2:rc-lookahead=48"};
        const int mbps = studioTargetMbps(profile);
        if (mbps > 0)
            args += {"-b:v", QString::number(mbps) + "M",
                "-maxrate", QString::number(mbps * 1.5, 'g') + "M",
                "-bufsize", QString::number(mbps * 2) + "M"};
        else if (encoder == 0)
            args += {"-cq", quality, "-b:v", "0"};
        else
            args += {"-crf", quality};
        args += {"-g", QString::number(settings.fps * 2), "-profile:v", "high"};
        return args;
    }
    const int bitrate = qMax(256, qRound(16000.0 * settings.width * settings.height / (1920.0 * 1080)
                * settings.fps / 30.0 * std::exp2((20 - settings.quality) / 12.0)));
    const auto bitRate = QString::number(bitrate) + QStringLiteral("k");
    switch (encoder) {
    case 0: return {"-c:v", "h264_nvenc", "-preset", settings.preview ? "p3" : "p5", "-rc", "constqp", "-qp", quality};
    case 1: return {"-c:v", "libx264", "-preset", "fast", "-crf", quality};
    case 2: {
        QStringList options{"-c:v", "libopenh264", "-profile:v", "high", "-coder", "cabac",
            "-g", QString::number(settings.fps * 2)};
        const int target = settings.preview ? 0 : studioTargetMbps(settings.studioEncodeProfile);
        if (target > 0) {
            // A delivery profile takes precedence over a quantizer bound.
            options += {"-b:v", QString::number(target) + "M", "-maxrate", QString::number(target * 1.5) + "M",
                "-rc_mode", "bitrate"};
        } else {
            options += {"-b:v", bitRate};
            // Rate control alone smears detailed frames during short bursts.
            // Preserve a quality floor on final encodes without forcing
            // high bitrates for cache and preview generation.
            if (!settings.preview) {
                const int ceiling = qBound(10, settings.quality + 4, 51);
                options += {"-qmin", QString::number(qBound(1, settings.quality - 4, 20)),
                    "-qmax", QString::number(ceiling)};
            }
        }
        return options;
    }
    default: return {"-c:v", "h264_mf", "-b:v", bitRate};
    }
}
}

QImage titleRasterPreview(const EditClip& clip, int width, int height, double localMs, int fps)
{
    ExportSettings settings;
    settings.fps = fps;
    settings.width = width;
    settings.height = height;
    return rasterTitle(clip, settings, localMs);
}

QString pausedSpatialGraph(const EditClip& clip, const QSize& source, const QSize& canvas, int fps,
                           qint64 sourceFrame, bool limited709)
{
    // This runs on the paused worker. No file input, device, script,
    // user-supplied filter syntax, temporal history or model is allowed.
    if (!pausedSpatialCandidate(clip, CanvasMode::Fit) || fps <= 0 || fps > 240
        || canvas.isEmpty() || source.isEmpty() || canvas.width() % 2 || canvas.height() % 2
        || canvas.width() > 4096 || canvas.height() > 4096 || qint64(canvas.width()) * canvas.height() > 1920LL * 1080
        || clip.cropLeft < 0 || clip.cropRight < 0 || clip.cropTop < 0 || clip.cropBottom < 0
        || clip.cropLeft + clip.cropRight >= 1 || clip.cropTop + clip.cropBottom >= 1) return {};
    for (const auto value : {clip.transform.scale, clip.transform.x, clip.transform.y, clip.cropLeft, clip.cropRight,
                             clip.cropTop, clip.cropBottom, clip.brightness, clip.contrast, clip.saturation})
        if (!std::isfinite(value) || std::abs(value) > 8.) return {};
    const auto zoomed = sourceZoomTarget(clip, source, canvas, CanvasMode::Fit);
    const bool transformAfterFit = !clip.keyframes.isEmpty() || clip.effect != ClipEffect::None;
    if (!transformAfterFit) {
        sourceFrame = 0;
        if ((clip.transform.scale > 1 && !zoomed.isValid()) || zoomed.width() > 8192 || zoomed.height() > 8192
            || qint64(zoomed.width()) * zoomed.height() > 4096LL * 2160) return {};
    } else {
        // Match the paused layer clock. Reject missing clocks and any
        // curve whose extrema could exceed the static workspace budget.
        const auto fits = [canvas](double scale) {
            const auto w = canvas.width() * scale, h = canvas.height() * scale;
            return w <= 8192 && h <= 8192 && w * h <= 4096LL * 2160;
        };
        if (clip.keyframes.isEmpty()) {
            if (!fits(clip.transform.scale)) return {};
            sourceFrame = 0;
        } else {
            if (sourceFrame < 0 || sourceFrame >= 24LL * 3600 * fps) return {};
            for (const auto& key : clip.keyframes)
                if (!fits(key.transform.scale)) return {};
        }
    }

    ExportSettings settings;
    settings.width = canvas.width();
    settings.height = canvas.height();
    settings.canvas = {settings.width, settings.height, fps};
    settings.fps = fps;
    settings.preview = true;
    const auto crop = staticZoomCrop(clip, source, zoomed, canvas);
    auto filters = inputImageFilters(clip, settings, sourceFrame, false, crop, zoomed, limited709);
    if (transformAfterFit) filters += transformFilters(clip, settings, sourceFrame);
    filters << QStringLiteral("format=yuva420p");
    const auto overlay = normalOverlay(crop.isValid() ? "x=0:y=0" : positionOptions(clip, sourceFrame, fps), false);
    return QStringLiteral("buffer@picture=video_size=%1x%2:pix_fmt=yuv420p:sar=1/1:time_base=1/%3:"
                          "frame_rate=%3/1%8,%4[layer];"
                          "color=c=black:s=%5x%6:r=%3,format=yuv420p[bg];"
                          "[bg][layer]%7,format=rgba,buffersink@display")
        .arg(source.width()).arg(source.height()).arg(fps).arg(filters.join(','))
        .arg(canvas.width()).arg(canvas.height()).arg(overlay).arg(limited709 ? ":colorspace=bt709:range=tv" : "");
}

// Keep the job's scratch directory alive until a cancelled drawing worker
// has left the current raster. No worker dereferences the owning QObject.
struct VideoExport::Scratch final : QTemporaryDir {
    using QTemporaryDir::QTemporaryDir;
    std::atomic_bool stopDrawing = false;
    qsizetype paintedWindow = -1;
};

VideoExport::VideoExport(QObject* parent) : QObject(parent)
{
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    ramWatch.setInterval(250);
    connect(&process, &QProcess::started, this, [this] { ramJob.attach(process.processId()); });
    connect(&ramWatch, &QTimer::timeout, this, [this] {
        if (!isRunning() || !ramFailure.isEmpty()) return;
        auto reason = CazyRam::pressure();
        if (reason.isEmpty() && step == Step::PrepareStudioMotion && motionActivity.isValid()
            && motionActivity.elapsed() >= 300000)
            reason = tr("Motion processing stopped: no new frames for five minutes. Try a lower preview resolution or disable optical flow / vector blur.");
        if (reason.isEmpty()) return;
        ramFailure = reason;
        cancelled = true;
        ramWatch.stop();
        // Close our job to stop its children before they consume more RAM.
        ramJob.close();
        if (step == Step::DrawTitles) cancel();
        else process.kill();
    });
    connect(&process, &QProcess::finished, this, &VideoExport::processFinished);
    connect(&process, &QProcess::readyReadStandardOutput, this, &VideoExport::readOutput);
    connect(&process, &QProcess::readyReadStandardError, this, &VideoExport::readErrors);
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::WriteError && step == Step::PausedFrame && originalSent) {
            // A broken input pipe must not leave the consumer waiting.
            process.kill();
            return;
        }
        if (error != QProcess::FailedToStart)
            return;
        if (step == Step::CheckRubberBand || step == Step::VelocityStretch)
            processFinished(-1, QProcess::CrashExit);
        else
            finish(false, tr("Could not start the media tools. %1").arg(process.errorString()));
    });
}

VideoExport::~VideoExport()
{
    if (temporary) temporary->stopDrawing = true;
    process.disconnect(this);
    ramWatch.stop();
    ramJob.close();
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished();
    }
}

QString VideoExport::ffmpegExecutable() { return findMediaTool(QStringLiteral("ffmpeg")); }
QString VideoExport::ffprobeExecutable() { return findMediaTool(QStringLiteral("ffprobe")); }

QString VideoExport::sourceDisplayFilter(const QJsonObject& stream, QString& error)
{
    error.clear();
    return displayFilter(stream, error);
}

bool VideoExport::samePreviewPictures(const QList<EditClip>& a, const QList<EditClip>& b, bool smooth)
{
    if (a == b) return true;
    const auto pictures = [smooth](const QList<EditClip>& clips) {
        // Do not strip audio before joining. An intervening audio item or
        // a gain change on one half can stop two splits sharing a clock.
        QList<EditClip> spans;
        spans.reserve(clips.size());
        for (auto clip : clips) {
            if (smooth) {
                clip.rifeInterpolation = false;
                clip.velocityShutter = 0;
            }
            clip.creativeEffects.removeIf([](const CreativeEffect& fx) { return !fx.enabled; });
            if (spans.isEmpty() || !joinUnchangedSplit(spans.last(), clip))
                spans.append(std::move(clip));
        }
        spans.removeIf([](const EditClip& clip) { return clip.track < 0; });
        for (auto& span : spans) {
            // Beat analysis and confirmed impact markers guide later edits.
            // Ignore them only after split reconstruction: annotations on
            // one side alone can change which source clock the render uses.
            span.music = {};
            span.gameplayMarkers.clear();
            span.audioLink.clear();
            span.audioUnlinked = false;
            span.volume = 1.;
            span.pan = 0.;
            span.audioGainKeys.clear();
            span.audioFadeInMs = span.audioFadeOutMs = 0;
            span.audioInFade = span.audioOutFade = {};
        }
        return spans;
    };
    return pictures(a) == pictures(b);
}

bool VideoExport::samePreviewSound(const QList<EditClip>& a, const QList<EditClip>& b)
{
    if (a == b) return true;
    const auto mix = [](const QList<EditClip>& clips) {
        QList<EditClip> spans;
        for (auto clip : clips) {
            // Mirror startReview before joining split audio handles.
            clip.velocityShutter = 0;
            clip.rifeInterpolation = false;
            clip.creativeEffects.removeIf([](const CreativeEffect& fx) { return !fx.enabled; });
            if (spans.isEmpty() || !joinUnchangedSplit(spans.last(), clip))
                spans.append(std::move(clip));
        }
        // Only the timing and audible properties survive. Keep the order
        // and silent neighbours because a split may borrow an audio handle.
        for (auto& s : spans) {
            EditClip t;
            t.path = s.path;
            t.startMs = s.startMs;
            t.endMs = s.endMs;
            t.sourceDurationMs = s.sourceDurationMs;
            t.timelineStartMs = s.timelineStartMs;
            t.sampleOffsetMs = s.sampleOffsetMs;
            t.speed = s.speed;
            t.velocity = s.velocity;
            // FFmpeg decodes the same history before trimming both streams.
            // On a non-zero window, a different preroll can affect a
            // resampler or the beginning of a pitch-preserved span.
            if (s.builtInAudioEnabled()) {
                t.motionBlurFrames = s.motionBlurFrames;
                t.motionInterpolation = s.motionInterpolation;
            }
            t.track = s.track;
            t.audioLink = s.audioLink;
            t.audioUnlinked = s.audioUnlinked;
            t.pan = s.pan;
            t.volume = s.volume;
            t.audioInFade = s.audioInFade;
            t.audioOutFade = s.audioOutFade;
            t.audioFadeInMs = s.audioFadeInMs;
            t.audioFadeOutMs = s.audioFadeOutMs;
            t.audioGainKeys = s.audioGainKeys;
            s = std::move(t);
        }
        return spans;
    };
    return mix(a) == mix(b);
}

void VideoExport::startReview(const QList<EditClip>& clips, ExportSettings options, ReviewTrack track,
                              const std::shared_ptr<ReviewBuffer>& buffer)
{
    if (isRunning()) return;
    const bool video = track == ReviewTrack::Picture;
    if (!buffer || !options.absoluteRange || options.rangeDurationMs <= 0
        || options.rangeDurationMs > (video ? 12000 : 60000)
        || options.width > 1280 || options.height > 1280 || options.fps > 60) {
        emit finished(false, tr("This range needs a rendered preview."));
        return;
    }
    options.preview = options.timelinePlayback = options.blendPreviewMotion = true;
    options.preferHardware = false;
    options.studioFx = {};
    options.studioMotion = {};
    options.studioEncodeProfile.clear();
    auto draft = clips;
    for (auto& clip : draft) {
        clip.velocityShutter = 0;
        clip.rifeInterpolation = false;
    }
    review = buffer;
    *review = {};
    begin(draft, {}, options, video ? Output::ReviewPicture : Output::ReviewSound);
    if (!isRunning()) review.reset();
}

bool VideoExport::isAvailable()
{
    return !ffmpegExecutable().isEmpty() && !ffprobeExecutable().isEmpty();
}

bool VideoExport::isRunning() const { return step != Step::Idle; }

void VideoExport::start(const QList<EditClip>& input, const QString& target, bool preferHardware)
{
    ExportSettings defaults;
    defaults.preferHardware = preferHardware;
    start(input, target, defaults);
}

qint64 VideoExport::frameAt(qint64 milliseconds) const
{
    return EditFrameGrid{settings.fps}.index(milliseconds);
}

void VideoExport::start(const QList<EditClip>& input, const QString& target, const ExportSettings& options)
{
    begin(input, target, options, Output::Movie);
}

void VideoExport::startPreviewRemix(const QList<EditClip>& input, const QString& target,
                                    const ExportSettings& options, const QString& cachedVideo)
{
    if (isRunning()) return;
    const QFileInfo source(cachedVideo), output(target);
    if (!source.isFile() || !source.isReadable() || source.size() <= 0
        || source.suffix().compare("mp4", Qt::CaseInsensitive) || output.exists() || output.isSymLink()) {
        emit finished(false, tr("The preview needs a readable cached MP4 and a new destination."));
        return;
    }
    begin(input, target, options, Output::Movie, {}, source.absoluteFilePath());
}

void VideoExport::startPausedFrame(const QList<EditClip>& input, const ExportSettings& options,
                                   PausedFrames originals)
{
    auto view = options;
    // One sample at the caller's clock, even at 240 fps. Avoid initializing
    // CUDA/NVENC for a single picture. Authored GPU effects still run.
    view.rangeDurationMs = 1;
    view.absoluteRange = false;
    view.preferHardware = false;
    view.studioEncodeProfile.clear();
    begin(input, {}, view, Output::PausedFrame, std::move(originals));
}

void VideoExport::startEffectInput(const EditClip& source, int beforeLayer, qint64 localMs, const ProjectCanvas& canvas)
{
    if (isRunning()) return;
    inputImage = {};
    pausedImage = {};
    if (beforeLayer < 0 || beforeLayer > source.creativeEffects.size() || source.track < 0
        || canvas.width < 16 || canvas.height < 16 || canvas.fps < 1 || canvas.fps > 240
        || source.timelineStartMs < 0 || source.timelineStartMs > EditProject::maxTimelineMs
        || localMs < 0 || localMs > EditProject::maxTimelineMs) {
        emit finished(false, tr("Choose a valid video layer and clip time to set the effect center."));
        return;
    }
    EditClip clip = source;
    clip.track = 0;
    clip.volume = 0;
    clip.transitionStyle.clear();
    clip.transitionMs = clip.transitionOffsetMs = 0;
    // Transform blur is a post-effect operation, even when the camera layer
    // that requested it lies after the layer currently being positioned.
    if (clip.keyframes.size() > 1 || std::any_of(clip.creativeEffects.cbegin(), clip.creativeEffects.cend(),
        [](const auto& effect) { return effect.enabled && isCameraEffect(effect); }))
        clip.motionBlurFrames = 1;
    clip.creativeEffects.resize(beforeLayer);
    const auto factor = qMin(1., 960. / qMax(canvas.width, canvas.height));
    const auto size = [factor](int n) { return qMax(16, 2 * qRound(n * factor / 2)); };
    ExportSettings view{size(canvas.width), size(canvas.height), canvas.fps, 16, false};
    view.canvas = canvas;
    if (view.canvas.mode == CanvasMode::Blurred) view.canvas.mode = CanvasMode::Fit;
    view.preview = true;
    view.rangeStartMs = clip.timelineStartMs + localMs;
    view.rangeDurationMs = 1; // one output sample even at 240 fps
    begin({clip}, {}, view, Output::EffectInput);
}

void VideoExport::begin(const QList<EditClip>& input, const QString& target, const ExportSettings& options, Output mode,
                        PausedFrames originals, const QString& cachedVideo)
{
    if (isRunning())
        return;
    if (mode != Output::ReviewSound && mode != Output::ReviewPicture) review.reset();
    remixSource = {};
    if (!cachedVideo.isEmpty()) {
        remixSource = PreviewFileStamp::read(QFileInfo(cachedVideo));
        if (!remixSource.intact()) {
            emit finished(false, tr("The cached picture is no longer available."));
            return;
        }
    }
    outputMode = mode;
    originalSent = false;
    inputImage = {};
    pausedImage = {};
    pausedBytes = 0;
    pausedSources.clear();
    ramFailure.clear();
    motionPrepared = false;
    motionProgress = -1;
    motionActivity.invalidate();
    const auto pressure = CazyRam::pressure();
    if (!pressure.isEmpty()) {
        emit finished(false, pressure);
        return;
    }
    if (input.isEmpty() || (target.isEmpty() && mode == Output::Movie)) {
        emit finished(false, tr("Add at least one clip and choose an MP4 destination."));
        return;
    }
    if (options.width < 16 || options.height < 16 || options.width > 7680 || options.height > 4320
        || options.width % 2 != 0 || options.height % 2 != 0 || options.fps < 1 || options.fps > 240
        || options.quality < 0 || options.quality > 51 || options.rangeStartMs < 0 || options.rangeDurationMs < 0
        || !std::isfinite(options.masterVolume) || options.masterVolume < 0.0 || options.masterVolume > 2.0) {
        emit finished(false, tr("The output dimensions, frame rate, quality, or render range are invalid."));
        return;
    }

    if (!options.studioEncodeProfile.isEmpty() && !options.preview) {
        const auto& profile = options.studioEncodeProfile;
        if (!QStringList{"High", "Balanced", "Smaller File", "TikTok Optimized", "TikTok Ultra",
                "TikTok Maximum"}.contains(profile)
            || (studioTargetMbps(profile) && (options.width != 1080 || options.height != 1920 || options.fps != 60))) {
            emit finished(false, tr("Studio TikTok profiles require 1080 × 1920 at 60 FPS."));
            return;
        }
    }
    ffmpeg = ffmpegExecutable();
    ffprobe = ffprobeExecutable();
    if (ffmpeg.isEmpty() || ffprobe.isEmpty()) {
        emit finished(false, tr("The Cazy AI export tools could not be found."));
        return;
    }
    settings = options;
    if (!validStudioFx(settings.studioFx) || !validStudioMotion(settings.studioMotion)) {
        emit finished(false, tr("The Studio Visual FX or Vector Motion settings are invalid."));
        return;
    }
    studioFxGraph.clear();
    studioFxFFmpeg.clear();
    rubberBand.clear();
    stretchTool = StretchTool::Unchecked;

    const QFileInfo output(target);
    const auto canonicalTarget = output.canonicalFilePath();
    const auto storage = cazyStorageConfig();
    QHash<QString, QString> resolvedSources;
    QList<EditClip> samplingClips;
    samplingClips.reserve(input.size());
    qint64 sequenceEnd = 0;
    qint64 durationMs = 0;
    for (auto clip : input) {
        // Filter the render copy once, before GPU selection or split
        // reconstruction. Disabled passes need no provider or conversion.
        clip.creativeEffects.removeIf([](const CreativeEffect& fx) { return !fx.enabled; });
        const bool validTiming = clip.startMs >= 0 && clip.endMs > clip.startMs && clip.timelineStartMs >= 0
            && std::isfinite(clip.speed) && clip.speed >= 0.10 && clip.speed <= 4.0;
        if (!validTiming || !validVelocityKeys(clip.velocity) || clip.durationMs() <= 0
            || clip.sampleOffsetMs < -EditProject::maxTimelineMs || clip.sampleOffsetMs > EditProject::maxTimelineMs
            || (clip.sampleOffsetMs && clip.isTitle())
            || clip.velocityShutter < 0 || clip.velocityShutter > 360
            || (clip.rifeInterpolation && !clip.motionInterpolation)
            || ((clip.motionInterpolation || clip.velocityShutter) && (clip.isTitle() || clip.track < 0))
            || (clip.isTitle() && !clip.velocity.isEmpty()) || clip.timelineStartMs > std::numeric_limits<qint64>::max() / 100000
            || clip.endMs > std::numeric_limits<qint64>::max() / 100000) {
            emit finished(false, tr("A timeline clip has an invalid placement, trim, or speed."));
            return;
        }
        // Stills and rolling review windows have no destination to protect.
        // Resolve only their contributing layers, after reconstructing the split clock.
        if (mode != Output::PausedFrame && mode != Output::ReviewPicture && mode != Output::ReviewSound
            && !clip.isTitle() && !resolvedSources.contains(clip.path)) {
            const auto resolved = resolveCazyAsset(clip.path, storage);
            resolvedSources.insert(clip.path, resolved);
#ifdef Q_OS_WIN
            constexpr auto pathCase = Qt::CaseInsensitive;
#else
            constexpr auto pathCase = Qt::CaseSensitive;
#endif
            if (!canonicalTarget.isEmpty() && (canonicalTarget.compare(QFileInfo(clip.path).canonicalFilePath(), pathCase) == 0
                || canonicalTarget.compare(QFileInfo(resolved).canonicalFilePath(), pathCase) == 0)) {
                emit finished(false, tr("Choose a separate MP4 destination to preserve the original media."));
                return;
            }
        }
        // Reconstruct before cropping so an excerpt starting on the right
        // fragment retains the same phase as a full-sequence render.
        if (samplingClips.isEmpty() || !joinUnchangedSplit(samplingClips.last(), clip))
            samplingClips.append(clip);
        const auto& span = samplingClips.constLast();
        sequenceEnd = qMax(sequenceEnd, qMax(frameAt(span.timelineStartMs) + 1, frameAt(span.timelineEndMs())));
        durationMs = qMax(durationMs, span.timelineEndMs());
    }

    constexpr qint64 limit = std::numeric_limits<qint64>::max() / 100000;
    const auto requestedStart = frameAt(qMin(options.rangeStartMs, limit));
    if (mode == Output::Movie && (!options.preview || options.absoluteRange) && options.rangeStartMs >= durationMs) {
        emit finished(false, tr("The requested export starts at or past the end of the timeline."));
        return;
    }
    const auto windowStart = qMin(sequenceEnd - 1, requestedStart);
    if (options.absoluteRange) {
        // Match the same frames as [in, out) in a full render. Rounding the
        // duration independently can leak the next shot or lose a picture.
        // At the physical end use the same forced final picture as the
        // complete timeline, even for a single sub-frame source clip.
        const auto end = options.rangeDurationMs >= durationMs - options.rangeStartMs
            ? sequenceEnd : frameAt(options.rangeStartMs + options.rangeDurationMs);
        if (end <= requestedStart) {
            emit finished(false, tr("No complete frame falls in this range. Widen the selection or raise the output frame rate."));
            return;
        }
        totalFrames = end - requestedStart;
    } else {
        totalFrames = options.rangeDurationMs == 0 ? sequenceEnd - windowStart
            : qMin(sequenceEnd - windowStart, qMax<qint64>(1, frameAt(qMin(options.rangeDurationMs, limit))));
    }
    const auto windowEnd = windowStart + totalFrames;
    layers.clear();
    for (qsizetype i = 0; i < samplingClips.size(); ++i) {
        const auto& clip = samplingClips.at(i);
        const auto first = frameAt(clip.timelineStartMs);
        const auto last = qMax(first + 1, frameAt(clip.timelineEndMs()));
        const auto visibleStart = qMax(first, windowStart);
        const auto visibleEnd = qMin(last, windowEnd);
        // Audio looks ahead farther than pictures. A linked or muted movie
        // later in the edit must not prevent playback of this sound window.
        if (visibleEnd <= visibleStart || (pictureOnly() && clip.track < 0)
            || (mode == Output::ReviewSound && !settings.reviewUsesSound(clip)))
            continue;
        // Camera passes bypass the color stack and a cropped range may
        // start after the overlap. Validate every participating clip here.
        if (!validLibraryTransition(clip)) {
            emit finished(false, tr("The clip contains an unsupported transition."));
            return;
        }
        if (clip.creativeEffects.size() > 32
            || !std::all_of(clip.creativeEffects.cbegin(), clip.creativeEffects.cend(), validCreativeEffect)) {
            emit finished(false, tr("The clip contains an invalid creative effect."));
            return;
        }
        auto copy = clip;
        if (!clip.isTitle()) {
            if (!resolvedSources.contains(clip.path))
                resolvedSources.insert(clip.path, resolveCazyAsset(clip.path, storage));
            const QFileInfo source(resolvedSources.value(clip.path, clip.path));
            if (!source.isFile() || !source.isReadable()) {
                emit finished(false, tr("Could not read media: %1").arg(source.fileName()));
                return;
            }
            copy.path = source.absoluteFilePath();
        }
        std::stable_sort(copy.keyframes.begin(), copy.keyframes.end(),
                         [](const TransformKeyframe& a, const TransformKeyframe& b) { return a.timeMs < b.timeMs; });
        const auto sourceFrame = visibleStart - first;
        const auto preroll = frameHistory(copy, sourceFrame, settings.fps);
        layers.append({std::move(copy), visibleStart - windowStart, visibleEnd - visibleStart, sourceFrame, preroll});
        if (visibleEnd == last && i + 1 < samplingClips.size())
            layers.last().audioHandleMs = splitAudioHandle(clip, samplingClips.at(i + 1), settings.fps);
    }
    std::stable_sort(layers.begin(), layers.end(),
                     [](const Layer& a, const Layer& b) { return a.clip.track < b.clip.track; });

    const auto scratch = cazyTempDirectory();
    const auto base = scratch.isEmpty() ? (mode == Output::Movie ? output.dir() : QDir::temp()) : QDir(scratch);
    temporary = std::make_shared<Scratch>((remixing() ? output.dir() : base).filePath(".CazyAI-export-XXXXXX"));
    delivery.reset();
    if (!temporary->isValid()) {
        finish(false, tr("Could not create a temporary folder in the export location."));
        return;
    }
    destination = mode == Output::Movie ? output.absoluteFilePath() : QString();
    probeIndex = 0;
    velocityIndex = 0;
    renderIndex = 0;
    encoderIndex = settings.preferHardware ? 0 : 1;
    gpuEnabled = settings.preferHardware && !remixing();
    cancelled = false;
    pausedOriginals = std::move(originals);
    process.setWorkingDirectory(temporary->path());
    planRenderWindows();
    // A transition can partition the picture without interrupting a
    // continuous soundtrack. Only real audio inputs count towards its cap.
    if (outputMode != Output::ReviewSound) boundGpuWindows();
    if (remixing()) {
        // Never recreate a picture or splice independent audio clocks here.
        // Reject incomplete and mismatched files before preparing ramp audio.
        if (windows.size() != 1) {
            finish(false, tr("This preview requires multiple render windows."));
            return;
        }
        launch(Step::ProbeRemix, ffprobe, {"-v", "error", "-protocol_whitelist", "file",
            "-select_streams", "v", "-count_packets", "-show_entries",
            "stream=codec_name,width,height,start_pts,avg_frame_rate,nb_frames,nb_read_packets:stream_disposition=attached_pic",
            "-of", "json", "-i", remixSource.path});
        return;
    }
    if (activeStudioFx(settings.studioFx)) {
        studioFxFFmpeg = studioCompatibilityFFmpeg();
        if (studioFxFFmpeg.isEmpty()) {
            finish(false, tr("Studio Visual FX needs FFmpeg 7.1. Open Quality Lab → Advanced → Media tools to install it."));
            return;
        }
        const auto python = studioPython();
        if (python.isEmpty()) {
            finish(false, tr("Studio Visual FX needs Python. Install Python 3.11 or newer with Add to PATH enabled, "
                             "or repair the Vector Motion runtime. Restart CAI afterward."));
            return;
        }
        for (const auto* file : {"engine.py", "quality_engine.py", "install_ai_addons.py", "studio_fx_worker.py"}) {
            if (!QFile::copy(QString(":/quality-lab/") + file, temporary->filePath(file))) {
                finish(false, tr("Could not prepare the Studio Visual FX worker."));
                return;
            }
        }
        const auto data = QJsonDocument(settings.studioFx).toJson(QJsonDocument::Compact);
        QFile request(temporary->filePath("studio-fx.json"));
        if (!request.open(QIODevice::WriteOnly) || request.write(data) != data.size() || !request.flush()) {
            finish(false, tr("Could not write the Studio Visual FX settings."));
            return;
        }
        request.close();
        launch(Step::PrepareStudioFx, python, {"-B", "studio_fx_worker.py", studioFxFFmpeg});
        return;
    }
    probeNext();
}

void VideoExport::cancel()
{
    if (!isRunning())
        return;
    cancelled = true;
    if (step == Step::DrawTitles) {
        // A queued raster may be waiting behind unrelated analysis work.
        // Acknowledge on the next GUI turn, leaving the old scratch folder
        // owned by the detached job. Never cancel a replacement export.
        if (!temporary->stopDrawing.exchange(true)) {
            QTimer::singleShot(0, this, [this, scratch = temporary] {
                if (temporary == scratch && step == Step::DrawTitles)
                    finish(false, ramFailure.isEmpty() ? tr("Export cancelled.") : ramFailure);
            });
        }
        return;
    }
    if (step == Step::PrepareStudioMotion && process.state() == QProcess::Running) {
        const auto pid = process.processId();
        QFile marker(temporary->filePath("studio-motion.cancel"));
        if (marker.open(QIODevice::WriteOnly)) {
            marker.close();
            QTimer::singleShot(3000, this, [this, pid] {
                if (step == Step::PrepareStudioMotion && cancelled && process.processId() == pid)
                    process.kill();
            });
            return;
        }
    }
    process.kill();
}

void VideoExport::planRenderWindows()
{
    windows.clear();
    // Reserve command-line space for FFmpeg options and leave headroom for decoder resources.
    // The filtergraph itself is passed in a file.
    constexpr qsizetype inputBudget = 12000;
    const auto cost = [this](const Layer& layer) {
        const auto base = qMax<qsizetype>(500, layer.clip.path.size() + 180);
        // Each non-normal layer creates several full-frame intermediate streams.
        // Limit how many a preview filter graph carries across the entire window.
        return settings.preview && outputMode != Output::ReviewSound && layer.clip.track >= 0 && layer.clip.blend != BlendMode::Normal
            ? 5 * base : base;
    };
    if (std::accumulate(layers.cbegin(), layers.cend(), qsizetype(0),
                        [&cost](qsizetype total, const Layer& layer) { return total + cost(layer); }) <= inputBudget) {
        windows.append({0, totalFrames});
        return;
    }
    QList<qsizetype> order;
    order.reserve(layers.size());
    for (qsizetype i = 0; i < layers.size(); ++i)
        order.append(i);
    std::stable_sort(order.begin(), order.end(), [this](qsizetype a, qsizetype b) {
        return layers[a].firstFrame < layers[b].firstFrame;
    });
    qsizetype next = 0;
    for (qint64 start = 0; start < totalFrames;) {
        qsizetype used = 0;
        for (qsizetype i = 0; i < next; ++i) {
            const auto& layer = layers[order[i]];
            if (layer.firstFrame + layer.frames > start)
                used += cost(layer);
        }
        qint64 end = totalFrames;
        while (next < order.size()) {
            const auto event = layers[order[next]].firstFrame;
            auto last = next;
            qsizetype added = 0;
            while (last < order.size() && layers[order[last]].firstFrame == event)
                added += cost(layers[order[last++]]);
            if (event > start && used + added > inputBudget) {
                end = event;
                break;
            }
            used += added;
            next = last;
        }
        windows.append({start, end - start});
        start = end;
    }
}

void VideoExport::probeNext()
{
    while (probeIndex < layers.size()) {
        const auto& clip = layers[probeIndex].clip;
        if (audioOnly() && (!clip.builtInAudioEnabled() || settings.masterVolume <= 0
                || clip.volume <= 0 || settings.trackVolumes.value(clip.track, 1) <= 0)) {
            ++probeIndex;
            continue;
        }
        if (!clip.isTitle() && !streamCache.contains(clip.path)) {
            if (outputMode == Output::PausedFrame || review) {
                const auto stamp = PreviewFileStamp::read(QFileInfo(clip.path));
                pausedSources.insert(clip.path, stamp);
                if (auto* found = pausedProbes.object(clip.path); found && found->source == stamp) {
                    streamCache.insert(clip.path, found->streams);
                    ++probeIndex;
                    continue;
                }
            }
            launch(Step::Probe, ffprobe, {"-v", "error", "-protocol_whitelist", "file",
                "-show_entries", "stream=index,codec_type,width,height,sample_aspect_ratio,channels,time_base,"
                "has_b_frames,r_frame_rate,avg_frame_rate,pix_fmt,color_space,color_transfer,"
                "color_primaries,color_range,codec_tag_string:stream_side_data=side_data_type:stream_disposition=attached_pic:format=format_name",
                "-of", "json", "-i", clip.path});
            return;
        }
        ++probeIndex;
    }
    if (audioOnly()) {
        prepareVelocityAudio();
        return;
    }
    for (const auto& layer : std::as_const(layers)) {
        const auto& clip = layer.clip;
        if (clip.track < 0 || clip.isTitle()) continue;
        const auto streams = streamCache.value(clip.path);
        if (!streams.displayError.isEmpty()) {
            finish(false, QFileInfo(clip.path).fileName() + ": " + streams.displayError);
            return;
        }
        if (clip.rifeInterpolation && !streams.displayFilter.isEmpty()) {
            finish(false, tr("RIFE requires an SDR source. Choose Optical flow or export the HDR clip as SDR first."));
            return;
        }
    }
    if (convertsHdr())
        emit stageChanged(tr("Converting PQ / HLG to SDR BT.709 with a static tone curve"));
    prepareVelocityAudio();
}

bool VideoExport::convertsHdr() const
{
    return std::any_of(layers.cbegin(), layers.cend(), [this](const Layer& layer) {
        return layer.clip.track >= 0 && !layer.clip.isTitle() && !streamCache.value(layer.clip.path).displayFilter.isEmpty();
    });
}

// Only review transports can reuse dry, pitch-corrected sound. The
// millisecond bounds include any split handle and stretcher padding.
// Gain, pan, FX, local sample trim and master limiting are always rebuilt.
VideoExport::StretchKey VideoExport::stretchKey(const Layer& layer) const
{
    const auto& clip = layer.clip;
    const auto span = stretchSpan(clip, layer.sourceFrame, layer.frames, layer.prerollFrames,
                                  settings.fps, layer.audioHandleMs);
    return {pausedSources.value(clip.path), PreviewFileStamp::read(QFileInfo(ffmpeg)),
        PreviewFileStamp::read(QFileInfo(rubberBand)), clip.startMs, span.firstMs, span.lastMs,
        streamCache.value(clip.path).audio, clip.speed, clip.velocity};
}

void VideoExport::clearReviewCache()
{
    stretched.clear();
    memoBytes = 0;
}

bool VideoExport::restoreStretch(Layer& layer)
{
    if (stretched.isEmpty()) return false;
    const auto key = stretchKey(layer);
    if (!key.source.intact() || !key.decoder.intact() || !key.stretcher.intact()) return false;
    for (qsizetype i = 0; i < stretched.size(); ++i) {
        const auto& entry = stretched.at(i);
        if (entry.key != key) continue;
        const auto name = QString("velocity-audio-%1.wav").arg(velocityIndex);
        QFile output(temporary->filePath(name));
        if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
        if (output.write(entry.wave) != entry.wave.size() || !output.flush()) {
            output.remove();
            return false;
        }
        layer.stereoSourceStartMs = key.first;
        layer.velocityAudio = name;
        stretched.move(i, 0);
        ++reusedAudio;
        return true;
    }
    return false;
}

void VideoExport::rememberStretch(const Layer& layer)
{
    constexpr qsizetype budget = 48 * 1024 * 1024;
    QFile file(temporary->filePath(layer.velocityAudio));
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 44 || file.size() > budget / 3) return;
    auto key = stretchKey(layer);
    if (!key.source.intact() || !key.decoder.intact() || !key.stretcher.intact()) return;
    auto wave = file.readAll();
    if (wave.size() != file.size() || (!wave.startsWith("RIFF") && !wave.startsWith("RF64"))) return;
    while (!stretched.isEmpty() && (stretched.size() >= 24 || memoBytes + wave.size() > budget))
        memoBytes -= stretched.takeLast().wave.size();
    memoBytes += wave.size();
    stretched.prepend({std::move(key), std::move(wave)});
}

void VideoExport::prepareVelocityAudio()
{
    while (velocityIndex < layers.size()) {
        auto& layer = layers[velocityIndex];
        const auto& clip = layer.clip;
        const auto streams = streamCache.value(clip.path);
        if (!audioOnly() && (clip.motionInterpolation || clip.velocityShutter) && (streams.video < 0 || streams.still)) {
            finish(false, tr("Motion interpolation and vector shutter require moving video."));
            return;
        }
        if (pictureOnly()) {
            // Even a one-frame ramp could otherwise decode and stretch
            // the entire source clip's audio before rendering its picture.
            ++velocityIndex;
            continue;
        }
        const bool audible = settings.masterVolume > 0 && streams.audio >= 0 && clip.builtInAudioEnabled() && clip.volume > 0
            && settings.trackVolumes.value(clip.track, 1) > 0;
        const bool ramp = !clip.velocity.isEmpty();
        const bool needsStretch = audible && (ramp || clip.speed < .5);
        if (needsStretch && stretchTool == StretchTool::Unchecked) {
            const auto managed = QDir(cazyStorageConfig().primary).filePath("Dependencies/RubberBand/rubberband.exe");
            rubberBand = QDir::isAbsolutePath(managed) && QFileInfo(managed).isFile()
                ? managed : QStandardPaths::findExecutable("rubberband");
            if (!rubberBand.isEmpty()) {
                launch(Step::CheckRubberBand, rubberBand, {"--version"});
                const auto pid = process.processId();
                QTimer::singleShot(5000, this, [this, pid] {
                    if (step == Step::CheckRubberBand && process.processId() == pid)
                        process.kill();
                });
                return;
            }
            stretchTool = StretchTool::Missing;
        }
        const bool stretch = needsStretch && (stretchTool == StretchTool::Version400 || stretchTool == StretchTool::Portable);
        if (needsStretch && !stretch) {
            const auto problem = stretchTool == StretchTool::Missing
                ? tr("Rubber Band is missing.") : tr("Rubber Band version 3 or newer is required.");
            if (ramp) {
                finish(false, problem + tr(" Install Rubber Band or mute the source audio for a visual-only ramp."));
                return;
            }
            if (layer.stereoAudio.isEmpty()) {
                const auto message = problem + tr(" Using FFmpeg atempo for slow audio. Timing may be less precise.");
                qWarning().noquote() << message;
                emit stageChanged(message);
            }
        }
        const auto span = stretchSpan(clip, layer.sourceFrame, layer.frames, layer.prerollFrames,
                                      settings.fps, layer.audioHandleMs);
        if (outputMode == Output::ReviewSound && stretch && layer.stereoAudio.isEmpty()
            && restoreStretch(layer)) {
            ++velocityIndex;
            continue;
        }
        // Repeated seeks in a coarse container timebase can shift a mono
        // waveform by several samples across a segment boundary. Decode the
        // visible source span once if this clip actually crosses a boundary.
        // Speed ramps already have a continuous PCM pass.
        bool splitMono = false;
        if (streams.audioChannels == 1 && clip.velocity.isEmpty() && windows.size() > 1) {
            const auto next = std::upper_bound(windows.cbegin(), windows.cend(), layer.firstFrame,
                [](qint64 frame, const RenderWindow& window) { return frame < window.firstFrame; });
            splitMono = next != windows.cend() && next->firstFrame < layer.firstFrame + layer.frames;
        }
        // AAC can change its speaker labels mid-stream while retaining two
        // channels. Canonicalize by channel index in a simple, continuous PCM
        // pass before the time-based mixing graph. Remapping inside that graph
        // alone would let FFmpeg reinitialize its clocks and duplicate audio.
        if ((streams.audioChannels == 2 || splitMono) && audible && layer.stereoAudio.isEmpty()) {
            const auto localStart = localAtFrame(clip, layer.sourceFrame - layer.prerollFrames, settings.fps);
            const auto localEnd = localAtFrame(clip, layer.sourceFrame + layer.frames + 1, settings.fps);
            layer.stereoSourceStartMs = stretch ? span.firstMs
                : qMax(0LL, qint64(std::floor(clip.sourceForLocalTime(localStart))));
            if (!stretch && streams.coarseAudio)
                layer.stereoSourceStartMs -= layer.stereoSourceStartMs % 1000;
            const qint64 sourceEnd = stretch ? span.lastMs
                : qMin(clip.endMs, qint64(std::ceil(clip.sourceForLocalTime(localEnd)))) + layer.audioHandleMs;
            layer.stereoAudio = QString("pcm-source-%1.wav").arg(velocityIndex);
            emit stageChanged(splitMono ? tr("Preparing continuous mono audio") : tr("Preparing continuous stereo audio"));
            launch(Step::NormalizeStereo, ffmpeg, {"-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                "-ss", number(layer.stereoSourceStartMs / 1000.0), "-protocol_whitelist", "file", "-i", clip.path,
                "-map", QString("0:%1").arg(streams.audio), "-vn",
                "-af", splitMono ? "aresample=48000" : "channelmap=map=0-FL|1-FR:channel_layout=stereo,aresample=48000",
                "-t", number((sourceEnd - layer.stereoSourceStartMs) / 1000.0),
                "-c:a", "pcm_f32le", "-rf64", "auto", layer.stereoAudio});
            return;
        }
        if (stretch) {
            if (ramp) {
                auto audioClip = clip;
                audioClip.endMs = span.lastMs;
                const auto map = stretchMap(audioClip, stretchTool == StretchTool::Version400);
                QFile file(temporary->filePath("velocity-map.txt"));
                if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
                    || file.write(map) != map.size() || !file.flush()) {
                    finish(false, tr("Could not write the velocity audio sample map."));
                    return;
                }
            }
            const auto sourceSamples = (span.lastMs - span.firstMs) * (sampleRate / 1000);
            layer.stereoSourceStartMs = span.firstMs;
            layer.velocityAudio = QString("velocity-audio-%1.wav").arg(velocityIndex);
            emit stageChanged(tr("Aligning pitch-preserved audio with Rubber Band"));
            launch(Step::VelocityDecode, ffmpeg, {"-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                "-ss", number(layer.stereoAudio.isEmpty() ? span.firstMs / 1000.0 : 0),
                "-protocol_whitelist", "file", "-i", layer.stereoAudio.isEmpty() ? clip.path : layer.stereoAudio,
                "-map", layer.stereoAudio.isEmpty() ? QString("0:%1").arg(streams.audio) : QString("0:a:0"), "-af",
                QString("aresample=48000:async=1000:first_pts=0,apad,atrim=end_sample=%1").arg(sourceSamples),
                "-ar", "48000", "-ac", "2", "-c:a", "pcm_s24le", "velocity-input.wav"});
            return;
        }
        ++velocityIndex;
    }
    if (audioOnly()) {
        render();
        return;
    }
    if (activeStudioMotion(settings.studioMotion) || std::any_of(layers.cbegin(), layers.cend(),
        [](const Layer& layer) { return layer.clip.velocityShutter > 0 || layer.clip.rifeInterpolation; })) {
        prepareStudioMotion();
        return;
    }
    render();
}

void VideoExport::prepareStudioMotion()
{
    QJsonArray jobs;
    QString rife;
    for (auto& layer : layers) {
        const auto& clip = layer.clip;
        const auto streams = streamCache.value(clip.path);
        if (clip.track < 0 || clip.isTitle() || streams.still || streams.video < 0
            || (!clip.rifeInterpolation && !clip.velocityShutter && !activeStudioMotion(settings.studioMotion)))
            continue;
        if (streams.width <= 0 || streams.height <= 0) {
            finish(false, tr("Motion processing requires the source frame size."));
            return;
        }
        const auto history = qMin(layer.sourceFrame, qMax<qint64>(1, layer.prerollFrames));
        layer.motionStartFrame = layer.sourceFrame - history;
        layer.motionPath = QString("studio-motion-%1.mkv").arg(jobs.size());
        const bool retimeFirst = !clip.velocity.isEmpty() || clip.motionInterpolation;
        auto width = streams.width;
        auto height = streams.height;
        if (retimeFirst) {
            const auto size = motionProcessingSize(width, height, settings);
            width = size.width();
            height = size.height();
        } else if (settings.preview) {
            const auto scale = qMin(1.0, qMax(settings.width, settings.height) / double(qMax(width, height)));
            width = qMax(16, qRound(width * scale));
            height = qMax(16, qRound(height * scale));
        }
        QJsonObject job{{"path", clip.path}, {"speed", clip.speed}, {"retimeStream", streams.video},
            {"width", width}, {"height", height}, {"frames", history + layer.frames}, {"output", layer.motionPath}};
        if (clip.velocityShutter) {
            auto motion = activeStudioMotion(settings.studioMotion) ? settings.studioMotion
                : studioMotionPresets().value("Smooth").toObject();
            motion.insert("enabled", true);
            motion.insert("shutter", clip.velocityShutter);
            job.insert("motion", motion);
        }
        if (clip.rifeInterpolation) {
            if (rife.isEmpty()) rife = studioRifeExecutable();
            if (rife.isEmpty()) {
                finish(false, tr("Install RIFE v4.6 in Quality Lab, or select Optical flow in Speed ramp."));
                return;
            }
            // Pass at most 24 source-time knots. Serializing millions of
            // per-frame timestamps here would block the editor and Cancel.
            QJsonArray knots;
            for (const auto& key : clip.velocity)
                knots.append(QJsonArray{key.sourceMs, key.rate, clip.localTimeForSource(key.sourceMs)});
            job.insert("rifeClock", QJsonObject{{"firstFrame", layer.motionStartFrame}, {"knots", knots},
                {"phase", samplePhase(clip, settings.fps)}});
            job.insert("sourceStart", clip.startMs / 1000.0);
            job.insert("sourceEnd", clip.endMs / 1000.0);
            job.insert("vector", clip.velocityShutter > 0 || activeStudioMotion(settings.studioMotion));
        } else {
            const auto seek = clip.velocity.isEmpty() ? signedSourceAtFrame(clip, layer.motionStartFrame, settings.fps)
                                                      : sourceAtFrame(clip, layer.motionStartFrame, settings.fps);
            const auto stop = qMin(double(clip.endMs), clip.sourceForLocalTime(
                localAtFrame(clip, layer.sourceFrame + layer.frames + 1, settings.fps))
                + (retimeFirst ? 250.0 : 0.0));
            const auto length = (stop - seek) / 1000.;
            auto filters = retimeFirst
                ? velocityVideoFilters(clip, seek, length, settings.fps, {width, height})
                : nativeVideoFilters(clip, length, settings.fps);
            const auto remainder = clip.velocity.isEmpty() ? (seek - qMax(0., std::floor(seek))) / 1000.
                : rampSeekRemainder(clip, seek, streams.videoSeekGridMs);
            prepareSourceFilters(filters, streams.displayFilter, remainder, settings.fps);
            job.insert("retimeSeek", number(seek / 1000. - remainder));
            job.insert("retimeFilter", filters.join(','));
            job.insert("retimeFirst", retimeFirst);
        }
        jobs.append(job);
    }
    if (jobs.isEmpty()) {
        render();
        return;
    }
    const auto python = studioMotionPython();
    if (python.isEmpty()) {
        finish(false, tr("RIFE and Vector Motion require Python with OpenCV and NumPy."));
        return;
    }
    for (const auto* file : {"engine.py", "quality_engine.py", "studio_motion_worker.py", "rife_retime.py"}) {
        const auto target = temporary->filePath(file);
        if (!QFile::exists(target) && !QFile::copy(QString(":/quality-lab/") + file, target)) {
            finish(false, tr("Could not prepare the Vector Motion worker."));
            return;
        }
    }
    const QJsonObject request{{"clips", jobs}, {"settings", settings.studioMotion}, {"ffmpeg", ffmpeg},
        {"ffprobe", ffprobe}, {"rifeExe", rife}, {"fps", settings.fps}};
    const auto data = QJsonDocument(request).toJson(QJsonDocument::Compact);
    QFile file(temporary->filePath("studio-motion.json"));
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.flush()) {
        finish(false, tr("Could not write the Vector Motion settings."));
        return;
    }
    file.close();
    motionActivity.start();
    motionProgress = -1;
    emit stageChanged(rife.isEmpty() ? tr("Preparing optical flow / vector motion") : tr("Preparing RIFE frame interpolation"));
    launch(Step::PrepareStudioMotion, python, {"-B", "studio_motion_worker.py"});
}

namespace {
// Round the two absolute positions, not the distance between them. A
// 600 ms transition split at 700 ms at 24 fps still starts at frame 14.
qint64 transitionOffsetFrames(const EditClip& clip, int fps)
{
    if (!clip.transitionOffsetMs)
        return 0;
    const double rate = fps / 1000.0;
    return qRound64(clip.timelineStartMs * rate)
        - qRound64((clip.timelineStartMs - clip.transitionOffsetMs) * rate);
}
}

qint64 VideoExport::transitionLength(const EditClip& clip) const
{
    const auto start = clip.timelineStartMs - clip.transitionOffsetMs;
    return qMax<qint64>(1, frameAt(start + clip.transitionMs) - frameAt(start));
}

void VideoExport::boundGpuWindows()
{
    QList<qint64> cuts;
    const auto frameBytes = qint64(settings.width) * settings.height * 4;
    const auto block = qMax<qint64>(1, (256 * 1024 * 1024) / frameBytes);
    for (const auto& layer : layers) {
        for (const auto& effect : layer.clip.creativeEffects) {
            if (effect.keys.size() < 2)
                continue;
            const auto origin = layer.firstFrame - layer.sourceFrame;
            const auto first = qMax(layer.firstFrame, origin + frameAt(effect.keys.first().timeMs - effect.keyOffsetMs));
            const auto end = qMin(layer.firstFrame + layer.frames,
                origin + frameAt(effect.keys.last().timeMs - effect.keyOffsetMs));
            for (auto cut = first + 600; cut < end; cut += 600)
                cuts.append(cut);
        }
        if (layer.clip.transitionStyle.isEmpty())
            continue;
        const auto first = layer.firstFrame - layer.sourceFrame
            - transitionOffsetFrames(layer.clip, settings.fps);
        const auto end = first + transitionLength(layer.clip);
        const auto visibleStart = qMax(first, layer.firstFrame);
        const auto visibleEnd = qMin(end, layer.firstFrame + layer.frames);
        if (visibleStart >= visibleEnd)
            continue;
        // A split keeps the original transition clock on each segment.
        // Both xfade and GL operate on a whole composite. Isolate the
        // segments so a wipe cannot distort an adjacent segment's frames.
        if (layer.clip.transitionStyle.startsWith("gpu.")) {
            for (auto i = visibleStart; i < visibleEnd; i += block)
                cuts.append(i);
            cuts.append(visibleEnd);
        } else {
            if (visibleStart > first && visibleStart > 0)
                cuts.append(visibleStart);
            if (visibleEnd < end && visibleEnd < totalFrames)
                cuts.append(visibleEnd);
        }
    }
    if (cuts.isEmpty())
        return;
    std::sort(cuts.begin(), cuts.end());
    QList<RenderWindow> bounded;
    for (const auto& window : windows) {
        auto cursor = window.firstFrame;
        const auto end = cursor + window.frames;
        for (const auto cut : cuts) {
            if (cut > cursor && cut < end) {
                bounded.append({cursor, cut - cursor});
                cursor = cut;
            }
        }
        bounded.append({cursor, end - cursor});
    }
    windows = std::move(bounded);
}

QStringList VideoExport::gpuResultInputs() const
{
    QStringList inputs{"-f", "rawvideo", "-pixel_format", "rgba", "-video_size",
        QString("%1x%2").arg(settings.width).arg(settings.height), "-framerate", QString::number(settings.fps),
        "-i", "gl-result.rgba"};
    if (!pictureOnly())
        inputs += {"-i", "gl-audio.wav"};
    return inputs;
}

// A native draft already decoded the group of pictures. Only consume its
// original planes when the final graph samples the very same interval.
qsizetype VideoExport::originalOffset(const Layer& layer) const
{
    const auto& clip = layer.clip;
    const auto streams = streamCache.value(clip.path);
    if (clip.isTitle() || clip.track < 0 || streams.video < 0 || streams.still
        || !streams.displayFilter.isEmpty() || streams.alpha || !layer.motionPath.isEmpty()
        || layer.frames != 1 || clip.motionInterpolation || clip.velocityShutter
        || !clip.velocity.isEmpty() || clip.speed != 1. || clip.sampleOffsetMs) return -1;
    const auto& format = pausedOriginals.first();
    if (format->size != QSize(streams.width, streams.height)) return -1;

    const auto source = pausedSources.value(clip.path);
    if (source.bytes <= 0 || source.path != clip.path) return -1;
    for (qsizetype offset = 0; offset + layer.prerollFrames < pausedOriginals.size(); ++offset) {
        bool matches = true;
        for (qsizetype k = 0; k <= layer.prerollFrames; ++k) {
            const auto& sample = pausedOriginals.at(offset + k);
            const auto frame = layer.sourceFrame - layer.prerollFrames + k;
            const auto local = localAtFrame(clip, frame, settings.fps) + 500. / settings.fps;
            const auto edge = qMin(double(clip.endMs), clip.sourceForLocalTime(local));
            if (sample->stream != streams.video || sample->source != source
                || sample->edgeUs != qRound64(edge * 1000.)) {
                matches = false;
                break;
            }
        }
        if (matches) return offset;
    }
    return -1;
}

QHash<qsizetype, QString> VideoExport::prepareOriginals(const QList<Layer>& renderLayers, QStringList& args,
                                                       QStringList& graph) const
{
    if (pausedOriginals.isEmpty() || pausedOriginals.size() > PausedSourceFrame::maxSamples
        || !pausedOriginals.first() || !studioFxGraph.isEmpty() || activeStudioMotion(settings.studioMotion))
        return {};
    const auto& first = *pausedOriginals.first();
    const auto pixels = qint64(first.size.width()) * first.size.height();
    if (first.size.isEmpty() || pixels > 4096LL * 2160 || first.size.width() % 2 || first.size.height() % 2) return {};
    const auto bytes = pixels * 3 / 2;
    if (bytes * pausedOriginals.size() > PausedSourceFrame::maxBytes) return {};
    for (const auto& sample : pausedOriginals)
        if (!sample || !first.compatible(*sample) || sample->planes.size() != bytes) return {};

    QMap<qsizetype, qsizetype> offsets;
    for (qsizetype i = 0; i < renderLayers.size(); ++i) {
        const auto& layer = renderLayers.at(i);
        if (!layer.clip.transitionStyle.isEmpty()) return {};
        if (const auto offset = originalOffset(layer); offset >= 0)
            offsets.insert(i, offset);
    }
    if (offsets.isEmpty()) return {};

    // A single bounded stdin stream avoids temp files and additional
    // decoders. Other layers still go through their normal file inputs.
    args += {"-protocol_whitelist", "pipe", "-threads", "2", "-f", "rawvideo",
             "-pixel_format", "yuv420p", "-video_size",
             QString("%1x%2").arg(first.size.width()).arg(first.size.height()),
             "-framerate", QString::number(settings.fps), "-colorspace", QString::number(first.matrix),
             "-color_primaries", QString::number(first.primaries), "-color_trc", QString::number(first.transfer),
             "-color_range", QString::number(first.range), "-chroma_sample_location", QString::number(first.chroma),
             "-i", "pipe:0"};
    if (offsets.size() > 1) {
        QString split = QStringLiteral("[0:v]split=%1").arg(offsets.size());
        for (auto i = offsets.cbegin(); i != offsets.cend(); ++i) split += label("raw", i.key());
        graph << split;
    }
    QHash<qsizetype, QString> inputs;
    for (auto i = offsets.cbegin(); i != offsets.cend(); ++i) {
        const auto index = i.key();
        const auto input = offsets.size() == 1 ? QStringLiteral("[0:v]") : label("raw", index);
        const auto end = i.value() + 1 + renderLayers.at(index).prerollFrames;
        inputs.insert(index, label("decoded", index));
        graph << input + QStringLiteral("trim=start_frame=%1:end_frame=%2,setpts=PTS-STARTPTS")
            .arg(i.value()).arg(end) + inputs.value(index);
    }
    return inputs;
}

void VideoExport::render(qsizetype firstVideoLayer)
{
    const bool paused = outputMode == Output::PausedFrame;
    const bool inputStill = outputMode == Output::EffectInput;
    const bool resumeGpu = firstVideoLayer > 0;
    glShader.clear();
    glNextLayer = 0;
    QString glBefore;
    const auto window = windows[renderIndex];
    const auto renderFrames = window.frames;
    QList<Layer> renderLayers;
    for (const auto& layer : layers) {
        const auto start = qMax(layer.firstFrame, window.firstFrame);
        const auto end = qMin(layer.firstFrame + layer.frames, window.firstFrame + window.frames);
        if (end <= start)
            continue;
        const auto source = layer.sourceFrame + start - layer.firstFrame;
        const auto preroll = frameHistory(layer.clip, source, settings.fps);
        renderLayers.append({layer.clip, start - window.firstFrame, end - start, source, preroll,
            layer.motionPath, layer.motionStartFrame, layer.velocityAudio, layer.stereoAudio, layer.stereoSourceStartMs,
            end == layer.firstFrame + layer.frames ? layer.audioHandleMs : 0});
    }
    gpuComposite = !resumeGpu && gpuEnabled && settings.canvas.mode != CanvasMode::Blurred
        && std::any_of(renderLayers.cbegin(), renderLayers.cend(), [this](const Layer& layer) {
            return layer.clip.track >= 0 && (layer.clip.isTitle() || streamCache.value(layer.clip.path).video >= 0);
        })
        && std::all_of(renderLayers.cbegin(), renderLayers.cend(), [](const Layer& layer) {
            return layer.clip.track < 0 || (layer.clip.transitionStyle.isEmpty() && fitsCudaFrame(layer.clip));
        });
    // Stock xfade shares the expression evaluator's mutable st/ld registers across slices.
    const bool usesPort = std::any_of(renderLayers.cbegin(), renderLayers.cend(), [](const Layer& layer) {
        return !libraryTransitionExpression(layer.clip.transitionStyle).isEmpty();
    });
    QStringList args{"-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-progress", "pipe:1",
                     "-stats_period", "0.25", "-filter_complex_threads", usesPort ? "1" : "4",
                     "-abort_on", "empty_output_stream"};
    if (gpuComposite)
        args += {"-init_hw_device", "cuda=cazy:0", "-filter_hw_device", "cazy"};

    const auto size = QStringLiteral("%1x%2").arg(settings.width).arg(settings.height);
    const auto fps = QString::number(settings.fps);
    // Difference of rounded endpoints keeps the sum exact even for
    // project rates that do not divide 48 kHz.
    const auto samples = outputMode == Output::ReviewSound
        ? samplesFor(window.firstFrame + renderFrames, settings.fps) - samplesFor(window.firstFrame, settings.fps)
        : samplesFor(renderFrames, settings.fps);
    const auto canvas = QStringLiteral("s=%1:r=%2,trim=end_frame=%3").arg(size, fps).arg(renderFrames);
    const auto upload = gpuComposite ? QStringLiteral(",hwupload") : QString();
    bool radialGpu = false;
    bool inputReady = false;
    QString base = label("base", 0);
    QStringList graph;
    if (resumeGpu) {
        // The shader completed a bounded window, including all layers below
        // it. Keep the same window-local timestamps for the remaining layers.
        args += gpuResultInputs();
        graph << QStringLiteral("[0:v:0]format=yuv420p,setsar=1,settb=1/%1,setpts=N%2").arg(fps, base);
    } else {
        if (!audioOnly())
            graph << QStringLiteral("color=c=black:%1,format=yuv420p%2%3").arg(canvas, upload, base);
        if (!pictureOnly())
            graph << QStringLiteral("anullsrc=r=48000:cl=stereo,atrim=end_sample=%1[a0]").arg(samples);
    }
    QString audioSources("[a0]");
    QMap<int, QStringList> effectedAudio;
    qsizetype audioCount = 1;
    qsizetype inputIndex = resumeGpu ? (pictureOnly() ? 1 : 2) : 0;

    const auto originals = paused && !resumeGpu ? prepareOriginals(renderLayers, args, graph)
                                                : QHash<qsizetype, QString>{};
    if (!originals.isEmpty()) ++inputIndex;
    // A 120 fps source must still decode all its predicted frames at
    // 360p. Share a bounded CPU budget across moving picture decoders.
    // Keep exports, single frames, massive inputs and audio on their
    // existing scheduling path.
    int decoderThreads = 2;
    if (settings.timelinePlayback && (outputMode == Output::Movie || review) && !audioOnly()) {
        const auto count = std::count_if(renderLayers.cbegin(), renderLayers.cend(),
            [](const Layer& layer) { return layer.clip.track >= 0 && !layer.clip.isTitle(); });
        const int budget = qBound(2, QThread::idealThreadCount() - 4, 28);
        decoderThreads = qBound(2, budget / qMax(1, int(count)), 14);
    }
    const auto entranceFrame = [&](const Layer& layer) {
        return layer.firstFrame - layer.sourceFrame - transitionOffsetFrames(layer.clip, settings.fps);
    };
    const auto visualLayer = [&](const Layer& layer) {
        if (audioOnly()) return false;
        const auto& clip = layer.clip;
        return clip.track >= 0 && (clip.isTitle() || streamCache.value(clip.path).video >= 0)
            && (clip.transitionStyle.isEmpty() || entranceFrame(layer) < layer.firstFrame + layer.frames);
    };
    // Use exactly the same trimmed source clock, including transition
    // preroll and the original reveal position after a split. One worker
    // draws a single raster at a time, ahead of all shader passes. A retry
    // with a different encoder can use this window's completed PNGs.
    const auto titleFrames = [&](qsizetype i) {
        const auto& layer = renderLayers.at(i);
        const auto& clip = layer.clip;
        const auto first = layer.sourceFrame - layer.prerollFrames;
        const auto end = qCeil(clip.revealDurationMs() * settings.fps / 1000.0)
            - clip.revealAdvanceFrames(settings.fps);
        const auto count = end > first ? qMin<qint64>(end-first+1, layer.frames + layer.prerollFrames) : 1;
        // Isolate windows so image2 cannot run on into a longer reveal
        // from a previous window occupying the same layer number.
        return TitleFrames{clip, QString("title-%1-%2").arg(renderIndex).arg(i), first, count, end > first};
    };
    if (!audioOnly() && temporary->paintedWindow != renderIndex) {
        QList<TitleFrames> jobs;
        for (qsizetype i = firstVideoLayer; i < renderLayers.size(); ++i) {
            const auto& layer = renderLayers.at(i);
            if (layer.clip.isTitle() && visualLayer(layer)) jobs.append(titleFrames(i));
        }
        if (!jobs.isEmpty()) {
            step = Step::DrawTitles;
            ramWatch.start();
            auto* watcher = new QFutureWatcher<bool>(this);
            connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, firstVideoLayer, scratch = temporary] {
                watcher->deleteLater();
                if (temporary != scratch) return;
                const bool ok = watcher->result();
                if (cancelled) {
                    finish(false, ramFailure.isEmpty() ? tr("Export cancelled.") : ramFailure);
                    return;
                }
                if (!ok) {
                    finish(false, tr("Could not draw a title in the render folder."));
                    return;
                }
                temporary->paintedWindow = renderIndex;
                render(firstVideoLayer);
            });
            watcher->setFuture(QtConcurrent::run([jobs, scratch = temporary, format = settings] {
                for (const auto& job : jobs) {
                    qsizetype previous = -1;
                    for (qint64 i = 0; i < job.count; ++i) {
                        if (scratch->stopDrawing) return false;
                        const auto time = (job.first + i) * 1000.0 / format.fps;
                        const auto path = scratch->filePath(job.file(i));
                        if (job.count > 1) {
                            // Only the reveal changes inside the title raster.
                            // Movement and opacity are sampled downstream. Keep
                            // one input per frame but avoid drawing an unchanged
                            // grapheme range, including expensive soft edges.
                            const auto visible = titleVisibleEnd(job.clip,
                                job.clip.revealTimeMs(time, format.fps), job.clip.revealDurationMs());
                            if (visible == previous && QFile::copy(scratch->filePath(job.file(i - 1)), path))
                                continue;
                            previous = visible;
                        }
                        const auto image = rasterTitle(job.clip, format, time);
                        // PNG remains lossless. On Qt the quality argument here only
                        // changes compression time and size for these scratch files.
                        // Avoid uncompressed output on high-resolution reviews.
                        if (scratch->stopDrawing || image.isNull()
                            || !image.save(path, "PNG", format.preview ? 80 : -1)) return false;
                    }
                }
                return true;
            }));
            return;
        }
    }
    // A transition needs two independent composites. Save a reference to
    // the canvas just before the outgoing shot is painted. Otherwise Fit
    // margins, masks and transparent pixels on the incoming side retain
    // the outgoing picture right up to the cut, then abruptly disappear.
    QHash<qsizetype, QStringList> canvasCopies;
    QHash<qsizetype, qsizetype> independentInputs;
    for (qsizetype i = firstVideoLayer; i < renderLayers.size(); ++i) {
        const auto& incoming = renderLayers.at(i);
        const auto& clip = incoming.clip;
        if (clip.transitionStyle.isEmpty() || !visualLayer(incoming)) continue;
        const auto first = entranceFrame(incoming);
        const auto start = qMax(first, incoming.firstFrame);
        const auto end = qMin(first + transitionLength(clip), incoming.firstFrame + incoming.frames);
        if (end <= start) continue;
        const auto endMs = clip.timelineStartMs - clip.transitionOffsetMs + clip.transitionMs;
        qsizetype outgoing = -1;
        // The outgoing shot may itself have been cut into independently
        // edited pieces. Retain every lower track and longer manual overlay.
        for (auto j = i; j > firstVideoLayer;) {
            const auto& previous = renderLayers.at(--j);
            if (previous.clip.track != clip.track) break;
            if (previous.firstFrame >= end || previous.firstFrame + previous.frames <= start
                || !visualLayer(previous)) continue;
            if (previous.clip.timelineEndMs() > endMs) break;
            outgoing = j;
        }
        if (outgoing >= 0) {
            canvasCopies[outgoing].append(label("xfcanvas", i));
            independentInputs.insert(i, outgoing);
        }
        // Later video layers are evaluated in the next shader pass.
        if (clip.transitionStyle.startsWith("gpu.")) break;
    }
    for (qsizetype i = firstVideoLayer; i < renderLayers.size(); ++i) {
        const auto& layer = renderLayers[i];
        const auto& clip = layer.clip;
        const auto streams = clip.isTitle() ? Streams{0, -1, true} : streamCache.value(clip.path);
        // A shader joins the two images at this point in the layer stack.
        // Defer only the video above it. Mix audio from every track once
        // during the initial pass, including audio on deferred clips.
        const auto transitionFrame = entranceFrame(layer);
        // Extending the in point can place an entire window before the
        // transition. Preserve its underlying image and still mix the audio.
        const bool visual = visualLayer(layer);
        if (visual && !glShader.isEmpty() && glNextLayer == 0)
            glNextLayer = i;
        const bool hasVideo = visual && glNextLayer == 0;
        const auto trackVolume = qBound(0.0, settings.trackVolumes.value(clip.track, 1.0), 2.0);
        const bool hasAudio = !pictureOnly() && !resumeGpu && settings.masterVolume > 0 && streams.audio >= 0 && clip.builtInAudioEnabled()
            && clip.volume > 0.0 && trackVolume > 0.0;
        if (!hasVideo && !hasAudio)
            continue;

        auto path = clip.path;
        bool titleSequence = false;
        if (clip.isTitle()) {
            const auto title = titleFrames(i);
            titleSequence = title.sequence;
            path = title.input();
        }
        const bool fromReader = originals.contains(i);
        // Pre-stretched/normalized audio is already a complete local input.
        // Keep the same trim calculations without opening the original twice.
        const bool originalInput = !fromReader && !(audioOnly()
            && (!layer.velocityAudio.isEmpty() || !layer.stereoAudio.isEmpty()));
        if (originalInput) {
            const bool fastDecode = hasVideo && !streams.still && streams.constantFps >= 48
                && qint64(streams.width) * streams.height <= 4096 * 2160;
            args += {"-protocol_whitelist", "file", "-threads", QString::number(fastDecode ? decoderThreads : 2)};
        }
        double sourceLength = 0.0;
        double startMs = clip.startMs;
        double seekRemainder = 0;
        double extraHistory = 0.;
        const bool pausedHalfSecond = paused && layer.frames == 1 && layer.prerollFrames * 2 == settings.fps
            && clip.motionInterpolation && !clip.rifeInterpolation && layer.motionPath.isEmpty()
            && clip.motionBlurFrames == 1 && !clip.velocityShutter && clip.transitionStyle.isEmpty();
        if (fromReader) {
            sourceLength = 1.;
        } else if (titleSequence) {
            args += {"-f", "image2", "-start_number", "0", "-framerate", fps};
        } else if (streams.still) {
            args += {"-loop", "1", "-framerate", fps, "-t",
                     number((layer.frames + layer.prerollFrames + 1) / double(settings.fps))};
        } else {
            const auto first = layer.sourceFrame - layer.prerollFrames;
            startMs = clip.velocity.isEmpty() ? signedSourceAtFrame(clip, first, settings.fps)
                                              : sourceAtFrame(clip, first, settings.fps);
            const auto stopMs = qMin(double(clip.endMs), clip.sourceForLocalTime(
                localAtFrame(clip, layer.sourceFrame + layer.frames + 1, settings.fps))
                + (clip.motionInterpolation || !clip.velocity.isEmpty() ? 250.0 : 0.0));
            sourceLength = (stopMs - startMs) / 1000.0;
            // A demuxer-side duration can cut off preroll before the requested seek time.
            // A millisecond demuxer clock can move PCM by 24 samples.
            // Give coarse audio a common whole-second anchor with less
            // than one second of preroll. Restore the exact remainder
            // independently in video ticks and 48 kHz audio samples.
            if (clip.velocity.isEmpty()) {
                // A paused sample must land on the same side of an exact
                // half-frame as continuous playback. -ss rounds to a stream
                // tick before the filter's sub-ms correction. Anchor it to
                // an integral number of ticks and shift the full remainder.
                const bool coarseAudio = streams.coarseAudio && hasAudio && layer.stereoAudio.isEmpty()
                    && layer.velocityAudio.isEmpty();
                // Each progressive window is a new seek. Give every one
                // the same tick phase as a paused sample or uninterrupted read.
                const bool tickAnchor = paused || outputMode == Output::ReviewPicture;
                const auto seekStep = coarseAudio ? 1000. : tickAnchor ? double(streams.videoSeekGridMs) : 1.;
                // Extending to source zero can snap the requested first
                // sample slightly before zero. Hold the first image and
                // pad audio there without moving later samples.
                // A reordered keyframe can have DTS before the target and
                // PTS after it. Decode enough history for the previous VFR
                // hold, keeping the same presentation time and export path.
                // At 0.10x the usual half-second of history spans just
                // 50 ms of source time. A sparse recording can hold one
                // sample for longer. Keep the preceding predictor inside
                // the clip, without changing the target clock or movies.
                if (pausedHalfSecond && streams.constantFps * clip.speed < 4.)
                    extraHistory = qBound(0., (startMs - clip.startMs) / 1000., .25);
                const auto anchor = qMax(0., startMs - (paused && streams.reorderedVideo ? 500. : extraHistory * 1000.));
                seekRemainder = (startMs - std::floor(anchor / seekStep) * seekStep) / 1000.;
            } else {
                seekRemainder = rampSeekRemainder(clip, startMs, streams.videoSeekGridMs);
            }
            if (originalInput)
                args += {"-ss", mediaSeconds(startMs / 1000.0 - seekRemainder), "-noaccurate_seek"};
        }
        if (originalInput) args += {"-i", path};

        const auto inputStream = [inputIndex](int index) {
            return QStringLiteral("[%1:%2]").arg(inputIndex).arg(index);
        };
        const auto hasMotion = hasVideo && !layer.motionPath.isEmpty();
        if (hasMotion)
            args += {"-threads", "2", "-i", layer.motionPath};
        const bool hasVelocityAudio = hasAudio && !layer.velocityAudio.isEmpty();
        if (hasVelocityAudio)
            args += {"-i", layer.velocityAudio};
        const bool hasStereoAudio = hasAudio && !hasVelocityAudio && !layer.stereoAudio.isEmpty();
        if (hasStereoAudio)
            args += {"-ss", number(qMax(0., startMs - layer.stereoSourceStartMs) / 1000.),
                "-i", layer.stereoAudio};
        if (hasVideo) {
            QStringList filters;
            const auto& effects = clip.creativeEffects;
            const bool blurTransform = clip.motionBlurFrames > 1 && (clip.keyframes.size() > 1
                || std::any_of(effects.cbegin(), effects.cend(), isCameraEffect));
            const auto filterStart = layer.sourceFrame - (blurTransform ? layer.prerollFrames : 0);
            // Integrate intermediate motion samples over the same shutter span.
            // Leave transform blur, Studio vector motion and fast previews on their own paths.
            const bool subframes = !settings.preview && !hasMotion && !blurTransform && clip.motionInterpolation
                && clip.motionBlurFrames > 1 && settings.fps <= 60;
            if (!streams.still && (!clip.velocity.isEmpty() || clip.motionInterpolation)) {
                filters = velocityVideoFilters(clip, startMs, sourceLength, settings.fps * (subframes ? 2 : 1),
                    motionProcessingSize(streams.width, streams.height, settings), pausedHalfSecond, extraHistory,
                    settings.timelinePlayback && settings.preview && settings.blendPreviewMotion
                        && (outputMode == Output::Movie || outputMode == Output::ReviewPicture));
            } else if (!streams.still) {
                filters = nativeVideoFilters(clip, sourceLength, settings.fps);
            } else {
                filters << QStringLiteral("tpad=stop_mode=clone:stop=-1") << QStringLiteral("fps=%1:start_time=0").arg(fps);
            }
            prepareSourceFilters(filters, streams.displayFilter, seekRemainder, settings.fps);
            if (clip.motionBlurFrames > 1 && !streams.still && !blurTransform) {
                if (subframes) {
                    filters << QStringLiteral("tmix=frames=%1").arg(2 * clip.motionBlurFrames - 1)
                            << "select='not(mod(n,2))'" << QStringLiteral("fps=%1:start_time=0").arg(fps);
                } else {
                    filters << QStringLiteral("tmix=frames=%1").arg(clip.motionBlurFrames);
                }
            }
            filters << QStringLiteral("trim=start_frame=%1:end_frame=%2").arg(blurTransform ? 0 : layer.prerollFrames)
                           .arg(layer.frames + layer.prerollFrames);
            filters << QStringLiteral("setpts=PTS-STARTPTS");
            QString inputVideo = fromReader ? originals.value(i) : inputStream(streams.video);
            QStringList motionFilters;
            if (hasMotion) {
                const auto first = layer.sourceFrame - layer.prerollFrames - layer.motionStartFrame;
                const auto last = first + layer.frames + layer.prerollFrames;
                // The lossless RIFE / Vector pass already contains exactly one
                // picture per project frame. Matroska reopens on a millisecond
                // clock. Rebuild the integer frame clock before framesync
                // combines it with masks or the 1/fps OpenCL control images.
                // At 60 fps two OpenCL passes otherwise stretch time 3x each.
                motionFilters << QString("trim=start_frame=%1:end_frame=%2").arg(first).arg(last)
                              << QString("settb=1/%1,setpts=N").arg(fps);
                if (clip.motionBlurFrames > 1 && !blurTransform)
                    motionFilters << QString("tmix=frames=%1").arg(clip.motionBlurFrames);
                if (!blurTransform && layer.prerollFrames)
                    motionFilters << QString("trim=start_frame=%1").arg(layer.prerollFrames) << "setpts=PTS-STARTPTS";
            }
            QString backgroundVideo;
            if (settings.canvas.mode == CanvasMode::Blurred && clip.track == 0 && !clip.isTitle()) {
                const auto bgSource = label("canvasSource", i);
                if (hasMotion) {
                    graph << (inputVideo + filters.join(',') + bgSource);
                } else {
                    const auto foreground = label("canvasForeground", i);
                    graph << (inputVideo + filters.join(',') + ",split=2" + bgSource + foreground);
                    inputVideo = foreground;
                    filters.clear();
                }
                const double shrink = qMin(1.0, 360.0 / qMin(settings.width, settings.height));
                const int bw = qMax(2, 2 * qRound(settings.width * shrink / 2));
                const int bh = qMax(2, 2 * qRound(settings.height * shrink / 2));
                const auto sigma = qMin(bw, bh) * .065 * settings.canvas.blur / 100;
                const auto luma = number(settings.canvas.brightness / 100.0);
                auto background = QString("scale=%1:%2:force_original_aspect_ratio=increase:force_divisible_by=2,"
                    "crop=%1:%2,setsar=1,format=yuv420p").arg(bw).arg(bh);
                if (sigma > 0)
                    background += ",gblur=sigma=" + number(sigma);
                background += QString(",lutyuv=y='clip((val-16)*%1+16,16,235)',scale=%2:%3:flags=bilinear")
                    .arg(luma).arg(settings.width).arg(settings.height);
                if (outputMode == Output::ReviewPicture)
                    background += QStringLiteral(":out_color_matrix=bt601:out_range=tv");
                if (blurTransform)
                    background += QString(",trim=start_frame=%1").arg(layer.prerollFrames);
                background += QString(",settb=1/%1,setpts=PTS-STARTPTS+%2,format=yuva420p").arg(fps).arg(layer.firstFrame);
                backgroundVideo = label("canvasBackground", i);
                graph << (bgSource + background + backgroundVideo);
            }
            if (hasMotion) {
                inputVideo = QString("[%1:v:0]").arg(inputIndex + 1);
                filters = motionFilters;
            }
            const bool radial = inputStill || std::any_of(effects.cbegin(), effects.cend(), isRadialEffect);
            const bool coveredRadial = radial && (streams.alpha || clip.isTitle() || clip.mask != MaskShape::None);
            const bool resizeAlpha = radial && streams.alpha && (streams.width != settings.width
                || streams.height != settings.height || clip.cropLeft + clip.cropRight > 0.
                || clip.cropTop + clip.cropBottom > 0.);
            // Preserve source detail through eligible static transforms,
            // including nonuniform crops and point colour adjustments.
            QSize zoomed;
            const QSize sourceSize(streams.width, streams.height);
            if (!inputStill && !hasMotion && !streams.still && !streams.alpha && streams.squareUnrotated
                && streams.displayFilter.isEmpty())
                zoomed = sourceZoomTarget(clip, sourceSize, {settings.width, settings.height}, settings.canvas.mode);
            const auto crop = staticZoomCrop(clip, sourceSize, zoomed, {settings.width, settings.height});
            filters += inputImageFilters(clip, settings, filterStart, resizeAlpha, crop, zoomed, streams.limited709);
            if (clip.effect == ClipEffect::EdgeGlow) {
                const auto matte = label("matte", i);
                const auto edges = label("edges", i);
                const auto original = label("original", i);
                const auto processed = label("processed", i);
                graph << (inputVideo + filters.join(',') + QStringLiteral(",split=2") + original + matte);
                graph << (matte + QStringLiteral("alphaextract") + edges);
                graph << (original + QStringLiteral("format=gbrp,edgedetect=low=0.05:high=0.18:mode=colormix,"
                                                    "format=gbrp") + processed);
                inputVideo = processed + edges;
                filters = {QStringLiteral("alphamerge,format=gbrap")};
            }
            if (!std::all_of(effects.cbegin(), effects.cend(), isCameraEffect)) {
                const auto rgb = label("fxcolor", i);
                const auto alpha = label("fxalpha", i);
                const auto matte = label("fxmatte", i);
                const auto painted = label("fxpainted", i);
                // Keep the same color path when the radial curve is at zero.
                QStringList color{radial ? "format=gbrp" : "format=yuv444p"};
                QStringList mask{"alphaextract"};
                qsizetype effectIndex = 0;
                // Express a fractional lead as an integer frame origin plus
                // whole milliseconds in the key offset. Keep the origin
                // non-negative even on an extended front trim.
                const auto ms = (clip.sampleOffsetMs % 1000 + 1000) % 1000;
                const auto shiftedStart = filterStart + (ms * settings.fps + samplePhase(clip, settings.fps)) / 1000;
                for (qsizetype k = 0; k < effects.size(); ++k) {
                    auto effect = effects.at(k);
                    if (isCameraEffect(effect)) continue;
                    if (!effect.keys.isEmpty()) effect.keyOffsetMs -= ms;
                    const auto instance = QString("cazy%1_%2").arg(i).arg(effectIndex++);
                    const auto count = layer.frames + (blurTransform ? layer.prerollFrames : 0);
                    if (isRadialEffect(effect)) {
                        QList<CreativeEffect> group{effect};
                        while (k + 1 < effects.size() && isRadialEffect(effects.at(k + 1))) {
                            auto next = effects.at(++k);
                            if (!next.keys.isEmpty()) next.keyOffsetMs -= ms;
                            group.append(next);
                        }
                        QString error;
                        const auto pass = radialGraph(group, mask, instance, settings.fps,
                                                      shiftedStart, count, temporary->path(), error);
                        if (pass.isEmpty()) {
                            finish(false, error);
                            return;
                        }
                        if (pass.first() != "null") {
                            radialGpu = true;
                            color += pass;
                        }
                        continue;
                    }
                    const auto stack = isLightEffect(effect)
                        ? glowGraph(effect, mask, instance, qMin(settings.width, settings.height),
                                    settings.fps, shiftedStart, count)
                        : creativeRenderFilters(effect, settings.fps, shiftedStart, count, instance);
                    if (stack.isEmpty()) {
                        finish(false, tr("The clip contains an invalid creative effect."));
                        return;
                    }
                    color += stack;
                    if (stack.last() == "hflip" || stack.last() == "vflip")
                        mask << stack.last();
                    // vflip is a negative-stride view. Make the matte
                    // contiguous before an alphamerge reads its rows.
                    if (stack.last() == "vflip") mask << "copy";
                }
                color << "format=gbrp";
                filters << "format=gbrap" << "split=2";
                graph << (inputVideo + filters.join(',') + rgb + alpha);
                graph << (alpha + mask.join(',') + matte);
                graph << (rgb + color.join(',') + painted);
                inputVideo = painted + matte;
                filters = {"alphamerge", "format=gbrap"};
            }
            if (inputStill) {
                // The selected radial stage reads these pixels. Preserve its
                // true aspect and alpha without canvas padding or placement.
                graph << (inputVideo + filters.join(',') + ",format=rgba[inputStill]");
                inputReady = true;
                break;
            }
            // Split/merge planes require a stable size. Camera and transform
            // keyframes can change dimensions on every subsequent frame.
            if (coveredRadial) filters << radialCoverageConversion(i);
            if (!zoomed.isValid()) filters += transformFilters(clip, settings, filterStart);
            // Software QVideoFrame readback assumes limited BT.601. Convert
            // each stream before overlay discards its matrix and range. A
            // single block can contain several different source encodings.
            if (outputMode == Output::ReviewPicture) {
                // An extra scaler after a variable-size transform can freeze
                // its dimensions at frame zero. Reuse that scaler instead.
                if (filters.isEmpty() || !filters.constLast().startsWith("scale="))
                    filters << QStringLiteral("scale=iw:ih");
                filters.last() += QStringLiteral(":out_color_matrix=bt601:out_range=tv");
            }
            filters << QStringLiteral("format=yuva420p");
            // Exact crops already include the transform's translation.
            QString position = crop.isValid() ? QStringLiteral("x=0:y=0")
                : positionOptions(clip, layer.sourceFrame - layer.firstFrame, settings.fps);
            if (blurTransform) {
                const auto unblurred = label("unblurred", i);
                const auto empty = label("blurCanvas", i);
                graph << (inputVideo + filters.join(',') + unblurred);
                graph << (QStringLiteral("color=c=black@0:s=%1:r=%2,trim=end_frame=%3,format=yuva420p")
                                   .arg(size, fps).arg(layer.frames + layer.prerollFrames) + empty);
                inputVideo = empty + unblurred;
                filters = {QStringLiteral("overlay=") + positionOptions(clip, filterStart, settings.fps)
                               + QStringLiteral(":eof_action=pass:repeatlast=0:format=auto:alpha=straight"),
                           "format=gbrap", "premultiply=planes=7:inplace=1",
                           QStringLiteral("tmix=frames=%1").arg(clip.motionBlurFrames),
                           "unpremultiply=planes=7:inplace=1",
                           QStringLiteral("trim=start_frame=%1").arg(layer.prerollFrames), "format=yuva420p"};
                position = QStringLiteral("x=0:y=0");
            }
            filters << QStringLiteral("settb=1/%1,setpts=PTS-STARTPTS+%2").arg(fps).arg(layer.firstFrame);
            if (gpuComposite)
                filters << QStringLiteral("hwupload");
            const auto layerVideo = label("layer", i);
            graph << (inputVideo + filters.join(',') + layerVideo);

            const auto composed = label("base", i + 1);
            if (const auto it = canvasCopies.constFind(i); it != canvasCopies.cend()) {
                const auto current = label("xfcurrent", i);
                graph << (base + "split=" + QString::number(it->size() + 1) + current + it->join(QString{}));
                base = current;
            }
            const auto transitionFrames = clip.transitionStyle.isEmpty() ? 0 : transitionLength(clip);
            const bool withTransition = !clip.transitionStyle.isEmpty()
                && transitionFrame + transitionFrames > layer.firstFrame;
            const bool nativeGl = withTransition && clip.transitionStyle.startsWith("gpu.");
            QString backdrop = base;
            auto under = label("xfunder", i);
            const auto output = withTransition ? label("xfover", i) : composed;
            if (const auto it = independentInputs.constFind(i); it != independentInputs.cend()) {
                const auto saved = label("xfcanvas", i);
                const auto end = transitionFrame + transitionFrames;
                if (i > it.value() + 1 && end < renderFrames) {
                    // Layer order need not match time order. A later shot may
                    // have been inserted between this pair. Only substitute
                    // the clean background through the end of the overlap.
                    const auto tail = label("xflater", i);
                    const auto head = label("xfclean", i);
                    backdrop = label("xfbackdrop", i);
                    graph << (base + "split=2" + under + tail)
                          << (saved + "trim=end_frame=" + QString::number(end) + head)
                          << (tail + head + normalOverlay("x=0:y=0", false) + backdrop);
                } else {
                    under = base;
                    backdrop = saved;
                }
            } else if (withTransition) {
                backdrop = label("xfbackdrop", i);
                graph << (base + "split=2" + under + backdrop);
            }
            if (!backgroundVideo.isEmpty()) {
                const auto composedBackground = label("canvasFilled", i);
                graph << (backdrop + backgroundVideo + normalOverlay("x=0:y=0", false) + composedBackground);
                backdrop = composedBackground;
            }
            if (clip.blend == BlendMode::Normal) {
                graph << (backdrop + layerVideo + normalOverlay(position, gpuComposite) + output);
            } else {
                const auto blendUnder = label("under", i);
                const auto background = label("background", i);
                const auto empty = label("empty", i);
                const auto placed = label("placed", i);
                const auto alpha = label("alpha", i);
                const auto mask = label("mask", i);
                const auto top = label("top", i);
                const auto rgb = label("rgb", i);
                const auto bottom = label("bottom", i);
                const auto blended = label("blended", i);
                const auto withAlpha = label("withAlpha", i);
                graph << (backdrop + QStringLiteral("split=2") + blendUnder + background);
                graph << (QStringLiteral("color=c=black@0:%1,format=yuva420p").arg(canvas) + empty);
                graph << (empty + layerVideo + QStringLiteral("overlay=") + position
                          + QStringLiteral(":eof_action=pass:repeatlast=0:format=auto:alpha=straight,format=yuva420p") + placed);
                graph << (placed + QStringLiteral("split=2") + top + alpha);
                graph << (alpha + QStringLiteral("alphaextract") + mask);
                graph << (top + QStringLiteral("format=gbrp") + rgb);
                graph << (background + QStringLiteral("format=gbrp") + bottom);
                graph << (rgb + bottom + QStringLiteral("blend=all_mode=%1").arg(blendName(clip.blend)) + blended);
                graph << (blended + mask + QStringLiteral("alphamerge,format=yuva420p") + withAlpha);
                graph << (blendUnder + withAlpha + normalOverlay(QStringLiteral("x=0:y=0"), false) + output);
            }
            if (nativeGl) {
                glShader = clip.transitionStyle.mid(4);
                glStart = transitionFrame;
                glLength = transitionFrames;
                glBefore = under;
            } else if (withTransition) {
                const auto a = label("xfa", i);
                const auto b = label("xfb", i);
                const qint64 pad = qMax<qint64>(0, -transitionFrame);
                const qint64 start = qMax<qint64>(0, transitionFrame);
                const qint64 end = qMin(renderFrames, transitionFrame + transitionFrames);
                // Keep frames outside the overlap in the original YUV 4:2:0
                // composite. Repeated trips through xfade's 4:4:4 format
                // soften chroma on unrelated clips with each added transition.
                const auto frameClock = QStringLiteral("settb=1/%1,setpts=N").arg(fps);
                QStringList parts;
                auto from = under, to = output;
                if (start > 0) {
                    from = label("xffrom", i);
                    const auto head = label("xfhead", i);
                    graph << (under + "split=2" + from + ",trim=end_frame=" + QString::number(start)
                        + "," + frameClock + head);
                    parts.append(head);
                }
                const auto mixed = start > 0 || end < renderFrames ? label("xfmix", i) : composed;
                parts.append(mixed);
                if (end < renderFrames) {
                    to = label("xfto", i);
                    const auto tail = label("xftail", i);
                    graph << (output + "split=2" + to + ",trim=start_frame=" + QString::number(end)
                        + "," + frameClock + tail);
                    parts.append(tail);
                }
                const auto expression = libraryTransitionExpression(clip.transitionStyle);
                auto slice = QStringLiteral("trim=start_frame=%1:end_frame=%2,").arg(start).arg(end);
                if (pad) slice += QStringLiteral("tpad=start=%1:start_mode=clone,").arg(pad);
                slice += QStringLiteral("format=%1,").arg(expression.isEmpty() ? "yuv444p" : "gbrp") + frameClock;
                graph << (from + slice + a) << (to + slice + b);
                const auto style = expression.isEmpty() ? clip.transitionStyle
                    : QStringLiteral("custom:expr='%1'").arg(expression);
                graph << (a + b + QStringLiteral("xfade=transition=%1:duration=%2:offset=0,"
                    "trim=start_frame=%3:end_frame=%4,format=yuv420p,")
                    .arg(style, number(transitionFrames / double(settings.fps))).arg(pad).arg(pad + end - start)
                    + frameClock + mixed);
                if (parts.size() > 1)
                    graph << (parts.join(QString{}) + QStringLiteral("concat=n=%1:v=1:a=0,").arg(parts.size())
                        + frameClock + composed);
            }
            base = nativeGl ? output : composed;
        }

        if (hasAudio) {
            const auto audio = label("audio", i);
            const auto preroll = samplesFor(layer.prerollFrames, settings.fps);
            const auto visible = samplesFor(layer.frames, settings.fps);
            const auto local = qRound64(localAtFrame(clip, layer.sourceFrame, settings.fps) * (sampleRate / 1000));
            const auto delay = samplesFor(layer.firstFrame, settings.fps);
            QStringList filters;
            auto audioInput = inputStream(streams.audio);
            auto audioOffset = preroll;
            if (hasVelocityAudio) {
                audioInput = QString("[%1:a:0]").arg(inputIndex + int(originalInput) + int(hasMotion));
                const auto origin = qRound64(clip.localTimeForSource(layer.stereoSourceStartMs) * (sampleRate / 1000));
                audioOffset = qMax<qint64>(0, local - origin);
                if (local < origin)
                    filters << QString("adelay=%1S:all=1").arg(origin - local);
            } else {
                if (hasStereoAudio)
                    audioInput = QString("[%1:a:0]").arg(inputIndex + int(originalInput) + int(hasMotion));
                // Even atempo=1 can shift isolated transients and drop a tail
                // window. At unity the logarithm gives zero filter stages.
                const int tempoSteps = int(std::ceil(std::abs(std::log2(clip.speed))));
                const auto remainder = hasStereoAudio ? qMin(0., seekRemainder) : seekRemainder;
                const auto audioLength = sourceLength + remainder + layer.audioHandleMs / 1000.;
                filters = {QStringLiteral("atrim=start=0:end=%1").arg(number(audioLength)),
                    "aresample=48000:async=1000:first_pts=0"};
                if (remainder > 0.)
                    filters << QString("atrim=start_sample=%1").arg(qRound64(remainder * sampleRate));
                else if (remainder < 0.)
                    filters << QString("adelay=%1S:all=1").arg(qRound64(-remainder * sampleRate));
                filters << "asetpts=PTS-STARTPTS";
                for (int j = 0; j < tempoSteps; ++j)
                    filters << QStringLiteral("atempo=%1").arg(number(std::pow(clip.speed, 1.0 / tempoSteps)));
            }
            filters += {"aformat=sample_rates=48000:channel_layouts=stereo", "apad"};
            filters << QStringLiteral("atrim=start_sample=%1:end_sample=%2").arg(audioOffset).arg(audioOffset + visible);
            const auto fadeIn = clip.audioInFade.withDefault(clip.audioFadeInMs);
            const auto fadeOut = clip.audioOutFade.withDefault(clip.audioFadeOutMs);
            constexpr int samplesPerMs = sampleRate / 1000;
            if (fadeIn.active()) {
                const auto progress = local + fadeIn.offsetMs * samplesPerMs;
                filters << QStringLiteral("asetpts=PTS-STARTPTS+(%1)/SR/TB").arg(progress);
                filters << QStringLiteral("afade=t=in:ss=0:ns=%1").arg(fadeIn.spanMs * samplesPerMs);
            }
            if (fadeOut.active()) {
                const auto fadeStart = (clip.durationMs() + fadeOut.offsetMs - fadeOut.spanMs) * samplesPerMs;
                filters << QStringLiteral("asetpts=PTS-STARTPTS+(%1)/SR/TB").arg(local - fadeStart);
                filters << QStringLiteral("afade=t=out:ss=0:ns=%1").arg(fadeOut.spanMs * samplesPerMs);
            }
            filters << QStringLiteral("asetpts=PTS-STARTPTS");
            const double gain = qBound(0.0, clip.volume, 2.0) * trackVolume;
            if (clip.audioGainKeys.isEmpty()) {
                filters << QStringLiteral("volume=%1").arg(number(gain));
            } else {
                filters << AudioEnvelope::filter(clip, gain, local, visible, sampleRate);
            }
            if (clip.pan != 0.0) {
                const auto left = number(1.0 - qMax(0.0, clip.pan));
                const auto right = number(1.0 + qMin(0.0, clip.pan));
                filters << QStringLiteral("pan=stereo|c0=%1*c0|c1=%2*c1").arg(left, right);
            }
            if (delay > 0)
                filters << QStringLiteral("adelay=%1S:all=1").arg(delay);
            graph << (audioInput + filters.join(',') + audio);
            if (settings.trackAudioEffects.contains(clip.track)) {
                effectedAudio[clip.track].append(audio);
            } else {
                audioSources += audio;
                ++audioCount;
            }
        }
        inputIndex += int(originalInput) + int(hasMotion) + int(hasVelocityAudio) + int(hasStereoAudio);
    }

    if (remixing())
        args += {"-protocol_whitelist", "file", "-i", remixSource.path};
    else if (!audioOnly() && !glShader.isEmpty())
        graph << (glBefore + "format=rgba[glfrom]") << (base + "format=rgba[glto]");
    else if (!audioOnly()) {
        auto output = gpuComposite ? QStringLiteral("hwdownload,format=yuv420p") : QStringLiteral("null");
        // The MP4 muxer needs primaries and transfer on its input frames.
        // Encoder flags alone can leave colr absent even with a correct VUI.
        // Keep the graph's matrix and range negotiation intact.
        if (studioFxGraph.isEmpty() && deliverySignal() != DeliverySignal::Automatic)
            output += QStringLiteral(",setparams=color_primaries=bt709:color_trc=bt709");
        graph << (base + output + "[v]");
    }
    for (auto track = effectedAudio.cbegin(); track != effectedAudio.cend(); ++track) {
        const auto filter = trackAudioFilter(settings.trackAudioEffects.value(track.key()));
        if (filter.isEmpty()) {
            audioSources += track.value().join(QString{});
            audioCount += track.value().size();
            continue;
        }
        const auto silence = label("trackSilence", audioCount);
        const auto mixed = label("trackFX", audioCount);
        graph << (QString("anullsrc=r=48000:cl=stereo,atrim=end_sample=%1").arg(samples) + silence);
        graph << (silence + track.value().join(QString{}) + QString("amix=inputs=%1:duration=first:normalize=0,")
            .arg(track.value().size() + 1) + filter + mixed);
        audioSources += mixed;
        ++audioCount;
    }
    if (!resumeGpu && !pictureOnly())
        graph << (audioSources + QStringLiteral("amix=inputs=%1:duration=first:normalize=0,volume=%2,"
                                               "alimiter=limit=0.98:level=0:latency=1,atrim=end_sample=%3[a]")
                                      .arg(audioCount).arg(number(settings.masterVolume)).arg(samples));

    if (inputStill) {
        if (!inputReady || renderLayers.size() != 1 || renderFrames != 1 || !glShader.isEmpty()) {
            finish(false, tr("No input image was available for this video layer."));
            return;
        }
        graph << "[v]nullsink" << "[a]anullsink";
    }
    if (radialGpu) {
        QString error;
        args += radialDeviceOptions(error);
        if (!error.isEmpty()) {
            finish(false, error);
            return;
        }
    }
    QFile script(temporary->filePath("compose.ffgraph"));
    const auto bytes = graph.join(QStringLiteral(";\n")).toUtf8();
    const bool saved = script.open(QIODevice::WriteOnly | QIODevice::Truncate) && script.write(bytes) == bytes.size()
        && script.flush();
    script.close();
    if (!saved) {
        finish(false, tr("Could not write the video composition settings."));
        return;
    }

    args += {"-filter_complex_script", "compose.ffgraph"};
    if (outputMode == Output::ReviewSound) {
        args += {"-map", "[a]", "-vn", "-c:a", "pcm_s16le", "-ar", "48000", "-ac", "2", "-f", "s16le"};
        streamReview(std::move(args));
        return;
    }
    if (remixing()) {
        // The probe guaranteed an exact video length. Limit only the audio
        // in the graph so the final AAC packet cannot be cut off by -frames:v.
        const auto timescale = QString::number(std::lcm(settings.fps * 1000, sampleRate));
        args += {"-map", QString("%1:v:0").arg(inputIndex), "-map", "[a]", "-map_metadata", "-1",
            "-map_chapters", "-1", "-c:v", "copy", "-video_track_timescale", timescale,
            "-movie_timescale", timescale, "-c:a", "aac", "-b:a", "192k", "-movflags", "+faststart", "output.mp4"};
        launch(Step::Remix, ffmpeg, args);
        return;
    }
    if (inputStill) {
        args += {"-map", "[inputStill]", "-frames:v", "1", "-c:v", "png", "-pix_fmt", "rgba",
                 "-update", "1", "-f", "image2", "effect-input.png"};
        launch(Step::EffectInput, ffmpeg, args);
        return;
    }
    if (!glShader.isEmpty()) {
        args += {"-map", "[glfrom]", "-threads", "1", "-c:v", "rawvideo", "-f", "rawvideo", "gl-before.rgba",
            "-map", "[glto]", "-threads", "1", "-c:v", "rawvideo", "-f", "rawvideo", "gl-after.rgba"};
        if (!resumeGpu && !pictureOnly())
            args += {"-map", "[a]", "-c:a", "pcm_s16le", "gl-audio.wav"};
        launch(Step::GpuCapture, ffmpeg, args);
        return;
    }
    args += {"-map", "[v]"};
    if (!pictureOnly())
        args += {"-map", resumeGpu ? "1:a:0" : "[a]"};
    if (!studioFxGraph.isEmpty()) {
        args += {"-frames:v", QString::number(renderFrames), "-c:v", "ffv1", "-level", "3", "-pix_fmt", "yuv420p"};
        if (!pictureOnly())
            args += {"-c:a", "pcm_s16le"};
        args << "studio-fx-source.mkv";
        launch(Step::StudioFxIntermediate, ffmpeg, args);
        return;
    }
    encodeWindow(std::move(args), !originals.isEmpty());
}

QStringList VideoExport::colorRefreshOptions(RenderWindow window) const
{
    // OpenH264 can retain stale chroma for an entire Hold when the
    // luminance barely changes. Preview NVENC can show a weaker version.
    // Leave delivery bitrate targets and hardware masters unchanged.
    if ((encoderIndex != 2 && !(encoderIndex == 0 && settings.preview))
        || (!settings.preview && studioTargetMbps(settings.studioEncodeProfile) > 0))
        return {};

    // Sparse cuts only. Never turn a dense animation into an intra-only
    // export, and don't force the first frame of a new encode twice.
    const auto fps = settings.fps;
    const auto budget = qBound(4LL, window.frames * 4 / fps, 8192LL);
    QSet<qint64> cuts;
    for (const auto& layer : layers) {
        if (layer.clip.track < 0 || layer.firstFrame >= window.firstFrame + window.frames
            || layer.firstFrame + layer.frames <= window.firstFrame)
            continue;
        const auto phase = samplePhase(layer.clip, fps);
        for (const auto& effect : layer.clip.creativeEffects) {
            if (!effect.enabled || effect.keys.size() < 2 || !effect.id.startsWith("color.")) continue;
            for (qsizetype i = 1; i < effect.keys.size(); ++i) {
                const auto& key = effect.keys.at(i);
                if (key.easing != "hold" || key.value == effect.keys.at(i - 1).value) continue;
                // First frame whose rounded local millisecond reaches the key.
                const auto ticks = (2 * (key.timeMs - effect.keyOffsetMs) - 1) * fps - 2 * phase;
                if (ticks <= 0) continue;
                const auto local = (ticks + 1999) / 2000 - layer.sourceFrame;
                const auto frame = layer.firstFrame + local - window.firstFrame;
                if (local < 0 || local >= layer.frames || frame <= 0 || frame >= window.frames) continue;
                cuts.insert(frame);
                if (cuts.size() > budget) return {};
            }
        }
    }
    if (cuts.isEmpty()) return {};
    auto ordered = cuts.values();
    std::sort(ordered.begin(), ordered.end());
    QByteArray times;
    for (const auto frame : std::as_const(ordered)) {
        if (!times.isEmpty()) times += ',';
        // FFmpeg can round an exact 2/3 second up to the next frame.
        times += QByteArray::number((frame - .25) / fps, 'f', 7);
    }
    if (times.size() <= 1024)
        return {"-force_key_frames", QString::fromLatin1(times)};

    // Avoid Windows command-line limits for long edits. The file lives
    // only in this job's temporary directory, including during retries.
    QTemporaryFile list(temporary->filePath("color-keys-XXXXXX.txt"));
    if (!list.open() || list.write(times) != times.size() || !list.flush()) {
        qWarning() << "Cannot write the optional color refresh list:" << list.errorString();
        return {};
    }
    list.setAutoRemove(false);
    return {"-/force_key_frames", QFileInfo(list.fileName()).fileName()};
}

VideoExport::DeliverySignal VideoExport::deliverySignal() const
{
    if (outputMode != Output::Movie) return DeliverySignal::Automatic;
    if ((!settings.preview && !settings.studioEncodeProfile.isEmpty()) || convertsHdr())
        return DeliverySignal::Limited709;
    if (!studioFxGraph.isEmpty() || activeStudioMotion(settings.studioMotion))
        return DeliverySignal::Automatic;

    // Preserve a native SDR signal only with explicit, unanimous source
    // declarations in this export range. Never infer it from resolution,
    // a single matrix field, or the first picture in a mixed edit.
    auto signal = DeliverySignal::Automatic;
    for (const auto& layer : layers) {
        const auto& clip = layer.clip;
        if (clip.track < 0 || clip.isTitle()) continue;
        const auto stream = streamCache.constFind(clip.path);
        if (stream == streamCache.cend()) return DeliverySignal::Automatic;
        if (stream->video < 0) continue;
        if (stream->still || !layer.motionPath.isEmpty() || clip.transitionStyle.startsWith("gpu.")
            || (!stream->limited709 && !stream->full709)) return DeliverySignal::Automatic;
        const auto next = stream->full709 ? DeliverySignal::Full709 : DeliverySignal::Limited709;
        if (signal != DeliverySignal::Automatic && signal != next) return DeliverySignal::Automatic;
        signal = next;
    }
    return signal;
}

QStringList VideoExport::deliveryEncoderSettings() const
{
    auto args = encoderSettings(encoderIndex, settings);
    if (settings.timelinePlayback && settings.studioEncodeProfile.isEmpty()) {
        // Bound random access after pause or EOF. Otherwise the default
        // 250-picture GOP can force almost the entire edit to decode.
        const auto length = QString::number(qBound(1, settings.fps / 2, 30));
        const auto gop = args.indexOf("-g");
        if (gop >= 0) args[gop + 1] = length;
        else args += {"-g", length};
    }
    args += {"-pix_fmt", "yuv420p"};
    // Request the real matrix/range before writing the H.264 sequence
    // header. The Windows encoders may drop part or all of the signal.
    const auto signal = deliverySignal();
    if (signal != DeliverySignal::Automatic) {
        const bool full = signal == DeliverySignal::Full709;
        args += {"-color_range", full ? "pc" : "tv", "-colorspace", "bt709",
            "-color_primaries", "bt709", "-color_trc", "bt709", "-bsf:v",
            QStringLiteral("h264_metadata=colour_primaries=1:transfer_characteristics=1:"
                           "matrix_coefficients=1:video_full_range_flag=%1").arg(int(full))};
    }
    return args;
}

void VideoExport::streamReview(QStringList args)
{
    const bool video = outputMode == Output::ReviewPicture;
    // Append each bounded graph to the same lane without encoding,
    // concatenating or restarting either playback clock.
    const auto through = [&](qint64 frames) {
        return video ? frames * settings.width * settings.height * 3 / 2
                     : samplesFor(frames, settings.fps) * 4;
    };
    const auto& window = windows.at(renderIndex);
    const auto budget = through(totalFrames);
    expectedBytes = through(window.firstFrame + window.frames);
    if (!review || budget <= 0 || budget > (video ? 512LL : 12LL) * 1024 * 1024
        || expectedBytes > budget || through(window.firstFrame) != review->data.size()) {
        finish(false, tr("Draft exceeds the review memory budget."));
        return;
    }
    review->data.reserve(budget);
    const auto progress = args.indexOf("-progress");
    if (progress >= 0) args.remove(progress, 2);
    args << "pipe:1";
    launch(Step::Review, ffmpeg, args);
}

void VideoExport::encodeWindow(QStringList args, bool useOriginals)
{
    args += {"-map_metadata", "-1", "-frames:v", QString::number(windows[renderIndex].frames)};
    if (outputMode == Output::ReviewPicture) {
        args += {"-an", "-c:v", "rawvideo", "-threads:v", "1", "-pix_fmt", "yuv420p", "-f", "rawvideo"};
        streamReview(std::move(args));
        return;
    }
    if (outputMode == Output::PausedFrame) {
        // All composition paths converge here, including the last GPU
        // transition and the Studio compatibility pass. Stream exactly
        // one raw picture, with no codec, MP4, or player startup.
        pausedImage = QImage(settings.width, settings.height, QImage::Format_RGBA8888);
        if (pausedImage.isNull() || windows.size() != 1 || totalFrames != 1) {
            finish(false, tr("Could not allocate a single timeline picture."));
            return;
        }
        const auto progress = args.indexOf("-progress");
        if (progress >= 0) args.remove(progress, 2);
        args += {"-an", "-threads:v", "1", "-pix_fmt", "rgba", "-f", "rawvideo", "pipe:1"};
        launch(Step::PausedFrame, studioFxGraph.isEmpty() ? ffmpeg : studioFxFFmpeg, args);
        if (useOriginals && step == Step::PausedFrame) {
            // QProcess drains this asynchronously. Never block the viewer
            // waiting for stdin or for the filtered picture on stdout.
            originalSent = true;
            for (const auto& sample : std::as_const(pausedOriginals)) {
                if (process.write(sample->planes) != sample->planes.size()) {
                    process.kill();
                    return;
                }
            }
            process.closeWriteChannel();
        }
        return;
    }
    // Studio HQ segmented renders retain lossless video/PCM until the final encode.
    if (windows.size() > 1 && !settings.preview && !settings.studioEncodeProfile.isEmpty()) {
        args += {"-c:v", "ffv1", "-level", "3", "-pix_fmt", "yuv420p",
            "-color_range", "tv", "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
            "-c:a", "pcm_s16le",
            renderPartName(renderIndex, true)};
        launch(Step::Render, studioFxGraph.isEmpty() ? ffmpeg : studioFxFFmpeg, args);
        return;
    }
    args += deliveryEncoderSettings();
    args += colorRefreshOptions(windows.at(renderIndex));
    const auto timescale = QString::number(std::lcm(settings.fps * 1000, sampleRate));
    if (settings.studioEncodeProfile.isEmpty() || settings.preview)
        args += {"-bf", "0"};
    args += {"-video_track_timescale", timescale, "-movie_timescale", timescale};
    if (windows.size() == 1)
        args += {"-c:a", "aac", "-b:a", "192k", "-movflags", "+faststart", "output.mp4"};
    else
        args += {"-c:a", "pcm_s16le", renderPartName(renderIndex)};
    launch(Step::Render, studioFxGraph.isEmpty() ? ffmpeg : studioFxFFmpeg, args);
}

void VideoExport::assemble()
{
    QFile list(temporary->filePath("composition.ffconcat"));
    QByteArray bytes("ffconcat version 1.0\n");
    const bool lossless = !settings.preview && !settings.studioEncodeProfile.isEmpty();
    for (qsizetype i = 0; i < windows.size(); ++i) {
        bytes += "file " + renderPartName(i, lossless).toLatin1() + '\n';
        bytes += "duration " + QByteArray::number(windows[i].frames / double(settings.fps), 'f', 9) + '\n';
    }
    const bool saved = list.open(QIODevice::WriteOnly | QIODevice::Truncate) && list.write(bytes) == bytes.size()
        && list.flush();
    list.close();
    if (!saved) {
        finish(false, tr("Could not write the export assembly list."));
        return;
    }
    const auto timescale = QString::number(std::lcm(settings.fps * 1000, sampleRate));
    QStringList args{"-hide_banner", "-loglevel", "error", "-nostdin", "-y",
        "-progress", "pipe:1", "-abort_on", "empty_output_stream", "-protocol_whitelist", "file",
        "-f", "concat", "-i", "composition.ffconcat", "-map", "0:v:0", "-map", "0:a:0"};
    if (lossless) {
        // NUT preserves the fine timebase but drops the matrix and range.
        // Declare the window's actual encoding to prevent a second conversion.
        args += {"-vf", QString("setparams=colorspace=bt709:range=tv:color_trc=bt709:color_primaries=bt709,fps=%1")
            .arg(settings.fps), "-frames:v", QString::number(totalFrames)};
        args += deliveryEncoderSettings();
        args += colorRefreshOptions({0, totalFrames});
    } else
        args += {"-c:v", "copy"};
    args += {"-c:a", "aac", "-b:a", "192k", "-movflags", "+faststart",
        "-video_track_timescale", timescale, "-movie_timescale", timescale, "output.mp4"};
    launch(Step::Assemble, ffmpeg, args);
}

void VideoExport::launch(Step nextStep, const QString& program, const QStringList& arguments)
{
    const bool afterGpu = step == Step::GpuRender;
    step = nextStep;
    standardOutput.clear();
    standardError.clear();
    const auto pressure = CazyRam::pressure();
    if (!pressure.isEmpty()) {
        finish(false, pressure);
        return;
    }
    ramWatch.start();
    process.start(program, arguments);
    if (step != nextStep)
        return;
    if (nextStep == Step::GpuCapture)
        emit stageChanged(tr("Preparing GPU transition %1").arg(glShader));
    else if (nextStep == Step::GpuRender)
        emit stageChanged(tr("Rendering GPU transition %1").arg(glShader));
    else if (afterGpu)
        emit stageChanged(tr("Compositing and encoding"));
}

void VideoExport::readOutput()
{
    if (step == Step::Review) {
        // QProcess owns a second buffer until read. Move directly into the
        // reserved lane instead of allocating/copying a full extra burst
        // on the UI thread when several decoded frames arrive at once.
        if (cancelled || !review || expectedBytes < 0) {
            process.readAllStandardOutput();
            return;
        }
        auto& data = review->data;
        while (const auto ready = process.bytesAvailable()) {
            const auto before = data.size();
            if (ready > expectedBytes - before) {
                expectedBytes = -1;
                process.kill();
                return;
            }
            data.resizeForOverwrite(before + ready);
            const auto count = process.read(data.data() + before, ready);
            if (count == ready) break;
            data.resize(before + qMax(0LL, count));
            if (count <= 0) break;
        }
        return;
    }
    if (step == Step::PausedFrame) {
        const auto chunk = process.readAllStandardOutput();
        if (pausedBytes < 0 || chunk.size() > pausedImage.sizeInBytes() - pausedBytes) {
            pausedBytes = -1;
        } else if (!chunk.isEmpty()) {
            std::memcpy(pausedImage.bits() + pausedBytes, chunk.constData(), chunk.size());
            pausedBytes += chunk.size();
        }
        return;
    }
    standardOutput += process.readAllStandardOutput();
    if (step == Step::Probe || step == Step::ProbeRemix || step == Step::PrepareStudioFx || step == Step::CheckRubberBand)
        return;
    for (auto end = standardOutput.indexOf('\n'); end >= 0; end = standardOutput.indexOf('\n')) {
        const auto line = standardOutput.first(end).trimmed();
        standardOutput.remove(0, end + 1);
        if (step == Step::PrepareStudioMotion) {
            if (line.startsWith("motion_stage=")) {
                motionActivity.restart();
                emit stageChanged(QString::fromUtf8(line.mid(13)));
            } else if (line.startsWith("motion_progress=")) {
                bool valid = false;
                const int next = qBound(0, line.mid(16).toInt(&valid), 10000);
                if (valid && next > motionProgress) {
                    motionProgress = next;
                    motionActivity.restart();
                    emit progressChanged(next * 70 / 10000);
                }
            }
            continue;
        }
        if (!line.startsWith("out_time_us="))
            continue;
        bool ok = false;
        const auto timestamp = line.sliced(12).toLongLong(&ok);
        if (ok) {
            const auto frames = timestamp * (settings.fps / 1000000.0);
            if (step == Step::Assemble) {
                const bool lossless = !settings.preview && !settings.studioEncodeProfile.isEmpty();
                const int value = (lossless ? 70 : 95) + int((lossless ? 29 : 4) * std::clamp(frames / totalFrames, 0.0, 1.0));
                emit progressChanged(motionPrepared ? 70 + value * 29 / 99 : value);
            } else if (step == Step::Render || step == Step::Remix) {
                const auto window = windows[renderIndex];
                const auto completed = window.firstFrame + std::clamp(frames, 0.0, double(window.frames));
                const bool lossless = windows.size() > 1 && !settings.preview && !settings.studioEncodeProfile.isEmpty();
                const int value = int((windows.size() == 1 ? 99 : lossless ? 70 : 95) * completed / totalFrames);
                emit progressChanged(motionPrepared ? 70 + value * 29 / 99 : value);
            }
        }
    }
}

void VideoExport::readErrors()
{
    standardError += process.readAllStandardError();
    constexpr qsizetype maxErrorBytes = 4096;
    if (standardError.size() > maxErrorBytes)
        standardError = standardError.last(maxErrorBytes);
}

void VideoExport::processFinished(int code, QProcess::ExitStatus status)
{
    ramWatch.stop();
    ramJob.close();
    readOutput();
    readErrors();
    if (cancelled) {
        finish(false, ramFailure.isEmpty() ? tr("Export cancelled.") : ramFailure);
        return;
    }
    const bool failed = code != 0 || status != QProcess::NormalExit;
    if (step == Step::CheckRubberBand) {
        const auto version = QString::fromLatin1(standardOutput + standardError).trimmed();
        if (failed || QVersionNumber::fromString(version).majorVersion() < 3)
            stretchTool = StretchTool::Unsupported;
        else
            stretchTool = version == "4.0.0" ? StretchTool::Version400 : StretchTool::Portable;
        prepareVelocityAudio();
        return;
    }
    if (step == Step::VelocityStretch || step == Step::VelocityDecode) {
        auto& layer = layers[velocityIndex];
        const QFileInfo output(temporary->filePath(layer.velocityAudio));
        const bool missing = step == Step::VelocityStretch && (!output.isFile() || output.size() <= 44);
        if ((failed || missing) && layer.clip.velocity.isEmpty()) {
            const auto warning = tr("Rubber Band failed. Using FFmpeg atempo for slow audio. Timing may be less precise.");
            qWarning().noquote() << warning << QString::fromLocal8Bit(standardError).trimmed();
            emit stageChanged(warning);
            layer.velocityAudio.clear();
            QFile::remove(temporary->filePath("velocity-input.wav"));
            ++velocityIndex;
            prepareVelocityAudio();
            return;
        }
        if (missing && !failed) {
            finish(false, tr("Rubber Band did not produce speed-ramped audio."));
            return;
        }
    }
    if (failed) {
        if ((standardError.contains("zscale") || standardError.contains("tonemap")) && convertsHdr()) {
            finish(false, tr("HDR to SDR conversion failed. Use the bundled FFmpeg with zscale and tonemap, or an SDR BT.709 copy.")
                + "\n" + QString::fromLocal8Bit(standardError).trimmed());
            return;
        }
        const auto radialError = radialDeviceError(process.arguments(), standardError);
        if (!radialError.isEmpty()) {
            finish(false, radialError + "\n" + QString::fromLocal8Bit(standardError).trimmed());
            return;
        }
        if ((step == Step::Render || step == Step::StudioFxIntermediate) && gpuComposite) {
            gpuEnabled = false;
            render();
            return;
        }
        // OpenH264 now supports the Studio targets. Media Foundation lacks
        // the same controls, so keep it for legacy, preview and High only.
        const int lastEncoder = !settings.studioEncodeProfile.isEmpty() && !settings.preview
            && settings.studioEncodeProfile != "High" ? 2 : 3;
        if (step == Step::Assemble && !settings.preview && !settings.studioEncodeProfile.isEmpty() && encoderIndex < lastEncoder) {
            ++encoderIndex;
            assemble();
            return;
        }
        if (step == Step::Render && encoderIndex < lastEncoder && !(windows.size() > 1 && !settings.preview && !settings.studioEncodeProfile.isEmpty())) {
            ++encoderIndex;
            // Rebuild every segment when the encoder changes so the muxer can copy one video stream.
            renderIndex = 0;
            emit progressChanged(motionPrepared ? 70 : 0);
            render();
            return;
        }
        const auto detail = QString::fromLocal8Bit(standardError).trimmed();
        finish(false, detail.isEmpty() ? tr("The export process stopped unexpectedly.") : detail);
        return;
    }

    if (step == Step::Review) {
        if (!review || expectedBytes <= 0 || review->data.size() != expectedBytes) {
            finish(false, tr("The renderer returned an incomplete preview stream."));
            return;
        }
        for (const auto& stamp : std::as_const(pausedSources)) {
            if (!stamp.intact()) {
                finish(false, tr("Media changed during playback."));
                return;
            }
        }
        if (++renderIndex < windows.size()) render();
        else finish(true, {});
        return;
    }
    if (step == Step::PausedFrame) {
        if (pausedBytes != pausedImage.sizeInBytes()) {
            finish(false, tr("The renderer returned an incomplete timeline picture."));
            return;
        }
        for (const auto& stamp : std::as_const(pausedSources)) {
            if (!stamp.intact()) {
                finish(false, tr("Media changed while preparing the timeline picture."));
                return;
            }
        }
        finish(true, {});
        return;
    }
    if (step == Step::EffectInput) {
        {
            QImageReader reader(temporary->filePath("effect-input.png"), "png");
            const auto size = reader.size();
            if (!size.isEmpty() && size.width() <= settings.width && size.height() <= settings.height)
                inputImage = reader.read();
        }
        if (inputImage.isNull()) {
            finish(false, tr("Could not read the effect input frame."));
            return;
        }
        finish(true, {});
        return;
    }
    if (step == Step::PrepareStudioFx) {
        QFile graph(temporary->filePath("studio-fx.ffgraph"));
        if (!graph.open(QIODevice::ReadOnly) || graph.size() > 1024 * 1024) {
            finish(false, tr("Could not read the Studio Visual FX graph."));
            return;
        }
        studioFxGraph = QString::fromUtf8(graph.readAll()).trimmed();
        if (studioFxGraph.isEmpty()) {
            finish(false, tr("Studio Visual FX did not return a rendering graph."));
            return;
        }
        probeNext();
        return;
    }
    if (step == Step::ProbeRemix) {
        const auto videos = QJsonDocument::fromJson(standardOutput).object().value("streams").toArray();
        const auto video = videos.size() == 1 ? videos.first().toObject() : QJsonObject{};
        if (!remixSource.intact() || !standardError.trimmed().isEmpty() || video.value("codec_name").toString() != "h264"
            || video.value("disposition").toObject().value("attached_pic").toInt(-1) != 0
            || video.value("width").toInt() != settings.width || video.value("height").toInt() != settings.height
            || video.value("start_pts").toInteger(-1) != 0
            || video.value("avg_frame_rate").toString() != QString::number(settings.fps) + "/1"
            || video.value("nb_frames").toString().toLongLong() != totalFrames
            || video.value("nb_read_packets").toString().toLongLong() != totalFrames) {
            finish(false, tr("The cached picture is incomplete or no longer matches this preview."));
            return;
        }
        probeNext();
        return;
    }
    if (step == Step::Probe) {
        Streams streams;
        const auto object = QJsonDocument::fromJson(standardOutput).object();
        const auto format = object.value("format").toObject().value("format_name").toString();
        streams.still = format.endsWith(QStringLiteral("_pipe")) || format == QStringLiteral("image2");
        for (const auto& entry : object.value("streams").toArray()) {
            const auto stream = entry.toObject();
            const auto type = stream.value("codec_type").toString();
            if (type == "video" && streams.video < 0
                && stream.value("disposition").toObject().value("attached_pic").toInt() == 0) {
                streams.video = stream.value("index").toInt(-1);
                streams.reorderedVideo = stream.value("has_b_frames").toInt() > 0;
                // Differing rates or unknown cadence can hide long holds.
                const auto rate = stream.value("r_frame_rate").toString();
                if (rate == stream.value("avg_frame_rate").toString()) {
                    const auto denominator = rate.section('/', 1).toInt();
                    if (denominator > 0) streams.constantFps = rate.section('/', 0, 0).toInt() / double(denominator);
                }
                streams.squareUnrotated = stream.value("sample_aspect_ratio").toString() == "1:1";
                for (const auto& side : stream.value("side_data_list").toArray())
                    if (side.toObject().value("side_data_type").toString().contains("Display Matrix", Qt::CaseInsensitive))
                        streams.squareUnrotated = false;
                streams.width = stream.value("width").toInt();
                streams.height = stream.value("height").toInt();
                const auto base = stream.value("time_base").toString();
                const qint64 tick = qint64(base.section('/', 0, 0).toInt()) * 1000;
                const auto den = base.section('/', 1).toInt();
                if (tick > 0 && den > 0) {
                    // Smallest positive whole-ms step exactly representable
                    // on this stream (e.g. 25 ms at 1/15360). Avoid unbounded
                    // preroll for malformed or unusually coarse clocks.
                    const auto stepMs = tick / std::gcd(tick, den);
                    if (stepMs <= 1001) streams.videoSeekGridMs = int(stepMs);
                }
                const auto pixelFormat = stream.value("pix_fmt").toString();
                const bool declared709 = stream.value("color_primaries").toString() == "bt709"
                    && stream.value("color_transfer").toString() == "bt709"
                    && stream.value("color_space").toString() == "bt709";
                const auto range = stream.value("color_range").toString();
                streams.limited709 = declared709 && pixelFormat == "yuv420p" && range == "tv";
                streams.full709 = declared709 && (pixelFormat == "yuv420p" || pixelFormat == "yuvj420p") && range == "pc";
                streams.displayFilter = sourceDisplayFilter(stream, streams.displayError);
                streams.alpha = pixelFormat == "pal8" || pixelFormat == "argb" || pixelFormat == "abgr"
                    || pixelFormat.startsWith("rgba") || pixelFormat.startsWith("bgra")
                    || pixelFormat.startsWith("yuva") || pixelFormat.startsWith("ayuv")
                    || pixelFormat.startsWith("gbrap") || pixelFormat.startsWith("ya");
            }
            if (type == "audio" && streams.audio < 0) {
                streams.audio = stream.value("index").toInt(-1);
                streams.audioChannels = stream.value("channels").toInt();
                const auto base = stream.value("time_base").toString();
                const auto num = base.section('/', 0, 0).toInt();
                const auto den = base.section('/', 1).toInt();
                streams.coarseAudio = num > 0 && den > 0 && qint64(num) * sampleRate > den;
            }
        }
        const auto& path = layers[probeIndex].clip.path;
        if (streams.video < 0 && streams.audio < 0) {
            finish(false, tr("No audio or video stream found in %1.").arg(QFileInfo(path).fileName()));
            return;
        }
        if (outputMode == Output::PausedFrame || review) {
            const auto stamp = pausedSources.value(path);
            if (!stamp.intact()) {
                finish(false, tr("Media changed while reading its stream information."));
                return;
            }
            pausedProbes.insert(path, new Probe{stamp, streams});
        }
        streamCache.insert(path, streams);
        probeNext();
        return;
    }

    if (step == Step::NormalizeStereo) {
        prepareVelocityAudio();
        return;
    }
    if (step == Step::VelocityDecode) {
        const auto& layer = layers[velocityIndex];
        const auto& clip = layer.clip;
        const auto span = stretchSpan(clip, layer.sourceFrame, layer.frames, layer.prerollFrames,
                                      settings.fps, layer.audioHandleMs);
        const auto duration = clip.localTimeForSource(span.lastMs) - clip.localTimeForSource(span.firstMs);
        // R3 keeps very long constant stretches sharper. For ordinary
        // slow motion and changing rates the short R2 window tracks the
        // map more closely without transient-driven timing adjustments.
        QStringList args = clip.velocity.isEmpty() && clip.speed < .2
            ? QStringList{"-3"} : QStringList{"-2", "--window-short", "--no-transients"};
        args += {"--duration", number(duration / 1000.)};
        if (!clip.velocity.isEmpty())
            args += {"--timemap", "velocity-map.txt"};
        args += {"velocity-input.wav", layer.velocityAudio};
        launch(Step::VelocityStretch, rubberBand, args);
        return;
    }
    if (step == Step::VelocityStretch) {
        auto& layer = layers[velocityIndex];
        if (outputMode == Output::ReviewSound) rememberStretch(layer);
        if (!layer.stereoAudio.isEmpty()) {
            QFile::remove(temporary->filePath(layer.stereoAudio));
            layer.stereoAudio.clear();
        }
        QFile::remove(temporary->filePath("velocity-input.wav"));
        QFile::remove(temporary->filePath("velocity-map.txt"));
        ++velocityIndex;
        prepareVelocityAudio();
        return;
    }
    if (step == Step::PrepareStudioMotion) {
        motionPrepared = true;
        emit progressChanged(70);
        emit stageChanged(tr("Compositing and encoding"));
        render();
        return;
    }

    if (step == Step::GpuCapture) {
        const auto worker = QDir(QCoreApplication::applicationDirPath()).filePath("CazyAI.exe");
        launch(Step::GpuRender, worker, {"--gpu-transition-worker", glShader, QString::number(settings.width),
            QString::number(settings.height), QString::number(windows[renderIndex].frames), QString::number(glStart),
            QString::number(glLength), QString::number(settings.fps)});
        return;
    }
    if (step == Step::StudioFxIntermediate) {
        // The compatibility binary hosts the original filters while the bundled
        // FFmpeg handles composition, including options added after FFmpeg 7.
        gpuComposite = false;
        QStringList args{"-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-progress", "pipe:1",
            "-i", "studio-fx-source.mkv", "-filter_complex", "[0:v:0]" + studioFxGraph + "[v]",
            "-map", "[v]"};
        if (!pictureOnly())
            args += {"-map", "0:a:0"};
        encodeWindow(std::move(args));
        return;
    }
    if (step == Step::GpuRender) {
        QFile::remove(temporary->filePath("gl-before.rgba"));
        QFile::remove(temporary->filePath("gl-after.rgba"));
        if (glNextLayer > 0) {
            // The next capture finishes reading gl-result before another
            // shader worker can overwrite it. All files are per export.
            render(glNextLayer);
            return;
        }
        QStringList args{"-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-progress", "pipe:1"};
        args += gpuResultInputs();
        if (studioFxGraph.isEmpty())
            args += {"-map", "0:v:0"};
        else
            args += {"-filter_complex", "[0:v:0]" + studioFxGraph + "[v]", "-map", "[v]"};
        if (!pictureOnly())
            args += {"-map", "1:a:0"};
        encodeWindow(std::move(args));
        return;
    }

    if (step == Step::Render && windows.size() > 1) {
        ++renderIndex;
        if (renderIndex < windows.size())
            render();
        else
            assemble();
        return;
    }
    publishOutput();
}

void VideoExport::publishOutput()
{
    if (remixing()) {
        // Use a same-volume, no-overwrite publish. The original cache file
        // stays playable even if it changes during an asynchronous remix.
        if (!remixSource.intact() || !standardError.trimmed().isEmpty()
            || !QFile::rename(temporary->filePath("output.mp4"), destination)) {
            finish(false, tr("The preview cache changed or the remixed preview could not be saved."));
            return;
        }
        emit progressChanged(100);
        finish(true, destination);
        return;
    }
    std::error_code error;
    if (step != Step::Transfer) {
        const auto sourceVolume = QStorageInfo(temporary->path()).device();
        const auto destinationVolume = QStorageInfo(QFileInfo(destination).absolutePath()).device();
        if (sourceVolume != destinationVolume) {
            delivery = std::make_unique<QTemporaryDir>(QFileInfo(destination).absoluteDir().filePath(".CazyAI-deliver-XXXXXX"));
            if (!delivery->isValid()) {
                finish(false, tr("Could not prepare a delivery folder on the export drive."));
                return;
            }
            launch(Step::Transfer, ffmpeg, {"-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                "-i", temporary->filePath("output.mp4"), "-map", "0", "-c", "copy", "-movflags", "+faststart",
                delivery->filePath("output.mp4")});
            return;
        }
    }
    const auto staged = (delivery ? delivery.get() : temporary.get())->filePath("output.mp4");
    // Publish the completed file with one same-filesystem rename.
    std::filesystem::rename(staged.toStdU16String(), destination.toStdU16String(), error);
    if (error) {
        finish(false, tr("Could not save the completed video. Check that the destination is writable and closed."));
        return;
    }
    emit progressChanged(100);
    finish(true, destination);
}

void VideoExport::finish(bool success, const QString& detail)
{
    const QString message = detail;
    ramWatch.stop();
    ramJob.close();
    step = Step::Idle;
    remixSource = {};
    review.reset();
    temporary.reset();
    delivery.reset();
    layers.clear();
    windows.clear();
    streamCache.clear();
    pausedSources.clear();
    pausedOriginals.clear();
    if (!success)
        pausedImage = {};
    emit finished(success, message);
}

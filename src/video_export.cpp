#include "video_export.h"
#include "storage_paths.h"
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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <QTransform>
#include <QGlyphRun>
#include <QTextBoundaryFinder>
#include <QTextLayout>
#include <QMap>
#include <QStandardPaths>
#include <QTimer>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <numeric>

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

qint64 frameHistory(const EditClip& clip, qint64 position, int fps)
{
    const int timeHistory = clip.motionInterpolation ? qMax(4, fps / 2) : (!clip.velocity.isEmpty() ? 2 : 0);
    return qMin(position, qint64(qMax(timeHistory, clip.motionBlurFrames - 1)));
}

QStringList velocityVideoFilters(const EditClip& clip, double startMs, double sourceLength, int fps,
    const QSize& processingSize)
{
    QStringList filters{QString("trim=start=0:end=%1").arg(number(sourceLength)), "settb=AVTB",
        clip.velocity.isEmpty() ? QString("setpts=PTS/%1").arg(number(clip.speed))
            : velocityFilter(clip.velocity, startMs)};
    if (clip.motionInterpolation) {
        filters << QString("scale=%1:%2:flags=lanczos").arg(processingSize.width()).arg(processingSize.height())
            << "format=yuv420p" << "tpad=stop_mode=clone:stop_duration=1"
            << QString("minterpolate=fps=%1:mi_mode=mci:mc_mode=aobmc:me_mode=bidir:me=epzs:vsbmc=1:scd=fdiff").arg(fps);
    }
    filters << "tpad=stop_mode=clone:stop=-1" << QString("fps=%1:start_time=0").arg(fps);
    return filters;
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

QPainterPath styledTitleShape(const EditClip& clip, QPainter& painter, const QFont& font, const QRect& rect,
    double localMs, double revealDuration)
{
    QPainterPath shape;
    shape.setFillRule(Qt::WindingFill);
    qsizetype visible = clip.title.size();
    if (revealDuration > 0 && localMs < revealDuration) {
        QList<qsizetype> ends;
        QTextBoundaryFinder boundaries(QTextBoundaryFinder::Grapheme, clip.title);
        for (auto end = boundaries.toNextBoundary(); end >= 0; end = boundaries.toNextBoundary())
            ends.append(end);
        if (!ends.isEmpty())
            visible = ends.at(qBound<qsizetype>(0, qsizetype(localMs / revealDuration * ends.size()), ends.size() - 1));
    }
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
            const auto revealDuration = qMin(double(style.revealMs), clip.durationMs() * .75);
            auto shape = styledTitleShape(clip, painter, font, rect, localMs, revealDuration);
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

bool renderTitle(const EditClip& clip, const ExportSettings& settings, const QString& path, double localMs = 0)
{
    return rasterTitle(clip, settings, localMs).save(path, "PNG");
}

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

QStringList imageFilters(const EditClip& clip, const ExportSettings& settings, qint64 sourceFrame)
{
    QStringList filters;
    if (clip.cropLeft + clip.cropRight > 0.0 || clip.cropTop + clip.cropBottom > 0.0) {
        filters << QStringLiteral("crop=w='max(2,iw*%1)':h='max(2,ih*%2)':x='iw*%3':y='ih*%4':exact=1")
                       .arg(number(1.0 - clip.cropLeft - clip.cropRight), number(1.0 - clip.cropTop - clip.cropBottom),
                            number(clip.cropLeft), number(clip.cropTop));
    }
    const bool fill = settings.canvas.mode == CanvasMode::Fill && !clip.isTitle();
    const bool hq = !settings.preview && !settings.studioEncodeProfile.isEmpty();
    filters << QStringLiteral("scale=%1:%2:force_original_aspect_ratio=%3:"
                              "force_divisible_by=2:reset_sar=1:flags=%4")
                   .arg(settings.width).arg(settings.height).arg(fill ? "increase" : "decrease", fill || hq ? "lanczos" : "bicubic");
    if (fill)
        filters << QStringLiteral("crop=%1:%2").arg(settings.width).arg(settings.height);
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
    const auto timeOffset = number(sourceFrame / double(settings.fps));
    const auto opacity = opacityFilter(clip, QStringLiteral("(T+%1)").arg(timeOffset));
    if (!opacity.isEmpty())
        filters << opacity;
    return filters;
}

QStringList transformFilters(const EditClip& clip, const ExportSettings& settings, qint64 sourceFrame)
{
    QStringList filters;
    const auto time = QStringLiteral("(t+%1)").arg(number(sourceFrame / double(settings.fps)));
    const auto rotation = animated(clip, &ClipTransform::rotation, time);
    if (rotation != "0") {
        filters << QStringLiteral("rotate=angle='(%1)*PI/180':ow='ceil(hypot(iw,ih)/2)*2':"
                                  "oh='ceil(hypot(iw,ih)/2)*2':fillcolor=black@0").arg(rotation);
    }
    const auto scale = animated(clip, &ClipTransform::scale, time);
    if (scale != "1") {
        filters << QStringLiteral("scale=w='max(2,2*trunc(iw*(%1)/2))':"
                                  "h='max(2,2*trunc(ih*(%1)/2))':eval=frame:flags=%2").arg(scale,
                                      !settings.preview && !settings.studioEncodeProfile.isEmpty() ? "lanczos" : "bicubic");
    }
    return filters;
}

QString positionOptions(const EditClip& clip, double timelineOrigin)
{
    const auto time = QStringLiteral("(t-(%1))").arg(number(timelineOrigin));
    return QStringLiteral("x='2*floor((W*(0.5+(%1))-w/2)/2)':y='2*floor((H*(0.5+(%2))-h/2)/2)'")
        .arg(animated(clip, &ClipTransform::x, time), animated(clip, &ClipTransform::y, time));
}

QString normalOverlay(const QString& position, bool gpu)
{
    const auto format = gpu ? QString() : QStringLiteral(":format=yuv420:alpha=straight");
    return (gpu ? QStringLiteral("overlay_cuda=") : QStringLiteral("overlay="))
        + position + QStringLiteral(":eof_action=pass:repeatlast=0") + format;
}

bool fitsCudaFrame(const EditClip& clip)
{
    if (clip.blend != BlendMode::Normal)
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

// Mirrors Studio v0.4.29 quality_engine.ultra_encode_args; native preview
// and legacy export settings remain unchanged unless explicitly selected.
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
        args += {"-g", QString::number(settings.fps * 2), "-profile:v", "high", "-pix_fmt", "yuv420p",
            "-color_range", "tv", "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709"};
        return args;
    }
    const int bitrate = qMax(256, qRound(16000.0 * settings.width * settings.height / (1920.0 * 1080)
                * settings.fps / 30.0 * std::exp2((20 - settings.quality) / 12.0)));
    const auto bitRate = QString::number(bitrate) + QStringLiteral("k");
    switch (encoder) {
    case 0: return {"-c:v", "h264_nvenc", "-preset", settings.preview ? "p3" : "p5", "-rc", "constqp", "-qp", quality};
    case 1: return {"-c:v", "libx264", "-preset", "fast", "-crf", quality};
    case 2: return {"-c:v", "libopenh264", "-b:v", bitRate};
    default: return {"-c:v", "h264_mf", "-b:v", bitRate};
    }
}
}

QImage titleRasterPreview(const EditClip& clip, int width, int height, double localMs)
{
    ExportSettings settings;
    settings.width = width;
    settings.height = height;
    return rasterTitle(clip, settings, localMs);
}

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
        process.kill();
    });
    connect(&process, &QProcess::finished, this, &VideoExport::processFinished);
    connect(&process, &QProcess::readyReadStandardOutput, this, &VideoExport::readOutput);
    connect(&process, &QProcess::readyReadStandardError, this, &VideoExport::readErrors);
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false, tr("Could not start the media tools. %1").arg(process.errorString()));
    });
}

VideoExport::~VideoExport()
{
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
    return qRound64(milliseconds * (settings.fps / 1000.0));
}

void VideoExport::start(const QList<EditClip>& input, const QString& target, const ExportSettings& options)
{
    if (isRunning())
        return;
    ramFailure.clear();
    motionPrepared = false;
    motionProgress = -1;
    motionActivity.invalidate();
    const auto pressure = CazyRam::pressure();
    if (!pressure.isEmpty()) {
        emit finished(false, pressure);
        return;
    }
    if (input.isEmpty() || target.isEmpty()) {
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

    const QFileInfo output(target);
    const auto canonicalTarget = output.canonicalFilePath();
    const auto storage = cazyStorageConfig();
    QHash<QString, QString> resolvedSources;
    qint64 sequenceEnd = 0;
    for (const auto& clip : input) {
        const bool validTiming = clip.startMs >= 0 && clip.endMs > clip.startMs && clip.timelineStartMs >= 0
            && std::isfinite(clip.speed) && clip.speed >= 0.10 && clip.speed <= 4.0;
        if (!validTiming || !validVelocityKeys(clip.velocity) || clip.durationMs() <= 0
            || clip.velocityShutter < 0 || clip.velocityShutter > 360
            || ((clip.motionInterpolation || clip.velocityShutter) && (clip.isTitle() || clip.track < 0))
            || (clip.isTitle() && !clip.velocity.isEmpty()) || clip.timelineStartMs > std::numeric_limits<qint64>::max() / 100000
            || clip.endMs > std::numeric_limits<qint64>::max() / 100000) {
            emit finished(false, tr("A timeline clip has an invalid placement, trim, or speed."));
            return;
        }
        if (!clip.isTitle() && !resolvedSources.contains(clip.path))
            resolvedSources.insert(clip.path, resolveCazyAsset(clip.path, storage));
        const auto source = QFileInfo(clip.path).canonicalFilePath();
        const auto cached = QFileInfo(resolvedSources.value(clip.path)).canonicalFilePath();
#ifdef Q_OS_WIN
        constexpr auto pathCase = Qt::CaseInsensitive;
#else
        constexpr auto pathCase = Qt::CaseSensitive;
#endif
        if (!clip.isTitle() && !canonicalTarget.isEmpty()
            && (canonicalTarget.compare(source, pathCase) == 0 || canonicalTarget.compare(cached, pathCase) == 0)) {
            emit finished(false, tr("Choose a separate MP4 destination to preserve the original media."));
            return;
        }
        sequenceEnd = qMax(sequenceEnd, qMax(frameAt(clip.timelineStartMs) + 1, frameAt(clip.timelineEndMs())));
    }

    const auto windowStart = qMin(sequenceEnd - 1, frameAt(qMin(options.rangeStartMs,
                                                               std::numeric_limits<qint64>::max() / 100000)));
    totalFrames = options.rangeDurationMs == 0 ? sequenceEnd - windowStart
        : qMin(sequenceEnd - windowStart, qMax<qint64>(1, frameAt(qMin(options.rangeDurationMs,
                                                                     std::numeric_limits<qint64>::max() / 100000))));
    const auto windowEnd = windowStart + totalFrames;
    layers.clear();
    for (const auto& clip : input) {
        const auto first = frameAt(clip.timelineStartMs);
        const auto last = qMax(first + 1, frameAt(clip.timelineEndMs()));
        const auto visibleStart = qMax(first, windowStart);
        const auto visibleEnd = qMin(last, windowEnd);
        if (visibleEnd <= visibleStart)
            continue;
        auto copy = clip;
        if (!clip.isTitle()) {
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
    }
    std::stable_sort(layers.begin(), layers.end(),
                     [](const Layer& a, const Layer& b) { return a.clip.track < b.clip.track; });

    const auto scratch = cazyTempDirectory();
    temporary = std::make_unique<QTemporaryDir>((scratch.isEmpty() ? output.dir() : QDir(scratch)).filePath(".CazyAI-export-XXXXXX"));
    delivery.reset();
    if (!temporary->isValid()) {
        finish(false, tr("Could not create a temporary folder in the export location."));
        return;
    }
    destination = output.absoluteFilePath();
    probeIndex = 0;
    velocityIndex = 0;
    renderIndex = 0;
    encoderIndex = settings.preferHardware ? 0 : 1;
    gpuEnabled = settings.preferHardware;
    cancelled = false;
    process.setWorkingDirectory(temporary->path());
    planRenderWindows();
    boundGpuWindows();
    if (activeStudioFx(settings.studioFx)) {
        studioFxFFmpeg = studioCompatibilityFFmpeg();
        if (studioFxFFmpeg.isEmpty()) {
            finish(false, tr("Studio Visual FX requires the Quality Lab compatibility FFmpeg."));
            return;
        }
        const auto python = QStandardPaths::findExecutable("python");
        if (python.isEmpty()) {
            finish(false, tr("Studio Visual FX requires the local Python runtime."));
            return;
        }
        for (const auto* file : {"engine.py", "quality_engine.py", "studio_fx_worker.py"}) {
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
        launch(Step::PrepareStudioFx, python, {"-B", "studio_fx_worker.py"});
        return;
    }
    probeNext();
}

void VideoExport::cancel()
{
    if (!isRunning())
        return;
    cancelled = true;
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
        return settings.preview && layer.clip.track >= 0 && layer.clip.blend != BlendMode::Normal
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
        if (!clip.isTitle() && !streamCache.contains(clip.path)) {
            launch(Step::Probe, ffprobe, {"-v", "error", "-protocol_whitelist", "file",
                "-show_entries", "stream=index,codec_type,width,height,channels:stream_disposition=attached_pic:format=format_name",
                "-of", "json", "-i", clip.path});
            return;
        }
        ++probeIndex;
    }
    prepareVelocityAudio();
}

void VideoExport::prepareVelocityAudio()
{
    while (velocityIndex < layers.size()) {
        auto& layer = layers[velocityIndex];
        const auto& clip = layer.clip;
        const auto streams = streamCache.value(clip.path);
        if ((clip.motionInterpolation || clip.velocityShutter) && (streams.video < 0 || streams.still)) {
            finish(false, tr("Motion interpolation and vector shutter require moving video."));
            return;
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
        if ((streams.audioChannels == 2 || splitMono) && clip.builtInAudioEnabled() && clip.volume > 0
            && settings.trackVolumes.value(clip.track, 1) > 0 && layer.stereoAudio.isEmpty()) {
            const auto localStart = qMax(0LL, layer.sourceFrame - layer.prerollFrames) * 1000. / settings.fps;
            const auto localEnd = (layer.sourceFrame + layer.frames + 1) * 1000. / settings.fps;
            layer.stereoSourceStartMs = clip.velocity.isEmpty()
                ? qMax(clip.startMs, qint64(std::floor(clip.sourceForLocalTime(localStart)))) : clip.startMs;
            const qint64 sourceEnd = clip.velocity.isEmpty()
                ? qMin(clip.endMs, qint64(std::ceil(clip.sourceForLocalTime(localEnd)))) : clip.endMs;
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
        if (!clip.velocity.isEmpty() && streams.audio >= 0 && clip.builtInAudioEnabled() && clip.volume > 0
            && settings.trackVolumes.value(clip.track, 1) > 0) {
            if (rubberBand.isEmpty()) {
                const auto managed = QDir(cazyStorageConfig().primary).filePath("Dependencies/RubberBand/rubberband.exe");
                rubberBand = QDir::isAbsolutePath(managed) && QFileInfo(managed).isFile()
                    ? managed : QStandardPaths::findExecutable("rubberband");
            }
            if (rubberBand.isEmpty()) {
                finish(false, tr("Clip audio on a speed ramp needs the local Rubber Band utility. Separate the music or mute the source audio to render visual-only ramps."));
                return;
            }
            const auto sourceSamples = (clip.endMs - clip.startMs) * (sampleRate / 1000);
            const auto outputSamples = qRound64(clip.localTimeForSource(clip.endMs) * (sampleRate / 1000));
            QList<qint64> anchors{0, sourceSamples};
            for (qint64 sample = sampleRate / 8; sample < sourceSamples; sample += sampleRate / 8)
                anchors.append(sample);
            for (const auto& key : clip.velocity)
                if (key.sourceMs > clip.startMs && key.sourceMs < clip.endMs)
                    anchors.append((key.sourceMs - clip.startMs) * (sampleRate / 1000));
            std::sort(anchors.begin(), anchors.end());
            QByteArray map;
            qint64 lastInput = -1;
            qint64 lastOutput = -1;
            for (const auto sample : anchors) {
                const auto position = qRound64(clip.localTimeForSource(clip.startMs + sample * (1000.0 / sampleRate))
                    * (sampleRate / 1000));
                if (sample == sourceSamples || sample == lastInput || position <= lastOutput || position >= outputSamples)
                    continue;
                map += QByteArray::number(sample) + ' ' + QByteArray::number(position) + '\n';
                lastInput = sample;
                lastOutput = position;
            }
            map += QByteArray::number(sourceSamples) + ' ' + QByteArray::number(outputSamples) + '\n';
            QFile file(temporary->filePath("velocity-map.txt"));
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
                || file.write(map) != map.size() || !file.flush()) {
                finish(false, tr("Could not write the velocity audio sample map."));
                return;
            }
            file.close();
            layer.velocityAudio = QString("velocity-audio-%1.wav").arg(velocityIndex);
            launch(Step::VelocityDecode, ffmpeg, {"-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                "-ss", number(layer.stereoAudio.isEmpty() ? clip.startMs / 1000.0 : 0),
                "-protocol_whitelist", "file", "-i", layer.stereoAudio.isEmpty() ? clip.path : layer.stereoAudio,
                "-map", layer.stereoAudio.isEmpty() ? QString("0:%1").arg(streams.audio) : QString("0:a:0"), "-af",
                QString("aresample=48000:async=1000:first_pts=0,apad,atrim=end_sample=%1").arg(sourceSamples),
                "-ar", "48000", "-ac", "2", "-c:a", "pcm_s24le", "velocity-input.wav"});
            return;
        }
        ++velocityIndex;
    }
    if (activeStudioMotion(settings.studioMotion) || std::any_of(layers.cbegin(), layers.cend(),
        [](const Layer& layer) { return layer.clip.velocityShutter > 0; })) {
        prepareStudioMotion();
        return;
    }
    render();
}

void VideoExport::prepareStudioMotion()
{
    QJsonArray jobs;
    for (auto& layer : layers) {
        const auto& clip = layer.clip;
        const auto streams = streamCache.value(clip.path);
        if (clip.track < 0 || clip.isTitle() || streams.still || streams.video < 0
            || (!clip.velocityShutter && !activeStudioMotion(settings.studioMotion)))
            continue;
        if (streams.width <= 0 || streams.height <= 0) {
            finish(false, tr("Vector Motion requires the source frame size."));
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
        const auto start = qMin(clip.endMs / 1000.0 - .001,
            clip.startMs / 1000.0 + layer.motionStartFrame * clip.speed / settings.fps);
        const auto end = qMin(clip.endMs / 1000.0, start + (history + layer.frames + 1) * clip.speed / settings.fps);
        QJsonObject job{{"path", clip.path}, {"speed", clip.speed}, {"start", start}, {"end", end},
            {"width", width}, {"height", height}, {"frames", history + layer.frames}, {"output", layer.motionPath}};
        if (clip.velocityShutter) {
            auto motion = activeStudioMotion(settings.studioMotion) ? settings.studioMotion
                : studioMotionPresets().value("Smooth").toObject();
            motion.insert("enabled", true);
            motion.insert("shutter", clip.velocityShutter);
            job.insert("motion", motion);
        }
        if (retimeFirst) {
            const auto seek = qMin(clip.endMs - 1.0, clip.sourceForLocalTime(layer.motionStartFrame * 1000.0 / settings.fps));
            const auto stop = qMin(double(clip.endMs), clip.sourceForLocalTime(
                (layer.sourceFrame + layer.frames + 1) * 1000.0 / settings.fps) + (clip.motionInterpolation ? 250.0 : 0.0));
            job.insert("retimeSeek", number(seek / 1000.0));
            job.insert("retimeStream", streams.video);
            job.insert("retimeFilter", velocityVideoFilters(clip, seek, (stop - seek) / 1000.0,
                settings.fps, {width, height}).join(','));
        }
        jobs.append(job);
    }
    if (jobs.isEmpty()) {
        render();
        return;
    }
    const auto python = studioMotionPython();
    if (python.isEmpty()) {
        finish(false, tr("Vector Motion requires Python with OpenCV and NumPy."));
        return;
    }
    for (const auto* file : {"engine.py", "quality_engine.py", "studio_motion_worker.py"}) {
        const auto target = temporary->filePath(file);
        if (!QFile::exists(target) && !QFile::copy(QString(":/quality-lab/") + file, target)) {
            finish(false, tr("Could not prepare the Vector Motion worker."));
            return;
        }
    }
    const QJsonObject request{{"clips", jobs}, {"settings", settings.studioMotion}, {"ffmpeg", ffmpeg}, {"fps", settings.fps}};
    const auto data = QJsonDocument(request).toJson(QJsonDocument::Compact);
    QFile file(temporary->filePath("studio-motion.json"));
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.flush()) {
        finish(false, tr("Could not write the Vector Motion settings."));
        return;
    }
    file.close();
    motionActivity.start();
    motionProgress = -1;
    emit stageChanged(tr("Preparing optical flow / vector motion"));
    launch(Step::PrepareStudioMotion, python, {"-B", "studio_motion_worker.py"});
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
        if (!layer.clip.transitionStyle.startsWith("gpu."))
            continue;
        const auto first = layer.firstFrame - layer.sourceFrame
            - qRound64(layer.clip.transitionOffsetMs * settings.fps / 1000.0);
        const auto end = qMin(totalFrames, first + qMax<qint64>(1, frameAt(layer.clip.transitionMs)));
        for (qint64 i = qMax<qint64>(0, first); i < end; i += block)
            cuts.append(i);
        if (end > 0)
            cuts.append(end);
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
    return {"-f", "rawvideo", "-pixel_format", "rgba", "-video_size",
        QString("%1x%2").arg(settings.width).arg(settings.height), "-framerate", QString::number(settings.fps),
        "-i", "gl-result.rgba", "-i", "gl-audio.wav"};
}

void VideoExport::render(qsizetype firstVideoLayer)
{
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
            layer.motionPath, layer.motionStartFrame, layer.velocityAudio, layer.stereoAudio, layer.stereoSourceStartMs});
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
    const auto samples = samplesFor(renderFrames, settings.fps);
    const auto canvas = QStringLiteral("s=%1:r=%2,trim=end_frame=%3").arg(size, fps).arg(renderFrames);
    const auto upload = gpuComposite ? QStringLiteral(",hwupload") : QString();
    QString base = label("base", 0);
    QStringList graph;
    if (resumeGpu) {
        // The shader completed a bounded window, including all layers below
        // it. Keep the same window-local timestamps for the remaining layers.
        args += gpuResultInputs();
        graph << QStringLiteral("[0:v:0]format=yuv420p,setsar=1,settb=1/%1,setpts=N%2").arg(fps, base);
    } else {
        graph << QStringLiteral("color=c=black:%1,format=yuv420p%2%3").arg(canvas, upload, base)
              << QStringLiteral("anullsrc=r=48000:cl=stereo,atrim=end_sample=%1[a0]").arg(samples);
    }
    QString audioSources("[a0]");
    QMap<int, QStringList> effectedAudio;
    qsizetype audioCount = 1;
    qsizetype inputIndex = resumeGpu ? 2 : 0;

    for (qsizetype i = firstVideoLayer; i < renderLayers.size(); ++i) {
        const auto& layer = renderLayers[i];
        const auto& clip = layer.clip;
        const auto streams = clip.isTitle() ? Streams{0, -1, true} : streamCache.value(clip.path);
        // A shader joins the two images at this point in the layer stack.
        // Defer only the video above it. Mix audio from every track once
        // during the initial pass, including audio on deferred clips.
        const bool visual = clip.track >= 0 && streams.video >= 0;
        if (visual && !glShader.isEmpty() && glNextLayer == 0)
            glNextLayer = i;
        const bool hasVideo = visual && glNextLayer == 0;
        const auto trackVolume = qBound(0.0, settings.trackVolumes.value(clip.track, 1.0), 2.0);
        const bool hasAudio = !resumeGpu && streams.audio >= 0 && clip.builtInAudioEnabled()
            && clip.volume > 0.0 && trackVolume > 0.0;
        if (!hasVideo && !hasAudio)
            continue;

        auto path = clip.path;
        bool titleSequence = false;
        if (clip.isTitle()) {
            const auto start = layer.sourceFrame - layer.prerollFrames;
            const auto reveal = qMin(double(clip.titleStyle.revealMs), clip.durationMs() * .75);
            const auto end = qCeil(reveal * settings.fps / 1000.0);
            titleSequence = end > start;
            if (titleSequence) {
                const auto prefix = QString("title-%1-").arg(i);
                const auto frames = qMin<qint64>(end - start + 1, layer.frames + layer.prerollFrames);
                for (qint64 frame = 0; frame < frames; ++frame) {
                    const auto name = prefix + QString("%1.png").arg(frame, 4, 10, QChar('0'));
                    if (!renderTitle(clip, settings, temporary->filePath(name), (start + frame) * 1000.0 / settings.fps)) {
                        finish(false, tr("Could not draw an animated title frame."));
                        return;
                    }
                }
                path = prefix + "%04d.png";
            } else {
                path = QStringLiteral("title-%1.png").arg(i);
                if (!renderTitle(clip, settings, temporary->filePath(path), start * 1000.0 / settings.fps)) {
                    finish(false, tr("Could not draw a title in the render folder."));
                    return;
                }
            }
        }
        args += {"-protocol_whitelist", "file", "-threads", "2"};
        double sourceLength = 0.0;
        double startMs = clip.startMs;
        if (titleSequence) {
            args += {"-f", "image2", "-start_number", "0", "-framerate", fps};
        } else if (streams.still) {
            args += {"-loop", "1", "-framerate", fps, "-t",
                     number((layer.frames + layer.prerollFrames + 1) / double(settings.fps))};
        } else {
            startMs = qMin(clip.endMs - 1.0, clip.sourceForLocalTime((layer.sourceFrame - layer.prerollFrames) * 1000.0 / settings.fps));
            const auto stopMs = qMin(double(clip.endMs), clip.sourceForLocalTime(
                (layer.sourceFrame + layer.frames + 1) * 1000.0 / settings.fps) + (clip.motionInterpolation ? 250.0 : 0.0));
            sourceLength = (stopMs - startMs) / 1000.0;
            // A demuxer-side duration can cut off preroll before the requested seek time.
            args += {"-ss", number(startMs / 1000.0), "-noaccurate_seek"};
        }
        args += {"-i", path};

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
            const bool blurTransform = clip.motionBlurFrames > 1 && clip.keyframes.size() > 1;
            const auto filterStart = layer.sourceFrame - (blurTransform ? layer.prerollFrames : 0);
            // Integrate intermediate motion samples over the same shutter span.
            // Leave transform blur, Studio vector motion and fast previews on their own paths.
            const bool subframes = !settings.preview && !hasMotion && !blurTransform && clip.motionInterpolation
                && clip.motionBlurFrames > 1 && settings.fps <= 60;
            if (!streams.still && (!clip.velocity.isEmpty() || clip.motionInterpolation)) {
                filters = velocityVideoFilters(clip, startMs, sourceLength, settings.fps * (subframes ? 2 : 1),
                    motionProcessingSize(streams.width, streams.height, settings));
            } else {
                if (!streams.still)
                    filters << QStringLiteral("trim=end=%1").arg(number(sourceLength))
                            << QStringLiteral("setpts=PTS/%1").arg(number(clip.speed));
                filters << QStringLiteral("tpad=stop_mode=clone:stop=-1") << QStringLiteral("fps=%1:start_time=0").arg(fps);
            }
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
            QString inputVideo = inputStream(streams.video);
            QStringList motionFilters;
            if (hasMotion) {
                const auto first = layer.sourceFrame - layer.prerollFrames - layer.motionStartFrame;
                const auto last = first + layer.frames + layer.prerollFrames;
                motionFilters << QString("trim=start_frame=%1:end_frame=%2").arg(first).arg(last) << "setpts=PTS-STARTPTS";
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
                    inputVideo = label("canvasForeground", i);
                    graph << (inputStream(streams.video) + filters.join(',') + ",split=2" + bgSource + inputVideo);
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
            filters += imageFilters(clip, settings, filterStart);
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
            if (!clip.creativeEffects.isEmpty()) {
                const auto rgb = label("fxcolor", i);
                const auto alpha = label("fxalpha", i);
                const auto matte = label("fxmatte", i);
                const auto painted = label("fxpainted", i);
                QStringList color{"format=yuv444p"};
                QStringList mask{"alphaextract"};
                qsizetype effectIndex = 0;
                for (const auto& effect : clip.creativeEffects) {
                    const auto stack = creativeRenderFilters(effect, settings.fps, filterStart,
                        layer.frames + (blurTransform ? layer.prerollFrames : 0),
                        QString("cazy%1_%2").arg(i).arg(effectIndex++));
                    if (stack.isEmpty()) {
                        finish(false, tr("The clip contains an invalid creative effect."));
                        return;
                    }
                    color += stack;
                    if (stack.last() == "hflip" || stack.last() == "vflip")
                        mask << stack.last();
                }
                color << "format=gbrp";
                filters << "format=gbrap" << "split=2";
                graph << (inputVideo + filters.join(',') + rgb + alpha);
                graph << (rgb + color.join(',') + painted);
                graph << (alpha + mask.join(',') + matte);
                inputVideo = painted + matte;
                filters = {"alphamerge", "format=gbrap"};
            }
            filters += transformFilters(clip, settings, filterStart);
            filters << QStringLiteral("format=yuva420p");
            QString position = positionOptions(clip, (layer.firstFrame - layer.sourceFrame) / double(settings.fps));
            if (blurTransform) {
                const auto unblurred = label("unblurred", i);
                const auto empty = label("blurCanvas", i);
                graph << (inputVideo + filters.join(',') + unblurred);
                graph << (QStringLiteral("color=c=black@0:s=%1:r=%2,trim=end_frame=%3,format=yuva420p")
                                   .arg(size, fps).arg(layer.frames + layer.prerollFrames) + empty);
                inputVideo = empty + unblurred;
                filters = {QStringLiteral("overlay=") + positionOptions(clip, -filterStart / double(settings.fps))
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
            const qint64 transitionFrame = layer.firstFrame - layer.sourceFrame
                - qRound64(clip.transitionOffsetMs * settings.fps / 1000.0);
            const qint64 transitionFrames = qMax<qint64>(1, qRound64(clip.transitionMs * settings.fps / 1000.0));
            const bool withTransition = !clip.transitionStyle.isEmpty()
                && transitionFrame + transitionFrames > layer.firstFrame && transitionFrame < renderFrames;
            const bool nativeGl = withTransition && clip.transitionStyle.startsWith("gpu.");
            QString backdrop = base;
            const auto under = label("xfunder", i);
            const auto output = withTransition ? label("xfover", i) : composed;
            if (withTransition) {
                if (!validLibraryTransition(clip)) {
                    finish(false, tr("The clip contains an unsupported transition."));
                    return;
                }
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
                const qint64 offset = qMax<qint64>(0, transitionFrame);
                const auto expression = libraryTransitionExpression(clip.transitionStyle);
                const auto timebase = QStringLiteral("format=%1,settb=1/%2,setpts=N")
                    .arg(expression.isEmpty() ? "yuv444p" : "gbrp", fps);
                const auto preroll = pad > 0 ? QStringLiteral("tpad=start=%1:start_mode=clone,").arg(pad) : QString();
                graph << (under + preroll + timebase + a);
                graph << (output + QStringLiteral("trim=start_frame=%1,").arg(offset) + preroll + timebase + b);
                const auto style = expression.isEmpty() ? clip.transitionStyle
                    : QStringLiteral("custom:expr='%1'").arg(expression);
                graph << (a + b + QStringLiteral("xfade=transition=%1:duration=%2:offset=%3,"
                    "trim=start_frame=%4,setpts=PTS-STARTPTS,format=yuv420p")
                    .arg(style, number(transitionFrames / double(settings.fps)),
                        number(offset / double(settings.fps))).arg(pad) + composed);
            }
            base = nativeGl ? output : composed;
        }

        if (hasAudio) {
            const auto audio = label("audio", i);
            const auto preroll = samplesFor(layer.prerollFrames, settings.fps);
            const auto visible = samplesFor(layer.frames, settings.fps);
            const auto local = samplesFor(layer.sourceFrame, settings.fps);
            const auto delay = samplesFor(layer.firstFrame, settings.fps);
            QStringList filters;
            auto audioInput = inputStream(streams.audio);
            auto audioOffset = preroll;
            if (hasVelocityAudio) {
                audioInput = QString("[%1:a:0]").arg(inputIndex + 1 + int(hasMotion));
                audioOffset = local;
            } else {
                if (hasStereoAudio)
                    audioInput = QString("[%1:a:0]").arg(inputIndex + 1 + int(hasMotion));
                const int tempoSteps = qMax(1, int(std::ceil(std::abs(std::log2(clip.speed)))));
                filters = {QStringLiteral("atrim=start=0:end=%1").arg(number(sourceLength)),
                    "aresample=48000:async=1000:first_pts=0", "asetpts=PTS-STARTPTS"};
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
            const auto gain = number(qBound(0.0, clip.volume, 2.0) * trackVolume);
            if (clip.audioGainKeys.isEmpty()) {
                filters << QStringLiteral("volume=%1").arg(gain);
            } else {
                const auto& keys = clip.audioGainKeys;
                const auto clock = QStringLiteral("(t+%1)").arg(number(local / double(sampleRate)));
                auto expression = number(keys.last().gain);
                for (auto j = keys.size() - 1; j > 0; --j) {
                    const auto& left = keys.at(j - 1);
                    const auto& right = keys.at(j);
                    const auto from = clip.localTimeForSource(left.sourceMs) / 1000.0;
                    const auto to = clip.localTimeForSource(right.sourceMs) / 1000.0;
                    if (to <= from) continue;
                    const auto ramp = QStringLiteral("(%1+(%2)*clip((%3-(%4))/%5,0,1))")
                        .arg(number(left.gain), number(right.gain - left.gain), clock, number(from), number(to - from));
                    expression = QStringLiteral("if(lt(%1,%2),%3,%4)").arg(clock, number(to), ramp, expression);
                }
                filters << QStringLiteral("volume='%1*(%2)':eval=frame").arg(gain, expression);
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
        inputIndex += 1 + int(hasMotion) + int(hasVelocityAudio) + int(hasStereoAudio);
    }

    if (!glShader.isEmpty())
        graph << (glBefore + "format=rgba[glfrom]") << (base + "format=rgba[glto]");
    else
        graph << (base + (gpuComposite ? QStringLiteral("hwdownload,format=yuv420p") : QStringLiteral("null")) + "[v]");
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
    if (!resumeGpu)
        graph << (audioSources + QStringLiteral("amix=inputs=%1:duration=first:normalize=0,volume=%2,"
                                               "alimiter=limit=0.98:level=0:latency=1,atrim=end_sample=%3[a]")
                                      .arg(audioCount).arg(number(settings.masterVolume)).arg(samples));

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
    if (!glShader.isEmpty()) {
        args += {"-map", "[glfrom]", "-threads", "1", "-c:v", "rawvideo", "-f", "rawvideo", "gl-before.rgba",
            "-map", "[glto]", "-threads", "1", "-c:v", "rawvideo", "-f", "rawvideo", "gl-after.rgba"};
        if (!resumeGpu)
            args += {"-map", "[a]", "-c:a", "pcm_s16le", "gl-audio.wav"};
        launch(Step::GpuCapture, ffmpeg, args);
        return;
    }
    args += {"-map", "[v]", "-map", resumeGpu ? "1:a:0" : "[a]"};
    if (!studioFxGraph.isEmpty()) {
        args += {"-frames:v", QString::number(renderFrames), "-c:v", "ffv1", "-level", "3",
            "-pix_fmt", "yuv420p", "-c:a", "pcm_s16le", "studio-fx-source.mkv"};
        launch(Step::StudioFxIntermediate, ffmpeg, args);
        return;
    }
    encodeWindow(std::move(args));
}

void VideoExport::encodeWindow(QStringList args)
{
    args += {"-map_metadata", "-1", "-frames:v", QString::number(windows[renderIndex].frames)};
    // Studio HQ segmented renders retain lossless video/PCM until the final encode.
    if (windows.size() > 1 && !settings.preview && !settings.studioEncodeProfile.isEmpty()) {
        args += {"-c:v", "ffv1", "-level", "3", "-pix_fmt", "yuv420p", "-c:a", "pcm_s16le",
            renderPartName(renderIndex, true)};
        launch(Step::Render, studioFxGraph.isEmpty() ? ffmpeg : studioFxFFmpeg, args);
        return;
    }
    args += encoderSettings(encoderIndex, settings);
    const auto timescale = QString::number(std::lcm(settings.fps * 1000, sampleRate));
    args += {"-pix_fmt", "yuv420p"};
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
        args += {"-vf", QString("fps=%1").arg(settings.fps), "-frames:v", QString::number(totalFrames)};
        args += encoderSettings(encoderIndex, settings);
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
    standardOutput += process.readAllStandardOutput();
    if (step == Step::Probe || step == Step::PrepareStudioFx)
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
            } else if (step == Step::Render) {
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
    if (code != 0 || status != QProcess::NormalExit) {
        if ((step == Step::Render || step == Step::StudioFxIntermediate) && gpuComposite) {
            gpuEnabled = false;
            render();
            return;
        }
        // LGPL media tools may lack libx264; use the existing native H.264
        // software encoders for a High timeline master rather than abandoning it.
        const int lastEncoder = !settings.studioEncodeProfile.isEmpty() && !settings.preview
            && settings.studioEncodeProfile != "High" ? 1 : 3;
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
                streams.width = stream.value("width").toInt();
                streams.height = stream.value("height").toInt();
            }
            if (type == "audio" && streams.audio < 0) {
                streams.audio = stream.value("index").toInt(-1);
                streams.audioChannels = stream.value("channels").toInt();
            }
        }
        const auto& path = layers[probeIndex].clip.path;
        if (streams.video < 0 && streams.audio < 0) {
            finish(false, tr("No audio or video stream found in %1.").arg(QFileInfo(path).fileName()));
            return;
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
        launch(Step::VelocityStretch, rubberBand, {"-3", "--duration",
            number(clip.localTimeForSource(clip.endMs) / 1000.0), "--timemap", "velocity-map.txt",
            "velocity-input.wav", layer.velocityAudio});
        return;
    }
    if (step == Step::VelocityStretch) {
        if (QFileInfo(temporary->filePath(layers[velocityIndex].velocityAudio)).size() <= 44) {
            finish(false, tr("Rubber Band did not produce speed-ramped audio."));
            return;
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
        encodeWindow({"-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-progress", "pipe:1",
            "-i", "studio-fx-source.mkv", "-filter_complex", "[0:v:0]" + studioFxGraph + "[v]",
            "-map", "[v]", "-map", "0:a:0"});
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
    const auto staged = (delivery ? delivery : temporary)->filePath("output.mp4");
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
    temporary.reset();
    delivery.reset();
    layers.clear();
    windows.clear();
    streamCache.clear();
    emit finished(success, message);
}

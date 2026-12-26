#pragma once

#include "edit_clip.h"
#include "media_types.h"
#include <QRect>
#include <cmath>

// Coordinate-dependent effects and animated transforms retain their
// existing order. Point colour controls can operate on the detailed crop.
inline bool simpleLayer(const EditClip& clip, CanvasMode mode, bool allowFittedEffects)
{
    return mode == CanvasMode::Fit && !clip.isTitle() && !isStillImage(clip.path)
        && clip.transform.rotation == 0
        && (clip.effect == ClipEffect::None || (allowFittedEffects && (clip.effect == ClipEffect::Sharpen
            || (clip.keyframes.isEmpty() && clip.effect == ClipEffect::Vignette))))
        && clip.creativeEffects.isEmpty() && clip.transitionStyle.isEmpty()
        && clip.mask == MaskShape::None && clip.blend == BlendMode::Normal && clip.motionBlurFrames == 1
        && !clip.motionInterpolation && !clip.velocityShutter && clip.velocity.isEmpty();
}

inline bool simpleGeometry(const EditClip& clip, CanvasMode mode, bool allowFittedEffects = false)
{
    return clip.keyframes.isEmpty() && simpleLayer(clip, mode, allowFittedEffects);
}

inline bool opaqueZoom(const EditClip& clip)
{
    return clip.transform.opacity == 1. && !clip.videoInFade.withDefault(clip.fadeInMs).active()
        && !clip.videoOutFade.withDefault(clip.fadeOutMs).active();
}

inline bool hasCrop(const EditClip& clip)
{
    return clip.cropLeft || clip.cropRight || clip.cropTop || clip.cropBottom;
}

inline bool hasGrade(const EditClip& clip)
{
    return clip.look != ClipLook::Normal || clip.brightness != 0 || clip.saturation != 1 || clip.contrast != 1;
}

inline bool spatialCandidate(const EditClip& clip, CanvasMode mode)
{
    // Sharpen and vignette are evaluated on the fitted picture. They may
    // use the paused graph, never the fused source-size crop below.
    const bool fitted = clip.effect != ClipEffect::None;
    return simpleGeometry(clip, mode, true) && opaqueZoom(clip)
        && clip.speed == 1. && !clip.sampleOffsetMs
        && clip.transform.scale >= (fitted ? .05 : 1.) && clip.transform.scale <= 4.
        && (clip.transform.scale > 1. || hasCrop(clip) || hasGrade(clip) || fitted);
}

// A paused keyframed edit takes the normal fit, grade, then transform
// route. Never fold keyframes into the static source zoom optimization.
inline bool pausedSpatialCandidate(const EditClip& clip, CanvasMode mode)
{
    if (clip.keyframes.isEmpty()) return spatialCandidate(clip, mode);
    if (clip.keyframes.size() > 8 || !simpleLayer(clip, mode, true) || !opaqueZoom(clip)
        || clip.speed != 1. || clip.sampleOffsetMs) return false;
    qint64 previous = -1;
    for (const auto& key : clip.keyframes) {
        const auto& t = key.transform;
        if (!(key.timeMs > previous && key.timeMs <= clip.durationMs()
              && t.opacity == 1. && t.rotation == 0. && t.scale >= .05 && t.scale <= 4.
              && std::abs(t.x) <= 2. && std::abs(t.y) <= 2.
              && key.ease.first >= 0. && key.ease.first <= 1.
              && key.ease.second >= 0. && key.ease.second <= 1.)) return false;
        previous = key.timeMs;
    }
    return true;
}

inline double filterPrecision(double value)
{
    return QString::number(value, 'g', 12).toDouble();
}

inline QSize staticZoomSize(const EditClip& clip, const QSize& fitted, CanvasMode mode)
{
    const double value = clip.transform.scale;
    if (!std::isfinite(value) || value <= 1 || value > 4 || !simpleGeometry(clip, mode)) return {};
    // Match number() and transformFilters, including the precision used
    // in FFmpeg expressions and the even-size truncation before overlay.
    const auto scale = filterPrecision(value);
    const QSize scaled(2 * int(fitted.width() * scale / 2), 2 * int(fitted.height() * scale / 2));
    return scaled == fitted ? QSize{} : scaled;
}

inline QSize sourceZoomTarget(const EditClip& clip, QSize source, const QSize& canvas, CanvasMode mode)
{
    if (clip.transform.scale <= 1 || !simpleGeometry(clip, mode) || source.isEmpty()) return {};
    // FFmpeg exact crop rounds each dimension to the nearest integer.
    // Fit then rounds the constrained edge to the nearest even size.
    // Recreate those dimensions only. The original samples stay intact.
    const auto crop = [](int size, double lead, double tail) {
        const auto ratio = filterPrecision(1. - lead - tail);
        if (!std::isfinite(ratio) || ratio <= 0 || ratio > 1) return 0;
        return qMax(2, int(std::nearbyint(size * ratio)));
    };
    const int w = crop(source.width(), clip.cropLeft, clip.cropRight);
    const int h = crop(source.height(), clip.cropTop, clip.cropBottom);
    if (w < 2 || h < 2) return {};
    const auto fit = [](int maximum, int other, int a, int b) {
        return int(qMin<qint64>(maximum, 2 * ((qint64(other) * a + b) / (2LL * b))));
    };
    const QSize fitted(fit(canvas.width(), canvas.height(), w, h),
                       fit(canvas.height(), canvas.width(), h, w));
    if (fitted.isEmpty() || (w <= fitted.width() && h <= fitted.height())) return {};
    return staticZoomSize(clip, fitted, mode);
}

// Negate the normal overlay's round-down to an even coordinate. Only
// crop when the entire canvas is covered. Otherwise the exposed edge
// must still be composited against the actual background.
inline QRect visibleZoomRect(const EditClip& clip, const QSize& zoomed, const QSize& canvas)
{
    const auto& t = clip.transform;
    if (zoomed.isEmpty() || canvas.isEmpty() || !(std::abs(t.x) <= 8 && std::abs(t.y) <= 8)) return {};
    const auto offset = [](int total, int view, double position) {
        return -2 * int(std::floor((view * (.5 + filterPrecision(position)) - total / 2.) / 2.));
    };
    const QRect view({offset(zoomed.width(), canvas.width(), t.x),
                      offset(zoomed.height(), canvas.height(), t.y)}, canvas);
    return QRect(QPoint(), zoomed).contains(view) ? view : QRect{};
}

inline QRect staticZoomCrop(const EditClip& clip, const QSize& source, const QSize& zoomed, const QSize& canvas)
{
    return zoomed == source && !hasCrop(clip) ? visibleZoomRect(clip, zoomed, canvas) : QRect{};
}

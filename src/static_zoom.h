#pragma once

#include "edit_clip.h"
#include "media_types.h"
#include <QRect>
#include <cmath>

// A static, otherwise unprocessed zoom can sample the original once at
// its final size. Effects and animated transforms depend on the fitted
// image's coordinates, so they keep their original order and resolution.
inline QSize staticZoomSize(const EditClip& clip, const QSize& canvas, CanvasMode mode)
{
    const double value = clip.transform.scale;
    if (mode != CanvasMode::Fit || !std::isfinite(value) || value <= 1 || value > 4
        || clip.isTitle() || isStillImage(clip.path) || !clip.keyframes.isEmpty() || clip.transform.rotation != 0
        || clip.cropLeft || clip.cropRight || clip.cropTop || clip.cropBottom
        || clip.look != ClipLook::Normal || clip.brightness != 0 || clip.saturation != 1 || clip.contrast != 1
        || clip.effect != ClipEffect::None || !clip.creativeEffects.isEmpty() || !clip.transitionStyle.isEmpty()
        || clip.mask != MaskShape::None || clip.blend != BlendMode::Normal || clip.motionBlurFrames != 1
        || clip.motionInterpolation || clip.velocityShutter || !clip.velocity.isEmpty()) return {};

    // Match number() and transformFilters, including the precision used
    // in FFmpeg expressions and the even-size truncation before overlay.
    const auto scale = QString::number(value, 'g', 12).toDouble();
    const QSize scaled(2 * int(canvas.width() * scale / 2), 2 * int(canvas.height() * scale / 2));
    return scaled == canvas ? QSize{} : scaled;
}

// One source pixel per output pixel. Negate the normal overlay's
// round-down to an even coordinate, including odd half-crop offsets.
inline QPoint zoomOrigin(const QSize& zoomed, const QSize& canvas)
{
    const auto offset = [](int extra) { return 2 * ((extra + 3) / 4); };
    return {offset(zoomed.width() - canvas.width()), offset(zoomed.height() - canvas.height())};
}

inline QRect staticZoomCrop(const EditClip& clip, const QSize& source, const QSize& zoomed, const QSize& canvas)
{
    if (!zoomed.isValid() || zoomed != source || clip.transform.x != 0 || clip.transform.y != 0) return {};
    return {zoomOrigin(source, canvas), canvas};
}

inline bool opaqueZoom(const EditClip& clip)
{
    return clip.transform.opacity == 1. && !clip.videoInFade.withDefault(clip.fadeInMs).active()
        && !clip.videoOutFade.withDefault(clip.fadeOutMs).active();
}

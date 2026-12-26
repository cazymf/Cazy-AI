#pragma once
#include "clip_timing.h"

#include <QString>
#include <QList>
#include <QtGlobal>

enum class ClipLook { Normal, Monochrome, Warm };
enum class BlendMode { Normal, Multiply, Screen, Add, Difference };
enum class MaskShape { None, Rectangle, Ellipse };
enum class ClipEffect { None, Vignette, Sharpen, EdgeGlow };

struct ClipTransform {
    double x = 0.0;
    double y = 0.0;
    double scale = 1.0;
    double rotation = 0.0;
    double opacity = 1.0;
    bool operator==(const ClipTransform&) const = default;
};

// Cubic Bezier value handles at fixed time positions 1/3 and 2/3.
struct TransformEase {
    double first = 1. / 3;
    double second = 2. / 3;
    double value(double t) const {
        const auto u = 1. - t;
        return t * (3 * u * u * first + 3 * u * t * second + t * t);
    }
    double derivative(double t) const {
        const auto u = 1. - t;
        return 3 * (u * u * first + 2 * u * t * (second - first) + t * t * (1 - second));
    }
    TransformEase portion(double a, double b) const {
        const double delta = value(b) - value(a);
        if (delta <= 1e-15) return {};
        return {qBound(0., derivative(a) * (b-a) / (3*delta), 1.),
                qBound(0., 1. - derivative(b) * (b-a) / (3*delta), 1.)};
    }
    bool operator==(const TransformEase&) const = default;
};

struct TransformKeyframe {
    qint64 timeMs = 0;
    ClipTransform transform;
    TransformEase ease; // outgoing segment
    bool operator==(const TransformKeyframe&) const = default;
};

// Call at a vacant time found by lower_bound. Split the existing easing so
// moving just one property leaves the other animated channels undisturbed.
inline void insertTransformKey(QList<TransformKeyframe>& keys, qsizetype index, TransformKeyframe key)
{
    if (index > 0 && index < keys.size() && keys.at(index - 1).ease != TransformEase{}) {
        auto& left = keys[index - 1];
        const auto fraction = (key.timeMs - left.timeMs) / double(keys.at(index).timeMs - left.timeMs);
        key.ease = left.ease.portion(fraction, 1.);
        left.ease = left.ease.portion(0., fraction);
    }
    keys.insert(index, key);
}

struct ClipFade {
    qint64 spanMs = 0;
    qint64 offsetMs = 0;
    // Only these audio anchors may be replaced or removed automatically.
    bool fromTransition = false;

    ClipFade withDefault(qint64 durationMs) const { return spanMs > 0 ? *this : ClipFade{durationMs, 0}; }
    bool active() const { return spanMs > 0 && offsetMs < spanMs; }
    bool operator==(const ClipFade&) const = default;
};

struct CreativeEffect {
    QString id;
    double value = 0;
    struct Key {
        qint64 timeMs;
        double value;
        QString easing = "linear";
        bool operator==(const Key&) const = default;
    };
    QList<Key> keys;
    qint64 keyOffsetMs = 0;
    // Normalized center of a radial pass in its input image.
    double centerX = .5;
    double centerY = .5;
    bool enabled = true;
    bool operator==(const CreativeEffect&) const = default;
};

struct ClipMusic {
    static constexpr int maxMarkers = 8192;
    double bpm = 0;
    QList<qint64> beats;
    QList<qint64> transients;
    QList<qint64> bassHits;

    bool operator==(const ClipMusic&) const = default;
};

struct TitleStyle {
    QString family;
    QString gradientEnd;
    QString glowColor = "#68cfff";
    QString outlineColor = "#081018";
    int glowRadius = 0;
    int outlineWidth = 0;
    int letterSpacing = 0;
    int revealMs = 0;

    bool bold = true;
    bool italic = false;
    int alignment = 1; // 0 left, 1 center, 2 right
    int textAlpha = 255;
    QString background = "#000000";
    int backgroundAlpha = 0;
    double leading = 1.0;
    int shadowAlpha = 0;
    QString shadowColor = "#000000";
    int shadowX = 5;
    int shadowY = 5;
    int shadowFeather = 0;
    double shearX = 0;
    bool operator==(const TitleStyle&) const = default;
};

struct GameplayMarker {
    qint64 sourceMs;
    QString evidence;
    int sourceFps;
    bool operator==(const GameplayMarker&) const = default;
};

enum class TrackAudioEffect { None, BassBoost, VoiceClarity, LowPass, Compressor };

enum class CanvasMode { Fit, Fill, Blurred };

struct ProjectCanvas {
    int width = 1920;
    int height = 1080;
    int fps = 30;
    CanvasMode mode = CanvasMode::Fit;
    int blur = 50;
    int brightness = 85;
    bool operator==(const ProjectCanvas&) const = default;
};

struct EditClip {
    QString path;
    QString audioLink;
    bool audioUnlinked = false;
    qint64 startMs = 0;
    qint64 endMs = 0;
    double speed = 1.0;
    QList<VelocityKey> velocity;
    bool motionInterpolation = false;
    // Preserve the established motionInterpolation flag for older readers.
    // When enabled, this selects the managed per-clip GPU backend.
    bool rifeInterpolation = false;
    int velocityShutter = 0;
    double volume = 1.0;
    struct AudioGainKey {
        qint64 sourceMs = 0;
        double gain = 1;
        bool operator==(const AudioGainKey&) const = default;
    };
    static constexpr int maxAudioGainKeys = 32;
    QList<AudioGainKey> audioGainKeys;
    ClipLook look = ClipLook::Normal;
    // Track zero and up are video. Negative tracks are audio-only.
    int track = 0;
    qint64 timelineStartMs = 0;
    qint64 sourceDurationMs = 0;
    ClipTransform transform;
    QList<TransformKeyframe> keyframes;
    double cropLeft = 0.0;
    double cropTop = 0.0;
    double cropRight = 0.0;
    double cropBottom = 0.0;
    double brightness = 0.0;
    double contrast = 1.0;
    double saturation = 1.0;
    double pan = 0.0;
    qint64 fadeInMs = 0;
    qint64 fadeOutMs = 0;
    qint64 audioFadeInMs = 0;
    qint64 audioFadeOutMs = 0;
    int motionBlurFrames = 1;
    BlendMode blend = BlendMode::Normal;
    MaskShape mask = MaskShape::None;
    double maskWidth = 1.0;
    double maskHeight = 1.0;
    double maskFeather = 0.0;
    ClipEffect effect = ClipEffect::None;
    QList<CreativeEffect> creativeEffects;
    ClipMusic music;
    QList<GameplayMarker> gameplayMarkers;
    QString transitionStyle;
    qint64 transitionMs = 0;
    qint64 transitionOffsetMs = 0;
    QString title;
    QString titleColor = "#ffffff";
    int titleSize = 72;
    TitleStyle titleStyle;
    // A cut preserves the original reveal span (including the 75% cap for
    // short titles) and the source text already visible at the new in-point.
    qint64 revealBaseMs = 0;
    qint64 revealAdvanceMs = 0;
    void restartReveal() { revealBaseMs = revealAdvanceMs = 0; }
    double revealDurationMs() const {
        return qMin(double(titleStyle.revealMs), (revealBaseMs ? revealBaseMs : durationMs()) * .75);
    }
    qint64 revealAdvanceFrames(int fps) const {
        if (!revealAdvanceMs || fps <= 0) return 0;
        const auto toFrame = [fps](qint64 ms) { return qRound64(ms * (fps / 1000.)); };
        return toFrame(timelineStartMs) - toFrame(timelineStartMs - revealAdvanceMs);
    }
    double revealTimeMs(double localMs, int fps) const {
        if (!revealAdvanceMs || fps <= 0) return localMs + revealAdvanceMs;
        // Add frame indices before converting to time. Adding two floating
        // point timestamps can round across a grapheme boundary.
        return (qRound64(localMs * (fps / 1000.)) + revealAdvanceFrames(fps)) * 1000. / fps;
    }
    // A trim keeps the original gain ramp. Duration controls show its remaining visible portion.
    ClipFade videoInFade;
    ClipFade videoOutFade;
    ClipFade audioInFade;
    ClipFade audioOutFade;
    // Signed timeline advance from a sequence-preserving front trim. Keep
    // it in milliseconds so each output rate can recover its own sample grid.
    qint64 sampleOffsetMs = 0;

    double sourceSpan(double from, double to) const {
        return velocity.isEmpty() ? (to - from) / speed
            : velocityPosition(velocity, speed, to) - velocityPosition(velocity, speed, from);
    }
    bool visibleTrim(qint64 in, qint64 out, qint64 at, int fps) const {
        return out > in && EditFrameGrid{fps}.containsFrame(at, at + qRound64(sourceSpan(in, out)));
    }
    double localTimeForSource(double sourceMs) const { return sourceSpan(startMs, sourceMs); }
    double sourceForLocalTime(double localMs) const {
        return velocity.isEmpty() ? startMs + localMs * speed
            : velocitySource(velocity, speed, velocityPosition(velocity, speed, startMs) + localMs);
    }
    qint64 durationMs() const { return qRound64(localTimeForSource(endMs)); }
    qint64 timelineEndMs() const { return timelineStartMs + durationMs(); }
    bool isTitle() const { return path.isEmpty() && !title.isEmpty(); }
    bool builtInAudioEnabled() const { return track < 0 || audioLink.isEmpty(); }
    bool operator==(const EditClip&) const = default;
};

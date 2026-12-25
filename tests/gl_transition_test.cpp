#include "gl_transition_renderer.h"
#include <QGuiApplication>
#include <cstdio>

namespace {
double difference(const QImage& a, const QImage& b)
{
    qint64 error = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            error += qAbs(qRed(p) - qRed(q)) + qAbs(qGreen(p) - qGreen(q)) + qAbs(qBlue(p) - qBlue(q));
        }
    }
    return error / (3. * a.width() * a.height());
}

bool signatureCheck(GlTransitionRenderer& renderer, const QString& id, QSize size, QString& error)
{
    if (!renderer.select(id, error)) return false;
    const int w = size.width(), h = size.height();
    QImage a(size, QImage::Format_RGBA8888), b(size, a.format());
    QImage vertical(size, a.format()), horizontal(size, a.format());
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            a.setPixel(x, y, qRgb(40 + x * 185 / w, 45 + y * 92 / h, 34));
            b.setPixel(x, y, qRgb(24, 80 + x * 76 / w, 220 - y * 100 / h));
            vertical.setPixel(x, y, x / 3 % 2 ? qRgb(224, 224, 224) : qRgb(32, 32, 32));
            horizontal.setPixel(x, y, y / 3 % 2 ? qRgb(224, 224, 224) : qRgb(32, 32, 32));
        }
    }
    QImage midpoint;
    for (float t : {0.f, .01f, .24f, .5f, .79f, .99f, 1.f}) {
        const auto frame = renderer.render(a, b, t, error);
        if (frame.size() != size) return false;
        if (t == 0.f || t == 1.f) {
            if (frame.convertToFormat(a.format()) != (t == 0.f ? a : b)) return false;
        } else if ((t < .02f || t > .98f) && difference(frame, t < .5f ? a : b) > 1.5) {
            return false;
        }
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const auto c = frame.pixel(x, y);
                if (qAlpha(c) != 255 || qGray(c) < 12 || qGray(c) > 228) return false;
            }
        }
        if (t == .5f) midpoint = frame;
    }
    if (difference(midpoint, a) < 8 || difference(midpoint, b) < 8
        || midpoint != renderer.render(a, b, .5f, error)) return false;
    if (id == "CAIWhipPan" || id == "CAIFocusPull") {
        // The whip smears vertical bars while preserving horizontal detail.
        // The circular aperture must blur in both directions.
        const auto contrast = [&](const QImage& stripe) {
            const auto blurred = renderer.render(stripe, stripe, .5f, error);
            if (blurred.isNull()) return -1.;
            double sum = 0, squares = 0;
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const double value = qRed(blurred.pixel(x, y));
                    sum += value;
                    squares += value * value;
                }
            }
            const double mean = sum / (w * h);
            return squares / (w * h) - mean * mean;
        };
        const double across = contrast(vertical), along = contrast(horizontal);
        if (across < 0 || along < 0 || across > 900) return false;
        return id == "CAIWhipPan" ? along > 1400 : along < 900;
    }
    if (id == "CAIPunchZoom") {
        // Follow a point on the red ramp through the impact and smaller rebound.
        const auto sample = [&](float t) {
            const auto frame = renderer.render(a, a, t, error);
            return frame.isNull() ? -1 : qRed(frame.pixel(9 * w / 10, h / 2));
        };
        const int hit = sample(.5f), recoil = sample(.7f), rebound = sample(.79f);
        return hit > 0 && hit + 20 < rebound && rebound + 1 < recoil && recoil <= sample(1.f);
    }
    if (id == "CAIFilmLeak") {
        a.fill(QColor(72, 72, 72));
        const auto light = renderer.render(a, a, .5f, error);
        if (light.isNull()) return false;
        const auto pixel = light.pixel(w / 2, h / 4);
        return qRed(pixel) > qGreen(pixel) + 18 && qRed(pixel) < 205;
    }
    if (id == "CAIGlassPrism")
        return qBlue(midpoint.pixel(w / 10, h / 2)) > 145 && qBlue(midpoint.pixel(9 * w / 10, h / 2)) < 55;
    return id == "CAIInkBloom" && qBlue(midpoint.pixel(2 * w / 5, h / 2)) > 145
        && qBlue(midpoint.pixel(w - 2, 1)) < 55;
}
} // namespace

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    GlTransitionRenderer renderer;
    QString error;
    if (!renderer.initialize(error)) {
        std::fprintf(stderr, "%s\n", qPrintable(error));
        return 77;
    }
    QImage from(96, 54, QImage::Format_RGBA8888);
    QImage to(from.size(), from.format());
    from.fill(Qt::red);
    to.fill(Qt::blue);
    std::printf("OpenGL renderer: %s\n", qPrintable(renderer.rendererName()));
    if (!renderer.select("CrossWarp", error))
        return 1;
    const auto check = renderer.render(from, to, .5f, error);
    if (check.isNull() || check.pixelColor(2, 27).red() < 200 || check.pixelColor(93, 27).blue() < 200)
        return 2;
    const QStringList signatures{"CAIWhipPan", "CAIPunchZoom", "CAIFilmLeak",
        "CAIGlassPrism", "CAIInkBloom", "CAIFocusPull"};
    for (const auto& name : signatures) {
        for (const QSize size : {QSize(160, 90), QSize(90, 160), QSize(96, 96)}) {
            if (signatureCheck(renderer, name, size, error)) continue;
            std::fprintf(stderr, "Signature check failed %s %dx%d %s\n", qPrintable(name),
                size.width(), size.height(), qPrintable(error.simplified()));
            return 4;
        }
    }
    if (app.arguments().contains("--sweep")) {
        int usable = 0;
        const auto shaders = GlTransitionRenderer::catalog();
        for (const auto& name : shaders) {
            if (renderer.select(name, error) && !renderer.render(from, to, .43f, error).isNull())
                ++usable;
            else
                std::fprintf(stderr, "INCOMPATIBLE %s: %s\n", qPrintable(name), qPrintable(error.simplified()));
        }
        std::printf("Compiled and rendered %d/%lld catalog shaders\n", usable, static_cast<long long>(shaders.size()));
        return !shaders.isEmpty() && usable == shaders.size() ? 0 : 3;
    }
    return 0;
}

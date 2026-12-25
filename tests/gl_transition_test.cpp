#include "gl_transition_renderer.h"
#include <QGuiApplication>
#include <cstdio>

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

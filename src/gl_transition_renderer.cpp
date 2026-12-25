#include "gl_transition_renderer.h"

#include <QDir>
#include <QFile>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFramebufferObject>
#include <QOpenGLShaderProgram>
#include <QRegularExpression>
#include <QSurfaceFormat>
#include <cmath>
#include <cstdio>

struct GlTransitionRenderer::State {
    QOffscreenSurface surface;
    QOpenGLContext context;
    QOpenGLExtraFunctions* gl = nullptr;
    std::unique_ptr<QOpenGLShaderProgram> program;
    std::unique_ptr<QOpenGLFramebufferObject> output;
    QString device;
    QString shader;
    GLuint vao = 0;
    GLuint textures[2]{};
};

GlTransitionRenderer::GlTransitionRenderer() : state(std::make_unique<State>()) {}

GlTransitionRenderer::~GlTransitionRenderer()
{
    auto& s = *state;
    if (!s.gl || !s.context.makeCurrent(&s.surface))
        return;
    s.output.reset();
    s.program.reset();
    s.gl->glDeleteTextures(2, s.textures);
    s.gl->glDeleteVertexArrays(1, &s.vao);
    s.context.doneCurrent();
}

QStringList GlTransitionRenderer::catalog()
{
    auto entries = QDir(":/gl-transitions").entryList({"*.glsl"}, QDir::Files, QDir::Name);
    for (auto& entry : entries)
        entry.chop(5);
    entries.removeAll("DisplacementMap");
    entries.removeAll("LumaWipe");
    return entries;
}

bool GlTransitionRenderer::initialize(QString& error)
{
    auto& s = *state;
    if (s.gl)
        return true;
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    s.context.setFormat(format);
    if (!s.context.create() || s.context.isOpenGLES() || s.context.format().version() < QPair(3, 3)) {
        error = "Desktop OpenGL 3.3 is unavailable.";
        return false;
    }
    s.surface.setFormat(s.context.format());
    s.surface.create();
    if (!s.surface.isValid() || !s.context.makeCurrent(&s.surface)) {
        error = "Could not initialize an offscreen OpenGL surface.";
        return false;
    }
    s.gl = s.context.extraFunctions();
    s.gl->initializeOpenGLFunctions();
    s.device = QString::fromLatin1(reinterpret_cast<const char*>(s.gl->glGetString(GL_RENDERER)));
    s.gl->glGenVertexArrays(1, &s.vao);
    s.gl->glGenTextures(2, s.textures);
    for (const auto texture : s.textures) {
        s.gl->glBindTexture(GL_TEXTURE_2D, texture);
        s.gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        s.gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        s.gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        s.gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    s.context.doneCurrent();
    return true;
}

QString GlTransitionRenderer::rendererName() const { return state->device; }

bool GlTransitionRenderer::select(const QString& name, QString& error)
{
    auto& s = *state;
    error.clear();
    if (s.program && s.shader == name)
        return true;
    if (!catalog().contains(name)) {
        error = "The shader is outside the licensed catalog.";
        return false;
    }
    if (!initialize(error))
        return false;
    QFile resource(":/gl-transitions/" + name + ".glsl");
    if (!resource.open(QIODevice::ReadOnly)) {
        error = resource.errorString();
        return false;
    }
    QString shader = QString::fromUtf8(resource.readAll());
    static const QRegularExpression declarations(
        R"rx((?m)^([ \t]*)uniform[ \t]+(float|int|bool|i?vec[234])[ \t]+(\w+)[ \t]*;[ \t]*//[ \t]*=[ \t]*([^/\r\n]+))rx");
    shader.replace(declarations, QStringLiteral("\\1uniform \\2 \\3 = \\4;"));
    static const QRegularExpression otherUniforms(R"((?m)^[ \t]*uniform[ \t]+\w+[ \t]+(\w+)[ \t]*;)");
    if (otherUniforms.match(shader).hasMatch()) {
        error = "Shader requires an extra input or a uniform without a supported default.";
        return false;
    }
    if (!s.context.makeCurrent(&s.surface)) {
        error = "OpenGL context could not be made current.";
        return false;
    }
    auto program = std::make_unique<QOpenGLShaderProgram>();
    const auto vertex = R"(#version 330 core
out vec2 uv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
})";
    const auto header = R"(#version 330 core
#define texture2D texture
in vec2 uv;
out vec4 cazyPixel;
uniform sampler2D cazyFrom;
uniform sampler2D cazyTo;
uniform float progress;
uniform float ratio;
vec4 getFromColor(vec2 p) { return texture(cazyFrom, vec2(p.x, 1.0-p.y)); }
vec4 getToColor(vec2 p) { return texture(cazyTo, vec2(p.x, 1.0-p.y)); }
)";
    if (!program->addShaderFromSourceCode(QOpenGLShader::Vertex, vertex)
        || !program->addShaderFromSourceCode(QOpenGLShader::Fragment, header + shader + "\nvoid main() { cazyPixel = transition(uv); }\n")
        || !program->link()) {
        error = program->log();
        program.reset();
        s.context.doneCurrent();
        return false;
    }
    s.program = std::move(program);
    s.shader = name;
    s.context.doneCurrent();
    return true;
}

QImage GlTransitionRenderer::render(const QImage& from, const QImage& to, float progress, QString& error)
{
    auto& s = *state;
    if (!s.program || from.isNull() || from.size() != to.size() || !std::isfinite(progress)
        || progress < 0 || progress > 1 || !s.context.makeCurrent(&s.surface)) {
        error = "Select a shader and furnish two equally sized frames and valid progress.";
        return {};
    }
    if (!s.output || s.output->size() != from.size()) {
        s.output = std::make_unique<QOpenGLFramebufferObject>(from.size(), GL_TEXTURE_2D);
        for (const auto texture : s.textures) {
            s.gl->glBindTexture(GL_TEXTURE_2D, texture);
            s.gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, from.width(), from.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        }
    }
    if (!s.output->isValid() || !s.output->bind() || !s.program->bind()) {
        error = "The OpenGL render target or program could not be bound.";
        s.context.doneCurrent();
        return {};
    }
    const QImage frames[]{from.convertToFormat(QImage::Format_RGBA8888), to.convertToFormat(QImage::Format_RGBA8888)};
    for (int i = 0; i < 2; ++i) {
        s.gl->glActiveTexture(GL_TEXTURE0 + i);
        s.gl->glBindTexture(GL_TEXTURE_2D, s.textures[i]);
        s.gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, from.width(), from.height(), GL_RGBA,
            GL_UNSIGNED_BYTE, frames[i].constBits());
    }
    s.program->setUniformValue("cazyFrom", 0);
    s.program->setUniformValue("cazyTo", 1);
    s.program->setUniformValue("progress", progress);
    s.program->setUniformValue("ratio", float(from.width()) / float(from.height()));
    s.gl->glViewport(0, 0, from.width(), from.height());
    s.gl->glBindVertexArray(s.vao);
    s.gl->glDrawArrays(GL_TRIANGLES, 0, 3);
    auto result = s.output->toImage();
    s.program->release();
    s.output->release();
    s.context.doneCurrent();
    error.clear();
    return result;
}

int runGlTransitionWorker(const QStringList& arguments)
{
    if (arguments.size() != 7)
        return 2;
    const auto shader = arguments[0];
    const int width = arguments[1].toInt(), height = arguments[2].toInt();
    const auto frames = arguments[3].toLongLong(), start = arguments[4].toLongLong(), length = arguments[5].toLongLong();
    const int fps = arguments[6].toInt();
    if (width < 16 || width > 7680 || height < 16 || height > 4320 || frames <= 0 || length <= 0 || fps < 1 || fps > 240) {
        std::fprintf(stderr, "The GPU transition dimensions, timing or frame rate are invalid.\n");
        return 2;
    }
    QFile first("gl-before.rgba"), second("gl-after.rgba"), result("gl-result.rgba");
    if (!first.open(QIODevice::ReadOnly) || !second.open(QIODevice::ReadOnly) || !result.open(QIODevice::WriteOnly)) {
        std::fprintf(stderr, "Could not open the GPU transition's temporary files.\n");
        return 3;
    }
    QString error;
    GlTransitionRenderer renderer;
    if (!renderer.select(shader, error)) {
        std::fprintf(stderr, "%s\n", qPrintable(error));
        return 4;
    }
    auto writeFailed = [&] {
        std::fprintf(stderr, "Could not save the GPU transition: %s\n", qPrintable(result.errorString()));
        return 6;
    };
    const qint64 bytes = qint64(width) * height * 4;
    for (qint64 i = 0; i < frames; ++i) {
        const auto a = first.read(bytes);
        const auto b = second.read(bytes);
        if (a.size() != bytes || b.size() != bytes) {
            std::fprintf(stderr, "The GPU transition did not receive both source frames.\n");
            return 5;
        }
        if (i <= start || i >= start + length) {
            if (result.write(i <= start ? a : b) != bytes)
                return writeFailed();
        } else {
            const QImage from(reinterpret_cast<const uchar*>(a.constData()), width, height, QImage::Format_RGBA8888);
            const QImage to(reinterpret_cast<const uchar*>(b.constData()), width, height, QImage::Format_RGBA8888);
            const auto frame = renderer.render(from, to, float(i - start) / float(length), error)
                .convertToFormat(QImage::Format_RGBA8888);
            if (frame.isNull()) {
                std::fprintf(stderr, "%s\n", qPrintable(error));
                return 6;
            }
            if (result.write(reinterpret_cast<const char*>(frame.constBits()), bytes) != bytes)
                return writeFailed();
        }
    }
    return result.flush() ? 0 : writeFailed();
}

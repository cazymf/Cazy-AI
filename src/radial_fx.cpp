#include "radial_fx.h"
#include "creative_tools.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtEndian>
#include <bit>
#include <cmath>
#include <limits>

namespace {
QString kernelFor(const QString& id)
{
    if (id == "blur.zoom") return "zoom";
    if (id == "blur.spin") return "spin";
    if (id == "light.rays") return "rays";
    if (id == "style.focus_lines") return "focusLines";
    if (id == "distort.shockwave") return "shockwave";
    if (id == "distort.prism") return "prism";
    return {};
}

bool writeKernel(const QDir& directory)
{
    QFile resource(":/cazy/radial_fx.cl");
    if (!resource.open(QIODevice::ReadOnly)) return false;
    const auto code = resource.readAll();
    QSaveFile file(directory.filePath("radial_fx.cl"));
    return !code.isEmpty() && file.open(QIODevice::WriteOnly)
        && file.write(code) == code.size() && file.commit();
}

// Store float bits as four lossless bytes. One row is repeated by framesync.
// This keeps program_opencl source fixed, even for animated values and crops.
bool writeControls(const CreativeEffect& effect, int fps, qint64 firstFrame, qint64 frames,
                   const QString& path, bool& active, QString& error)
{
    qint64 start = 0, last = 0;
    if (effect.keys.size() > 1) {
        // The window planner bounds the changing part of a curve to 600
        // frames. Long held tails cost one sample, regardless of clip length.
        const auto local = [&](qint64 time) {
            return (time - effect.keyOffsetMs) * fps / 1000 - firstFrame;
        };
        start = qBound<qint64>(0, local(effect.keys.first().timeMs) - 1, frames - 1);
        last = qBound<qint64>(0, local(effect.keys.last().timeMs) + 2, frames - 1);
    }
    if (last - start >= 1024) {
        error = "The radial effect curve exceeds the render window. Split the clip or shorten the export range.";
        return false;
    }

    QImage controls(int(last - start + 4), 1, QImage::Format_RGBA8888);
    if (controls.isNull()) {
        error = "Not enough memory to prepare radial effect controls.";
        return false;
    }
    auto* data = controls.bits();
    const auto write = [&](int slot, double value) {
        qToLittleEndian(std::bit_cast<quint32>(float(value)), data + 4 * slot);
    };
    write(0, effect.centerX);
    write(1, effect.centerY);
    qToLittleEndian(quint32(start), data + 8);
    active = false;
    for (auto frame = start; frame <= last; ++frame) {
        const auto ms = qRound64((firstFrame + frame) * 1000. / fps);
        const auto value = creativeValueAt(effect, ms);
        if (!std::isfinite(value)) {
            error = "A radial effect keyframe contains an invalid value.";
            return false;
        }
        // At 100% the wave has exited the frame. Held tails should not
        // require a GPU, including when an excerpt starts after the pulse.
        active |= value != 0 && !(effect.id == "distort.shockwave" && value == 100);
        write(int(frame - start) + 3, value);
    }
    if (!active) return true;
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) || !controls.save(&output, "PNG") || !output.commit()) {
        error = "Could not save radial effect controls. Check the temporary drive's free space.";
        return false;
    }
    return true;
}
} // namespace

bool isRadialEffect(const CreativeEffect& effect)
{
    return !kernelFor(effect.id).isEmpty();
}

QString radialCoverageConversion(qsizetype layer)
{
    // A 4:2:0 chroma sample covers several pixels. Average the RGB weighted
    // by coverage first, then restore straight chroma at half resolution.
    // Keep the full-resolution luma and alpha and the original backdrop.
    // This also runs on zero-strength windows so a later GPU pass cannot
    // reveal a different edge just because it cleared fully hidden RGB.
    const auto restore = QStringLiteral("lut2=c0='if(eq(y,0),128,clip(round((x-128)*255/y+128),0,255))'");
    return QStringLiteral("format=gbrap,split=3[%1main][%1pixels][%1matte];"
        "[%1main]format=yuva420p,extractplanes=y+a[%1y][%1a];"
        "[%1pixels]format=gbrp[%1rgb];"
        "[%1matte]alphaextract,split=2[%1weight][%1full];"
        "[%1rgb][%1weight]blend=all_mode=multiply,format=yuv420p,extractplanes=u+v[%1u][%1v];"
        "[%1full]scale=iw/2:ih/2:flags=bicubic,split=2[%1au][%1av];"
        "[%1u][%1au]%2[%1U];[%1v][%1av]%2[%1V];"
        "[%1y][%1U][%1V][%1a]mergeplanes=format=yuva420p:map0s=0:map1s=1:map2s=2:map3s=3")
        .arg("radialMatte" + QString::number(layer), restore);
}

QStringList radialGraph(const QList<CreativeEffect>& passes, QStringList& mask,
                        const QString& instance, int fps, qint64 firstFrame, qint64 frames,
                        const QString& directory, QString& error)
{
    error.clear();
    static const QRegularExpression safeName(QStringLiteral("\\A[A-Za-z0-9_]{1,64}\\z"));
    if (passes.isEmpty() || !safeName.match(instance).hasMatch() || fps < 1 || fps > 1000
        || firstFrame < 0 || frames < 1 || firstFrame > std::numeric_limits<int>::max()
        || frames > std::numeric_limits<int>::max() || !QDir::isAbsolutePath(directory)) {
        error = "The radial effect has an invalid render window.";
        return {};
    }
    const QDir dir(directory);
    const auto coverage = "[" + instance + "coverage]";
    const auto onward = "[" + instance + "onward]";
    const auto rgb = "[" + instance + "rgb]";
    QString graph = "format=gbrp" + rgb + ";" + rgb + coverage + "alphamerge,format=rgba,hwupload";
    int activeCount = 0;
    for (const auto& pass : passes) {
        const auto kernel = kernelFor(pass.id);
        if (kernel.isEmpty() || !validCreativeEffect(pass)) {
            error = "Check the strength, center and keyframes of the radial effect.";
            return {};
        }
        const auto label = instance + "_" + QString::number(activeCount);
        const auto file = "radial_" + label + ".png";
        bool active = false;
        if (!writeControls(pass, fps, firstFrame, frames, dir.filePath(file), active, error)) return {};
        if (!active) continue;
        const auto frame = "[" + label + "frame]";
        const auto curve = "[" + label + "curve]";
        // A PNG defaults to a 1/25 s clock. Letting framesync inherit it
        // stretches the effect and can freeze a whole 24 fps clip.
        graph += frame + ";movie=filename=" + file + ":dec_threads=1,settb=1/" + QString::number(fps)
            + ",setpts=0,format=rgba,hwupload" + curve
            + ";" + frame + curve + "program_opencl=inputs=2:source=radial_fx.cl:kernel=" + kernel;
        ++activeCount;
    }
    if (!activeCount) return {"null"};
    if (!writeKernel(dir)) {
        error = "Could not prepare CAI's radial GPU filters. Check the installation and temporary drive.";
        return {};
    }
    // Read the matte at this point in the stack without consuming or
    // changing the original branch. Later flips must still transform it.
    mask << "split=2" + coverage + onward + ";" + onward + "null";
    return {graph + ",hwdownload,format=rgba,format=gbrp"};
}

QStringList radialDeviceOptions(QString& error)
{
    error.clear();
    // FFmpeg probes the driver out of process. Restrict overrides to a
    // platform.device number, with no extra options or project input.
    const auto adapter = qEnvironmentVariable("CAZY_OPENCL_DEVICE");
    static const QRegularExpression valid(QStringLiteral("\\A[0-9]{1,3}\\.[0-9]{1,3}\\z"));
    if (!adapter.isEmpty() && !valid.match(adapter).hasMatch()) {
        error = "Set CAZY_OPENCL_DEVICE to an OpenCL platform and GPU index such as 0.0, or remove it for automatic selection.";
        return {};
    }
    return {"-init_hw_device", "opencl=cazyRadial:" + adapter + ",device_type=gpu",
            "-filter_hw_device", "cazyRadial"};
}

QString radialDeviceError(const QStringList& arguments, const QByteArray& diagnostics)
{
    if (!arguments.contains("cazyRadial")) return {};
    const auto text = diagnostics.toLower();
    if (text.contains("more than one matching device"))
        return "Multiple OpenCL GPUs detected. Set CAZY_OPENCL_DEVICE to the desired platform and GPU index, "
               "for example 0.0, then restart CAI. You can also remove the radial effects.";
    if (text.contains("no matching devices") || text.contains("no such device")) {
        for (const auto& argument : arguments) {
            if (argument.startsWith("opencl=cazyRadial:") && !argument.startsWith("opencl=cazyRadial:,"))
                return "No OpenCL GPU matches CAZY_OPENCL_DEVICE. Remove that setting for automatic selection "
                       "or choose a valid platform and GPU index such as 0.0, then restart CAI.";
        }
    }
    if (text.contains("opencl") || text.contains("hwupload") || text.contains("hwdownload")
        || text.contains("device creation failed") || text.contains("no matching devices")
        || text.contains("cazyradial"))
        return "These effects need an OpenCL GPU. Check the graphics driver and bundled FFmpeg, "
               "or disable the GPU effects in the clip's effect stack and retry.";
    return {};
}

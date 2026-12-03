#include "creative_tools.h"
#include "edit_project.h"
#include "video_export.h"

#include <QApplication>
#include <QEventLoop>
#include <QImage>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

namespace {
bool render(const QList<EditClip>& clips, const QString& path, ExportSettings settings)
{
    VideoExport exporter;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &exporter, &VideoExport::cancel);
    bool success = false;
    QObject::connect(&exporter, &VideoExport::finished, &loop, [&](bool ok, const QString& detail) {
        success = ok;
        if (!ok)
            std::fprintf(stderr, "%s\n", qPrintable(detail));
        loop.quit();
    });
    timer.start(25000);
    exporter.start(clips, path, settings);
    if (exporter.isRunning())
        loop.exec();
    return success;
}

QImage frame(const QString& path, const QString& png)
{
    if (QProcess::execute(VideoExport::ffmpegExecutable(),
        {"-v", "error", "-y", "-i", path, "-frames:v", "1", "-update", "1", png}) != 0)
        return {};
    return QImage(png).convertToFormat(QImage::Format_RGB32);
}

double error(const QImage& a, const QImage& b)
{
    if (a.isNull() || a.size() != b.size())
        return 255;
    qint64 total = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const auto p = a.pixel(x, y);
            const auto q = b.pixel(x, y);
            total += qAbs(qRed(p) - qRed(q)) + qAbs(qGreen(p) - qGreen(q)) + qAbs(qBlue(p) - qBlue(q));
        }
    return total / (3.0 * a.width() * a.height());
}
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    if (!VideoExport::isAvailable())
        return 77;
    QTemporaryDir output;
    const auto path = [&](const QString& name) { return output.filePath(name); };
    if (!output.isValid() || QProcess::execute(VideoExport::ffmpegExecutable(),
        {"-v", "error", "-f", "lavfi", "-i", "testsrc2=s=320x180:r=30:d=1", "-c:v", "libopenh264", path("source.mp4")}) != 0)
        return 1;

    EditClip base;
    base.path = path("source.mp4");
    base.endMs = 1000;
    auto edited = base;
    QString detail;
    for (const auto& tool : creativeTools())
        if (!executeCreativeAction(edited, QJsonObject{{"tool", tool.id}}, detail))
            return 2;
    if (executeCreativeAction(edited, QJsonObject{{"tool", "style.mosaic"},
        {"parameters", QJsonObject{{"pixels", 2.5}}}}, detail)
        || creativeManifest().value("tools").toArray().size() != edited.creativeEffects.size())
        return 3;
    EditProject project;
    project.media = {base.path};
    project.clips = {edited};
    EditProject restored;
    if (!project.save(path("test.cazyai"), detail) || !EditProject::load(path("test.cazyai"), restored, detail)
        || restored != project)
        return 4;

    ExportSettings settings;
    settings.width = 320;
    settings.height = 180;
    settings.preferHardware = false;
    if (!render({base}, path("base.mp4"), settings) || !render(restored.clips, path("full.mp4"), settings))
        return 5;
    settings.rangeDurationMs = 250;
    if (!render(restored.clips, path("preview.mp4"), settings))
        return 6;
    const auto full = frame(path("full.mp4"), path("full.png"));
    const auto preview = frame(path("preview.mp4"), path("preview.png"));
    const auto original = frame(path("base.mp4"), path("base.png"));
    if (full.isNull() || preview.isNull() || original.isNull())
        return 7;
    const auto delta = error(full, preview);
    std::printf("Preview/export pixel mean difference: %.3f\n", delta);
    return delta < 5.0 && error(original, full) > 6.0 ? 0 : 8;
}

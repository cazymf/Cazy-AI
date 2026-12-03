#include "creative_tools.h"
#include "edit_project.h"
#include "local_edit_planner.h"
#include "storage_paths.h"
#include <QSettings>
#include <QDir>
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

QImage frame(const QString& path, const QString& png, const QString& position = "0")
{
    if (QProcess::execute(VideoExport::ffmpegExecutable(),
        {"-v", "error", "-y", "-ss", position, "-i", path, "-frames:v", "1", "-update", "1", png}) != 0)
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
    QTemporaryDir settingsDirectory;
    app.setOrganizationName("CazyCreativeTest");
    app.setApplicationName("CazyCreativeTest");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());
    const auto primary = qEnvironmentVariable("CAZY_TEST_PRIMARY");
    QString storageError;
    if (!primary.isEmpty() && !saveCazyStorageConfig({primary, {}, 0}, storageError)) {
        std::fprintf(stderr, "%s\n", qPrintable(storageError));
        return 1;
    }
    const auto exportRoot = qEnvironmentVariable("CAZY_TEST_EXPORT_ROOT");
    QTemporaryDir output(exportRoot.isEmpty() ? QDir::tempPath() + "/CazyCreativeTest-XXXXXX"
        : QDir(exportRoot).filePath("CazyCreativeTest-XXXXXX"));
    if (qEnvironmentVariableIsSet("CAZY_KEEP_TEST_RENDERS")) {
        output.setAutoRemove(false);
        std::fprintf(stdout, "Test renders: %s\n", qPrintable(output.path()));
    }
    const auto path = [&](const QString& name) { return output.filePath(name); };
    if (!output.isValid() || QProcess::execute(VideoExport::ffmpegExecutable(),
        {"-v", "error", "-f", "lavfi", "-i", "testsrc2=s=320x180:r=30:d=1", "-c:v", "libopenh264", path("source.mp4")}) != 0)
        return 1;

    EditClip base;
    base.path = path("source.mp4");
    base.endMs = 1000;
    if (qEnvironmentVariableIsSet("CAZY_TEST_STAGE_INPUT")) {
        const auto config = cazyStorageConfig();
        const auto staged = stageCazyAsset(base.path, config);
        if (!staged.error.isEmpty() || staged.file == base.path || resolveCazyAsset(base.path, config) != staged.file)
            return 17;
    }
    if (app.arguments().contains("--local-plan")) {
        EditProject project;
        project.clips = {base};
        LocalEditPlanner planner;
        QEventLoop loop;
        bool success = false;
        QString error;
        QObject::connect(&planner, &LocalEditPlanner::planned, &loop, [&](const QJsonArray& actions, const QString& model) {
            int selection = 0;
            success = applyCreativeBatch(project, selection, actions, error)
                && project.clips.first().creativeEffects.contains({"retro.grain", 12});
            std::fprintf(stdout, "Planner model: %s\n", qPrintable(model));
            loop.quit();
        });
        QObject::connect(&planner, &LocalEditPlanner::failed, &loop, [&](const QString& message) {
            error = message;
            loop.quit();
        });
        QTimer::singleShot(0, &loop, [&] {
            planner.request(project, 0, "Apply only film grain to clip 0, strength 12. Use tool retro.grain.");
        });
        QTimer::singleShot(100000, &loop, &QEventLoop::quit);
        loop.exec();
        if (!success)
            std::fprintf(stderr, "Local planning failed: %s\n", qPrintable(error));
        ExportSettings settings;
        settings.width = 320;
        settings.height = 180;
        settings.preferHardware = false;
        return success && render(project.clips, path("planned.mp4"), settings) ? 0 : 11;
    }
    auto edited = base;
    QString detail;
    const QSet<QString> staticFilters{"retro.grain", "color.lift", "color.contrast"};
    for (const auto& tool : creativeTools())
        if (!executeCreativeAction(edited, *tool.parameter && !staticFilters.contains(tool.id) ? QJsonObject{{"tool", tool.id},
                {"keyframes", QJsonArray{QJsonObject{{"timeMs", 0}, {"value", tool.defaultValue}},
                    QJsonObject{{"timeMs", 900}, {"value", tool.maximum}, {"easing", "smoothstep"}}}}} : QJsonObject{{"tool", tool.id}}, detail))
            return 2;
    if (executeCreativeAction(edited, QJsonObject{{"tool", "style.mosaic"},
        {"parameters", QJsonObject{{"pixels", 2.5}}}}, detail)
        || creativeManifest().value("tools").toArray().size() != edited.creativeEffects.size() + 6)
        return 3;
    EditProject project;
    project.media = {base.path};
    project.clips = {edited};
    auto batchProject = project;
    int selection = 0;
    const QJsonObject move{{"tool", "clip.move"}, {"clipIndex", 0},
        {"parameters", QJsonObject{{"timelineMs", 100}, {"track", 1}}}};
    const QJsonObject trim{{"tool", "clip.trim"},
        {"parameters", QJsonObject{{"inMs", 100}, {"outMs", 800}}}};
    const QJsonObject split{{"tool", "clip.split"}, {"parameters", QJsonObject{{"timelineMs", 400}}}};
    const QJsonObject clear{{"tool", "effects.clear"}, {"clipIndex", 1}};
    const QJsonObject remove{{"tool", "clip.remove"}, {"clipIndex", 0},
        {"parameters", QJsonObject{{"ripple", true}}}};
    auto presetClip = base;
    auto badPreset = creativePreset(edited);
    badPreset.insert("actions", QJsonArray{QJsonObject{{"tool", "style.flip"}}, remove});
    if (applyCreativePreset(presetClip, badPreset, detail) || presetClip != base
        || !applyCreativePreset(presetClip, creativePreset(edited), detail) || presetClip != edited)
        return 12;
    if (applyCreativeBatch(batchProject, selection, {move, QJsonObject{{"tool", "clip.remove"}, {"clipIndex", 9}}}, detail)
        || batchProject != project || selection != 0)
        return 9;
    if (!applyCreativeBatch(batchProject, selection, {move, trim, split, clear, remove}, detail)
        || batchProject.clips.size() != 1 || !batchProject.clips.first().creativeEffects.isEmpty()
        || batchProject.clips.first().track != 1 || batchProject.clips.first().timelineStartMs != 100 || selection != -1)
        return 10;
    EditProject restored;
    if (!project.save(path("test.cazyai"), detail) || !EditProject::load(path("test.cazyai"), restored, detail)
        || restored != project)
        return 4;

    ExportSettings settings;
    settings.width = 320;
    settings.height = 180;
    settings.preferHardware = false;
    auto transitionProject = project;
    transitionProject.clips.append(base);
    transitionProject.clips[1].timelineStartMs = 1000;
    selection = 1;
    auto styles = app.arguments().contains("--transition-library") ? libraryTransitions()
        : QStringList{"wipeleft", "circleopen", "pixelize", "zoomin", "gl.crosswarp", "gl.swirl"};
    styles.removeIf([](const QString& style) { return style.startsWith("gpu."); });
    if (app.arguments().contains("--gpu-timeline"))
        styles = {"gpu.CrossWarp", "gpu.Cube", "gpu.Swirl"};
    for (const auto& style : styles) {
        auto edit = transitionProject;
        const auto command = QJsonObject{{"tool", "transition.library"}, {"parameters",
            QJsonObject{{"style", style}, {"durationMs", 400}}}};
        if (!applyCreativeBatch(edit, selection, {command}, detail)) {
            std::fprintf(stderr, "%s: %s\n", qPrintable(style), qPrintable(detail));
            return 13;
        }
        const auto name = "transition-" + style;
        if (!render(edit.clips, path(name + ".mp4"), settings)) {
            std::fprintf(stderr, "Failed transition %s\n", qPrintable(style));
            return 14;
        }
        if (style == "wipeleft" || style == "gl.crosswarp" || style == "gpu.CrossWarp") {
            auto subset = settings;
            subset.rangeStartMs = 800;
            subset.rangeDurationMs = 150;
            if (!render(edit.clips, path("transition-preview.mp4"), subset))
                return 15;
            const auto whole = frame(path(name + ".mp4"), path("transition-whole.png"), "0.8");
            const auto partial = frame(path("transition-preview.mp4"), path("transition-preview.png"));
            const auto difference = error(whole, partial);
            std::printf("Transition preview/export pixel mean difference: %.3f\n", difference);
            if (difference > 5.0)
                return 16;
        }
    }
    std::printf("Rendered %lld library styles\n", static_cast<long long>(styles.size()));
    if (!render({base}, path("base.mp4"), settings) || !render(restored.clips, path("full.mp4"), settings))
        return 5;
    settings.rangeDurationMs = 250;
    settings.rangeStartMs = 500;
    if (!render(restored.clips, path("preview.mp4"), settings))
        return 6;
    const auto full = frame(path("full.mp4"), path("full.png"), "0.5");
    const auto preview = frame(path("preview.mp4"), path("preview.png"));
    const auto original = frame(path("base.mp4"), path("base.png"));
    if (full.isNull() || preview.isNull() || original.isNull())
        return 7;
    const auto delta = error(full, preview);
    std::printf("Preview/export pixel mean difference: %.3f\n", delta);
    return delta < 5.0 && error(original, full) > 6.0 ? 0 : 8;
}

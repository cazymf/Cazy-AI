#include "edit_project.h"

#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>

#define CHECK_SCHEMA(check) do { if (!(check)) { \
    qWarning() << "Project schema regression" << __LINE__ << #check << error; \
    return 1; } } while (false)

int verifyProjectSchema()
{
    QTemporaryDir temp;
    QString error;
    CHECK_SCHEMA(temp.isValid());
    const auto path = temp.filePath("edit.cazyai");
    const auto fixture = temp.filePath("draft.cazyai");
    const auto write = [&](const QJsonObject& data) {
        QFile file(fixture);
        const auto bytes = QJsonDocument(data).toJson();
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
    };

    // Ordinary title reveals already worked in 0.8.1. Only a preserved
    // source timing anchor after a trim or cut needs the new schema.
    EditClip title;
    title.title = "A short reveal";
    title.titleStyle.revealMs = 500;
    title.endMs = 800;
    EditProject plain;
    auto next = title;
    next.timelineStartMs = title.endMs;
    plain.clips = {title, next};
    plain.directorHistory = {{"user", "Keep my source timing"}};
    const QJsonObject delivery{
        {"preset", "Clean"}, {"resolution", "Source"}, {"fit", "Fit / black bars"}, {"fps", 60},
        {"encoder", "CPU x264"}, {"quality", "High"}, {"frame_method", "Native / Duplicate"},
        {"motion_blur_mode", "Temporal mix"}, {"fluid_shutter", 180}, {"fluid_gpu_quality", "Balanced"},
        {"fluid_scene_guard", "On"}, {"upscale", "Lanczos"}, {"ai_speed", "Every output frame"},
        {"motion_blur", 0}, {"denoise", 0}, {"sharpen", 10}, {"contrast", 100}, {"saturation", 100},
        {"preserveCanvas", true}
    };
    QByteArray bytes;
    for (int flags = 0; flags < 4; ++flags) {
        for (int reveal = 0; reveal < 3; ++reveal) {
            auto edit = plain;
            if (flags & 1) edit.markers = {{40, -1, "Point"}, {100, 300, "Range"}};
            if (flags & 2) edit.finishingRecipe = {{"name", "Delivery"}, {"version", 1}, {"delivery", delivery}};
            if (reveal) edit.clips.last().revealBaseMs = 1000;
            if (reveal == 2) edit.clips.last().revealAdvanceMs = 200;
            const int expected = (flags || reveal) ? 5 : 4;
            CHECK_SCHEMA(edit.save(path, error));
            EditProject loaded;
            CHECK_SCHEMA(EditProject::load(path, loaded, error, &bytes) && loaded == edit);
            auto json = QJsonDocument::fromJson(bytes).object();
            CHECK_SCHEMA(json.value("schema").toInt() == expected);

            // Development builds previously included these same fields in
            // schema 4. Preserve such documents and upgrade on the next save.
            json.insert("schema", 4);
            CHECK_SCHEMA(write(json) && EditProject::load(fixture, loaded, error) && loaded == edit);
            CHECK_SCHEMA(loaded.encodeForSave(bytes, error));
            CHECK_SCHEMA(QJsonDocument::fromJson(bytes).object().value("schema").toInt() == expected);
            loaded.markers.clear();
            loaded.finishingRecipe = {};
            loaded.clips.last().restartReveal();
            CHECK_SCHEMA(loaded == plain && loaded.encodeForSave(bytes, error));
            CHECK_SCHEMA(QJsonDocument::fromJson(bytes).object().value("schema").toInt() == 4);
        }
    }

    // A nonzero advance without a base cannot describe the original reveal.
    QByteArray previous;
    EditProject before, intact;
    CHECK_SCHEMA(EditProject::load(path, before, error, &previous));
    auto invalid = plain;
    invalid.clips[0].revealAdvanceMs = 100;
    CHECK_SCHEMA(!invalid.save(path, error));
    CHECK_SCHEMA(EditProject::load(path, intact, error, &bytes) && before == intact && previous == bytes);
    auto json = QJsonDocument::fromJson(bytes).object();
    auto loaded = plain;
    json.insert("schema", 6);
    CHECK_SCHEMA(write(json) && !EditProject::load(fixture, loaded, error) && loaded == plain);
    json.insert("schema", 5);
    auto badTitle = json.value("clips").toArray().first().toObject();
    badTitle.insert("revealTiming", QJsonArray{0, 100});
    json.insert("clips", QJsonArray{badTitle});
    CHECK_SCHEMA(write(json) && !EditProject::load(fixture, loaded, error) && loaded == plain);
    return 0;
}

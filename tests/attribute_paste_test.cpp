#include "attribute_dialog.h"
#include "creative_tools.h"
#include "edit_commands.h"
#include "paste_attributes.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>
#include <utility>

namespace {
#define VERIFY(test) do { if (!(test)) { \
    std::fprintf(stderr, "Attribute paste regression at line %d: %s (%s)\n", __LINE__, #test, qPrintable(error)); return 1; \
} } while (false)

EditClip makeClip(const QString& name, qint64 start, qint64 duration)
{
    EditClip clip;
    clip.path = name;
    clip.timelineStartMs = start;
    clip.sourceDurationMs = clip.endMs = duration;
    return clip;
}
}

int verifyAttributePaste()
{
    QTemporaryDir scratch;
    QString error;
    VERIFY(scratch.isValid());
    auto source = makeClip(scratch.filePath("source.mp4"), 0, 1600);
    source.speed = 2.;
    source.volume = .3;
    source.fadeInMs = 65;
    source.transform = {.13, -.08, 1.6, 15, .83};
    source.keyframes = {{0, {}, {.11, .75}}, {800, source.transform}};
    source.cropBottom = .125;
    source.contrast = 1.35;
    source.saturation = .9;
    source.look = ClipLook::Warm;
    source.blend = BlendMode::Screen;
    source.mask = MaskShape::Ellipse;
    source.maskWidth = .35;
    source.maskFeather = .09;
    source.effect = ClipEffect::Vignette;
    source.motionBlurFrames = 4;
    source.creativeEffects = {
        {"blur.zoom", 35, {{0, 0}, {370, 35, "smoothstep"}, {700, 0, "ease-out"}}, 100, .2, .84, false},
        {"color.saturation", 1.8},
        {"color.hue", 20, {{0, 0}, {300, 20, "ease-in"}, {650, 0, "hold"}}, -100}
    };
    for (const auto& layer : std::as_const(source.creativeEffects)) VERIFY(validCreativeEffect(layer));
    auto original = makeClip(scratch.filePath("dest.mp4"), 900, 800);
    original.speed = .5;
    original.volume = .7;
    original.fadeOutMs = 80;
    original.pan = -.2;
    original.sampleOffsetMs = 111;
    original.motionInterpolation = true;
    original.music.beats = {150, 670};
    original.creativeEffects = {{"color.saturation", .5}};
    VERIFY(!sameTimelineSource(original, source));
    auto target = original;
    AttributePaste settings;
    VERIFY(!pasteClipAttributes(source, target, settings, error) && target == original);
    settings.color = true;
    VERIFY(pasteClipAttributes(source, target, settings, error));
    auto expected = original;
    expected.look = source.look;
    expected.contrast = source.contrast;
    expected.saturation = source.saturation;
    VERIFY(target == expected);
    settings.layers = {2, 0};
    settings.crop = settings.transform = settings.inspectorEffect = settings.blendMask = settings.motionBlur = true;
    VERIFY(pasteClipAttributes(source, target, settings, error));
    VERIFY(target.durationMs() == 1600 && target.timelineStartMs == original.timelineStartMs);
    VERIFY(target.motionInterpolation && target.volume == original.volume && target.pan == original.pan
           && target.fadeOutMs == 80 && target.fadeInMs == 0 && target.sampleOffsetMs == 111
           && target.speed == original.speed && target.music == original.music);
    VERIFY(target.creativeEffects.size() == 3 && target.creativeEffects.first() == original.creativeEffects.first());
    const auto zoom = target.creativeEffects.at(1);
    const auto hue = target.creativeEffects.at(2);
    VERIFY(!zoom.enabled && zoom.centerX == .2 && zoom.centerY == .84 && zoom.keyOffsetMs == 200);
    VERIFY(hue.id == "color.hue" && hue.keyOffsetMs == -200);
    VERIFY(target.mask == MaskShape::Ellipse && target.maskWidth == .35 && target.maskFeather == .09);
    VERIFY(target.effect == ClipEffect::Vignette && target.cropBottom == .125 && target.motionBlurFrames == 4);
    VERIFY(target.keyframes.last().timeMs == 1600);
    for (qint64 ms = 0; ms <= 800; ++ms) {
        VERIFY(transformAt(source, ms) == transformAt(target, ms * 2));
        VERIFY(creativeValueAt(zoom, ms * 2) == creativeValueAt(source.creativeEffects.at(0), ms));
        VERIFY(creativeValueAt(hue, ms * 2) == creativeValueAt(source.creativeEffects.at(2), ms));
    }
    auto shortened = makeClip(original.path, 2600, 277);
    settings.fit = false;
    settings.replace = true;
    VERIFY(pasteClipAttributes(source, shortened, settings, error));
    VERIFY(shortened.creativeEffects.size() == 2 && shortened.creativeEffects.first() == source.creativeEffects.first());
    VERIFY(shortened.keyframes.last().timeMs == 277);
    for (qint64 ms = 0; ms <= 277; ++ms) {
        const auto a = transformAt(source, ms), b = transformAt(shortened, ms);
        VERIFY(std::abs(a.x - b.x) < 1e-11 && std::abs(a.scale - b.scale) < 1e-11);
    }
    EditProject project, restored;
    project.media = {source.path, original.path};
    project.clips = {source, target, shortened};
    const auto path = scratch.filePath("project.cazyai");
    VERIFY(project.save(path, error) && EditProject::load(path, restored, error) && restored == project);

    settings.fit = true;
    settings.replace = false;
    auto tiny = makeClip(original.path, 4000, 8);
    auto dense = source;
    dense.creativeEffects[0].keys.clear();
    for (int i = 0; i < 128; ++i) dense.creativeEffects[0].keys.append({i, 4.});
    const auto before = tiny;
    VERIFY(!pasteClipAttributes(dense, tiny, settings, error) && tiny == before && error.contains("effect keys"));
    dense.keyframes.clear();
    for (int i = 0; i < 26; ++i) dense.keyframes.append(TransformKeyframe{i, {}});
    VERIFY(!pasteClipAttributes(dense, tiny, settings, error) && tiny == before && error.contains("Transform"));
    auto audio = original;
    audio.track = -1;
    auto title = makeClip({}, 0, 700);
    title.title = "Title";
    title.track = 1;
    project.clips = {source, original, shortened, audio, title};
    int changed = -1;
    const auto unedited = project;
    VERIFY(!pasteSelectedAttributes(project, source, {1, 5}, settings, changed, error) && !changed && project == unedited);
    VERIFY(pasteSelectedAttributes(project, source, {1, 1, 2, 3, 4}, settings, changed, error) && changed == 2);
    VERIFY(project.clips.at(0) == source && project.clips.at(3) == audio && project.clips.at(4) == title);
    VERIFY(project.clips.at(1) == target && project.clips.at(2).creativeEffects.size() == 4);
    project.clips[2].creativeEffects.fill({"color.saturation", 1.3}, 31);
    const auto full = project;
    VERIFY(!pasteSelectedAttributes(project, source, {1, 2}, settings, changed, error) && !changed);
    VERIFY(error.contains("32 layers") && project == full);
    settings.replace = true;
    VERIFY(pasteSelectedAttributes(project, source, {1, 2}, settings, changed, error) && changed == 2);
    VERIFY(project.clips.at(2).creativeEffects.size() == 2);
    settings.layers = {-1};
    VERIFY(!pasteClipAttributes(source, tiny, settings, error) && tiny == before);

    AttributeDialog dialog(unedited, {audio, source, original}, {0, 0, 1, 2, 3, 4});
    auto* from = dialog.findChild<QComboBox*>("attributesSource");
    auto* to = dialog.findChild<QComboBox*>("attributesTarget");
    auto* skip = dialog.findChild<QCheckBox*>("pasteSkipSource");
    auto* layers = dialog.findChild<QListWidget*>("pasteLayers");
    auto* none = dialog.findChild<QPushButton*>("pasteNone");
    auto* all = dialog.findChild<QPushButton*>("pasteAll");
    auto* apply = dialog.findChild<QPushButton*>("pasteApply");
    VERIFY(from && to && skip && layers && none && all && apply);
    VERIFY(from->count() == 2 && to->count() == 2 && layers->count() == 3 && skip->isChecked());
    from->setCurrentIndex(1);
    VERIFY(layers->count() == 1 && to->count() == 2 && to->findData(1) < 0);
    none->click();
    VERIFY(!apply->isEnabled());
    all->click();
    VERIFY(apply->isEnabled());
    skip->click();
    VERIFY(to->count() == 3);
    auto* defaults = dialog.findChild<QPushButton*>("pasteResetDefaults");
    auto* compare = dialog.findChild<QPushButton*>("pasteCompare");
    auto* mode = dialog.findChild<QComboBox*>("pasteMode");
    auto* timing = dialog.findChild<QComboBox*>("pasteTiming");
    auto* transform = dialog.findChild<QCheckBox*>("pasteTransform");
    VERIFY(defaults && compare && mode && timing && transform);
    to->setCurrentIndex(to->findData(2));
    mode->setCurrentIndex(1);
    timing->setCurrentIndex(1);
    transform->setChecked(true);
    compare->click();
    none->click();
    defaults->click();
    VERIFY(from->currentIndex() == 1 && to->currentData().toInt() == 2 && to->count() == 2);
    VERIFY(skip->isChecked() && !compare->isChecked() && !transform->isChecked());
    VERIFY(!mode->currentIndex() && !timing->currentIndex() && layers->item(0)->checkState() == Qt::Checked);
    VERIFY(dialog.resultProject() == unedited && !dialog.changeCount() && apply->isEnabled());
    from->setCurrentIndex(0);
    transform->setChecked(false);
    defaults->click();
    VERIFY(transform->isChecked() && layers->count() == 3);
    layers->item(1)->setCheckState(Qt::Unchecked);
    apply->click();
    VERIFY(dialog.result() == QDialog::Accepted && dialog.changeCount() == 2);
    VERIFY(dialog.resultProject().clips.at(1) == target && dialog.resultProject().clips.at(0) == source);
    VERIFY(dialog.resultProject().clips.at(3) == audio && dialog.resultProject().clips.at(4) == title);
    return 0;
}

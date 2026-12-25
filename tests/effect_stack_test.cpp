#include "effect_stack_dialog.h"
#include "creative_tools.h"
#include "edit_project.h"
#include "video_export.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QProcess>
#include <QSlider>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

namespace {
#define CHECK_FX(test) do { if (!(test)) { \
    std::fprintf(stderr, "Effect stack regression at line %d: %s\n", __LINE__, #test); return 1; \
} } while (false)

QPushButton* button(QWidget& window, const char* name)
{
    return window.findChild<QPushButton*>(name);
}

QDoubleSpinBox* field(QWidget& window, const char* name)
{
    return window.findChild<QDoubleSpinBox*>(name);
}

void mouse(QWidget* graph, QEvent::Type type, const QPointF& point)
{
    QMouseEvent event(type, point, graph->mapToGlobal(point),
        type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
        type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(graph, &event);
}
}

int verifyEffectStack()
{
    // A single frozen source frame isolates animated blur from motion.
    // A keyed change should match rendering directly from the second key.
    const auto blurFrame = [](qint64 start, int frames) {
        QProcess render;
        const auto filters = creativeRenderFilters({"blur.gaussian", .1, {{0, .1}, {50, 15}}},
            20, start, frames, "blurTest");
        render.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-f", "lavfi",
            "-i", "testsrc2=size=160x90:rate=20", "-vf",
            "format=yuv444p,loop=loop=-1:size=1:start=0," + filters.join(',') + ",format=gbrp",
            "-frames:v", QString::number(frames), "-f", "rawvideo", "pipe:1"});
        if (!render.waitForFinished(10000) || render.exitCode()) return QByteArray{};
        return render.readAllStandardOutput();
    };
    const auto blurSequence = blurFrame(0, 2);
    const auto cropped = blurFrame(1, 1);
    CHECK_FX(cropped.size() == 160 * 90 * 3 && blurSequence.size() == 2 * cropped.size());
    CHECK_FX(!blurSequence.startsWith(cropped) && blurSequence.endsWith(cropped));
    const auto hueFrame = [](qint64 start, int frames) {
        QProcess render;
        const auto filters = creativeRenderFilters({"color.hue", 0, {{100, 0}, {300, 120, "hold"}}},
            30, start, frames, "holdTest");
        render.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-f", "lavfi",
            "-i", "color=red:size=96x64:rate=30", "-vf", filters.join(',') + ",format=gbrp",
            "-frames:v", QString::number(frames), "-f", "rawvideo", "pipe:1"});
        if (!render.waitForFinished(10000) || render.exitCode()) return QByteArray{};
        return render.readAllStandardOutput();
    };
    const auto holds = hueFrame(0, 11);
    const auto atHold = hueFrame(9, 1);
    CHECK_FX(atHold.size() == 96 * 64 * 3 && holds.size() == 11 * atHold.size());
    CHECK_FX(!holds.startsWith(atHold) && holds.endsWith(atHold + atHold));
    CHECK_FX(holds.mid(8 * atHold.size(), atHold.size()) == holds.first(atHold.size()));
    EditClip clip;
    clip.path = "source.mp4";
    clip.startMs = 500;
    clip.endMs = 1500;
    clip.sourceDurationMs = 3000;
    clip.creativeEffects = {{"blur.gaussian", 4, {{0, 2}, {1000, 12}, {2000, 3}}, 500},
        {"retro.rgb", 6}, {"style.flip", 0}};
    const auto original = clip.creativeEffects;
    EffectStackDialog dialog(clip, 250);
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();
    QApplication::processEvents();
    auto* list = dialog.findChild<QListWidget*>("fxStack");
    auto* value = field(dialog, "fxValue");
    auto* easing = dialog.findChild<QComboBox*>("fxEasing");
    auto* time = field(dialog, "fxKeyTime");
    auto* curve = dialog.findChild<QWidget*>("fxCurve");
    auto* head = button(dialog, "fxAtHead");
    CHECK_FX(list && value && easing && time && curve && head && list->count() == 3);
    CHECK_FX(dialog.effects() == original && time->value() == .5);
    auto* enabled = dialog.findChild<QCheckBox*>("fxEnabled");
    CHECK_FX(enabled && enabled->isChecked());
    enabled->click();
    CHECK_FX(!dialog.effects().at(0).enabled && dialog.effects().at(0).keys == original.first().keys);
    button(dialog, "fxUndo")->click();
    CHECK_FX(enabled->isChecked() && dialog.effects() == original);
    head->click();
    auto effect = dialog.effects().first();
    CHECK_FX(effect.keys.size() == 4 && effect.keyOffsetMs == 500 && effect.keys.at(1).timeMs == 750);
    CHECK_FX(effect.keys.at(1).value == 9.5 && time->value() == .25);
    head->click();
    CHECK_FX(dialog.effects().first() == effect);
    value->setValue(19.75);
    time->setValue(.375);
    easing->setCurrentIndex(easing->findData("smoothstep"));
    effect = dialog.effects().first();
    CHECK_FX(effect.keys.at(1).timeMs == 875 && effect.keys.at(1).value == 19.75);
    CHECK_FX(effect.keys.at(1).easing == "smoothstep");
    CHECK_FX(effect.keys.first() == original.first().keys.first());
    CHECK_FX(effect.keys.last() == original.first().keys.last());
    CHECK_FX(creativeValueAt(effect, 375) == 19.75);
    QTemporaryDir temp;
    EditProject edited, loaded;
    edited.media = {clip.path};
    edited.clips = {clip};
    edited.clips.first().creativeEffects = dialog.effects();
    QString error;
    const auto file = temp.filePath("effect-stack.cazyai");
    CHECK_FX(temp.isValid() && edited.save(file, error) && EditProject::load(file, loaded, error));
    CHECK_FX(edited == loaded);
    button(dialog, "fxRemoveKey")->click();
    CHECK_FX(dialog.effects() == original);
    button(dialog, "fxUndo")->click();
    CHECK_FX(dialog.effects().first() == effect);
    button(dialog, "fxRedo")->click();
    CHECK_FX(dialog.effects() == original);

    list->setCurrentRow(1);
    CHECK_FX(value->decimals() == 0);
    value->setValue(12);
    CHECK_FX(dialog.effects().at(1).value == 12);
    button(dialog, "fxUp")->click();
    CHECK_FX(dialog.effects().first().id == "retro.rgb");
    button(dialog, "fxDown")->click();
    CHECK_FX(dialog.effects().at(1).id == "retro.rgb");
    button(dialog, "fxRemove")->click();
    CHECK_FX(dialog.effects().size() == 2 && !value->isVisible() && !curve->isVisible());
    dialog.reject();
    CHECK_FX(dialog.effects() == original && clip.creativeEffects == original);

    // Extending the front of the clip can make the raw time negative.
    // Rebasing must preserve the original local times of untouched keys.
    clip.creativeEffects = {{"retro.rgb", 3, {{0, 4}, {400, 9, "hold"}}, -200}};
    EffectStackDialog extended(clip, 0);
    button(extended, "fxAtHead")->click();
    effect = extended.effects().first();
    CHECK_FX(effect.keyOffsetMs == 0 && effect.keys.size() == 3 && effect.keys.at(1).timeMs == 200);
    CHECK_FX(effect.keys.at(2).timeMs == 600 && effect.keys.at(2).easing == "hold");
    CHECK_FX(validCreativeEffect(effect));
    for (int t : {200, 450, 600, 999})
        CHECK_FX(creativeValueAt(effect, t) == creativeValueAt(clip.creativeEffects.first(), t));

    const auto maxTime = EditProject::maxTimelineMs;
    clip.creativeEffects = {{"retro.rgb", 3, {{0, 4}, {maxTime, 9}}, -200}};
    EffectStackDialog constrained(clip, 0);
    button(constrained, "fxAtHead")->click();
    CHECK_FX(constrained.effects() == clip.creativeEffects);
    CHECK_FX(!constrained.findChild<QLabel*>("fxStatus")->text().isEmpty());

    clip.creativeEffects = {{"blur.gaussian", 4}};
    EffectStackDialog graph(clip, -1);
    graph.setAttribute(Qt::WA_DontShowOnScreen);
    graph.show();
    QApplication::processEvents();
    CHECK_FX(!button(graph, "fxAtHead")->isEnabled());
    auto* plot = graph.findChild<QWidget*>("fxCurve");
    const QPointF center = plot->rect().center();
    mouse(plot, QEvent::MouseButtonDblClick, center);
    const auto added = graph.effects().first();
    CHECK_FX(added.keys.size() == 1 && !graph.findChild<QComboBox*>("fxEasing")->isEnabled());
    mouse(plot, QEvent::MouseButtonPress, center);
    mouse(plot, QEvent::MouseMove, center + QPointF(15, -10));
    mouse(plot, QEvent::MouseMove, center + QPointF(40, -25));
    mouse(plot, QEvent::MouseButtonRelease, center + QPointF(40, -25));
    effect = graph.effects().first();
    CHECK_FX(effect.keys.first().timeMs > added.keys.first().timeMs);
    CHECK_FX(effect.keys.first().value > added.keys.first().value);
    button(graph, "fxUndo")->click();
    CHECK_FX(graph.effects().first() == added);

    bool rejectedInvalid = false;
    QTimer::singleShot(0, &graph, [&] {
        auto* editor = graph.findChild<QDialog*>("fxJsonEditor");
        if (!editor) {
            if (auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) modal->reject();
            return;
        }
        auto* input = editor->findChild<QPlainTextEdit*>("fxJsonText");
        auto* ok = editor->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        input->setPlainText(R"([{"timeMs":500,"value":8},{"timeMs":500,"value":12}])");
        ok->click();
        rejectedInvalid = editor->isVisible() && graph.effects().first() == added;
        input->setPlainText(R"([{"timeMs":250,"value":4},{"timeMs":650,"value":8,"easing":"ease-out"}])");
        ok->click();
        if (editor->isVisible()) editor->reject();
    });
    button(graph, "fxJson")->click();
    CHECK_FX(rejectedInvalid && graph.effects().first().keys.size() == 2);
    graph.accept();
    CHECK_FX(graph.result() == QDialog::Accepted && graph.effects().first().keys.last().easing == "ease-out");
    EditClip saved = clip;
    saved.creativeEffects = graph.effects();
    EditClip restored = clip;
    restored.creativeEffects.clear();
    CHECK_FX(applyCreativePreset(restored, creativePreset(saved), error) && saved == restored);

    clip.creativeEffects.clear();
    EffectStackDialog empty(clip, 0);
    CHECK_FX(empty.effects().isEmpty() && !button(empty, "fxRemove")->isEnabled());
    auto* picker = empty.findChild<QComboBox*>("fxBrowse");
    for (const auto& tool : creativeTools()) {
        const auto index = picker->findData(tool.id);
        CHECK_FX(index >= 0);
        picker->setCurrentIndex(index);
        button(empty, "fxAdd")->click();
        CHECK_FX(empty.effects().size() == 1 && validCreativeEffect(empty.effects().first()));
        CHECK_FX(empty.effects().first().id == tool.id);
        if (QString::fromLatin1(tool.category).startsWith("GPU")) {
            auto* x = field(empty, "fxCenterX");
            auto* y = field(empty, "fxCenterY");
            auto* pad = empty.findChild<QWidget*>("fxCenterPad");
            CHECK_FX(pad && x && y && x->value() == 50 && y->value() == 50);
            mouse(pad, QEvent::MouseButtonPress, {22, 23});
            mouse(pad, QEvent::MouseButtonRelease, {22, 23});
            CHECK_FX(x->value() == 25 && y->value() == 50);
            x->setValue(27.5);
            y->setValue(0);
            empty.findChild<QCheckBox*>("fxEnabled")->click();
            auto sample = clip;
            sample.creativeEffects = empty.effects();
            CHECK_FX(!sample.creativeEffects.first().enabled && sample.creativeEffects.first().centerX == .275
                && sample.creativeEffects.first().centerY == 0.);
            auto reloaded = clip;
            CHECK_FX(applyCreativePreset(reloaded, creativePreset(sample), error) && reloaded == sample);
            auto invalid = sample.creativeEffects.first();
            invalid.centerY = qQNaN();
            CHECK_FX(!validCreativeEffect(invalid));
            CHECK_FX(!executeCreativeAction(reloaded, {{"tool", tool.id},
                {"parameters", QJsonObject{{"centerX", 1.01}}}}, error) && reloaded == sample);
            empty.findChild<QCheckBox*>("fxEnabled")->click();
            button(empty, "fxRecenter")->click();
            CHECK_FX(x->value() == 50 && y->value() == 50);
        }
        if (*tool.parameter) {
            field(empty, "fxValue")->setValue(tool.maximum);
            CHECK_FX(empty.effects().first().value == tool.maximum);
            button(empty, "fxReset")->click();
            CHECK_FX(empty.effects().first().value == tool.defaultValue);
            if (creativeCanAnimate(tool.id)) {
                button(empty, "fxAtHead")->click();
                CHECK_FX(empty.effects().first().keys.size() == 1 && validCreativeEffect(empty.effects().first()));
            }
        }
        button(empty, "fxRemove")->click();
        CHECK_FX(empty.effects().isEmpty());
    }

    clip.creativeEffects.clear();
    for (int i = 0; i < 32; ++i)
        clip.creativeEffects.append(CreativeEffect{"blur.gaussian", 4});
    for (int k = 0; k < 128; ++k)
        clip.creativeEffects.first().keys.append({k * 2, 5});
    EffectStackDialog full(clip, 900);
    CHECK_FX(!button(full, "fxAdd")->isEnabled());
    button(full, "fxAtHead")->click();
    CHECK_FX(full.effects() == clip.creativeEffects);
    return 0;
}
#undef CHECK_FX

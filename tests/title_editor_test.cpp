#include "title_editor.h"
#include "creative_tools.h"
#include "edit_commands.h"
#include "video_export.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QThreadPool>
#include <QSemaphore>
#include <QtConcurrentRun>
#include <QTimer>
#include <cstdio>

namespace {
#define TITLE_CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "Title editor regression at line %d: %s\n", __LINE__, #expr); return 1; \
} } while (false)

void openEditor(TitleEditorDialog& dialog)
{
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();
    QApplication::processEvents();
}

QImage actualFrame(EditClip clip, ProjectCanvas canvas, qint64 localMs)
{
    QTemporaryDir temp;
    if (!temp.isValid()) return {};
    const auto output = temp.filePath("test.mp4");
    VideoExport renderer;
    QEventLoop wait;
    bool success = false;
    QObject::connect(&renderer, &VideoExport::finished, &wait, [&](bool ok, const QString& detail) {
        if (!ok) std::fprintf(stderr, "Title export: %s\n", qPrintable(detail));
        success = ok;
        wait.quit();
    });
    ExportSettings settings{canvas.width, canvas.height, canvas.fps, 12, false};
    settings.canvas = canvas;
    settings.rangeStartMs = clip.timelineStartMs + localMs;
    settings.rangeDurationMs = 1;
    QTimer::singleShot(20000, &wait, &QEventLoop::quit);
    renderer.start({clip}, output, settings);
    if (renderer.isRunning()) wait.exec();
    if (!success) return {};
    QProcess decode;
    decode.start(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-i", output,
        "-frames:v", "1", "-f", "image2pipe", "-c:v", "png", "pipe:1"});
    if (!decode.waitForFinished(10000) || decode.exitCode()) return {};
    return QImage::fromData(decode.readAllStandardOutput(), "png");
}

int titleCancellation()
{
    // Hold the only analysis slot. Cancellation must free the exporter
    // before a queued raster can even start. An old callback must never
    // finish the next job or publish an unwanted movie.
    QTemporaryDir dir;
    TITLE_CHECK(dir.isValid());
    QSemaphore entered, release;
    auto* pool = QThreadPool::globalInstance();
    const int limit = pool->maxThreadCount();
    pool->setMaxThreadCount(1);
    auto occupied = QtConcurrent::run([&] {
        entered.release();
        release.tryAcquire(1, 15000);
    });
    const bool waiting = entered.tryAcquire(1, 3000);
    EditClip clip;
    clip.title = "A queued title";
    clip.endMs = 1000;
    clip.titleStyle.revealMs = 800;
    const auto path = dir.filePath("discard.mp4");
    VideoExport job;
    ExportSettings settings{320, 180, 30, 17, false};
    settings.canvas = {320, 180, 30};
    settings.preview = true;
    QEventLoop loop;
    int cancelled = 0, ready = 0, other = 0;
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool ok, const QString& text) {
        if (ok) ++ready;
        else if (text.contains("cancel", Qt::CaseInsensitive)) ++cancelled;
        else ++other;
        loop.quit();
    });
    job.start({clip}, path, settings);
    job.cancel();
    job.cancel();
    QApplication::processEvents();
    const bool acknowledged = cancelled == 1 && !job.isRunning();
    if (acknowledged) {
        clip.titleStyle.backgroundAlpha = 255;
        clip.titleStyle.background = "#102d9e";
        job.startPausedFrame({clip}, settings);
    }
    release.release();
    occupied.waitForFinished();
    pool->setMaxThreadCount(limit);
    TITLE_CHECK(waiting && acknowledged);
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    if (job.isRunning()) loop.exec();
    TITLE_CHECK(ready == 1 && cancelled == 1 && !other && !QFileInfo::exists(path));
    TITLE_CHECK(!job.pausedFrame().isNull() && job.pausedFrame().pixelColor(9, 9).blue() > 120);
    return 0;
}

int titleWindowIsolation()
{
    // 25 inputs cross the window budget. The second window reuses slot
    // zero with a much shorter reveal. A shared PNG stem lets image2
    // read leftover red frames, then hold the wrong card to the end.
    QTemporaryDir temp;
    TITLE_CHECK(temp.isValid());
    const auto path = temp.filePath("cards.mp4");
    QList<EditClip> cards;
    qint64 time = 0;
    for (int i = 0; i < 25; ++i) {
        EditClip c;
        c.title = QString("TITLE CARD %1").arg(i);
        c.titleStyle.background = !i ? "#cb1e23" : i == 24 ? "#124eaa" : "#19331c";
        c.titleStyle.backgroundAlpha = 255;
        c.titleStyle.revealMs = !i ? 900 : i == 24 ? 100 : 0;
        c.timelineStartMs = time;
        c.endMs = !i ? 1000 : i == 24 ? 1200 : 200;
        time += c.endMs;
        cards.append(c);
    }
    VideoExport job;
    QEventLoop loop;
    bool success = false;
    QObject::connect(&job, &VideoExport::finished, &loop, [&](bool ok, const QString& detail) {
        if (!ok) std::fprintf(stderr, "Title window export: %s\n", qPrintable(detail));
        success = ok;
        loop.quit();
    });
    ExportSettings settings{320, 180, 30, 17, false};
    settings.canvas = {320, 180, 30};
    settings.preview = true;
    QTimer::singleShot(30000, &loop, &QEventLoop::quit);
    job.start(cards, path, settings);
    if (job.isRunning()) loop.exec();
    TITLE_CHECK(success);
    QProcess decode;
    decode.start(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-i", path, "-an",
        "-vf", "crop=8:8:12:12,scale=1:1", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"});
    TITLE_CHECK(decode.waitForFinished(10000) && decode.exitCode() == 0);
    const auto sample = decode.readAllStandardOutput();
    TITLE_CHECK(sample.size() == 204 * 3);
    for (int frame = 0; frame < 204; ++frame) {
        const auto rgb = reinterpret_cast<const uchar*>(sample.constData() + frame * 3);
        const int channel = frame < 30 ? 0 : frame < 168 ? 1 : 2;
        TITLE_CHECK(rgb[channel] > rgb[(channel + 1) % 3] && rgb[channel] > rgb[(channel + 2) % 3]);
    }
    return 0;
}

QRectF ink(const QImage& source)
{
    auto image = source.convertToFormat(QImage::Format_RGB32);
    QRect bounds;
    for (int y = 0; y < image.height(); ++y) {
        const auto* scan = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x)
            if (qGray(scan[x]) > 105) bounds |= QRect(x, y, 1, 1);
    }
    if (!bounds.isValid()) return {};
    return {bounds.x() / double(image.width()), bounds.y() / double(image.height()),
        bounds.width() / double(image.width()), bounds.height() / double(image.height())};
}

QImage preview(TitleEditorDialog& dialog, const ProjectCanvas& canvas)
{
    dialog.findChild<QCheckBox*>("titleGrid")->setChecked(false);
    dialog.findChild<QCheckBox*>("titleGuides")->setChecked(false);
    QApplication::processEvents();
    auto* view = dialog.findChild<QWidget*>("titleStage");
    const auto size = QSize(canvas.width, canvas.height).scaled(view->size() - QSize(12, 12), Qt::KeepAspectRatio);
    QRect area(QPoint(), size);
    area.moveCenter(view->rect().center());
    return view->grab(area).toImage();
}
}

int verifyTitleEditor()
{
    // Cutting a title must not rescale the reveal on its left half, or
    // restart it on the right. Compare decoded pixels, including the seam.
    if (VideoExport::isAvailable()) {
        TITLE_CHECK(titleCancellation() == 0);
        TITLE_CHECK(titleWindowIsolation() == 0);
        EditProject one;
        one.canvas = {480, 270, 60};
        EditClip word;
        word.title = "ABCD EFGH IJKL";
        word.titleSize = 98;
        word.titleStyle.backgroundAlpha = 255;
        word.titleStyle.revealMs = 1200;
        word.timelineStartMs = 13;
        word.endMs = 2050;
        one.clips = {word};
        auto cut = one;
        TITLE_CHECK(splitClip(cut, 0, 532));
        QTemporaryDir root;
        QString why;
        TITLE_CHECK(root.isValid() && cut.save(root.filePath("cut.cazyai"), why));
        EditProject again;
        TITLE_CHECK(EditProject::load(root.filePath("cut.cazyai"), again, why) && again == cut);
        double error = 0;
        for (int sample : {272, 532, 854, 1347}) {
            const auto& half = again.clips.at(sample < 532 ? 0 : 1);
            const auto original = actualFrame(word, one.canvas, sample - word.timelineStartMs);
            const auto after = actualFrame(half, one.canvas, sample - half.timelineStartMs);
            TITLE_CHECK(!original.isNull() && !after.isNull());
            const auto expected = ink(original), observed = ink(after);
            const auto diff = qAbs(expected.width() - observed.width());
            const auto log = qEnvironmentVariable("CAZY_TITLE_COMPARE");
            if (!log.isEmpty()) {
                original.save(log + QString("-%1-full.png").arg(sample));
                after.save(log + QString("-%1-cut.png").arg(sample));
            }
            if (diff > .01)
                std::fprintf(stderr, "Reveal at %d ms: width %.3f vs %.3f after split\n", sample,
                    expected.width(), observed.width());
            error = qMax(error, diff);
        }
        TITLE_CHECK(error < .01);
        // Repeated cuts, including a non-aligned in-point, must retain
        // the same glyphs at the same output frame after reopening.
        TITLE_CHECK(splitClip(again, 1, 973) && splitClip(again, 2, 1491));
        for (const int fps : {24, 30, 60, 120}) {
            auto f = [fps](qint64 ms) { return qRound64(ms * (fps / 1000.)); };
            for (const auto& piece : std::as_const(again.clips))
                for (auto i = f(piece.timelineStartMs); i < f(piece.timelineEndMs()); i += 3) {
                    auto sample = [i, f, fps](const EditClip& c) {
                        return titleRasterPreview(c, 320, 180,
                            (i - f(c.timelineStartMs)) * 1000. / fps, fps);
                    };
                    TITLE_CHECK(sample(piece) == sample(word));
                }
        }
        auto invalid = again;
        invalid.clips[0].revealAdvanceMs = -1;
        TITLE_CHECK(!invalid.save(root.filePath("cut.cazyai"), why));
        EditProject intact;
        TITLE_CHECK(EditProject::load(root.filePath("cut.cazyai"), intact, why) && intact == cut);
        TitleEditorDialog dialog(again, 1, 532);
        openEditor(dialog);
        auto* restart = dialog.findChild<QPushButton*>("titleRestartReveal");
        TITLE_CHECK(restart && restart->isEnabled());
        restart->click();
        dialog.accept();
        auto expected = again;
        expected.clips[1].restartReveal();
        TITLE_CHECK(dialog.editedProject() == expected);
    }
    EditClip first;
    first.title = "Title A";
    first.titleStyle.family = "QA missing font 80954";
    first.titleStyle.leading = 1.0234567;
    first.titleStyle.shearX = .025678;
    first.endMs = 2500;
    first.keyframes = {{0, {.1023, .05, 1.08, 8, .9}, {.17, .75}}, {2500, {-.055, -.15, 1.2, -7.9, .9}}};
    EditClip second = first;
    second.title = "Title B";
    second.timelineStartMs = 2600;
    second.titleStyle.revealMs = 675;
    second.transform.y = .17;
    EditClip third = second;
    third.title = "Different track";
    third.track = 1;
    EditProject project;
    project.clips = {first, second, third};
    project.canvas = {640, 360, 60};
    {
        TitleEditorDialog dialog(project, 0, 347);
        openEditor(dialog);
        auto* defaults = dialog.findChild<QPushButton*>("titleResetDefaults");
        auto* apply = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        auto* transition = dialog.findChild<QComboBox*>("titleAnimation");
        auto* others = dialog.findChild<QCheckBox*>("titleApplyAppearance");
        auto* confirm = dialog.findChild<QCheckBox*>("titleReplaceMotion");
        QLineEdit* color = nullptr;
        for (auto* field : dialog.findChildren<QLineEdit*>())
            if (field->accessibleName() == "Text color") color = field;
        TITLE_CHECK(defaults && color);
        dialog.findChild<QPlainTextEdit*>("generatorText")->setPlainText("My new words");
        dialog.findChild<QSpinBox*>("titleSize")->setValue(128);
        dialog.findChild<QSpinBox*>("titleRevealMs")->setValue(800);
        transition->setCurrentIndex(transition->findData("pop"));
        others->setChecked(true);
        confirm->setChecked(true);
        color->setText("invalid");
        TITLE_CHECK(!apply->isEnabled());
        defaults->click();
        const EditClip clean;
        TITLE_CHECK(apply->isEnabled() && dialog.isVisible() && !others->isChecked() && !confirm->isChecked());
        TITLE_CHECK(dialog.findChild<QSpinBox*>("titleSize")->value() == clean.titleSize);
        TITLE_CHECK(color->text() == clean.titleColor && !transition->currentIndex());
        TITLE_CHECK(dialog.findChild<QSlider*>("titleTimeline")->value() == 347);
        auto expected = project;
        expected.clips.first().title = "My new words";
        expected.clips.first().titleStyle = clean.titleStyle;
        apply->click();
        TITLE_CHECK(dialog.editedProject() == expected);
    }
    {
        auto positioned = project;
        auto& caption = positioned.clips.first();
        caption.keyframes.clear();
        caption.transform = {-.22, .1, 1.75, 45, .35};
        caption.titleStyle.shadowAlpha = 120;
        caption.titleColor = "#fee001";
        caption.titleSize = 51;
        TitleEditorDialog dialog(positioned, 0, 321);
        auto* defaults = dialog.findChild<QPushButton*>("titleResetDefaults");
        defaults->click();
        TITLE_CHECK(dialog.findChild<QDoubleSpinBox*>("titleX")->value() == 0);
        dialog.findChild<QDoubleSpinBox*>("titleScale")->setValue(1.1);
        dialog.accept();
        auto canonical = EditClip{};
        canonical.title = caption.title;
        canonical.endMs = caption.endMs;
        canonical.transform.scale = 1.1;
        TITLE_CHECK(dialog.editedProject().clips.first() == canonical);
    }
    {
        TitleEditorDialog dialog(project, 0, 347);
        openEditor(dialog);
        dialog.accept();
        TITLE_CHECK(dialog.result() == QDialog::Accepted && dialog.editedProject() == project);
    }
    {
        TitleEditorDialog dialog(project, 0, 347);
        openEditor(dialog);
        auto* text = dialog.findChild<QPlainTextEdit*>("generatorText");
        const auto before = preview(dialog, project.canvas);
        text->setPlainText("A different title");
        TITLE_CHECK(before != preview(dialog, project.canvas));
        auto expected = project;
        expected.clips.first().title = text->toPlainText();
        dialog.accept();
        TITLE_CHECK(dialog.editedProject() == expected);
    }
    {
        TitleEditorDialog dialog(project, 0, 347);
        openEditor(dialog);
        auto* x = dialog.findChild<QDoubleSpinBox*>("titleX");
        x->setValue(.331);
        dialog.findChild<QDoubleSpinBox*>("titleY")->setValue(-.2);
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(x, &enter);
        TITLE_CHECK(dialog.isVisible());
        auto* transition = dialog.findChild<QComboBox*>("titleAnimation");
        transition->setCurrentIndex(transition->findData("pop"));
        dialog.findChild<QSpinBox*>("titleSize")->setValue(129);
        dialog.findChild<QSpinBox*>("titleRevealMs")->setValue(322);
        dialog.findChild<QCheckBox*>("titleApplyAppearance")->setChecked(true);
        auto* confirm = dialog.findChild<QCheckBox*>("titleReplaceMotion");
        auto* apply = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        TITLE_CHECK(confirm->isVisible() && !apply->isEnabled());
        dialog.accept();
        TITLE_CHECK(dialog.isVisible() && dialog.editedProject() == project);
        confirm->click();
        TITLE_CHECK(apply->isEnabled());
        apply->click();
        const auto& after = dialog.editedProject().clips;
        auto resting = transformAt(first, 347);
        resting.x = .331;
        resting.y = -.2;
        TITLE_CHECK(after[0].transform == resting && after[0].keyframes == titleAnimationKeys(after[0], "pop"));
        TITLE_CHECK(after[0].titleSize == 129 && after[0].titleStyle.revealMs == 322);
        auto expected = second;
        expected.titleSize = 129;
        TITLE_CHECK(after[1] == expected && after[2] == third);
    }
    {
        TitleEditorDialog dialog(project, 0, 347);
        openEditor(dialog);
        auto* transition = dialog.findChild<QComboBox*>("titleAnimation");
        transition->setCurrentIndex(transition->findData("rise"));
        dialog.findChild<QDoubleSpinBox*>("titleX")->setValue(-.16);
        transition->setCurrentIndex(0);
        dialog.accept();
        const auto& changed = dialog.editedProject().clips.first();
        TITLE_CHECK(changed.keyframes.size() == 3 && transformAt(changed, 347).x == -.16);
        for (int t = 0; t <= 2500; t += 37) {
            const auto a = transformAt(first, t), b = transformAt(changed, t);
            TITLE_CHECK(qAbs(a.y - b.y) < 1e-8 && qAbs(a.rotation - b.rotation) < 1e-8);
        }
    }
    {
        TitleEditorDialog dialog(project, 0, 347);
        openEditor(dialog);
        dialog.findChild<QPlainTextEdit*>("generatorText")->setPlainText("Cancelled change");
        dialog.findChild<QPushButton*>("titleResetDefaults")->click();
        dialog.reject();
        TITLE_CHECK(dialog.editedProject() == project);
    }
    {
        auto edited = project;
        int focus = 0;
        QString error;
        const QJsonArray animate{QJsonObject{{"tool", "text.style"},
            {"parameters", QJsonObject{{"animation", "rise"}, {"wholeTrack", true}}}}};
        TITLE_CHECK(!applyCreativeBatch(edited, focus, animate, error) && edited == project && !error.isEmpty());
        auto lyric = first;
        auto opening = lyric.transform;
        opening.scale = .88;
        opening.opacity = .55;
        lyric.keyframes = {{0, opening}, {100, lyric.transform}};
        edited.clips = {lyric};
        TITLE_CHECK(applyCreativeBatch(edited, focus, animate, error));
        TITLE_CHECK(edited.clips.first().keyframes == titleAnimationKeys(lyric, "rise"));
        TITLE_CHECK(applyCreativeBatch(edited, focus, animate, error));
        edited.clips.first().keyframes[1].ease = {.1, .8};
        TITLE_CHECK(!applyCreativeBatch(edited, focus, animate, error));
    }
    {
        EditClip title;
        title.title = "THE QUALITY...";
        title.titleSize = 120;
        title.titleStyle.revealMs = 1200;
        title.titleStyle.backgroundAlpha = 255;
        title.endMs = 2600;
        title.keyframes = {{0, {-.04, .05, 1}}, {2600, {.06, -.05, .95}}};
        trimClip(title, 100, 2400, 113);
        project.clips = {title};
        TitleEditorDialog dialog(project, 0, title.timelineStartMs + 103);
        openEditor(dialog);
        const auto early = ink(preview(dialog, project.canvas));
        dialog.findChild<QSlider*>("titleTimeline")->setValue(1500);
        const auto late = ink(preview(dialog, project.canvas));
        TITLE_CHECK(!early.isEmpty() && late.width() > early.width() * 2);
        const auto exported = ink(actualFrame(title, project.canvas, 103));
        TITLE_CHECK(!exported.isEmpty() && qAbs(exported.x() - early.x()) < .02
            && qAbs(exported.y() - early.y()) < .02 && qAbs(exported.width() - early.width()) < .02);
        dialog.accept();
        TITLE_CHECK(dialog.editedProject() == project);
    }
    {
        EditClip caption;
        caption.title = "A long caption to check the wrapping of portrait titles";
        caption.titleSize = 56;
        caption.titleStyle.outlineWidth = 2;
        caption.endMs = 3000;
        project.clips = {caption};
        project.canvas = {360, 640, 60};
        TitleEditorDialog dialog(project, 0, 350);
        openEditor(dialog);
        const auto shown = ink(preview(dialog, project.canvas));
        const auto exported = ink(actualFrame(caption, project.canvas, 350));
        TITLE_CHECK(!shown.isEmpty() && !exported.isEmpty() && qAbs(exported.height() - shown.height()) < .025
            && qAbs(exported.width() - shown.width()) < .025);
    }
    return 0;
}
#undef TITLE_CHECK

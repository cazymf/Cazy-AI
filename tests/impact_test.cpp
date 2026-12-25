#include "impact_dialog.h"
#include "video_export.h"
#include "impact_fx.h"
#include "creative_tools.h"
#include "edit_commands.h"
#include "edit_project.h"
#include "local_edit_planner.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QThread>

namespace {
constexpr int width = 320, height = 180, bytes = width * height * 3;
#define CHECK_HIT(t) do { if (!(t)) { qWarning("Impact regression %d: %s", __LINE__, #t); return 1; } } while (false)

bool render(const EditClip& clip, const QString& path, QByteArray& rgb, qint64 from = 0, int count = 36)
{
    VideoExport exportJob;
    QEventLoop loop;
    bool success = false;
    QObject::connect(&exportJob, &VideoExport::finished, &loop, [&](bool ok, const QString& detail) {
        if (!ok) qWarning() << detail;
        success = ok;
        loop.quit();
    });
    QTimer::singleShot(15000, &exportJob, &VideoExport::cancel);
    ExportSettings output{width, height, 30, 12, false};
    output.canvas = {width, height, 30};
    output.studioEncodeProfile = "High";
    output.rangeStartMs = from;
    output.rangeDurationMs = qRound64(count * 1000. / 30);
    exportJob.start({clip}, path, output);
    if (exportJob.isRunning()) loop.exec();
    if (!success) return false;
    QProcess decode;
    decode.start(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-i", path, "-an",
        "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"});
    if (!decode.waitForFinished(10000) || decode.exitCode()) return false;
    rgb = decode.readAllStandardOutput();
    return rgb.size() == count * bytes;
}

double difference(const QByteArray& a, int frame, const QByteArray& b, int other)
{
    qint64 sum = 0;
    for (int i = 0; i < bytes; ++i)
        sum += qAbs(int(uchar(a.at(frame * bytes + i))) - int(uchar(b.at(other * bytes + i))));
    return sum / double(bytes);
}
}

int verifyImpacts()
{
    QTemporaryDir scratch;
    CHECK_HIT(scratch.isValid());
    const auto directory = qEnvironmentVariable("CAZY_IMPACT_ARTIFACTS", scratch.path());
    CHECK_HIT(QDir().mkpath(directory));
    const auto file = [directory](const QString& name) { return QDir(directory).filePath(name); };
    QImage backdrop(640, 360, QImage::Format_RGB32);
    backdrop.fill(QColor("#172649"));
    {
        QPainter paint(&backdrop);
        paint.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < 24; ++i) {
            paint.setPen(QPen(i % 2 ? QColor("#e55f9b") : QColor("#35acdd"), 3));
            paint.drawLine(30 * i, 0, 30 * i - 75, 360);
        }
        paint.setBrush(QColor("#ffe596"));
        paint.setPen(QPen(Qt::white, 10));
        paint.drawEllipse(QPoint(320, 180), 67, 67);
        paint.setBrush(QColor("#1c253b"));
        paint.setPen(Qt::NoPen);
        paint.drawEllipse(QPoint(320, 180), 39, 39);
    }
    EditClip source;
    source.path = scratch.filePath("fixture.png");
    source.sourceDurationMs = source.endMs = 1200;
    CHECK_HIT(backdrop.save(source.path));
    const auto untouched = source;
    QString error;
    QByteArray base;
    CHECK_HIT(render(source, file("without.mp4"), base));
    for (const auto& style : impactStyles()) {
        auto edited = source;
        CHECK_HIT(applyImpact(edited, style.id, 500, style.durationMs, 100, true, error));
        CHECK_HIT(edited.creativeEffects.size() >= 2 && edited.keyframes.isEmpty());
        EditProject project;
        project.media = {source.path};
        project.clips = {edited};
        EditProject restored;
        const auto saved = scratch.filePath("effect.cazyai");
        CHECK_HIT(project.save(saved, error) && EditProject::load(saved, restored, error) && project == restored);
        auto replay = source;
        CHECK_HIT(applyCreativePreset(replay, creativePreset(edited), error) && replay == edited);
        QByteArray with;
        CHECK_HIT(render(replay, file(style.id + ".mp4"), with));
        const auto change = difference(with, 15, base, 15);
        const auto after = difference(with, 35, base, 35);
        qInfo() << style.id << "peak mean RGB change" << change << "after recovery" << after;
        CHECK_HIT(change > 2. && after < 5.);
        for (const auto ms : {0, 1199}) {
            auto test = source;
            CHECK_HIT(applyImpact(test, style.id, ms, 120, 200, false, error));
            for (const auto& layer : test.creativeEffects)
                CHECK_HIT(layer.id != "color.exposure" && validCreativeEffect(layer));
        }
        if (style.id == "impact.burst") {
            QByteArray crop;
            CHECK_HIT(render(replay, file("crop.mp4"), crop, 400, 9));
            for (int f = 0; f < 9; ++f) CHECK_HIT(difference(crop, f, with, 12 + f) < 6.);
        }
    }
    auto full = source;
    for (int i = 0; i < 31; ++i) full.creativeEffects.append({"style.flip", 0});
    const auto prior = full;
    CHECK_HIT(!applyImpact(full, "impact.burst", 500, 500, 100, true, error) && full == prior);
    auto shake = source;
    shake.creativeEffects = {{"camera.shake", 1.5}};
    QByteArray moving, trimmed;
    CHECK_HIT(render(shake, file("shake.mp4"), moving));
    trimClip(shake, 400, 1200, 0);
    CHECK_HIT(shake.creativeEffects.first().keyOffsetMs == 400);
    auto reload = shake;
    reload.creativeEffects.clear();
    CHECK_HIT(applyCreativePreset(reload, creativePreset(shake), error) && reload == shake);
    CHECK_HIT(render(reload, file("shaketrim.mp4"), trimmed, 0, 24));
    for (int i = 0; i < 24; ++i) CHECK_HIT(difference(moving, i+12, trimmed, i) < 6.);
    auto edge = source;
    edge.path = scratch.filePath("flat.png");
    backdrop.fill(QColor("#a0a0a0"));
    CHECK_HIT(backdrop.save(edge.path));
    edge.creativeEffects = {{"camera.shake", .1}};
    QByteArray flat;
    CHECK_HIT(render(edge, file("subpixel.mp4"), flat));
    for (const auto sample : std::as_const(flat)) CHECK_HIT(uchar(sample) > 120);

    EditProject plan;
    plan.clips = {source};
    plan.clips[0].timelineStartMs = 750;
    CopilotContext context;
    context.playheadMs = 1250;
    auto actions = directCopilotCommand("Add a prismatic burst here without flash", context);
    int selection = 0;
    CHECK_HIT(!actions.isEmpty() && validateCopilotPlan(plan, 0, actions, error));
    CHECK_HIT(applyCreativeBatch(plan, selection, actions, error));
    CHECK_HIT(plan.clips[0].creativeEffects.size() == 4);
    for (const auto& effect : plan.clips[0].creativeEffects) {
        CHECK_HIT(effect.id != "color.exposure" && creativeValueAt(effect, 500) > 0);
    }
    ImpactDialog dialog(source, {320, 180, 30}, 500);
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();
    auto* style = dialog.findChild<QComboBox*>("impactStyle");
    auto* flash = dialog.findChild<QCheckBox*>("impactFlash");
    auto* value = dialog.findChild<QSpinBox*>("impactStrength");
    auto* compare = dialog.findChild<QPushButton*>("impactCompare");
    auto* apply = dialog.findChild<QPushButton*>("applyImpact");
    auto* play = dialog.findChild<QPushButton*>("impactPlay");
    auto* pos = dialog.findChild<QSlider*>("impactPosition");
    auto* monitor = dialog.findChild<QLabel*>("impactMonitor");
    CHECK_HIT(style && flash && value && compare && apply && play && pos && monitor);
    const auto ready = [&] {
        QElapsedTimer timer;
        timer.start();
        while (!play->isEnabled() && timer.elapsed() < 12000) {
            QApplication::processEvents();
            QThread::msleep(10);
        }
        return play->isEnabled() && !monitor->pixmap().isNull() && pos->maximum() > 8;
    };
    style->setCurrentIndex(style->findData("impact.burst"));
    flash->setChecked(false);
    value->setValue(175);
    value->setValue(150);
    CHECK_HIT(ready() && dialog.resultClip().creativeEffects.size() == 4);
    play->click();
    pos->setValue(10);
    const auto burst = monitor->pixmap().toImage();
    if (directory != scratch.path()) dialog.grab().save(file("designer.png"));
    compare->click();
    CHECK_HIT(!apply->isEnabled() && ready());
    play->click();
    pos->setValue(10);
    CHECK_HIT(monitor->pixmap().toImage() != burst);
    compare->click();
    CHECK_HIT(apply->isEnabled());
    apply->click();
    CHECK_HIT(dialog.result() == QDialog::Accepted && source == untouched);
    return 0;
}

#include "quality_lab.h"
#include "storage_paths.h"

#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <utility>

namespace {
QString clockText(qint64 ms)
{
    const QChar zero('0');
    return QString("%1:%2:%3.%4").arg(ms / 3600000, 2, 10, zero)
        .arg(ms / 60000 % 60, 2, 10, zero).arg(ms / 1000 % 60, 2, 10, zero)
        .arg(ms % 1000, 3, 10, zero);
}

QString span(QualityTest::Range range)
{
    return clockText(range.first) + " – " + clockText(range.second);
}
}

void QualityLab::setTestSource(std::function<QualityTest::Source()> provider)
{
    if (isBusy()) return;
    testSource = std::move(provider);
    auto* action = findChild<QPushButton*>("qualitySample");
    action->setText(testSource ? "Test render…" : "Render sample…");
    action->setToolTip(testSource
        ? "Render 3–5 seconds from the edited timeline with the current delivery settings"
        : "Render up to three seconds with the current settings");
}

QualityTest::Range QualityLab::renderRange(QualityTest::Range selected) const
{
    if (!testing()) return selected;
    // Fail closed if the user selected a different scope before preparation.
    return selected == testScope ? testRange : QualityTest::Range{};
}

void QualityLab::chooseTest()
{
    if (isBusy() || testing() || !testSource || !timelineProvider) return;
    refreshRecipe();
    if (!frameRateIssue.isEmpty()) {
        status->setText(frameRateIssue);
        return;
    }
    const auto input = testSource();
    const auto [from, to] = input.scope;
    if (input.fps <= 0 || from < 0 || !EditFrameGrid{input.fps}.containsFrame(from, to)) {
        status->setText("Choose a nonempty timeline range and finish pending edits before testing.");
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle("Test render");
    dialog.setObjectName("qualityTestDialog");
    dialog.setMinimumWidth(438);
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(12);
    const auto addLabel = [&](const QString& text, const QString& role = "muted") {
        auto* label = new QLabel(text, &dialog);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setProperty("role", role);
        layout->addWidget(label);
        return label;
    };
    addLabel("Test the edited timeline", "section");
    addLabel(scope->currentText() + "  ·  " + span(input.scope));
    auto* form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    auto* where = new QComboBox(&dialog);
    where->setObjectName("qualityTestPlacement");
    using Placement = QualityTest::Placement;
    where->addItem("Recommended interval", int(Placement::Recommended));
    where->addItem("Around the playhead", int(Placement::Playhead));
    where->addItem("Manual start", int(Placement::Manual));
    where->addItem("Start of range", int(Placement::Beginning));
    where->setCurrentIndex(where->findData(int(testPlacement)));
    auto* duration = new QSpinBox(&dialog);
    duration->setObjectName("qualityTestLength");
    duration->setRange(3, 5);
    duration->setValue(testSeconds);
    duration->setSuffix(" s");
    if (to - from <= 3000) {
        duration->setRange(0, 0);
        duration->setSuffix({});
        duration->setSpecialValueText("Whole range");
    }
    auto* manual = new QDoubleSpinBox(&dialog);
    manual->setObjectName("qualityTestStart");
    manual->setDecimals(3);
    manual->setSuffix(" s");
    manual->setKeyboardTracking(false);
    manual->setSingleStep(1. / input.fps);
    manual->setRange(from / 1000., to / 1000.);
    manual->setValue(testManualMs / 1000.);
    form->addRow("Position", where);
    form->addRow("Length", duration);
    form->addRow("Start on timeline", manual);
    layout->addLayout(form);
    auto* summary = addLabel({}, "section");
    summary->setObjectName("qualityTestInterval");
    auto* reason = addLabel({});
    reason->setObjectName("qualityTestReason");
    addLabel("Output  ·  " + recipeTitle->text() + "  ·  " + settings().value("frame_method").toString());
    addLabel("Uses the current export settings. Each MP4 goes into a new folder under Quality Tests.");
    auto* actions = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    auto* render = actions->addButton("Render test", QDialogButtonBox::AcceptRole);
    render->setObjectName("qualityTestRender");
    render->setProperty("primary", true);
    render->setDefault(true);
    layout->addWidget(actions);
    connect(actions, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QualityTest::Selection selection;
    const auto update = [&] {
        const auto mode = Placement(where->currentData().toInt());
        const auto seconds = duration->value() ? duration->value() : testSeconds;
        const QSignalBlocker block(manual);
        manual->setMaximum(qMax(from, to - seconds * 1000LL) / 1000.);
        manual->setEnabled(mode == Placement::Manual && manual->maximum() > manual->minimum());
        duration->setEnabled(to - from > 3000);
        selection = QualityTest::choose(input, mode, seconds, qRound64(manual->value() * 1000.));
        if (mode != Placement::Manual) manual->setValue(selection.range.first / 1000.);
        render->setEnabled(selection.valid());
        summary->setText(QString("%1  ·  %2 frames at %3 fps  ·  %4 s")
            .arg(span(selection.range)).arg(selection.frames).arg(input.fps)
            .arg(selection.frames / double(input.fps), 0, 'f', 3));
        auto note = selection.issue;
        if (selection.valid()) {
            if (to - from <= seconds * 1000LL)
                note = "The entire selected range fits in this test.";
            else if (mode == Placement::Recommended)
                note = selection.reasons.isEmpty()
                    ? "No demanding edits stand out. Selected the nearest video to the playhead."
                    : "Estimated from edits · " + selection.reasons.mid(0, 4).join(" · ");
            else if (mode == Placement::Playhead && (input.playheadMs < from || input.playheadMs >= to))
                note = "The playhead is outside this range. Using the nearest end.";
            else
                note = "The interval stays inside your selection and follows the project frame grid.";
        }
        reason->setText(note);
    };
    connect(where, &QComboBox::currentIndexChanged, &dialog, update);
    connect(duration, &QSpinBox::valueChanged, &dialog, update);
    connect(manual, &QDoubleSpinBox::valueChanged, &dialog, update);
    update();
    if (dialog.exec() != QDialog::Accepted || !selection.valid() || isBusy()) return;
    const auto current = testSource();
    if (current.scope != input.scope || current.fps != input.fps || current.clips != input.clips) {
        status->setText("The timeline changed. Choose the test interval again.");
        return;
    }
    testPlacement = Placement(where->currentData().toInt());
    if (duration->value()) testSeconds = duration->value();
    testManualMs = selection.range.first;
    const auto exports = cazyExportsDirectory();
    const auto root = QDir(exports).filePath("Quality Tests");
    if (!QDir::isAbsolutePath(exports) || !QDir().mkpath(root)) {
        status->setText("Could not create the test folder. Check the export storage location.");
        return;
    }
    // An exclusive folder for each attempt keeps retries, recovery copies
    // and the full delivery independent. Only remove empty folders on failure.
    QTemporaryDir folder(QDir(root).filePath(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-") + "XXXXXX"));
    if (!folder.isValid()) {
        status->setText("Could not create the test folder. " + folder.errorString());
        return;
    }
    folder.setAutoRemove(false);
    testScope = input.scope;
    testRange = selection.range;
    testTarget = folder.filePath(QString("Test %1-%2 ms.mp4").arg(testRange.first).arg(testRange.second));
    openTest->hide();
    retryTest->hide();
    testClock.start();
    // The prepared timeline already covers only the requested interval.
    // Use the full worker, including its normal final encode and audit.
    start("render", testTarget);
    if (testing() && !isBusy()) finishTest(false);
}

void QualityLab::finishTest(bool success)
{
    const auto target = std::exchange(testTarget, {});
    if (target.isEmpty()) return;
    if (describeTimeline) media->setText(describeTimeline());
    const QFileInfo file(target);
    if (success && (QFileInfo(timelineResult) != file || !file.isFile() || file.size() <= 0)) {
        success = false;
        status->setText("The worker did not confirm the requested test MP4. Check the test folder and retry.");
    }
    const auto elapsed = QString::number(testClock.elapsed() / 1000., 'f', 2) + " s";
    if (success) {
        lastTest = target;
        openTest->setToolTip(QDir::toNativeSeparators(lastTest));
        status->setText("Test complete · " + QDir::toNativeSeparators(lastTest));
        progress->setValue(100);
        progress->setFormat("100% · Test complete");
        timing->setText(span(testRange) + "  ·  " + elapsed + " elapsed  ·  "
                        + QLocale().formattedDataSize(file.size()));
    } else {
        QDir().rmdir(file.absolutePath());
        timing->setText("Test stopped · " + span(testRange) + "  ·  " + elapsed + " elapsed");
    }
    timing->show();
    openTest->setText(success ? "Open test" : "Open previous test");
    openTest->setVisible(!lastTest.isEmpty() && QFileInfo(lastTest).isFile());
    retryTest->setVisible(!success);
}

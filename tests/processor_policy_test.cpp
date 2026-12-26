#include "../src/processor_policy.h"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

bool ProcessorPolicy::test()
{
    const Available restricted{10, 15};
    const auto value = encode(restricted, 3);
    if (evaluate(restricted, {}).decision != Decision::Default
        || evaluate(restricted, value).mask != 2
        || evaluate(restricted, value).decision != Decision::Narrow
        || evaluate({2, 15}, value).decision != Decision::Inherited
        || evaluate({8, 15}, value).decision != Decision::Invalid
        || evaluate({3, 3}, value).decision != Decision::Invalid
        || evaluate({0, 0}, value).decision != Decision::Invalid
        || evaluate({~quint64{0}, ~quint64{0}}, "v1-ffffffffffffffff-63").mask != ((quint64{1}<<63)-1))
        return false;
    for (const auto* bad : {"v1-f--2", "v1-f-02", "v1-f-64", "v1-f-4", "v2-f-3", "v1-f-", "v1-FF-1"})
        if (evaluate(restricted, bad).decision != Decision::Invalid) return false;

    QTemporaryDir scratch;
    if (!scratch.isValid()) return false;
    QSettings store(scratch.filePath("processors.ini"), QSettings::IniFormat);
    const auto before = available();
    if (!apply(store).isEmpty() || available().current != before.current) return false;
    // Limit only this disposable test process. Single-CPU and restricted CI
    // configurations still run the synthetic and default coverage above.
    if (!(before.current & (before.current - 1))) return true;
    int skip = 0;
    while (!(before.current & (quint64{1} << skip))) ++skip;
    const auto chosen = encode(before, skip);
    const auto after = evaluate(before, chosen);
    auto edit = [&](const QString& selection, bool accept) {
        bool found = false;
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* options = dialog->findChild<QComboBox*>("processorSelection");
            const int index = options ? options->findData(selection) : -1;
            if (index >= 0) { options->setCurrentIndex(index); found = true; }
            if (found && accept) dialog->accept();
            else dialog->reject();
        });
        const bool saved = configure(nullptr, store);
        return found && saved == accept;
    };
    if (!edit(chosen, false) || store.contains(key) || !edit(chosen, true)
        || available().current != before.current || store.value(key) != chosen
        || !apply(store).isEmpty() || available().current != after.mask) return false;
    // The child reads only its own process mask. No saved settings or
    // project can grant it processors that were unavailable to its parent.
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {"--processor-inheritance-test", QString::number(after.mask,16)});
    if (!child.waitForFinished(15000) || child.exitStatus() != QProcess::NormalExit || child.exitCode()) return false;
    if (!edit({}, true) || store.contains(key) || available().current != after.mask) return false;
    qInfo() << "Processor choice, cancellation, child inheritance and clearing verified.";
    return true;
}

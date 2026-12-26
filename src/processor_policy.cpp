#include "processor_policy.h"
#include "editor_viewport.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QMessageBox>
#include <QSettings>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace ProcessorPolicy {
static bool includes(quint64 mask, int index)
{
    return index >= 0 && index < 64 && (mask & (quint64{1} << index)) != 0;
}

Available available()
{
#ifdef Q_OS_WIN
    // A logical index alone is ambiguous on a multi-group host. Leave
    // scheduling entirely to Windows in that case.
    if (GetActiveProcessorGroupCount() != 1) return {};
    DWORD_PTR current{}, system{};
    if (GetProcessAffinityMask(GetCurrentProcess(), &current, &system))
        return {current, system};
#endif
    return {};
}

QString encode(Available cpus, int index)
{
    if (!includes(cpus.system, index)) return {};
    return QStringLiteral("v1-%1-%2").arg(cpus.system, 0, 16).arg(index);
}

Plan evaluate(Available cpus, const QString& preference)
{
    if (preference.isEmpty()) return {Decision::Default, cpus.current};
    const Plan invalid{Decision::Invalid, cpus.current};
    if (!cpus.current || (cpus.current & ~cpus.system)) return invalid;
    bool ok = false;
    const int index = preference.section('-', -1).toInt(&ok);
    if (!ok || encode(cpus, index) != preference) return invalid;
    if (!includes(cpus.current, index)) return {Decision::Inherited, cpus.current, index};
    const auto remaining = cpus.current & ~(quint64{1} << index);
    if (!remaining) return invalid;
    return {Decision::Narrow, remaining, index};
}

QString apply(QSettings& store)
{
    const auto preference = store.value(key).toString();
    if (preference.isEmpty()) return {};
    const Plan plan = evaluate(available(), preference);
    if (plan.decision == Decision::Invalid)
        return QObject::tr("Processor selection unavailable. Review Settings > Processor compatibility.");
#ifdef Q_OS_WIN
    if (plan.decision == Decision::Narrow &&
        (!SetProcessAffinityMask(GetCurrentProcess(), static_cast<DWORD_PTR>(plan.mask))
         || available().current != plan.mask))
        return QObject::tr("Windows could not confirm the processor selection. Review Settings > Processor compatibility.");
#endif
    return {};
}

bool configure(QWidget* parent, QSettings& store)
{
    const auto cpus = available();
    const auto old = store.value(key).toString();
    const auto plan = evaluate(cpus, old);
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Processor compatibility"));
    auto* layout = new QVBoxLayout(&dialog);
    auto note = [&](const QString& text) {
        auto* message = new QLabel(text);
        message->setWordWrap(true);
        message->setTextFormat(Qt::PlainText);
        layout->addWidget(message);
    };
    note(QObject::tr("Use the Windows default unless repeated tests identify one unstable logical processor. "
                     "This setting limits Cazy AI and processes it starts. It cannot repair a hardware fault."));
    auto* choices = new QComboBox;
    choices->setObjectName("processorSelection");
    choices->addItem(QObject::tr("Use all processors allowed by Windows"), QString());
    for (int index = 0; index < 64; ++index) {
        if (!includes(cpus.system, index)) continue;
        const auto value = encode(cpus, index);
        if (evaluate(cpus, value).decision == Decision::Invalid) continue;
        choices->addItem(QObject::tr("Skip logical processor %1").arg(index), value);
        if (old == value) choices->setCurrentIndex(choices->count()-1);
    }
    layout->addWidget(choices);
    if (plan.decision == Decision::Invalid)
        note(QObject::tr("The saved selection is unavailable. Save a new selection or restore the default."));
    else if (choices->count() == 1)
        note(QObject::tr("A single group with more than one available processor is required."));
    note(QObject::tr("Changes apply the next time you start Cazy AI. Save your work before closing the editor."));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    EditorViewport::fit(&dialog, {485, 285});
    if (dialog.exec() != QDialog::Accepted) return false;
    const auto value = choices->currentData().toString();
    if (value == old) return false;
    if (value.isEmpty()) store.remove(key);
    else store.setValue(key, value);
    store.sync();
    if (store.status() == QSettings::NoError) return true;
    QMessageBox::warning(parent, dialog.windowTitle(), QObject::tr("Could not save the processor selection."));
    return false;
}
}

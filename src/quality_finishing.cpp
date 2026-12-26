#include "quality_lab.h"
#include "finishing_preset.h"

#include <QCheckBox>
#include <QLabel>

QualityLab::Delivery QualityLab::deliveryState() const
{
    // A live edit takes priority over a subsequent undo or redo of an
    // older project command. Custom model paths never enter history.
    const auto current = Finishing::delivery(settings(), preserveCanvas->isChecked());
    return {current, current == activeDelivery.current ? activeDelivery.previous : QJsonObject{}};
}

QualityLab::Delivery QualityLab::deliveryFor(const QJsonObject& projectRecipe) const
{
    const auto before = deliveryState();
    const auto fallback = before.previous.isEmpty() ? before.current : before.previous;
    if (projectRecipe.isEmpty()) return {fallback, {}};
    return {projectRecipe.value("delivery").toObject(), fallback};
}

QJsonObject QualityLab::sessionSettings() const
{
    auto recipe = settings();
    recipe.remove("start");
    recipe.remove("duration");
    // A project default must never replace the user's next blank-project
    // profile, even when autosave or render completion writes other fields.
    const auto state = deliveryState();
    for (auto i = state.previous.constBegin(); i != state.previous.constEnd(); ++i)
        if (i.key() != "preserveCanvas") recipe.insert(i.key(), i.value());
    return recipe;
}

void QualityLab::changeDelivery(const Delivery& expected, const Delivery& target)
{
    if (!timelineProvider || !Finishing::validDelivery(target.current)) return;
    if (isBusy() || !isEnabled()) {
        // Opening another project or using history during a job must not
        // alter either the input contract or any controls until it's idle.
        if (!waitingForDelivery) {
            pendingBefore = expected;
            waitingForDelivery = true;
            QTimer::singleShot(250, this, [this] {
                waitingForDelivery = false;
                changeDelivery(pendingBefore, pendingAfter);
            });
        }
        pendingAfter = target;
        return;
    }
    if (waitingForDelivery) {
        pendingAfter = target;
        return;
    }
    // Compare the visible controls only. An intervening overlay may
    // have changed its private fallback while leaving every field intact.
    if (deliveryState().current != expected.current) {
        status->setText("Your newer Quality Lab choices are still active. Reapply a finishing preset to replace them.");
        return;
    }
    if (target == expected) return;
    const bool savePending = recipeAutosave.isActive();
    preserveCanvas->setChecked(target.current.value("preserveCanvas").toBool());
    setSettings(target.current);
    activeDelivery = target;
    hasRecipe = true;
    if (!savePending) recipeAutosave.stop();
    status->setText(target.previous.isEmpty() ? "Previous delivery settings restored."
        : "Project delivery settings applied. Your timeline range is unchanged.");
}

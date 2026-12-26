    bool finishingBusy() const
    {
        return exporter.isRunning() || neuralExportActive || manualRenderer.isRunning()
            || (qualityLab && (qualityLab->busy() || !qualityLab->isEnabled()));
    }

    bool applyFinishing(const QJsonObject& preset, const QSet<int>& targets, bool unlink = false)
    {
        const auto fail = [this](const QString& reason) {
            statusBar()->showMessage(reason, 6500);
            return false;
        };
        if (finishingBusy()) return fail("Finish or cancel the active render before applying a finishing preset.");
        if (inspector->hasDraft()) return fail("Apply or revert the pending inspector edit first.");
        EditProject next = project;
        QString error;
        if (unlink) next.finishingRecipe = {};
        else if (!Finishing::apply(next, preset, targets, error)) return fail(error);
        std::function<void(bool)> updateDelivery;
        if (unlink || preset.contains("delivery")) {
            if (!qualityLab || !qualityLab->hasTimelineProvider())
                return fail("Open the timeline in Quality Lab before applying delivery settings.");
            const auto before = qualityLab->deliveryState();
            const auto after = qualityLab->deliveryFor(next.finishingRecipe);
            if (before != after) {
                updateDelivery = [lab = QPointer<QualityLab>(qualityLab), before, after](bool forward) {
                    if (!lab) return;
                    if (forward) lab->changeDelivery(before, after);
                    else lab->changeDelivery(after, before);
                };
            }
        }
        if (next == project && !updateDelivery) return fail("Those finishing settings are already applied.");
        commit(unlink ? "Unlink project delivery" : "Apply finishing preset",
               std::move(next), selected, multiSelection, {}, std::move(updateDelivery));
        const auto message = unlink ? "Project delivery unlinked." : "Applied “" + preset.value("name").toString() + "”.";
        statusBar()->showMessage(message + " Undo restores the previous edit.", 5000);
        return true;
    }

    void finishingPresets()
    {
        if (finishingBusy()) {
            statusBar()->showMessage("Finish or cancel the active render before editing finishing presets.", 5000);
            return;
        }
        if (!finishInspectorEdit()) return;
        if (qualityLab && !qualityLab->hasTimelineProvider()) {
            statusBar()->showMessage("Open the edited timeline in Quality Lab first.", 5000);
            return;
        }
        if (!qualityLab) configureQualityLab();
        const auto delivery = qualityLab->deliveryState();
        const auto snapshot = project;
        auto group = multiSelection;
        if (hasSelection()) group.insert(selected);
        FinishingDialog dialog(this, project, group, selected, delivery.current);
        if (dialog.exec() != QDialog::Accepted) return;
        if (project != snapshot || qualityLab->deliveryState() != delivery) {
            statusBar()->showMessage("The project or Quality Lab changed. Review the preset again before applying it.", 6000);
            return;
        }
        applyFinishing(dialog.selectedPreset(), dialog.targets(), dialog.forgetDelivery());
    }

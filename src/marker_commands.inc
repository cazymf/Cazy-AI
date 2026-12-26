    // Marker edits leave the playback clock, cached media and inspector
    // draft alone. Undoing a montage operation still restores the full edit.
    void updateMarkers(const QList<TimelineMarker>& entries)
    {
        project.markers = entries;
        timeline->setTimelineMarkers(entries);
        updateTitle();
    }

    void commitMarkers(QList<TimelineMarker> entries, const QString& command)
    {
        if (entries == project.markers) return;
        history.push(new Change(command, [this, old = project.markers] { updateMarkers(old); },
            [this, next = std::move(entries)] { updateMarkers(next); }));
    }

    qint64 markerTime(qint64 time) const
    {
        const EditFrameGrid grid{project.canvas.fps};
        return qBound(0LL, grid.time(grid.index(time)), project.durationMs());
    }

    bool markerReady()
    {
        if (sourceMode || project.clips.isEmpty()) {
            statusBar()->showMessage(tr("Click the timeline to mark an edited sequence."), 4500);
            return false;
        }
        return true;
    }

    void placeMarker(qint64 time, qint64 end = -1)
    {
        if (!markerReady()) return;
        if (time < 0 || time > timelineDuration || end > timelineDuration) {
            statusBar()->showMessage(tr("Choose a time inside the timeline."), 4000);
            return;
        }
        const auto at = markerTime(time);
        const auto until = end >= 0 ? markerTime(end) : -1;
        if (end >= 0 && !EditFrameGrid{project.canvas.fps}.containsFrame(at, until)) {
            statusBar()->showMessage(tr("First set I and O at least one project frame apart."), 5000);
            return;
        }
        auto list = project.markers;
        const auto index = TimelineMarker::find(list, at);
        if (index < list.size() && list.at(index).at == at) {
            if (until < 0 || until == list.at(index).end) {
                statusBar()->showMessage(tr("Already marked at %1. Shift+M edits markers.").arg(TimelineMarker::clock(at)), 2800);
                return;
            }
            list[index].end = until;
        } else if (list.size() >= TimelineMarker::limit) {
            statusBar()->showMessage(tr("This project already has 4,096 markers. Remove one to continue."), 4500);
            return;
        } else list.insert(index, TimelineMarker{at, until, {}});
        commitMarkers(std::move(list), until < 0 ? tr("Add marker") : tr("Keep marked range"));
        statusBar()->showMessage((until < 0 ? tr("Marked %1") : tr("Kept range at %1")).arg(TimelineMarker::clock(at)), 2000);
    }

    void jumpMarker(bool next)
    {
        const auto& markers = project.markers;
        const auto at = markerTime(playhead);
        auto i = TimelineMarker::find(markers, at + (next ? 1 : 0));
        if (!next) --i;
        if (i >= 0 && i < markers.size() && markers.at(i).at <= timelineDuration) {
            const auto marker = markers.at(i);
            seek(marker.at);
            statusBar()->showMessage(marker.title() + "  ·  " + TimelineMarker::clock(marker.at), 3000);
        } else statusBar()->showMessage(next ? tr("No later marker.") : tr("No earlier marker."), 2000);
    }

    void buildRoughCut(const QList<TimelineMarker>& entries, const QList<TimelineMarker>& chosen,
                       int before, int after)
    {
        if (!finishInspectorEdit()) return;
        auto source = project;
        source.markers = entries;
        EditProject cutProject;
        QString error;
        if (!Highlights::assemble(source, chosen, before, after, cutProject, error)) {
            statusBar()->showMessage(error, 8500);
            return;
        }
        applyRoughCut(std::move(cutProject));
    }

    void applyRoughCut(EditProject cutProject)
    {
        if (cutProject == project) {
            statusBar()->showMessage(tr("These highlights already cover the full edit."), 4000);
            return;
        }
        // Marker ranges are absolute on the original timeline. Restore them
        // when undoing the assembly, but never loop an obsolete range.
        const auto rangeIn = copilotContext.rangeStartMs, rangeOut = copilotContext.rangeEndMs;
        const auto duration = cutProject.durationMs();
        history.push(new Change(tr("Build rough cut"),
            [this, original = project, focus = selected, group = multiSelection, time = playhead,
             rangeIn, rangeOut, active = playSelectedRange, follows = rangeFollowsClips] {
                project = original;
                selected = focus;
                multiSelection = group;
                playhead = time;
                copilotContext.rangeStartMs = rangeIn;
                copilotContext.rangeEndMs = rangeOut;
                playSelectedRange = active;
                rangeFollowsClips = follows;
                refresh();
                showCopilotRange();
            }, [this, result = std::move(cutProject)] {
                project = result;
                selected = -1;
                multiSelection.clear();
                playhead = 0;
                copilotContext.rangeStartMs = copilotContext.rangeEndMs = -1;
                playSelectedRange = rangeFollowsClips = false;
                refresh();
                showCopilotRange();
            }));
        statusBar()->showMessage(tr("Rough cut  ·  %1  ·  Undo restores the full timeline")
            .arg(TimelineMarker::clock(duration)), 7000);
    }

    void manageMarkers(qint64 where)
    {
        if (project.clips.isEmpty() && project.markers.isEmpty()) {
            statusBar()->showMessage(tr("Add footage to the timeline before marking highlights."), 5000);
            return;
        }
        if (!finishInspectorEdit()) return;
        stopPlayback();
        const auto original = project;
        MarkerDialog dialog(original, where, copilotContext.rangeStartMs, copilotContext.rangeEndMs, this);
        const auto choice = dialog.exec();
        if (!choice) return;
        if (project != original || inspector->hasDraft()) {
            statusBar()->showMessage(tr("The timeline changed. Open markers again to keep the newer edit."), 6000);
            return;
        }
        if (choice == MarkerDialog::Assemble) {
            applyRoughCut(dialog.takeAssembly());
            return;
        }
        commitMarkers(dialog.markers(), tr("Edit timeline markers"));
        if (choice == MarkerDialog::Locate) {
            const auto target = dialog.target();
            const auto i = TimelineMarker::find(project.markers, target);
            if (i >= project.markers.size()) return;
            const auto cue = project.markers.at(i);
            if (cue.range() && cue.end <= timelineDuration) {
                copilotContext.rangeStartMs = cue.at;
                copilotContext.rangeEndMs = cue.end;
                rangeFollowsClips = false;
                playSelectedRange = true;
                showCopilotRange();
            }
            seek(cue.at);
        }
    }

    void setupMarkers(QMenu* copilot)
    {
        auto* add = markerMenu->addAction(tr("Add marker at playhead"), this, [this] { placeMarker(playhead); });
        registerShortcut("timeline.addMarker", add, {"M"});
        auto* manage = markerMenu->addAction(tr("Markers and highlights…"), this, [this] { manageMarkers(markerTime(playhead)); });
        manage->setProperty("searchTerms", "rough cut edit marker bookmark highlight range montage note cue color");
        registerShortcut("timeline.editMarkers", manage, {"Shift+M"});
        auto* earlier = markerMenu->addAction(tr("Previous marker"), this, [this] { jumpMarker(false); });
        auto* later = markerMenu->addAction(tr("Next marker"), this, [this] { jumpMarker(true); });
        registerShortcut("timeline.previousMarker", earlier, {"Ctrl+Left"});
        registerShortcut("timeline.nextMarker", later, {"Ctrl+Right"});
        markerMenu->addSeparator();
        auto* in = markerMenu->addAction(tr("Set range start at playhead"), this, [this] {
            if (!markerReady()) return;
            copilotContext.rangeStartMs = markerTime(playhead);
            rangeFollowsClips = playSelectedRange = false;
            if (copilotContext.rangeEndMs <= copilotContext.rangeStartMs) copilotContext.rangeEndMs = -1;
            showCopilotRange();
            statusBar()->showMessage(tr("In  ·  %1  ·  Press O at the end").arg(TimelineMarker::clock(copilotContext.rangeStartMs)), 4000);
        });
        auto* out = markerMenu->addAction(tr("Set range end at playhead"), this, [this] {
            if (!markerReady()) return;
            const auto end = markerTime(playhead);
            if (copilotContext.rangeStartMs < 0 || end <= copilotContext.rangeStartMs) {
                statusBar()->showMessage(tr("Press I before the end of the range."), 4000);
                return;
            }
            copilotContext.rangeEndMs = end;
            rangeFollowsClips = playSelectedRange = false;
            showCopilotRange();
            statusBar()->showMessage(tr("Range  ·  %1 – %2  ·  Ctrl+M keeps this highlight")
                .arg(TimelineMarker::clock(copilotContext.rangeStartMs), TimelineMarker::clock(end)), 5500);
        });
        registerShortcut("timeline.markIn", in, {"I"});
        registerShortcut("timeline.markOut", out, {"O"});
        copilot->addAction(in);
        copilot->addAction(out);
        auto* saveRange = markerMenu->addAction(tr("Keep marked range as a highlight"), this, [this] {
            if (copilotContext.rangeStartMs < 0 || copilotContext.rangeEndMs <= copilotContext.rangeStartMs) {
                statusBar()->showMessage(tr("Press I and O first or drag a range on the time ruler."), 5000);
                return;
            }
            placeMarker(copilotContext.rangeStartMs, copilotContext.rangeEndMs);
        });
        registerShortcut("timeline.keepRange", saveRange, {"Ctrl+M"});
        auto* assemble = markerMenu->addAction(tr("Build rough cut from highlights"), this, [this] {
            QList<TimelineMarker> chosen;
            for (const auto& cue : std::as_const(project.markers))
                if (cue.range() || cue.kind == TimelineMarker::Highlight) chosen.append(cue);
            if (chosen.isEmpty()) {
                statusBar()->showMessage(tr("Press M to mark highlights, or Ctrl+M to keep a range."), 5000);
                return;
            }
            buildRoughCut(project.markers, chosen, 2000, 1500);
        });
        assemble->setToolTip(tr("All tracks. Keeps 2 seconds before each point and 1.5 seconds after. Shift+M changes the selection."));
        registerShortcut("timeline.highlightCut", assemble, {"Ctrl+Shift+H"});
        connect(timeline, &TimelineView::placeMarkerRequested, this, [this](qint64 time) { placeMarker(time); });
        connect(timeline, &TimelineView::manageMarkersRequested, this, &Studio::manageMarkers);
    }

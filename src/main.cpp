#include <QMap>
#include <QFontDatabase>
#include <functional>
#include <initializer_list>
#include <memory>
#include "build_config.h"
#include "editor_number_field.h"
#include "live_timeline.h"
#include <QStackedLayout>
#include <QScreen>
#include <QScopedValueRollback>
#include <QOpenGLWidget>
#include <QOpenGLFunctions>
#include "catalog_grid.h"
#include "catalog_search.h"
#include "composition_editor.h"
#include "composition_engine.h"
#include "import_browser.h"
#include "media_picker.h"
#include "settings_defaults.h"
#include "processor_policy.h"
#include "clip_inspector.h"
#include "creative_tools.h"
#include "director_chat.h"
#include "edit_commands.h"
#include "project_files.h"
#include "editor_viewport.h"
#include "title_editor.h"
#include "retime.h"
#include "speed_ramp.h"
#include "video_scopes.h"
#include "impact_fx.h"
#include "impact_dialog.h"
#include "effect_stack_dialog.h"
#include "attribute_dialog.h"
#include "editor_style.h"
#include "media_types.h"
#include "command_picker.h"
#include "gl_transition_renderer.h"
#include "transition_dialog.h"
#include "local_edit_planner.h"
#include "lyrics_analysis.h"
#include "reference_style.h"
#include "relink_media.h"
#include "motion_tracking.h"
#include "music_analysis.h"
#include "model_inventory.h"
#include "preview_monitor.h"
#include "quality_lab.h"
#include "finishing_dialog.h"
#include <QPointer>
#include "motion_studio.h"
#include "montage_dialog.h"
#include "mmd_dialog.h"
#include "fight_studio.h"
#include "fight_direction.h"
#include <QUuid>
#include <QProcessEnvironment>
#include "render_complete_dialog.h"
#include "sequence_preview.h"
#include "review_transport.h"
#include "paused_timeline.h"
#include "storage_paths.h"
#include "studio_import.h"
#include "studio_fx.h"
#include "studio_template.h"
#include "timeline_view.h"
#include "updater.h"
#include "vision_scan.h"

#include "audio_peak.h"
#include "gain_dialog.h"
#include "mixer_dialog.h"
#include "marker_dialog.h"
#include "highlight_edit.h"
#include "ripple_trim.h"
#include <QAudioBufferOutput>
#include <QApplication>
#include <QAbstractSpinBox>
#include <QCloseEvent>
#include <QDateTime>
#include <QComboBox>
#include <QColorDialog>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include "video_export.h"

#include <QClipboard>
#include <QCheckBox>
#include <QDesktopServices>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QStorageInfo>
#include <atomic>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDir>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDrag>
#include <QDropEvent>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QFontComboBox>
#include <QHeaderView>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QPen>
#include <QFormLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonArray>
#include <QLineEdit>
#include <QImageReader>
#include <QKeySequence>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QMediaFormat>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QProcess>
#include <QStandardPaths>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QThread>
#include <QKeyEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QSslSocket>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QTextEdit>
#include <QTableWidget>
#include <QTabBar>
#include <QVideoSink>
#include <QVideoFrame>
#include <QTabWidget>
#include <QPalette>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <optional>
#include <cmath>
#include <utility>
#include <functional>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
class TransformGraphView final : public QGraphicsView {
public:
    using QGraphicsView::QGraphicsView;
    std::function<int(QPointF)> pick;
    std::function<void(int, QPointF)> drag;
protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && pick) {
            row = pick(mapToScene(event->position().toPoint()));
            if (row >= 0) { viewport()->setCursor(Qt::ClosedHandCursor); event->accept(); return; }
        }
        QGraphicsView::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (row >= 0 && drag && (event->buttons() & Qt::LeftButton)) {
            drag(row, mapToScene(event->position().toPoint()));
            event->accept();
            return;
        }
        QGraphicsView::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (row >= 0 && event->button() == Qt::LeftButton) {
            viewport()->unsetCursor();
            row = -1;
            event->accept();
            return;
        }
        QGraphicsView::mouseReleaseEvent(event);
    }
private:
    int row = -1;
};

QString timeText(qint64 ms)
{
    return QString("%1:%2:%3.%4").arg(ms / 3600000, 2, 10, QChar('0'))
        .arg(ms / 60000 % 60, 2, 10, QChar('0')).arg(ms / 1000 % 60, 2, 10, QChar('0'))
        .arg(ms % 1000, 3, 10, QChar('0'));
}

struct SourceFormat {
    QString path;
    QSize size;
    double fps = 0;
    QString displayFilter;
    QString displayError;
};

SourceFormat readSourceFormat(const QStringList& candidates, const CazyStorageConfig& storage)
{
    const auto probe = VideoExport::ffprobeExecutable();
    for (const auto& path : candidates) {
        const auto media = resolveCazyAsset(path, storage);
        if (isStillImage(media) || !QFileInfo(media).isFile())
            continue;
        QProcess process;
#ifdef Q_OS_WIN
        process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
            args->flags |= CREATE_NO_WINDOW;
        });
#endif
        process.start(probe, {"-v", "error", "-protocol_whitelist", "file", "-select_streams", "V:0", "-show_entries",
            "stream=width,height,avg_frame_rate,pix_fmt,color_range,color_transfer,color_space,color_primaries,codec_tag_string:"
            "stream_side_data=side_data_type", "-of", "json", media});
        if (!process.waitForFinished(2500)) {
            process.kill();
            process.waitForFinished(1000);
            continue;
        }
        const auto streams = QJsonDocument::fromJson(process.readAllStandardOutput()).object().value("streams").toArray();
        if (process.exitCode() != 0 || streams.isEmpty())
            continue;
        const auto stream = streams.first().toObject();
        const QSize size(stream.value("width").toInt(), stream.value("height").toInt());
        const auto rate = stream.value("avg_frame_rate").toString().split('/');
        const auto denominator = rate.value(1).toDouble();
        if (!size.isEmpty()) {
            SourceFormat result{path, size, denominator > 0 ? rate.value(0).toDouble() / denominator : 0};
            result.displayFilter = VideoExport::sourceDisplayFilter(stream, result.displayError);
            return result;
        }
    }
    return {};
}

bool hasGameplayAudio(const QString& path)
{
    const auto probe = VideoExport::ffprobeExecutable();
    if (probe.isEmpty())
        return false;
    QProcess process;
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    process.start(probe, {"-v", "error", "-protocol_whitelist", "file", "-show_entries",
        "stream=codec_type:stream_disposition=attached_pic", "-of", "json", path});
    if (!process.waitForFinished(5000)) {
        process.kill();
        process.waitForFinished(1000);
        return false;
    }
    const auto streams = QJsonDocument::fromJson(process.readAllStandardOutput()).object().value("streams").toArray();
    bool video = false;
    bool audio = false;
    for (const auto& stream : streams) {
        const auto attributes = stream.toObject();
        const auto type = attributes.value("codec_type").toString();
        audio |= type == "audio";
        video |= type == "video" && !attributes.value("disposition").toObject().value("attached_pic").toInt();
    }
    return process.exitCode() == 0 && audio && video;
}

class Change final : public QUndoCommand {
public:
    Change(const QString& title, std::function<void()> before, std::function<void()> after)
        : QUndoCommand(title), revert(std::move(before)), apply(std::move(after)) {}
    void undo() override { revert(); }
    void redo() override { apply(); }
private:
    std::function<void()> revert, apply;
};
}

#include "montage_render.h"
class Studio final : public QMainWindow {
public:
    explicit Studio(bool persist = true) : persistent(persist), preview(cazyCacheDirectory()),
        manualCacheDirectory(QDir(cazyCacheDirectory()).filePath("cazy-prerender-XXXXXX"))
    {
        resize(1440, 900);
        setDockNestingEnabled(true);
        setAnimated(false);
        buildLibrary();
        buildMonitor();
        // Qt can recreate a visible top-level window when the first
        // QOpenGLWidget is added. Parent the live surface before showing it.
        prepareLiveMonitor();
        buildTimeline();
        inspector = new ClipInspector;
        inspector->setMinimumWidth(275);
        dock("CLIP INSPECTOR", Qt::RightDockWidgetArea, inspector);
        connect(inspector, &ClipInspector::speedRampRequested, this, &Studio::editVelocityCurve);
        connect(inspector, &ClipInspector::settingsApplied, this, &Studio::applyInspectorEdit);
        connect(inspector, &ClipInspector::previewChanged, this, &Studio::previewInspector);
        connect(inspector, &ClipInspector::draftChanged, this, [this](bool pending) {
            if (!pending) {
                recoveryIncludesDraft = false;
                if (!applyingInspector && !hasUnsavedChanges()) releaseRecovery();
            }
            updateTitle();
        });
        buildDirector();
        buildScopes();
        buildMenus();
        qApp->installEventFilter(this);
        setAcceptDrops(true);
        wirePreview();
        wireJobs();
        history.setUndoLimit(100);
        connect(&history, &QUndoStack::cleanChanged, this, [this](bool clean) {
            if (clean && !hasUnsavedChanges())
                releaseRecovery();
            updateTitle();
        });
        auto* inspectorPanel = findChild<QDockWidget*>("CLIP INSPECTOR");
        auto* libraryPanel = findChild<QDockWidget*>("MEDIA LIBRARY");
        auto* videoPanel = findChild<QDockWidget*>("VIDEO PREVIEW");
        if (inspectorPanel && libraryPanel && videoPanel) {
            resizeDocks({libraryPanel, videoPanel, inspectorPanel}, {360, 745, 335}, Qt::Horizontal);
            inspectorPanel->raise();
        }
        defaultWorkspaceState = saveState(2);
        if (persistent) {
            QSettings settings;
            restoreGeometry(settings.value("window/geometry").toByteArray());
            initialDockSizing = !restoreState(settings.value("window/state").toByteArray(), 2);
            previewSettings.longEdge = settings.value("preview/longEdge", PreviewSettings::smoothChoice).toInt();
            previewSettings.maxFps = settings.value("preview/maxFps", previewSettings.maxFps).toInt();
            previewSettings.continuous = settings.value("preview/continuous", false).toBool();
            pausedQuality = settings.value("preview/pausedQuality", pausedQuality).toInt();
            pausedFps = settings.value("preview/pausedFps", pausedFps).toInt();
            quickSeek = settings.value("preview/quickSeek", true).toBool();
        }
        paused.setSeekCacheEnabled(persistent && quickSeek);
        refreshPreviewQualityControls();
        refresh(true);
        statusBar()->showMessage("Ready");
        if (persistent) {
            recoveryTimer.setInterval(15000);
            connect(&recoveryTimer, &QTimer::timeout, this, &Studio::writeRecovery);
            recoveryTimer.start();
        }
    }

    ~Studio() override
    {
        qApp->removeEventFilter(this);
        paused.clear();
        if (proxyStop) *proxyStop = true;
        proxyTask.waitForFinished();
        if (gpuQuery.state() != QProcess::NotRunning) {
            gpuQuery.kill();
            gpuQuery.waitForFinished();
        }
        if (live) live->release();
        if (assetTransfer)
            assetTransfer->cancel();
        if (musicJob)
            musicJob->cancel();
        if (lyricsJob)
            lyricsJob->cancel();
        if (referenceJob)
            referenceJob->cancel();
        monitor->clear();
        if (persistent) {
            QSettings settings;
            settings.setValue("window/geometry", saveGeometry());
            settings.setValue("window/state", previousWorkspace.isEmpty() ? saveState(2) : previousWorkspace);
        }
        // A pending Qt media load can hold the MP4 open even after clear().
        // Release the player before our preview directories are destroyed.
        // QWidget would normally delete this child after the member objects.
        delete monitor;
        monitor = nullptr;
        live = nullptr;
    }

    void startupCheck() { updater.check(false); }

    bool verifyDirectorChat(const QString& liveSource = {})
    {
        QTemporaryDir scratch;
        if (!scratch.isValid())
            return false;
        const auto path = scratch.filePath("director.cazyai");
        EditClip clip;
        clip.path = liveSource;
        if (clip.path.isEmpty())
            clip.title = "Director test clip";
        clip.endMs = clip.sourceDurationMs = 4000;
        EditProject fixture;
        if (!clip.path.isEmpty())
            fixture.media = {clip.path};
        fixture.clips = {clip};
        open(fixture, path);
        selected = 0;
        if (liveSource.isEmpty()) {
            seek(1000);
            auto* input = director->findChild<QPlainTextEdit*>(QString{}, Qt::FindDirectChildrenOnly);
            for (auto* candidate : director->findChildren<QPlainTextEdit*>())
                if (candidate->accessibleName() == "AI Director instruction")
                    input = candidate;
            if (!input || input->accessibleName().isEmpty())
                return false;
            directorSnapshot = project;
            CopilotContext draftContext;
            draftContext.playheadMs = 1000;
            const auto cutActions = directCopilotCommand("Cut here", draftContext);
            if (!stageDirectorDraft(cutActions, project, selected) || project != fixture || directorDraft.clips.size() != 2)
                return false;
            const auto expected = directorDraft;
            applyDirectorProposal();
            if (project != expected || !directorProposal.isEmpty())
                return false;
            history.undo();
            if (project != fixture)
                return false;
            directorSnapshot = project;
            if (!stageDirectorDraft(cutActions, project, selected))
                return false;
            auto changed = project;
            changed.clips.first().title = "Manual change";
            commit("Manual title edit", changed, selected);
            applyDirectorProposal();
            if (project != changed)
                return false;
            clearDirectorProposal();
            history.undo();
            seek(1000);
            directorMessages.clear();
            input->setPlainText("Cut here");
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(input, &enter);
            if (project.clips.size() != 2 || project.clips.first().endMs != 1000)
                return false;
            requestDirector("Undo that last change", {scratch.filePath("reference.mp4")}, false);
            if (project != fixture || !saveProject())
                return false;
            EditProject reopened;
            QString detail;
            return EditProject::load(path, reopened, detail) && reopened.directorHistory.size() == 4
                && reopened.directorHistory[2].attachments.size() == 1
                && reopened.directorHistory[2].text == "Undo that last change";
        }

        requestDirector("Apply only film grain to clip 0, strength 12. Use tool retro.grain.", {}, false);
        if (!directorPlanner)
            return false;
        QEventLoop waiting;
        connect(directorPlanner, &LocalEditPlanner::planned, &waiting, &QEventLoop::quit);
        connect(directorPlanner, &LocalEditPlanner::failed, &waiting, &QEventLoop::quit);
        QTimer::singleShot(95000, &waiting, &QEventLoop::quit);
        waiting.exec();
        if (directorProposal.isEmpty() || project != fixture)
            return false;
        applyDirectorProposal();
        if (project.clips.first().creativeEffects.size() != 1
            || project.clips.first().creativeEffects.first().id != "retro.grain"
            || project.clips.first().creativeEffects.first().value != 12)
            return false;
        runDirectorHistory("Undo");
        return project == fixture && saveProject();
    }

    bool verifyCopilotEdits()
    {
        const auto review = describeDirectorActions({
            QJsonObject{{"tool", "retro.grain"}, {"clipIndex", 0}, {"parameters", QJsonObject{{"strength", 12}}}}});
        if (!review.contains("film grain", Qt::CaseInsensitive) || !review.contains("Clip 1")
            || !review.contains("12") || review.contains("retro.grain"))
            return false;
        EditClip scanned;
        scanned.startMs = 100;
        scanned.endMs = 1100;
        scanned.timelineStartMs = 2000;
        scanned.speed = 2;
        const QJsonArray labels{
            QJsonObject{{"state", "present"}, {"startMs", 100}, {"endMs", 400}},
            QJsonObject{{"state", "uncertain"}, {"startMs", 400}, {"endMs", 600}},
            QJsonObject{{"state", "absent"}, {"startMs", 600}, {"endMs", 1100}}};
        if (visualIntent("Remove every section except those containing the pink-haired character Varesa.") != VisualIntent::KeepMatches
            || visualIntent("Describe the scene") != VisualIntent::Inspect || visualIntent("Cut this section") != VisualIntent::None
            || confirmedVisualKeepRanges(scanned, labels) != QJsonArray{QJsonObject{{"startMs", 2000}, {"endMs", 2250}}}
            || !confirmedVisualKeepRanges(scanned, {labels.at(0), labels.at(2)}).isEmpty())
            return false;
        EditProject fixture;
        EditClip foreground;
        foreground.title = "Copilot test";
        foreground.endMs = 4000;
        auto overlay = foreground;
        overlay.title = "Keep this layer";
        overlay.track = 1;
        fixture.clips = {foreground, overlay};
        open(fixture, {});
        selected = 0;
        if (!executeDirectCopilot("Cut here", {1000}) || project.clips.size() != 3
            || project.clips[0].durationMs() != 1000 || project.clips.last() != overlay)
            return false;
        if (!executeDirectCopilot("Undo that last change", {}) || project != fixture
            || !executeDirectCopilot("Redo", {}) || project.clips.size() != 3
            || !executeDirectCopilot("Undo", {}) || project != fixture)
            return false;
        if (!executeDirectCopilot("Cut this section", {1600, 1000, 1600}) || project.clips.size() != 3
            || project.clips[1].timelineStartMs != 1600 || project.clips.last() != overlay)
            return false;
        if (!executeDirectCopilot("Undo", {}) || project != fixture)
            return false;
        selected = 0;
        if (!executeDirectCopilot("Duplicate this clip", {}) || project.clips.size() != 3
            || project.clips[1].timelineStartMs != foreground.durationMs() || project.clips.last() != overlay
            || selected != 1)
            return false;
        return executeDirectCopilot("Undo", {}) && project == fixture
            && executeDirectCopilot("Redo", {}) && project.clips.size() == 3;
    }

    bool verifyLargeImports()
    {
        QTemporaryDir files;
        if (!files.isValid()) return false;
        const auto longName = QString(80, 'W') + "-final.png";
        for (const auto color : {Qt::red, Qt::blue}) {
            QImage image(480, 240, QImage::Format_RGB32);
            image.fill(color);
            const auto path = files.filePath(color == Qt::blue ? longName : "short.png");
            if (!image.save(path)) return false;
            project.media.append(path);
        }
        refresh(true);
        library->setCurrentRow(0);
        const auto before = project;
        bool checked = false;
        QTimer inspect;
        connect(&inspect, &QTimer::timeout, this, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* tiles = dialog->findChild<QListWidget*>();
            if (!tiles || tiles->count() != 2) { dialog->reject(); return; }
            const auto thumbnail = tiles->item(1)->icon().pixmap(120, 72).toImage();
            if (thumbnail.isNull() || thumbnail.pixelColor(thumbnail.rect().center()) != QColor(Qt::blue)) return;
            tiles->setCurrentRow(1);
            auto* caption = dialog->findChild<QLabel*>("importFileName");
            if (!caption) { dialog->reject(); return; }
            caption->resize(160, caption->height());
            checked = dialog->isMaximized() && tiles->iconSize().width() >= 200
                && caption->sizePolicy().horizontalPolicy() == QSizePolicy::Ignored
                && caption->text() == caption->fontMetrics().elidedText(longName, Qt::ElideMiddle, caption->contentsRect().width())
                && caption->toolTip() == longName && caption->accessibleName() == longName;
            dialog->accept();
        });
        QTimer timeout;
        timeout.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, this, [this] {
            if (auto* dialog = findChild<QDialog*>(QString(), Qt::FindDirectChildrenOnly)) dialog->reject();
        });
        inspect.start(50);
        timeout.start(5000);
        findChild<QPushButton*>("browseImports")->click();
        return checked && library->currentRow() == 1 && project == before;
    }

    bool verifyEditorWorkspace()
    {
        const auto fail = [](const char* section) {
            qWarning() << "Editor workspace regression:" << section;
            return false;
        };
        setAttribute(Qt::WA_DontShowOnScreen);
        resize(1660,940);
        show();
        QApplication::processEvents();
        auto* left = findChild<QDockWidget*>("MEDIA LIBRARY");
        auto* video = findChild<QDockWidget*>("VIDEO PREVIEW");
        auto* below = findChild<QDockWidget*>("TIMELINE");
        auto* resources = findChild<QTabWidget*>("resourceBrowser");
        auto* focus = findChild<QToolButton*>("focusViewer");
        auto* filter = findChild<QLineEdit*>("mediaSearch");
        auto* type = findChild<QComboBox*>("mediaType");
        if (!left || !video || !below || !focus || !resources || !filter || !type)
            return fail("required controls");
        auto* strip = findChild<QToolButton*>("toggleTimelineFilmstrips");
        if (!strip || timeline->filmstripsVisible()) return fail("initial timeline display");
        const auto originalProject = project;
        const auto oldHistory = history.count();
        strip->click();
        if (!filmstrips->isChecked() || !timeline->filmstripsVisible()) return fail("filmstrip toggle");
        filmstrips->trigger();
        if (strip->isChecked() || timeline->filmstripsVisible() || project != originalProject
            || history.count() != oldHistory) return fail("filmstrips changed the project");
        balanceEditor();
        QApplication::processEvents();
        if (resources->count() != 8 || video->height() < below->height()
            || resources->tabBar()->tabRect(7).bottom() >= resources->tabBar()->height())
            return fail("initial layout");
        const auto oldWidth = video->width();
        focus->click();
        QApplication::processEvents();
        if (!focus->isChecked() || left->isVisible() || !below->isVisible() || video->width() <= oldWidth)
            return fail("focus layout");
        QKeyEvent restore(QEvent::KeyPress,Qt::Key_F11,Qt::NoModifier);
        QApplication::sendEvent(timeline,&restore);
        QApplication::processEvents();
        if (focus->isChecked() || !left->isVisible() || qAbs(video->width()-oldWidth) > 5 || !previousWorkspace.isEmpty())
            return fail("workspace restore");
        QTemporaryDir files;
        QImage plate(320,180,QImage::Format_RGB32);
        plate.fill(QColor("#DA518E"));
        const auto dawn = files.filePath("Dawn.png");
        const auto night = files.filePath("Night.png");
        if (!files.isValid() || !plate.save(dawn) || !plate.save(night)) return fail("create plates");
        addMedia({dawn,night});
        if (!append->isEnabled() || library->currentRow() != 0 || previewedSource != dawn)
            return fail("source readiness");
        QImage replacement(192, 108, QImage::Format_RGB32);
        replacement.fill(Qt::blue);
        if (!replacement.save(dawn)) return fail("replace selected plate");
        library->itemClicked(library->currentItem());
        const auto updated = monitor->scopeSample();
        if (!append->isEnabled() || updated.isNull() || updated.pixelColor(10, 10) != QColor(Qt::blue))
            return fail("same-source reactivation");
        filter->setText("NIGHT");
        if (!library->isRowHidden(0) || library->isRowHidden(1) || library->currentRow() >= 0 || append->isEnabled())
            return fail("filter selection");
        appendClip();
        if (!project.clips.isEmpty()) return fail("hidden selection");
        library->setCurrentRow(1);
        filter->clear();
        QPersistentModelIndex stable(library->model()->index(1,0));
        appendClip();
        if (project.clips.size() != 1 || project.clips.first().path != night || !stable.isValid()
            || timelineDuration != 5000 || timelineDuration != project.durationMs())
            return fail("append and reuse media rows");
        type->setCurrentText("Unused");
        if (library->isRowHidden(0) || !library->isRowHidden(1)) return fail("unused only");
        history.undo();
        if (library->isRowHidden(1) || timelineDuration != 0) return fail("undo usage");
        history.redo();
        if (!library->isRowHidden(1) || timelineDuration != 5000 || !stable.isValid()) return fail("redo usage");
        library->clearFilters();
        removeUnusedSource(night);
        if (project.media.size() != 2) return fail("used source removed");
        removeUnusedSource(dawn);
        if (project.media != QStringList{night} || !QFileInfo::exists(dawn)) return fail("unused source removal");
        history.undo();
        if (project.media.size() != 2 || !QFileInfo::exists(dawn)) return fail("restore source");
        auto repeated = project;
        auto replay = repeated.clips.first();
        replay.timelineStartMs = 5500;
        repeated.clips.append(replay);
        commit("Test repeated source",std::move(repeated),1);
        selectSourceUses(night);
        if (multiSelection != QSet<int>{0,1} || selected != 0 || timelineDuration != 10500)
            return fail("locate source uses");
        const auto before = project;
        bool inspected = false;
        QObject guard;
        QTimer::singleShot(0,&guard,[&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* field = dialog->findChild<QLineEdit*>("commandSearch");
            auto* results = dialog->findChild<QListWidget*>("commands");
            if (field && results) {
                field->setText("RIFE speed keyframes");
                const bool retime = results->currentItem() && results->currentItem()->text().startsWith("Speed ramp");
                field->setText("does not exist xyz");
                const bool empty = !results->count();
                field->setText("RGB parade");
                inspected = retime && empty && results->currentItem() && results->currentItem()->text() == "Color scopes";
                if (inspected) { emit field->returnPressed(); return; }
            }
            dialog->reject();
        });
        QTimer::singleShot(5000,&guard,[] {
            if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
        });
        QKeyEvent launch(QEvent::KeyPress,Qt::Key_P,Qt::ControlModifier | Qt::ShiftModifier);
        QApplication::sendEvent(timeline,&launch);
        QApplication::processEvents();
        if (!inspected || !scopesActive || project != before) return fail("search and command execution");
        resize(1120,710);
        balanceEditor();
        QApplication::processEvents();
        if (clock->fontMetrics().horizontalAdvance(clock->text()) > clock->contentsRect().width() + 1)
            return fail("narrow timecode");
        open({},{});
        if (stable.isValid() || timelineDuration || library->count()) return fail("project switch");
        return true;
    }

    bool verifyEditingControls()
    {
        QTemporaryDir scratch;
        if (!scratch.isValid()) return false;
        const auto file = scratch.filePath("test.mp4");
        QProcess make;
        make.start(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-f", "lavfi", "-i",
            "testsrc2=s=320x180:r=60:d=2", "-c:v", "libopenh264", file});
        if (!make.waitForFinished(15000) || make.exitCode()) return false;
        EditClip clip;
        clip.path = file;
        clip.startMs = 500;
        clip.endMs = 1500;
        clip.sourceDurationMs = 2000;
        EditProject fixture;
        fixture.media = {file};
        fixture.clips = {clip};
        fixture.canvas = {320, 180, 60};
        open(fixture, {});
        selectClip(0);
        playhead = 500;
        auto* browser = findChild<QTabWidget*>("resourceBrowser");
        if (!browser) return false;
        auto* page = browser->widget(1);
        auto* input = page->findChild<QLineEdit*>("catalogSearch");
        auto* shortcuts = page->findChild<QWidget*>("speedSearchResults");
        auto* ramp = page->findChild<QPushButton*>("openClipRamp");
        if (!shortcuts || !ramp || !input || QPixmap(":/branding/down.xpm").isNull()
            || QPixmap(":/branding/check.xpm").isNull()) return false;
        for (const auto* query : {"slow", "FLOW", "speed ramp", "slo-mo", "frame interpolation", "RIFE",
                                  "time warp", "framegen", "keyframes", "slowdown", "time stretch"}) {
            input->setText(query);
            if (shortcuts->isHidden()) return false;
        }
        bool entered = false;
        QObject modalTest;
        // Changing controls in the simple dialog, then switching to the
        // curve, must preserve one draft and make one undoable change.
        auto* simple = page->findChild<QPushButton*>("openClipSpeed");
        auto* batch = page->findChild<QPushButton*>("openFrameInterpolation");
        if (!simple || !batch) return false;
        bool transferred = false;
        QTimer::singleShot(0, &modalTest, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* percent = dialog->findChild<QSpinBox*>("simpleSpeedPercent");
            auto* method = dialog->findChild<QComboBox*>("speedInterpolation");
            auto* shutter = dialog->findChild<QSpinBox*>("simpleShutter");
            auto* ripple = dialog->findChild<QCheckBox*>("simpleRipple");
            auto* advance = dialog->findChild<QPushButton*>("openAdvancedSpeed");
            if (!percent || !method || !shutter || !ripple || !advance) { dialog->reject(); return; }
            percent->setValue(20);
            method->setCurrentIndex(1);
            shutter->setValue(135);
            ripple->setChecked(true);
            QTimer::singleShot(0, &modalTest, [&] {
                auto* curve = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!curve) return;
                auto* rate = curve->findChild<QDoubleSpinBox*>("rampRate");
                auto* flow = curve->findChild<QCheckBox*>("rampInterpolation");
                auto* blur = curve->findChild<QSpinBox*>("rampShutter");
                auto* shift = curve->findChild<QCheckBox*>("rampRipple");
                auto* confirm = curve->findChild<QPushButton*>("applyRamp");
                transferred = project == fixture && rate && rate->value() == 20 && flow && flow->isChecked()
                    && blur && blur->value() == 135 && shift && shift->isChecked() && confirm && confirm->isEnabled();
                if (transferred) confirm->click();
                else curve->reject();
            });
            advance->click();
        });
        simple->click();
        if (!transferred || history.count() != 1 || project.clips[0].speed != .2
            || !project.clips[0].motionInterpolation || project.clips[0].velocityShutter != 135) return false;
        history.undo();
        if (project != fixture || playhead != 500) return false;
        {
            auto mixed = fixture;
            auto adjacent = clip;
            adjacent.timelineStartMs = 1000;
            mixed.clips.append(adjacent);
            if (detachGameplayAudio(mixed, 0) != 2 || detachGameplayAudio(mixed, 1) != 3) return false;
            EditClip title;
            title.title = "Keep me";
            title.track = 1;
            title.endMs = 800;
            mixed.clips.append(title);
            open(mixed, {});
            selectClip(4); // Focus on a title, select a linked audio peer and the next video.
            const QSet<int> group{4, 2, 1};
            multiSelection = group;
            timeline->setSelectedClips(group);
            bool applied = false;
            QTimer::singleShot(0, &modalTest, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                auto* method = dialog->findChild<QComboBox*>("frameMethod");
                auto* confirm = dialog->findChild<QPushButton*>("applyFrameMethod");
                if (!method || !confirm) { dialog->reject(); return; }
                method->setCurrentIndex(1);
                applied = confirm->isEnabled();
                if (const auto dir = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !dir.isEmpty())
                    dialog->grab().save(QDir(dir).filePath("styled-frame-selection.png"));
                if (applied) confirm->click();
                else dialog->reject();
            });
            batch->click();
            auto expected = mixed;
            expected.clips[0].motionInterpolation = expected.clips[1].motionInterpolation = true;
            if (!applied || history.count() != 1 || project != expected || multiSelection != group) return false;
            history.undo();
            if (project != mixed || multiSelection != group || selected != 4) return false;
            history.redo();
            if (project != expected || multiSelection != group || selected != 4) return false;
            // A pending mix must not consume the mixed selection or overwrite
            // a newer edit delivered while the modal event loop is running.
            enum MixCheck { ApplyMix, CancelMix, ChangedClip, ChangedTrack, ChangedFocus };
            for (const auto scenario : {ApplyMix, CancelMix, ChangedClip, ChangedTrack, ChangedFocus}) {
                open(expected, {});
                selectClip(4);
                multiSelection = group;
                timeline->setSelectedClips(group);
                auto changed = expected;
                bool visited = false;
                QTimer::singleShot(0, &modalTest, [&] {
                    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if (!dialog) return;
                    auto* master = dialog->findChild<QDoubleSpinBox*>("mixMaster");
                    auto* apply = dialog->findChild<QPushButton*>("applyMix");
                    auto* cancel = dialog->findChild<QPushButton*>("cancelMix");
                    if (!master || !apply || !cancel || apply->isEnabled()) { dialog->reject(); return; }
                    master->setValue(42.);
                    if (!apply->isEnabled()) { dialog->reject(); return; }
                    if (scenario == ChangedClip) changed.clips[4].title = "Newer title";
                    if (scenario == ChangedTrack) ++changed.audioTracks;
                    if (scenario == ChangedClip || scenario == ChangedTrack) commit("Concurrent edit", changed, 4, group);
                    if (scenario == ChangedFocus) selectClip(0);
                    visited = true;
                    (scenario == CancelMix ? cancel : apply)->click();
                });
                adjustMix();
                if (!visited) return false;
                if (scenario == ApplyMix) changed.masterVolume = .42;
                if (project != changed || history.count() != int(scenario != CancelMix && scenario != ChangedFocus)) return false;
                if (scenario == ChangedFocus) { if (selected != 0) return false; }
                else if (selected != 4 || multiSelection != group) return false;
                if (scenario == ApplyMix) {
                    history.undo();
                    if (project != expected || multiSelection != group || selected != 4) return false;
                    history.redo();
                    if (project != changed || multiSelection != group || selected != 4) return false;
                }
            }
            open(fixture, {});
            selectClip(0);
            playhead = 500;
        }
        QTimer::singleShot(0, &modalTest, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* burst = dialog->findChild<QPushButton*>("burst20");
            auto* accept = dialog->findChild<QPushButton*>("applyRamp");
            if (!burst || !accept) { dialog->reject(); return; }
            entered = true;
            burst->click();
            dialog->layout()->activate();
            if (const auto dir = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS"); !dir.isEmpty()) {
                auto* frame = dialog->findChild<QLabel*>("rampSource");
                QElapsedTimer clock;
                clock.start();
                while (frame && frame->pixmap().isNull() && clock.elapsed() < 2500) {
                    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
                    QThread::msleep(6);
                }
                dialog->grab().save(QDir(dir).filePath("styled-speed.png"));
                if (auto* section = dialog->findChild<QPushButton*>("rampSection")) {
                    QTimer::singleShot(0, &modalTest, [&] {
                        auto* child = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                        if (!child) return;
                        child->grab().save(QDir(dir).filePath("styled-section.png"));
                        child->reject();
                    });
                    section->click();
                }
            }
            if (accept->isEnabled()) accept->click();
            else dialog->reject();
        });
        ramp->click();
        if (!entered || project.clips.first().velocity.size() < 6) return false;
        const auto edited = project;
        const auto rampHead = playhead;
        if (rampHead == 500 || std::abs(edited.clips.first().sourceForLocalTime(rampHead) - 1000.) > 1.) return false;
        history.undo();
        if (project != fixture || playhead != 500) return false;
        history.redo();
        if (project != edited || playhead != rampHead) return false;
        history.undo();
        applyClipSpeed(0, .2, 0, 0);
        if (playhead != 2500) return false;
        history.undo();
        if (playhead != 500 || project != fixture) return false;
        history.redo();
        if (playhead != 2500) return false;
        input->setText("glow");
        if (!shortcuts->isHidden() || !page->findChild<CatalogGrid*>()->count()) return false;
        const auto* transitions = browser->widget(2);
        transitions->findChild<QLineEdit*>("catalogSearch")->setText("cross zoom");
        if (!transitions->findChild<CatalogGrid*>()->count()) return false;
        fixture.clips[0].endMs = 800;
        clip.timelineStartMs = 300;
        fixture.clips.append(clip);
        open(fixture, {});
        selectClip(1);
        applyCatalogItem(1, "wipeleft", true);
        if (project.clips.at(1).transitionMs != 150 || project.clips.at(1).timelineStartMs != 150) return false;
        const auto wipe = project;
        const auto capture = [](QDialog* dialog, const QString& id) {
            const auto dir = qEnvironmentVariable("CAZY_TEST_SCREENSHOTS");
            if (dir.isEmpty()) return;
            const auto prefix = id.endsWith("-impact") ? QString("impact") : id;
            auto* play = dialog->findChild<QPushButton*>(prefix + "Play");
            QElapsedTimer timer;
            timer.start();
            while (play && !play->isEnabled() && timer.elapsed() < 9000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                QThread::msleep(6);
            }
            if (play && play->isEnabled()) play->click();
            if (auto* frames = dialog->findChild<QSlider*>(prefix + "Position"))
                frames->setValue(frames->maximum() / 2);
            dialog->grab().save(QDir(dir).filePath("styled-" + id + ".png"));
        };
        QTimer::singleShot(0, &modalTest, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* frames = dialog->findChild<QSpinBox*>("transitionFrames");
            auto* accept = dialog->findChild<QPushButton*>("applyTransition");
            if (!frames || !accept) { dialog->reject(); return; }
            frames->setValue(6);
            capture(dialog, "transition");
            if (accept->isEnabled()) accept->click();
            else dialog->reject();
        });
        addTransition();
        if (project.clips.at(1).transitionMs != 100 || project.clips.at(1).timelineStartMs != 200) return false;
        history.undo();
        if (project != wipe) return false;
        history.redo();
        applyCatalogItem(1, "fadeblack", true);
        if (project.clips.at(1).transitionMs != 100 || project.clips.at(1).transitionStyle != "fadeblack") return false;
        const auto faded = project;
        selectClip(1);
        copySelection();
        playhead = 1420;
        pasteSelection();
        if (project.clips.size() != 3 || !project.clips.last().transitionStyle.isEmpty()
            || project.clips.last().audioFadeInMs || project.clips.last().timelineStartMs != 1420) return false;
        history.undo();
        if (project != faded) return false;
        selectClip(1);
        playhead = 500;
        QTimer::singleShot(0, &modalTest, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* accept = dialog->findChild<QPushButton*>("applyImpact");
            capture(dialog, "impact");
            if (accept && accept->isEnabled()) accept->click();
            else dialog->reject();
        });
        designImpact();
        if (project.clips.at(1).creativeEffects.size() != 3) return false;
        const auto hit = project;
        QTimer::singleShot(0, &modalTest, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* check = dialog->findChild<QCheckBox*>("fxEnabled");
            auto* previewButton = dialog->findChild<QPushButton*>("fxPreview");
            if (!check || !previewButton) { dialog->reject(); return; }
            check->click();
            if (qEnvironmentVariableIsSet("CAZY_TEST_SCREENSHOTS")) {
                previewButton->click();
                capture(dialog, "stack");
            }
            dialog->accept();
        });
        manageEffects();
        if (project.clips.at(1).creativeEffects.first().enabled) return false;
        history.undo();
        if (project != hit) return false;
        history.undo();
        if (project != faded) return false;
        auto scored = faded;
        scored.clips[1].music.beats = {600, 850, 1100, 1350};
        open(scored, {});
        selectClip(1);
        QTimer::singleShot(0, &modalTest, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* accept = dialog->findChild<QPushButton*>("applyImpact");
            capture(dialog, "impact");
            if (accept && accept->isEnabled()) accept->click();
            else dialog->reject();
        });
        if (!openImpactDesigner("impact.strike", {{"every", 2}})) return false;
        const auto& synced = project.clips.at(1).creativeEffects;
        if (synced.size() != 2 || synced.first().keys.size() != 6 || project.durationMs() != scored.durationMs()) return false;
        history.undo();
        if (project != scored) return false;
        auto marked = faded;
        const auto start = marked.clips.at(1).timelineStartMs;
        marked.markers = {{start+200,-1,"Impact",TimelineMarker::Contact},
                          {start+350,-1,"Miss",TimelineMarker::Note},
                          {start+600,-1,"Guard",TimelineMarker::Block}};
        open(marked, {});
        selectClip(1);
        QTimer::singleShot(0, &modalTest, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* accept = dialog->findChild<QPushButton*>("applyImpact");
            auto* source = dialog->findChild<QComboBox*>("impactSource");
            auto* analyze = dialog->findChild<QPushButton*>("impactAnalyze");
            auto* count = dialog->findChild<QLabel*>("impactCounter");
            capture(dialog, "marker-impact");
            if (accept && accept->isEnabled() && source && !source->isVisible() && analyze && !analyze->isVisible()
                && count && count->text().endsWith("/ 2")) accept->click();
            else dialog->reject();
        });
        if (!openImpactDesigner("impact.recoil", {{"rhythm", int(RhythmSource::Contacts)}})
            || project.markers != marked.markers || project.clips[1].creativeEffects.isEmpty()) return false;
        const auto keyed = project;
        history.undo();
        if (project != marked) return false;
        history.redo();
        if (project != keyed) return false;
        auto cues = marked;
        cues.markers.prepend(TimelineMarker{40, -1, "Entry", TimelineMarker::Contact});
        open(cues, {});
        selectClip(0);
        selectAllClips();
        const auto pictures = multiSelection;
        const auto previousTime = playhead;
        if (pictures.size() != 2) return false;
        QTimer::singleShot(0, &modalTest, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* accept = dialog->findChild<QPushButton*>("applyImpact");
            auto* include = dialog->findChild<QCheckBox*>("impactAcrossClips");
            auto* previewClip = dialog->findChild<QComboBox*>("impactInspectClip");
            if (!include || !previewClip || !include->isVisible() || include->isChecked()) {
                dialog->reject();
                return;
            }
            include->click();
            if (previewClip->count() != 2 || !previewClip->isVisible()) { dialog->reject(); return; }
            previewClip->setCurrentIndex(1);
            capture(dialog, "group-impact");
            if (accept && accept->isEnabled()) accept->click(); else dialog->reject();
        });
        if (!openImpactDesigner("impact.recoil", {{"rhythm", int(RhythmSource::Contacts)}})
            || selected != 1 || multiSelection != pictures || project.markers != cues.markers
            || project.clips[0].creativeEffects.isEmpty() || project.clips[1].creativeEffects.isEmpty()
            || qAbs(playhead - (start + 200)) > 1) return false;
        const auto together = project;
        history.undo();
        if (project != cues || multiSelection != pictures || selected != 0 || playhead != previousTime) return false;
        history.redo();
        if (project != together || multiSelection != pictures || selected != 1) return false;
        auto groupFixture = hit;
        auto& from = groupFixture.clips[1];
        from.transform.scale = 1.25;
        from.saturation = 1.4;
        auto target = clip;
        target.timelineStartMs = groupFixture.durationMs();
        target.audioLink = "pair";
        auto sound = target;
        sound.track = -1;
        groupFixture.clips.append(target);
        groupFixture.clips.append(sound);
        open(groupFixture, {});
        selectClip(1);
        copySelection();
        selectAllClips();
        const auto group = multiSelection;
        QTimer::singleShot(0, &modalTest, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* accept = dialog->findChild<QPushButton*>("pasteApply");
            auto* compare = dialog->findChild<QPushButton*>("pasteCompare");
            auto* destinations = dialog->findChild<QComboBox*>("attributesTarget");
            if (!accept || !compare || !destinations || destinations->count() != 2) { dialog->reject(); return; }
            destinations->setCurrentIndex(1);
            compare->click();
            if (accept->isEnabled()) { dialog->reject(); return; }
            compare->click();
            capture(dialog, "attributes");
            if (accept->isEnabled()) accept->click();
            if (dialog->isVisible()) dialog->reject();
        });
        pasteAttributes();
        const auto pasted = project;
        if (pasted.clips.at(1) != groupFixture.clips.at(1) || pasted.clips.last() != sound
            || pasted.clips.at(0).transform.scale != 1.25 || pasted.clips.at(2).saturation != 1.4
            || pasted.clips.at(0).creativeEffects.size() != 3 || pasted.clips.at(2).creativeEffects.size() != 3
            || pasted.durationMs() != groupFixture.durationMs() || group != multiSelection) return false;
        history.undo();
        if (project != groupFixture || group != multiSelection) return false;
        history.redo();
        const bool restored = project == pasted && group == multiSelection;
        open(EditProject{}, {});
        return restored;
    }

    bool verifyVisualCatalog()
    {
        auto* resources = findChild<QTabWidget*>("resourceBrowser");
        if (!resources)
            return false;
        auto* mediaDock = findChild<QDockWidget*>("MEDIA LIBRARY");
        if (!mediaDock) return false;
        resizeDocks({mediaDock}, {450}, Qt::Horizontal);
        show();
        QApplication::processEvents();
        openScopes();
        QApplication::processEvents();
        auto* scopes = static_cast<VideoScopes*>(scopesDock->widget());
        auto* refresh = scopes->findChild<QPushButton*>("scopeRefresh");
        auto* freeze = scopes->findChild<QPushButton*>("scopeFreeze");
        auto* level = scopes->findChild<QLabel*>("scopeRange");
        auto* throttle = scopes->findChild<QTimer*>("scopeThrottle");
        if (!scopesActive || !refresh || !freeze || !level || !throttle) {
            qWarning() << "Could not show scopes" << scopesActive;
            return false;
        }
        QImage chip(120, 90, QImage::Format_RGB32);
        chip.fill(Qt::white);
        monitor->showStill(chip);
        refresh->click();
        if (!level->text().startsWith("Luma 255")) { qWarning() << level->text(); return false; }
        freeze->click();
        chip.fill(Qt::black);
        monitor->showStill(chip);
        scopes->setFrame(monitor->scopeSample());
        if (!level->text().startsWith("Luma 255")) return false;
        freeze->click();
        if (!level->text().startsWith("Luma 0")) return false;
        freeze->click();
        scopesDock->hide();
        monitor->clear();
        if (throttle->isActive() || scopesActive) return false;
        struct Request { QString tab; QString query; QString id; };
        const auto selectSample = [resources](const Request& request) -> CatalogGrid* {
            for (int i = 0; i < resources->count(); ++i) {
                if (resources->tabText(i) != request.tab)
                    continue;
                resources->setCurrentIndex(i);
                auto* page = resources->widget(i);
                page->findChild<QLineEdit*>("catalogSearch")->setText(request.query);
                auto* grid = page->findChild<CatalogGrid*>();
                for (int row = 0; row < grid->count(); ++row) {
                    if (grid->tile(grid->item(row)).id == request.id) {
                        grid->setCurrentRow(row);
                        grid->scrollToItem(grid->currentItem());
                        return grid;
                    }
                }
            }
            return nullptr;
        };
        const auto thumbnail = [](CatalogGrid* grid) {
            if (!grid)
                return QImage{};
            const auto* row = grid->currentItem();
            QEventLoop loop;
            QTimer poll;
            QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
                if (row->data(Qt::UserRole + 1).toBool())
                    loop.quit();
            });
            if (!row->data(Qt::UserRole + 1).toBool()) {
                poll.start(25);
                QTimer::singleShot(15'000, &loop, &QEventLoop::quit);
                loop.exec();
            }
            if (!row->data(Qt::UserRole + 1).toBool() || row->toolTip().contains("Preview unavailable"))
                return QImage{};
            return row->icon().pixmap(grid->iconSize()).toImage();
        };
        const Request fx{"Video FX", "Horizontal mirror", "style.mirror"};
        auto* grid = selectSample(fx);
        const auto mirror = thumbnail(grid);
        const auto blur = thumbnail(selectSample({"Video FX", "Gaussian blur", "blur.gaussian"}));
        const auto neon = thumbnail(selectSample({"Text", "Neon glow", "neon"}));
        const auto type = thumbnail(selectSample({"Text", "Editorial", "editorial"}));
        const auto fade = thumbnail(selectSample({"Transitions", "fade", "fade"}));
        const auto warp = thumbnail(selectSample({"Transitions", "gpu.CrossWarp", "gpu.CrossWarp"}));
        const auto generator = thumbnail(selectSample({"Media Generators", "purple", "purple"}));
        const auto profile = thumbnail(selectSample({"Presets", "Soft Glow", "Cinematic / Soft Glow"}));
        if (profile.isNull() || mirror.isNull() || blur.isNull() || neon.isNull() || type.isNull()
            || fade.isNull() || warp.isNull() || generator.isNull() || mirror == blur || neon == type || fade == warp) {
            qWarning() << "Visual catalog thumbnails (mirror, blur, neon, type, fade, warp, generator):"
                       << mirror.size() << blur.size() << neon.size() << type.size() << fade.size() << warp.size()
                       << generator.size() << "profile:" << profile.size() << (mirror == blur) << (neon == type) << (fade == warp);
            return false;
        }

        QTemporaryDir fixtureDir;
        const auto path = fixtureDir.filePath("fixture.png");
        if (!fixtureDir.isValid() || !generator.save(path))
            return false;
        EditClip clip;
        clip.path = path;
        clip.endMs = clip.sourceDurationMs = 3000;
        EditProject fixture;
        fixture.videoTracks = 1;
        fixture.clips = {clip};
        open(fixture, {});
        focusClip(0, false);
        if (freeze->isChecked()) return false;
        grid = selectSample(fx);
        if (!grid || thumbnail(grid) != mirror)
            return false;
        emit grid->itemDoubleClicked(grid->currentItem());
        if (project.clips.first().creativeEffects.size() != 1
            || project.clips.first().creativeEffects.first().id != fx.id)
            return false;
        const auto point = timeline->viewportClipRect(0).center().toPoint();
        grid = selectSample({"Video FX", "Gaussian blur", "blur.gaussian"});
        if (!grid)
            return false;
        const auto drop = [this, point](CatalogGrid* source) {
            const std::unique_ptr<QMimeData> mime(source->dragPayload(source->currentItem()));
            if (!mime)
                return false;
            QDragEnterEvent enter(point, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(timeline->viewport(), &enter);
            QDropEvent event(point, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(timeline->viewport(), &event);
            return enter.isAccepted() && event.isAccepted();
        };
        if (!drop(grid) || project.clips.first().creativeEffects.size() != 2) {
            qWarning() << "Catalog drop failed" << project.clips.first().creativeEffects.size();
            return false;
        }
        grid = selectSample({"Video FX", "Prismatic burst", "impact.burst"});
        const auto hit = thumbnail(grid);
        if (!grid || hit.isNull() || !drop(grid) || project.clips.first().creativeEffects.size() != 7) {
            qWarning() << "Impact thumbnail or drop failed";
            return false;
        }
        history.undo();
        if (project.clips.first().creativeEffects.size() != 2) return false;
        grid = selectSample({"Text", "Neon glow", "neon"});
        const bool styled = grid && drop(grid) && project.clips.size() == 2 && project.clips.last().titleStyle.glowRadius > 0;
        open(EditProject{}, {});
        return styled;
    }

    bool verifyMigrationPreview()
    {
        EditProject fixture;
        fixture.canvas = {320, 180, 30};
        EditClip a;
        a.title = QString::fromUtf8("لقطة 12");
        a.endMs = 1000;
        a.timelineStartMs = 500;
        fixture.clips = {a};
        open(fixture, {});
        selectClipPlaybackRange(0);
        if (!playSelectedRange || playhead != 500 || previewPlaybackEnd() != 1500) {
            qWarning() << "Migration preview range mismatch" << playSelectedRange << playhead << previewPlaybackEnd();
            return false;
        }
        bool done = false, success = false;
        QEventLoop wait;
        connect(&manualRenderer, &VideoExport::finished, &wait, [&](bool ok, const QString& detail) {
            done = true;
            success = ok;
            if (!ok) qWarning() << "Migration pre-render failed:" << detail;
            wait.quit();
        });
        prerenderSelection();
        if (!done && manualRenderer.isRunning()) {
            QTimer::singleShot(45000, &wait, &QEventLoop::quit);
            wait.exec();
        }
        if (!success || manualPreviews.size() != 1 || !QFileInfo(manualPreviews.first().path).isFile()) {
            qWarning() << "Migration cache missing" << success << manualPreviews.size() << statusBar()->currentMessage();
            return false;
        }
        if (manualProgressPanel->isHidden() || manualProgressBar->value() != 100
            || !manualProgressText->text().startsWith("Pre-render ready")) {
            qWarning() << "Pre-render completion status missing";
            return false;
        }
        const auto path = manualPreviews.first().path;
        seek(800);
        if (monitor->transport()->source() != QUrl::fromLocalFile(path)) {
            qWarning() << "Migration cache not reused" << monitor->transport()->source() << path;
            return false;
        }
        // Playback of a cached range must work even when a selected range ends
        // before the end of the cached file.
        copilotContext.rangeEndMs = 1300;
        if (!useManualPreview(true, previewPlaybackEnd()) || proxyDuration != 800) {
            qWarning() << "Pre-render cache rejected by shorter playback range";
            return false;
        }
        auto next = project;
        next.clips[0].title = "Edited";
        next.clips[0].endMs = 2000;
        commit("Edit title", std::move(next), 0);
        return manualPreviews.isEmpty() && !manualPendingValid && previewPlaybackEnd() == 2500;
    }

    bool verifyTimelineGestures()
    {
        EditClip clip;
        clip.title = "Range fixture";
        clip.timelineStartMs = 1000;
        clip.endMs = 6000;
        auto second = clip;
        second.title = "Second cut";
        second.timelineStartMs = 7000;
        second.endMs = 3000;
        EditProject fixture;
        fixture.videoTracks = 1;
        fixture.clips = {clip, second};
        open(fixture, {});
        show();
        QApplication::processEvents();
        timeline->setZoomPercent(0);
        timeline->setSnapping(true);
        auto* surface = timeline->viewport();
        const double pixelsPerMs = qMin(.8, qMax(1, surface->width() - 144 - 15) / 10000.);
        const auto point = [pixelsPerMs](qint64 ms, double y) { return QPointF(144 + ms * pixelsPerMs, y); };
        const auto dispatch = [surface](QEvent::Type type, QPointF position, Qt::MouseButton button,
                                       Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            QMouseEvent event(type, position, surface->mapToGlobal(position.toPoint()), button, buttons, modifiers);
            QCoreApplication::sendEvent(surface, &event);
        };
        const auto drag = [&](QPointF from, QPointF to) {
            dispatch(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
            dispatch(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
            dispatch(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        };
        // Dragging the visible handle must not accidentally create a range.
        // The release can be beyond the last delivered mouse move.
        seek(3200);
        dispatch(QEvent::MouseButtonPress, point(3200, 5), Qt::LeftButton, Qt::LeftButton);
        if (!timeline->draggingPlayhead()) return false;
        dispatch(QEvent::MouseMove, point(4700, 5), Qt::NoButton, Qt::LeftButton);
        dispatch(QEvent::MouseButtonRelease, point(6200, 5), Qt::LeftButton, Qt::NoButton);
        if (qAbs(playhead - 6200) > 34 || timeline->draggingPlayhead() || playSelectedRange
            || project != fixture || history.count()) return false;
        dispatch(QEvent::MouseButtonDblClick, point(4000, 47), Qt::LeftButton, Qt::LeftButton);
        dispatch(QEvent::MouseButtonRelease, point(4000, 47), Qt::LeftButton, Qt::NoButton);
        if (!playSelectedRange || copilotContext.rangeStartMs != 1000 || copilotContext.rangeEndMs != 7000)
            return false;
        // Extend the double-click highlight over the second cut using its right handle.
        drag(point(7000, 6), point(10000, 6));
        if (copilotContext.rangeStartMs != 1000 || copilotContext.rangeEndMs != 10000
            || previewPlaybackEnd() != 10000 || qualityTimelineRange() != QPair<qint64, qint64>{1000, 10000}
            || selected != 0 || project != fixture || rangeFollowsClips)
            return false;
        drag(point(1000, 6), point(3000, 6));
        if (qAbs(copilotContext.rangeStartMs - 3000) > 34 || copilotContext.rangeEndMs != 10000)
            return false;
        // Move the range by its upper band without touching the media events.
        const auto length = copilotContext.rangeEndMs - copilotContext.rangeStartMs;
        drag(point(6000, 6), point(5000, 6));
        if (qAbs(copilotContext.rangeStartMs - 2000) > 34
            || copilotContext.rangeEndMs - copilotContext.rangeStartMs != length || project != fixture)
            return false;
        // A plain ruler drag creates a new range; crossing a handle keeps ordered endpoints.
        drag(point(3000, 22), point(5000, 22));
        if (qAbs(copilotContext.rangeStartMs - 3000) > 34 || qAbs(copilotContext.rangeEndMs - 5000) > 34)
            return false;
        drag(point(3000, 6), point(6000, 6));
        if (qAbs(copilotContext.rangeStartMs - 5000) > 34 || qAbs(copilotContext.rangeEndMs - 6000) > 34
            || !playSelectedRange || previewPlaybackEnd() != copilotContext.rangeEndMs || project != fixture)
            return false;
        // All primary export entrances open the same full Quality Lab, without a settings modal.
        exportProject();
        auto* sameLab = qualityLab;
        if (!sameLab || !sameLab->isVisible() || QApplication::activeModalWidget()
            || sameLab->timelineScope() != 0 || qualityTimelineRange(0) != QPair<qint64, qint64>{1000, 10000})
            return false;
        auto* scope = sameLab->findChild<QComboBox*>("qualityTimelineScope");
        if (!scope) return false;
        scope->setCurrentIndex(1);
        if (qualityTimelineRange(1) != QPair<qint64, qint64>{copilotContext.rangeStartMs, copilotContext.rangeEndMs}) return false;
        scope->setCurrentIndex(0);
        sameLab->hide();
        exportButton->click();
        if (qualityLab != sameLab || !sameLab->isVisible()) return false;
        auto* menu = menuBar()->findChild<QMenu*>("qualityLabMenu");
        if (!menu || menu->actions().isEmpty()) return false;
        sameLab->hide();
        menu->actions().first()->trigger();
        if (qualityLab != sameLab || !sameLab->isVisible()) return false;
        sameLab->hide();
        return project == fixture;
    }

    bool verifyMmdStudio(const QString& model, const QString& motion)
    {
        auto* action = menuBar()->findChild<QAction*>("mmdStudioWorkspace");
        if (!action || !QFileInfo(model).isFile() || !QFileInfo(motion).isFile()) return false;
        action->trigger();
        if (!mmd || !mmd->isVisible()) return false;
        QJsonObject request{{"model", model}, {"motion", motion}, {"frames", true},
                            {"width", 640}, {"height", 360}, {"fps", 60}, {"duration", .5},
                            {"transparent", true}, {"samples", 4}, {"physics", true}, {"toon", true}};
        emit mmd->runRequested(request);
        if (mmdJob.isEmpty()) return false;
        const QString video = QDir(mmdJob).filePath("Performance.mov");
        QEventLoop loop;
        QTimer timer;
        connect(&timer, &QTimer::timeout, &loop, [&] {
            if (mmdJob.isEmpty()) loop.quit();
        });
        timer.start(100);
        QTimer::singleShot(240000, &loop, &QEventLoop::quit);
        loop.exec();
        if (!mmdJob.isEmpty() || !QFileInfo(video).isFile()) return false;
        emit mmd->importRequested(video);
        if (project.clips.size() != 1 || project.clips.first().path != video ||
            project.clips.first().durationMs() != 500) return false;
        history.undo();
        return project.clips.isEmpty();
    }

    bool verifyReplacement(const QString& video, const QString& rig, const QString& destination)
    {
        auto* action = menuBar()->findChild<QAction*>("motionStudioWorkspace");
        if (!action) return false;
        action->trigger();
        if (!motionStudio || !motionStudio->verifyReplacement(video, rig, destination)
            || project.clips.size() != 1 || project.clips.first().path != destination) return false;
        history.undo();
        return project.clips.isEmpty();
    }

    bool verifyMotionStudio(const QString& animatedGlb, const QString& transparentMov, const QString& composite)
    {
        auto* action = menuBar()->findChild<QAction*>("motionStudioWorkspace");
        if (!action) return false;
        action->trigger();
        auto* studio = motionStudio;
        if (!studio || !studio->isVisible()) return false;
        studio->hide();
        action->trigger();
        if (!studio->isVisible() || motionStudio != studio) return false;
        auto* mode = studio->findChild<QComboBox*>("characterReplacementMode");
        if (!mode || mode->count() != 2) return false;
        mode->setCurrentIndex(1);
        mode->setCurrentIndex(0);
        if (animatedGlb.isEmpty()) return true;
        if (!studio->verifyViewport(animatedGlb)) return false;
        if (transparentMov.isEmpty() || composite.isEmpty()) return false;
        QTemporaryDir fixture;
        if (!fixture.isValid()) return false;
        QImage blue(320, 180, QImage::Format_RGB32);
        blue.fill(QColor(10, 75, 210));
        const auto still = fixture.filePath("background.png");
        if (!blue.save(still)) return false;
        EditClip background;
        background.track = 0;
        background.path = still;
        background.endMs = 1500;
        project.clips = {background};
        project.videoTracks = 2;
        targetTrack = 1;
        emit studio->sendToTimeline(transparentMov, 5000);
        if (project.clips.size() != 2 || project.clips.last().path != transparentMov
            || project.clips.last().track != 1 || !project.media.contains(transparentMov)) return false;
        history.undo();
        if (project.clips.size() != 1) return false;
        history.redo();
        if (project.clips.size() != 2 || project.clips.last().path != transparentMov) return false;
        ExportSettings settings;
        settings.width = 320;
        settings.height = 180;
        settings.preferHardware = false;
        settings.rangeDurationMs = 1500;
        QEventLoop loop;
        VideoExport renderer;
        bool rendered = false;
        connect(&renderer, &VideoExport::finished, &loop, [&](bool success, const QString& detail) {
            rendered = success;
            if (!success) qWarning("Motion composite failed: %s", qPrintable(detail));
            loop.quit();
        });
        QTimer::singleShot(18000, &loop, &QEventLoop::quit);
        renderer.start(project.clips, composite, settings);
        if (renderer.isRunning()) loop.exec();
        return rendered && QFileInfo(composite).size() > 0;
    }

    bool verifyQualityTimelineExport()
    {
        QTemporaryDir scratch;
        if (!scratch.isValid()) return false;
        const auto source = scratch.filePath("raw.mp4");
        const auto output = scratch.filePath("new export folder/nested/edited.mp4");
        QProcess generator;
        generator.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-y", "-f", "lavfi",
            "-i", "color=c=red:s=320x180:r=30:d=1.2", "-c:v", "libopenh264", source});
        if (!generator.waitForFinished(15000) || generator.exitCode() != 0) return false;
        EditClip video;
        video.path = source;
        video.endMs = video.sourceDurationMs = 1200;
        video.transform.scale = .6;
        EditClip title;
        title.title = "CAZY";
        title.titleSize = 180;
        title.track = 1;
        title.endMs = 1200;
        EditProject fixture;
        fixture.canvas = {180, 320, 30, CanvasMode::Fit};
        fixture.media = {source};
        fixture.clips = {video, title};
        open(fixture, {});
        selectClip(0);
        openQualityLab();
        // The temporary master is not the only input that must be protected.
        const auto* message = qualityLab->findChild<QLabel*>("qualityLabStatus");
        if (!message || qualityLab->verifyEditorTimelineRender(source)
            || !message->text().contains("original footage")) return false;
        if (!qualityLab->verifyEditorTimelineRender(output)) return false;
        QProcess decode;
        const auto png = scratch.filePath("frame.png");
        decode.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-y", "-ss", "0.5", "-i", output,
            "-frames:v", "1", png});
        if (!decode.waitForFinished(15000) || decode.exitCode() != 0) return false;
        const QImage frame(png);
        if (frame.size() != QSize(180, 320)) return false;
        int white = 0, red = 0;
        for (int y = 140; y < 180; ++y)
            for (int x = 36; x < 144; ++x) {
                const auto c = frame.pixelColor(x,y);
                if (c.red() > 180 && c.green() > 180 && c.blue() > 180) ++white;
                if (c.red() > 120 && c.green() < 80 && c.blue() < 80) ++red;
            }
        const auto edge = frame.pixelColor(10, 160);
        const auto black = edge.red() < 45 && edge.green() < 45 && edge.blue() < 45;
        return white > 20 && red > 100 && black;
    }

    bool verifyPreviewProxy()
    {
        QTemporaryDir scratch;
        if (!scratch.isValid()) return false;
        const auto source = scratch.filePath("proxy-input.mp4");
        QProcess fixture;
        fixture.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-f", "lavfi", "-i", "testsrc2=s=1024x576:r=90:d=1",
            "-c:v", "libopenh264", source});
        if (!fixture.waitForFinished(12000) || fixture.exitCode()) return false;
        EditClip clip;
        clip.path = source;
        clip.endMs = clip.sourceDurationMs = 1000;
        EditProject original;
        original.clips = {clip};
        original.media = {source};
        open(original, {});
        selectClip(0);
        createPreviewProxy();
        const auto proxy = proxyMedia(source, true);
        if (proxy == source || !QFileInfo(proxy).isFile() || project != original
            || proxyMedia(source, false) != source) return false;
        const int quality = previewSettings.longEdge;
        previewSettings.longEdge = -2;
        if (proxyMedia(source, true) != source) return false;
        previewSettings.longEdge = quality;
        if (proxyMedia(source, true) != proxy) return false;
        QFile truncated(proxy);
        if (!truncated.open(QIODevice::WriteOnly) || truncated.write("broken") != 6) return false;
        truncated.close();
        if (proxyMedia(source, true) != source || previewProxies.contains(source)) return false;
        usePreviewProxies->setChecked(false);
        if (proxyMedia(source, true) != source) return false;
        previewProxies.clear();
        autoProxies->setChecked(true);
        gpuProxies->setChecked(true);
        scanProxy();
        QEventLoop wait;
        connect(&proxyTask, &QFutureWatcher<QString>::finished, &wait, &QEventLoop::quit);
        QTimer::singleShot(15000, &wait, &QEventLoop::quit);
        if (!proxyCandidate.isEmpty()) wait.exec();
        const auto automatic = proxyMedia(source, true);
        const auto format = readSourceFormat({automatic}, cazyStorageConfig());
        if (automatic == source || format.size != QSize(960, 540) || qAbs(format.fps - 90) > 1
            || project != original || proxyMedia(source, false) != source) return false;
        autoProxies->setChecked(false);
        // 100-nit patches must be converted, not merely relabeled as SDR.
        // Exercise both manual software and automatic GPU/fallback paths.
        for (const bool hlg : {false, true}) {
            const auto file = scratch.filePath(hlg ? "hlg.mkv" : "pq.mkv");
            const QString trc = hlg ? "arib-std-b67" : "smpte2084";
            const QString range = hlg ? "pc" : "tv";
            fixture.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-f", "lavfi", "-i",
                QString("nullsrc=s=320x192:r=90:d=0.2,format=yuv420p10le,geq=lum=%1:cb=512:cr=512").arg(hlg ? 644 : 509),
                "-vf", QString("setparams=range=%1:colorspace=bt2020nc:color_primaries=bt2020:color_trc=%2").arg(range, trc),
                "-c:v", "ffv1", "-level", "3", "-color_range", range, "-colorspace", "bt2020nc",
                "-color_primaries", "bt2020", "-color_trc", trc, file});
            if (!fixture.waitForFinished(10000) || fixture.exitCode()
                || readSourceFormat({file}, cazyStorageConfig()).displayFilter.isEmpty()) return false;
            auto tagged = original;
            tagged.clips[0].path = file;
            tagged.clips[0].endMs = tagged.clips[0].sourceDurationMs = 200;
            tagged.media = {file};
            open(tagged, {});
            selectClip(0);
            if (hlg) {
                autoProxies->setChecked(true);
                scanProxy();
                QEventLoop pendingProxy;
                connect(&proxyTask, &QFutureWatcher<QString>::finished, &pendingProxy, &QEventLoop::quit);
                QTimer::singleShot(12000, &pendingProxy, &QEventLoop::quit);
                if (!proxyCandidate.isEmpty()) pendingProxy.exec();
                autoProxies->setChecked(false);
            } else createPreviewProxy();
            const auto result = proxyMedia(file, true);
            const auto converted = readSourceFormat({result}, cazyStorageConfig());
            if (result == file || project != tagged || proxyMedia(file, false) != file
                || !converted.displayFilter.isEmpty() || !converted.displayError.isEmpty()
                || converted.size != QSize(320, 192) || qAbs(converted.fps - 90) > 1) return false;
            fixture.start(VideoExport::ffprobeExecutable(), {"-v", "error", "-select_streams", "v:0",
                "-show_entries", "stream=color_transfer,color_primaries,color_space,color_range", "-of", "default", result});
            if (!fixture.waitForFinished(5000) || fixture.exitCode()) return false;
            const auto tags = fixture.readAllStandardOutput();
            if (!tags.contains("color_transfer=bt709") || !tags.contains("color_primaries=bt709")
                || !tags.contains("color_space=bt709") || !tags.contains("color_range=tv")) return false;
            fixture.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-i", result, "-vf", "extractplanes=y",
                "-fps_mode", "passthrough", "-f", "rawvideo", "-"});
            if (!fixture.waitForFinished(6000) || fixture.exitCode()) return false;
            const auto raw = fixture.readAllStandardOutput();
            if (raw.size() != 320 * 192 * 18) return false;
            for (int i = 0; i < 18; ++i)
                if (qAbs(int(uchar(raw.at((i * 192 + 96) * 320 + 160))) - 199) > 4) return false;
        }
        open(original, {});
        directSizes.insert(source, {PreviewFileStamp::read(QFileInfo(source)), QSize(1024, 576)});
        QFile changed(source);
        if (!changed.open(QIODevice::Append) || changed.write("x") != 1) return false;
        changed.close();
        if (proxyMedia(source, true) != source || !directPreview(false) || directSizes.contains(source))
            return false;
        auto* pending = pendingDirectProbes.value(source);
        if (!pending) return false;
        // Switching projects must retire even a probe that has finished on
        // its worker thread but has not yet delivered the size to the UI.
        QEventLoop delivery;
        bool completed = false;
        connect(pending, &QFutureWatcher<SourceFormat>::finished, &delivery, [&] {
            completed = true;
            delivery.quit();
        });
        open({}, {});
        QTimer::singleShot(6000, &delivery, &QEventLoop::quit);
        delivery.exec();
        if (!completed || !directSizes.isEmpty() || !pendingDirectProbes.isEmpty()) return false;

        // A manual range is independent of playback proxies. Replace its
        // source in place, then damage the replacement pre-render itself.
        original.canvas = {320, 180, 30};
        original.clips[0].creativeEffects = {{"style.negative", 0}};
        open(original, {});
        selectClip(0);
        stopPlayback();
        playhead = 600; // Do not hold the file open in a media player.
        copilotContext.rangeStartMs = 0;
        copilotContext.rangeEndMs = 200;
        const auto makeRange = [this]() -> QString {
            QEventLoop pendingRange;
            connect(&manualRenderer, &VideoExport::finished, &pendingRange, &QEventLoop::quit);
            prerenderSelection();
            if (manualRenderer.isRunning()) {
                QTimer::singleShot(12000, &pendingRange, &QEventLoop::quit);
                pendingRange.exec();
            }
            return !manualRenderer.isRunning() && manualPreviews.size() == 1 ? manualPreviews.first().path : QString{};
        };
        const auto first = makeRange();
        if (first.isEmpty() || !changed.open(QIODevice::ReadWrite)
            || !changed.setFileTime(QDateTime::currentDateTime().addSecs(-180), QFileDevice::FileModificationTime))
            return false;
        changed.close();
        const auto second = makeRange();
        if (second.isEmpty() || first == second || !QFile::resize(second, 8)) return false;
        playhead = 0;
        return !useManualPreview(false, 1000) && manualPreviews.isEmpty();
    }

    bool verifyTransformGraph()
    {
        EditClip title;
        title.title = "Graph test";
        title.endMs = 1500;
        title.keyframes = {{0, title.transform}, {1000, title.transform}};
        EditProject fixture;
        fixture.clips = {title};
        open(fixture, {});
        selectClip(0);
        bool dragged = false;
        QTimer::singleShot(0, this, [&dragged] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* table = dialog->findChild<QTableWidget*>();
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            if (!table || !buttons) {
                dialog->reject();
                return;
            }
            auto* graph = static_cast<TransformGraphView*>(dialog->findChild<QGraphicsView*>("transformCurveEditor"));
            if (!graph || !graph->pick || !graph->drag) { dialog->reject(); return; }
            auto* property = dialog->findChild<QComboBox*>();
            if (!property) { dialog->reject(); return; }
            property->setCurrentIndex(2);
            const QPointF point(440, 130 * (4. - 1.) / 3.95);
            const auto row = graph->pick(point);
            if (row != 1) { dialog->reject(); return; }
            graph->drag(row, QPointF(440, 130 * (4. - 2.5) / 3.95));
            dragged = qAbs(table->item(1, 3)->text().toDouble() - 2.5) < .000001;
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        editTransformGraph();
        if (!dragged || qAbs(transformAt(project.clips.front(), 500).scale - 1.75) > .000001)
            return false;
        history.undo();
        return project == fixture;
    }

    bool verifyCompositionProject()
    {
        const auto original=project;
        QTimer::singleShot(50,this,[this]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* stack=dialog->findChild<QListWidget*>("compositionLayers");
            auto* create=dialog->findChild<QPushButton*>("createCompositionMask");
            auto* canvas=dialog->findChild<QLabel*>("compositionCanvas");
            auto* button=dialog->findChild<QPushButton*>("saveComposition");
            if (!stack||!create||!canvas||!button) {dialog->reject();return;}
            stack->setCurrentRow(1);
            create->click();
            QApplication::processEvents();
            const auto pixmap=canvas->pixmap();
            const QPointF start((canvas->width()-pixmap.width())/2.+612.*pixmap.width()/1280.,
                (canvas->height()-pixmap.height())/2.+332.*pixmap.height()/720.);
            const QPointF end=start+QPointF(15,0);
            QMouseEvent press(QEvent::MouseButtonPress,start,canvas->mapToGlobal(start.toPoint()),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QMouseEvent move(QEvent::MouseMove,end,canvas->mapToGlobal(end.toPoint()),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
            QMouseEvent release(QEvent::MouseButtonRelease,end,canvas->mapToGlobal(end.toPoint()),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(canvas,&press);QApplication::sendEvent(canvas,&move);QApplication::sendEvent(canvas,&release);
            if (button) button->click(); else dialog->reject();
        });
        auto* action=findChild<QAction*>("compositionWorkspace");
        if(!action)return false;
        action->trigger();
        if(project.composition.isEmpty()||project==original)return false;
        const auto ring=project.composition.value("layers").toArray().at(1).toObject();
        if(ring.value("maskKeys").toArray().isEmpty())return false;
        const auto sample=Composition::samplePath(project.composition,"ring",0,true);
        if(!sample||qAbs(sample->points[0].x()+140)<1e-3)return false;
        QTemporaryDir fixture;
        QString error;
        const auto path=fixture.filePath("composition.cazyai");
        EditProject reopened;
        const auto saved=project;
        if(!project.save(path,error)||!EditProject::load(path,reopened,error)||reopened!=project)return false;
        history.undo();
        if(project!=original)return false;
        history.redo();
        return project==saved;
    }

    bool verifyEasingCurves()
    {
        EditClip clip;
        clip.title = "Ease test";
        clip.endMs = 1000;
        ClipTransform end;
        end.scale = 3;
        clip.keyframes = {{0, {}, {0,1}}, {1000, end}};
        if (qAbs(transformAt(clip,250).scale - 1.3125) > 1e-8) return false;
        auto trimmed = clip;
        trimClip(trimmed, 200, 850, 0);
        for (qint64 t = 0; t <= 650; t+=25)
            if (qAbs(transformAt(trimmed,t).scale - transformAt(clip,t+200).scale)>1e-8) return false;
        EditProject eased;
        eased.clips = {clip};
        QTemporaryDir dir;
        QString error;
        const auto path = dir.filePath("ease.cazyai");
        EditProject reopened;
        return eased.save(path,error) && EditProject::load(path,reopened,error) && reopened == eased;
    }

    bool verifySlide()
    {
        QTemporaryDir scratch;
        if (!scratch.isValid()) return false;
        EditClip left;
        left.path = scratch.filePath("left.mp4");
        left.startMs = 1000;
        left.endMs = 3000;
        left.sourceDurationMs = 5000;
        auto middle = left;
        middle.timelineStartMs = 2000;
        auto right = middle;
        right.timelineStartMs = 4000;
        EditProject fixture;
        fixture.clips = {left, middle, right};
        open(fixture, {});
        selectClip(1);
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            dialog->setIntValue(15);
            dialog->accept();
        });
        slideClip();
        const auto offset = qRound64(15000.0 / fixture.canvas.fps);
        if (project.clips[0].timelineEndMs() != 2000 + offset
            || project.clips[1].timelineStartMs != 2000 + offset
            || project.clips[1].startMs != middle.startMs || project.clips[1].endMs != middle.endMs
            || project.clips[2].timelineStartMs != 4000 + offset || project.clips[2].timelineEndMs() != 6000)
            return false;
        history.undo();
        if (project != fixture) return false;
        selectClip(1);
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            dialog->setIntValue(-15);
            dialog->accept();
        });
        rippleTrimEnd();
        if (project.clips[0] != left || project.clips[1].timelineEndMs() != 4000 - offset
            || project.clips[2].timelineStartMs != 4000 - offset || project.clips[2].startMs != right.startMs)
            return false;
        history.undo();
        return project == fixture;
    }

    bool verifySlip()
    {
        QTemporaryDir scratch;
        if (!scratch.isValid()) return false;
        EditClip video;
        video.path = scratch.filePath("source.mp4");
        video.startMs = 1000;
        video.endMs = 3000;
        video.sourceDurationMs = 6000;
        video.timelineStartMs = 500;
        video.audioLink = QUuid::createUuid().toString(QUuid::Id128);
        auto audio = video;
        audio.track = -1;
        EditProject fixture;
        fixture.audioTracks = 1;
        fixture.media = {video.path};
        fixture.clips = {video, audio};
        open(fixture, {});
        selectClip(0);
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            dialog->setIntValue(15);
            dialog->accept();
        });
        slipClipSource();
        const auto shift = qRound64(15000.0 / fixture.canvas.fps);
        for (const auto& clip : project.clips)
            if (clip.startMs != 1000 + shift || clip.endMs != 3000 + shift || clip.timelineStartMs != 500)
                return false;
        history.undo();
        return project == fixture;
    }

    bool verifyTitleTiming()
    {
        EditClip title;
        title.title = "Original";
        title.endMs = 1000;
        title.timelineStartMs = 500;
        const EditProject before = [&] {
            auto fixture = project;
            fixture.clips = {title};
            return fixture;
        }();
        open(before, {});
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* table = dialog->findChild<QTableWidget*>();
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            if (!table || !buttons) {
                dialog->reject();
                return;
            }
            table->item(0, 0)->setText("Corrected");
            table->item(0, 1)->setText("750");
            table->item(0, 2)->setText("1400");
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        editTitleTiming();
        if (project.clips.size() != 1) return false;
        const auto& edited = project.clips.front();
        if (edited.title != "Corrected" || edited.timelineStartMs != 750 || edited.timelineEndMs() != 1400)
            return false;
        history.undo();
        return project == before;
    }

    bool verifyInspectorDraft(const QDir& scratch)
    {
        QString error;
        const auto fail = [&](const char* check) {
            qWarning() << "Inspector draft" << check << error;
            return false;
        };
        auto* text = inspector->findChild<QLineEdit*>("titleText");
        auto* color = inspector->findChild<QLineEdit*>("titleColor");
        auto* scale = inspector->findChild<QDoubleSpinBox*>("clipScale");
        auto* out = inspector->findChild<QDoubleSpinBox*>("sourceOut");
        auto* speed = inspector->findChild<QDoubleSpinBox*>("clipSpeed");
        auto* add = inspector->findChild<QPushButton*>("addTransformKeyframe");
        auto* revert = inspector->findChild<QPushButton*>("revertClipSettings");
        auto* apply = inspector->findChild<QPushButton*>("applyClipSettings");
        const auto action = [this](const QString& id) -> QAction* {
            for (const auto& binding : shortcutBindings)
                if (binding.id == id) return binding.action;
            return nullptr;
        };
        auto* undo = action("edit.undo");
        auto* redo = action("edit.redo");
        if (!text || !color || !scale || !out || !speed || !add || !apply || !revert || !undo || !redo)
            return fail("missing controls");
        const auto file = scratch.filePath("inspector.cazyai");
        EditProject baseline, disk;
        EditClip first;
        first.title = "First";
        first.titleColor = "#ff0000";
        first.endMs = 1200;
        auto second = first;
        second.title = "Second";
        second.timelineStartMs = 1200;
        baseline.canvas = {320, 180, 30};
        baseline.clips = {first, second};
        if (!baseline.save(file, error)) return fail("fixture");
        open(baseline, file);
        selectClip(0);
        if (hasUnsavedChanges() || revert->isEnabled()) return fail("untouched inspector");
        color->setText("#00ff00");
        add->click();
        writeRecovery();
        const auto backup = recoveryPath;
        if (!isWindowModified() || !revert->isEnabled() || history.count() || project != baseline
            || !EditProject::load(backup, disk, error) || disk.clips[0].titleColor != "#00ff00"
            || disk.clips[0].keyframes.size() != 1) return fail("recovery without committing");
        text->clear();
        apply->click();
        selectClip(1);
        selectAllClips();
        emit timeline->clipBoxSelectionRequested({});
        togglePlayback();
        writeRecovery();
        if (saveProject() || playback || selected != 0 || !multiSelection.isEmpty() || !text->text().isEmpty()
            || !inspector->hasDraft() || history.count() || project != baseline
            || !EditProject::load(backup, disk, error) || disk.clips[0].titleColor != "#00ff00"
            || !EditProject::load(file, disk, error) || disk != baseline) return fail("invalid draft retained");
        revert->click();
        if (hasUnsavedChanges() || text->text() != first.title || QFileInfo::exists(backup))
            return fail("revert to clean");
        selectAllClips();
        scale->setValue(140.);
        text->setText("Edited");
        writeRecovery();
        if (!EditProject::load(recoveryPath, disk, error) || disk.clips[1].transform.scale != 1.4)
            return fail("group recovery");
        selectClip(1);
        if (project != disk || history.count() != 1 || selected != 1 || !undo->isEnabled())
            return fail("apply before changing selection");
        undo->trigger();
        if (project != baseline || selected != 0 || multiSelection.size() != 2 || !redo->isEnabled())
            return fail("single undo");
        redo->trigger();
        if (project != disk || selected != 0 || text->text() != "Edited") return fail("redo");
        text->setText("Save this");
        if (undo->isEnabled() || redo->isEnabled()) return fail("protect draft from project history");
        QKeyEvent save(QEvent::KeyPress, Qt::Key_S, Qt::ControlModifier);
        QCoreApplication::sendEvent(text, &save);
        if (hasUnsavedChanges() || !EditProject::load(file, disk, error) || disk != project
            || disk.clips[0].title != "Save this" || history.count() != 2) return fail("save from focused editor");
        color->setText("#00ff00");
        togglePlayback();
        stopPlayback();
        if (project.clips[0].titleColor != "#00ff00" || inspector->hasDraft() || history.count() != 3)
            return fail("apply before playback");
        text->setText("Mix");
        setTimelineTrackGain(-1, .65);
        if (project.clips[0].title != "Mix" || history.count() != 5) return fail("mixer preserves edits");
        undo->trigger();
        if (project.clips[0].title != "Mix" || project.trackVolumes.contains(-1)) return fail("undo mixer only");
        text->setText("Previous draft");
        writeRecovery();
        text->setText("Latest applied edit");
        apply->click();
        text->clear();
        writeRecovery();
        if (!EditProject::load(recoveryPath, disk, error) || disk != project || !inspector->hasDraft())
            return fail("new committed edits survive incomplete input");
        revert->click();
        // A locally valid value can still fail the project-level timing check.
        second.timelineStartMs = EditProject::maxTimelineMs - second.durationMs();
        baseline.clips = {second};
        open(baseline, {});
        selectClip(0);
        out->setValue(2.);
        apply->click();
        if (finishInspectorEdit() || !inspector->hasDraft() || project != baseline || history.count())
            return fail("rejected timing edit retained");
        revert->click();
        speed->setValue(2.);
        apply->click();
        if (inspector->hasDraft() || project.clips[0].speed != 2. || history.count() != 1)
            return fail("explicit apply");
        first.sourceDurationMs = first.endMs;
        baseline.clips = {first};
        open(baseline, file);
        selectClip(0);
        out->setValue(2.);
        writeRecovery();
        if (!EditProject::load(recoveryPath, disk, error) || disk.clips[0].endMs != 2000
            || disk.clips[0].sourceDurationMs != 0) return fail("extend generated title");
        EditClip media;
        media.path = scratch.filePath("linked.mp4");
        media.audioLink = "same-source";
        media.endMs = 1000;
        media.sourceDurationMs = 2000;
        auto audio = media;
        audio.track = -1;
        audio.sourceDurationMs = 1500;
        baseline.media = {media.path};
        baseline.clips = {media, audio};
        open(baseline, file);
        selectClip(0);
        out->setValue(1.8);
        if (finishInspectorEdit() || project != baseline) return fail("short linked source");
        out->setValue(1.4);
        speed->setValue(.2);
        writeRecovery();
        if (!EditProject::load(recoveryPath, disk, error) || disk.clips[1].durationMs() != 7000
            || !finishInspectorEdit() || project != disk || history.count() != 1)
            return fail("linked trim and speed match recovery");
        return true;
    }

    bool verifyRecovery()
    {
        QTemporaryDir temp;
        if (!temp.isValid()) return false;
        recoveryPath = temp.filePath("recovery.cazyai");
        EditClip title;
        title.title = "Unsaved title";
        title.endMs = 1500;
        auto edited = project;
        edited.clips = {title};
        commit("Add title", edited, 0);
        writeRecovery();
        EditProject restored;
        QString error;
        if (!EditProject::load(recoveryPath, restored, error) || restored != edited)
            return false;
        const auto original = temp.filePath("original.cazyai");
        if (!project.save(original, error)) return false;
        open(std::move(restored), original);
        return !QFile::exists(temp.filePath("recovery.cazyai")) && QFile::exists(original);
    }

    bool verifyProjectSafety(const QDir& scratch)
    {
        QString error;
        const auto fail = [&](const char* check) {
            qWarning() << "Project safety" << check << error;
            return false;
        };
        for (const auto& suffix : QStringList{"cazyai", "cazyfx.json", "json", "mp4"}) {
            const auto base = scratch.filePath("save-" + suffix);
            for (const auto& name : QStringList{base, base + ".v2", base + "." + suffix.toUpper()}) {
                const auto target = name.endsWith(suffix.toUpper()) ? name : name + "." + suffix;
                QFile existing(target);
                if (!existing.open(QIODevice::WriteOnly) || existing.write("protected") != 9)
                    return fail("save target fixture");
                existing.close();
                QString asked;
                const auto denied = confirmedOutput(name, suffix, [&](const QString& candidate) {
                    asked = candidate;
                    return false;
                });
                if (!denied.isEmpty() || asked != target
                    || confirmedOutput(name, suffix, [](const QString&) { return true; }) != target)
                    return fail("confirm normalized destination");
            }
            const auto fresh = base + "-new";
            if (!confirmedOutput({}, suffix, [](const QString&) { return true; }).isEmpty()
                || confirmedOutput(fresh, suffix, [](const QString&) { return false; }) != fresh + "." + suffix)
                return fail("cancelled or fresh destination");
        }
        const auto file = scratch.filePath("original.cazyai");
        EditProject baseline, loaded;
        EditClip title;
        title.title = "Original";
        title.endMs = 1500;
        baseline.clips = {title};
        if (!baseline.save(file, error)) return fail("fixture");
        open(baseline, file);
        auto edited = baseline;
        edited.clips[0].title = "Revised";
        commit("Edit title", edited, 0);
        writeRecovery();
        const auto first = recoveryPath;
        if (!EditProject::load(first, loaded, error) || loaded != edited) return fail("autosave");
        history.undo();
        if (hasUnsavedChanges() || QFileInfo::exists(first)) return fail("undo to clean");
        history.redo();
        // Open reads the target before asking whether to save the current edits.
        if (!EditProject::load(file, loaded, error) || !saveProject()
            || !activateProjectFile(loaded, file, false, error) || project != edited || hasUnsavedChanges())
            return fail("save in open dialog");

        commit("Revert title", baseline, 0);
        writeRecovery();
        const auto destination = recoveryPath;
        if (!saveProjectTo(destination) || !EditProject::load(destination, loaded, error) || loaded != baseline)
            return fail("save as recovery path");
        commit("Edit again", edited, 0);
        writeRecovery();
        const auto replaced = recoveryPath;
        auto other = baseline;
        other.clips[0].title = "Foreign"; // Same length as Revised.
        if (!other.save(replaced, error)) return fail("external replacement");
        QFile foreign(replaced);
        if (!foreign.open(QIODevice::ReadWrite)
            || !foreign.setFileTime(recoveryModified, QFileDevice::FileModificationTime))
            return fail("external replacement date");
        foreign.close();
        if (QFileInfo(replaced).size() != recoveryBytes || QFileInfo(replaced).lastModified() != recoveryModified
            || ownsRecovery()) return fail("same-size, same-time external replacement");
        writeRecovery();
        const auto snapshot = recoveryPath;
        if (snapshot == replaced || !EditProject::load(replaced, loaded, error) || loaded != other
            || !EditProject::load(snapshot, loaded, error) || loaded != edited)
            return fail("isolate external replacement");
        if (!saveProjectTo(file, snapshot) || !activateProjectFile(loaded, snapshot, true, error)
            || !projectPath.isEmpty() || !hasUnsavedChanges() || !QFileInfo::exists(snapshot))
            return fail("recover a live autosave");
        writeRecovery();
        if (recoveryPath == snapshot || !ownsRecovery() || !saveProjectTo(file)
            || !QFileInfo::exists(snapshot)) return fail("recovered project save");

        setTimelineTrackGain(-2, .423);
        emit timeline->trackMuteRequested(-2);
        if (!saveProject() || !EditProject::load(file, loaded, error) || loaded != project)
            return fail("muted project save");
        open(loaded, file);
        deleteTimelineTrack(-1);
        if (project.mutedTrackGains.value(-1) != .423) return fail("renumber muted track");
        history.undo();
        emit timeline->trackMuteRequested(-2);
        if (project.trackVolumes.value(-2) != .423 || !project.mutedTrackGains.isEmpty())
            return fail("undo delete and unmute");
        history.undo();
        changeTracks(false, -1);
        if (!project.mutedTrackGains.isEmpty()) return fail("remove outer track");
        history.undo();
        if (project != loaded) return fail("restore muted track");

        auto invalid = loaded;
        invalid.directorHistory = {{"assistant", {}, {}}};
        EditProject preserved;
        if (invalid.save(file, error) || !EditProject::load(file, preserved, error) || preserved != loaded)
            return fail("invalid history overwrote good file");
        invalid = loaded;
        invalid.mutedTrackGains.insert(-1, .8);
        if (invalid.save(file, error)) return fail("gain on an audible track");
        QFile legacy(scratch.filePath("legacy.cazyai"));
        if (!legacy.open(QIODevice::WriteOnly)) return fail("legacy fixture");
        legacy.write(R"({"format":"cazy-ai","schema":2,"media":[],"clips":[],"canvas":{"width":320,"height":180,"fps":0,"mode":0,"blur":0,"brightness":100}})");
        legacy.close();
        if (EditProject::load(legacy.fileName(), preserved, error) || preserved != loaded)
            return fail("invalid legacy canvas");

        // Missing defaults are legal. Wrong types must not be flattened into
        // a plausible clean project or modify the caller's current project.
        const auto guardedPath = scratch.filePath(QString::fromUtf8(u8"تحرير 画面.cazyai"));
        ProjectFileGuard version;
        if (!baseline.save(guardedPath, error, &version) || !version.matches(guardedPath)
            || !edited.save(guardedPath, error, &version) || !version.matches(guardedPath)
            || !other.save(guardedPath, error) || baseline.save(guardedPath, error, &version)
            || !version.conflict || !EditProject::load(guardedPath, preserved, error) || preserved != other)
            return fail("external edits survive save");
        if (!activateProjectFile(edited, guardedPath, false, error) || project != other
            || hasUnsavedChanges() || !projectFileGuard.matches(guardedPath))
            return fail("stale selection after modal dialog");
        QByteArray document;
        if (!ProjectFileGuard::read(guardedPath, document, error)) return fail("read guarded fixture");
        const auto source = QJsonDocument::fromJson(document).object();
        for (const auto* key : {"masterVolume", "media", "speed", "volume", "keyframes", "transform", "titleSize"}) {
            auto malformed = source;
            auto clip = source.value("clips").toArray().first().toObject();
            if (QLatin1StringView(key) == "masterVolume") malformed[key] = "invalid";
            else if (QLatin1StringView(key) == "media") malformed[key] = QJsonArray{3};
            else {
                clip[key] = "invalid";
                malformed["clips"] = QJsonArray{clip};
            }
            if (!ProjectFileGuard::publish(guardedPath, QJsonDocument(malformed).toJson(), error, nullptr)
                || EditProject::load(guardedPath, preserved, error) || preserved != other)
                return fail("malformed optional setting");
        }
        auto old = QJsonObject{{"format", "cazy-ai"}, {"schema", 2}, {"media", QJsonArray{}},
            {"clips", QJsonArray{QJsonObject{{"path", "offline.mp4"}, {"inMs", 0}, {"outMs", 200}}}}};
        if (!ProjectFileGuard::publish(guardedPath, QJsonDocument(old).toJson(), error, nullptr)
            || !EditProject::load(guardedPath, preserved, error) || preserved.clips.size() != 1
            || preserved.clips.first().speed != 1 || preserved.clips.first().volume != 1)
            return fail("omitted legacy defaults");

        // One missing file can be used in separate retimed edits and as
        // detached audio. Check the source limits of every affected stream.
        EditClip intro;
        intro.path = "missing.mp4";
        intro.endMs = 400;
        intro.sourceDurationMs = 3000;
        auto later = intro;
        later.startMs = 800;
        later.endMs = 1200;
        later.speed = .2;
        auto soundtrack = intro;
        soundtrack.track = -1;
        soundtrack.endMs = 1000;
        RelinkUse use;
        for (const auto& sampleClip : {later, intro, soundtrack}) use.include(sampleClip);
        if (use.videoEnd != 1200 || use.audioEnd != 1000) return fail("source out points");
        QJsonObject picture{{"codec_type", "video"}, {"duration", "0.400000"}};
        QJsonObject sound{{"codec_type", "audio"}, {"duration", "2.000000"}};
        const QJsonObject container{{"duration", "2.000000"}, {"format_name", "mov,mp4"}};
        const auto review = [&] {
            return reviewRelink(use, false, false, {{"streams", QJsonArray{picture, sound}}, {"format", container}});
        };
        if (review().warning.isEmpty()) return fail("short video hidden by longer audio");
        const auto unmodified = later;
        review().apply(later, "short.mp4");
        if (later.startMs != unmodified.startMs || later.endMs != unmodified.endMs
            || later.speed != unmodified.speed || later.sourceDurationMs != later.endMs)
            return fail("intentional short replacement changed the edit");
        picture.remove("duration");
        if (review().warning.isEmpty()) return fail("unverified mixed stream");
        picture.insert("tags", QJsonObject{{"DURATION", "00:00:01.250000000"}});
        const auto valid = review();
        if (!valid.error.isEmpty() || !valid.warning.isEmpty()) return fail("valid replacement");
        valid.apply(later, "new.mkv");
        valid.apply(soundtrack, "new.mkv");
        if (later.sourceDurationMs != 1250 || soundtrack.sourceDurationMs != 2000)
            return fail("stream-specific replacement limits");
        picture.insert("disposition", QJsonObject{{"attached_pic", 1}});
        if (review().error.isEmpty()) return fail("audio artwork treated as a video");
        const QJsonObject image{{"format", QJsonObject{{"format_name", "png_pipe"}}},
            {"streams", QJsonArray{QJsonObject{{"codec_type", "video"}}}}};
        const auto still = reviewRelink({1200, 0}, true, true, image);
        if (!still.error.isEmpty() || !still.warning.isEmpty() || reviewRelink(use, true, true, image).error.isEmpty()
            || reviewRelink({1200, 0}, false, true, image).error.isEmpty() || reviewRelink(use, false, false, {}).error.isEmpty())
            return fail("still or invalid replacement");
        still.apply(intro, "new.png");
        if (intro.sourceDurationMs || intro.endMs != 400) return fail("still image limits");

        // Build a valid project whose compact form lands exactly on the
        // existing size limit. Use ASCII so each extra character adds a byte.
        constexpr qint64 limit = 16 * 1024 * 1024;
        const auto largeFile = scratch.filePath("large.cazyai");
        EditProject large;
        for (int i = 0; i < 3900; ++i) {
            EditClip caption;
            caption.title = "x";
            caption.endMs = 100;
            caption.timelineStartMs = i * 100;
            large.clips.append(caption);
        }
        if (!large.save(largeFile, error)) return fail("initial caption project");
        QFile captionFile(largeFile);
        if (!captionFile.open(QIODevice::ReadOnly)) return fail("read caption project");
        const auto compact = QJsonDocument::fromJson(captionFile.readAll()).toJson(QJsonDocument::Compact).size();
        if (compact <= 0 || compact >= captionFile.size() || compact >= limit) return fail("normal project formatting");
        captionFile.close();
        auto remaining = limit - compact;
        for (auto& caption : large.clips) {
            const auto extra = qMin<qint64>(4095, remaining);
            caption.title += QString(extra, 'x');
            remaining -= extra;
        }
        if (remaining != 0 || large.clips.last().title.size() >= 4096) return fail("caption fixture size");
        open({}, {});
        commit("Many captions", large, 0);
        writeRecovery();
        const auto copy = recoveryPath;
        if (!ownsRecovery() || QFileInfo(copy).size() != limit
            || !EditProject::load(copy, loaded, error) || loaded != large)
            return fail("compact recovery at limit");
        auto excess = large;
        excess.clips.last().title += 'x';
        commit("One byte too large", excess, 0);
        writeRecovery();
        if (!ownsRecovery() || recoveryPath != copy
            || !EditProject::load(copy, loaded, error) || loaded != large)
            return fail("oversized recovery preserved previous snapshot");
        history.undo();
        if (!saveProjectTo(largeFile) || QFileInfo(largeFile).size() != limit
            || excess.save(largeFile, error) || !error.contains("16 MB")
            || !EditProject::load(largeFile, loaded, error) || loaded != large
            || !loaded.save(largeFile, error) || QFileInfo(largeFile).size() != limit)
            return fail("compact save, overwrite guard and round trip");
        if (!captionFile.open(QIODevice::Append) || captionFile.write(" ") != 1) return fail("oversized input fixture");
        captionFile.close();
        preserved = baseline;
        if (EditProject::load(largeFile, preserved, error) || !error.contains("16 MB") || preserved != baseline)
            return fail("oversized input guard");
        return true;
    }

    bool verifyTimelineTools()
    {
        EditClip first;
        first.title = "First event";
        first.timelineStartMs = 1000;
        first.endMs = 4000;
        EditClip second = first;
        second.title = "Second event";
        second.timelineStartMs = 5000;
        EditProject fixture;
        fixture.videoTracks = fixture.audioTracks = 1;
        fixture.clips = {first, second};
        open(fixture, {});
        show();
        QApplication::processEvents();
        timeline->setZoomPercent(0);
        timeline->setSnapping(false);
        auto* surface = timeline->viewport();
        const auto scale = qMin(.8, qMax(1, surface->width() - 144 - 15) / 9000.);
        const auto point = [scale](qint64 ms, double y) { return QPointF(144 + ms * scale, y); };
        const auto dispatch = [surface](QEvent::Type type, QPointF position, Qt::MouseButton button,
                                       Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            QMouseEvent event(type, position, surface->mapToGlobal(position.toPoint()), button, buttons, modifiers);
            QCoreApplication::sendEvent(surface, &event);
        };
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            dispatch(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, modifiers);
            dispatch(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, modifiers);
            dispatch(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, modifiers);
        };
        const auto check = [](bool ok, const char* stage) {
            if (!ok) qWarning() << "Timeline tools regression:" << stage;
            return ok;
        };
        drag(point(8800, 100), point(2500, 48));
        if (!check(multiSelection == QSet<int>{0, 1} && project == fixture, "box selection")) return false;
        drag(point(3000, 55), point(4000, 55));
        if (!check(qAbs(project.clips.at(0).timelineStartMs - 2000) <= qCeil(1 / scale)
                && project.clips.at(1).timelineStartMs - project.clips.at(0).timelineStartMs == 4000,
                "group move after box selection")) return false;
        history.undo();
        if (!check(project == fixture, "group undo")) return false;
        selectClip(0);
        drag(point(8800, 100), point(5500, 48), Qt::ControlModifier);
        if (!check(multiSelection == QSet<int>{0, 1}, "additive box selection")) return false;
        dispatch(QEvent::MouseButtonPress, point(500, 100), Qt::LeftButton, Qt::LeftButton);
        dispatch(QEvent::MouseMove, point(2500, 48), Qt::NoButton, Qt::LeftButton);
        QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(timeline, &cancel);
        dispatch(QEvent::MouseButtonRelease, point(2500, 48), Qt::LeftButton, Qt::NoButton);
        if (!check(multiSelection == QSet<int>{0, 1} && project == fixture, "cancel selection")) return false;
        selectClip(0);
        drag(point(1000, 40) + QPointF(5, 0), point(2000, 40));
        if (!check(qAbs(project.clips.at(0).fadeInMs - 1000) <= 34 && project.clips.at(1) == second,
                "fade in handle")) return false;
        history.undo();
        if (!check(project == fixture, "fade undo")) return false;
        history.redo();
        drag(point(5000, 40) - QPointF(6, 0), point(4000, 40));
        if (!check(qAbs(project.clips.at(0).fadeOutMs - 1000) <= 34, "fade out handle")) return false;
        const auto faded = project;
        dispatch(QEvent::MouseButtonPress, point(2000, 40), Qt::LeftButton, Qt::LeftButton);
        dispatch(QEvent::MouseMove, point(3500, 40), Qt::NoButton, Qt::LeftButton);
        QCoreApplication::sendEvent(timeline, &cancel);
        dispatch(QEvent::MouseButtonRelease, point(3500, 40), Qt::LeftButton, Qt::NoButton);
        if (!check(project == faded, "cancel fade")) return false;

        QTemporaryDir scratch;
        auto video = first;
        video.title.clear();
        video.path = scratch.filePath("linked.mp4");
        QFile media(video.path);
        if (!media.open(QIODevice::WriteOnly)) return false;
        media.close();
        video.sourceDurationMs = 4000;
        video.audioLink = QUuid::createUuid().toString(QUuid::Id128);
        auto audio = video;
        audio.track = -1;
        fixture.media = {video.path};
        fixture.clips = {video, audio};
        open(fixture, {});
        timeline->clipFadeRequested(0, true, 600);
        if (!check(project.clips.at(0).fadeInMs == 600 && project.clips.at(1).audioFadeInMs == 600,
                "linked audio/video fades")) return false;
        auto saved = project;
        QString error;
        EditProject loaded;
        if (!saved.save(scratch.filePath("fades.cazyai"), error)
            || !EditProject::load(scratch.filePath("fades.cazyai"), loaded, error) || loaded != saved) return false;
        history.undo();
        if (!check(project == fixture, "linked fade undo")) return false;

        auto active = first;
        active.timelineStartMs = 0;
        active.endMs = 100;
        auto future = active;
        future.timelineStartMs = 500;
        auto tail = active;
        tail.timelineStartMs = 2900;
        fixture.media.clear();
        fixture.clips = {future, active, tail};
        open(fixture, {});
        playhead = 0;
        pausedQuality = -3;
        pausedFps = -1;
        auto end = fixture.durationMs();
        if (!check(!livePreview(true, end) && end == fixture.durationMs(), "render across word boundaries")) return false;
        return true;
    }

    bool verifyTimelineIntegrity(const QDir& scratch);
    bool verifyHighlights(const QDir& scratch);
    int verifyFightStudio(const QDir& scratch);
    bool verifyUpdateSafety(const QDir& scratch);
    bool verifyRippleShortcuts();
    bool verifyQualityTest(const QDir& scratch);
    bool verifyFinishing(const QDir& scratch);
    bool verifyResponsiveEditing(const QString& folder);
    bool verifyPlaybackReview(const QDir& root);
    bool verifyStreamReview(const QDir& root);

    bool pausedPictureMatches(const QString& media, int second, bool mirror) const
    {
        const auto still = monitor->scopeSample();
        if (still.isNull() || playback || monitor->transport()->isPlaying()) return false;
        QProcess decode;
        const QString filter = (mirror ? QString("hflip,") : QString{}) + "scale=64:36:flags=area";
        decode.start(VideoExport::ffmpegExecutable(), {"-nostdin", "-v", "error", "-ss", QString::number(second),
            "-i", media, "-an", "-vf", filter, "-frames:v", "1", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"});
        if (!decode.waitForFinished(8000) || decode.exitCode() != 0) return false;
        const auto raw = decode.readAllStandardOutput();
        if (raw.size() != 64 * 36 * 3) return false;
        const auto thumb = still.scaled(64, 36, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
            .convertToFormat(QImage::Format_RGB888);
        int error = 0;
        for (int i = 0; i < raw.size(); ++i) error += qAbs(int(thumb.constBits()[i]) - int(uchar(raw[i])));
        std::fprintf(stderr, "Parked picture mean RGB error %.3f/255\n", double(error) / raw.size());
        return double(error) / raw.size() < 16.;
    }

    bool verifyDirectPlayback(const QString& path)
    {
        EditClip clip;
        clip.path = path;
        clip.endMs = clip.sourceDurationMs = 48683;
        EditProject fixture;
        fixture.canvas = {2560, 1440, 120};
        auto second = clip;
        clip.endMs = 6000;
        second.startMs = second.timelineStartMs = clip.endMs;
        fixture.clips = {clip, second};
        open(fixture, {});
        show();
        auto* player = monitor->transport();
        QEventLoop wait;
        QElapsedTimer elapsed;
        qint64 startup = -1;
        connect(player->videoSink(), &QVideoSink::videoFrameChanged, &wait, [&](const QVideoFrame& frame) {
            if (frame.isValid() && player->source() == QUrl::fromLocalFile(path) && startup < 0) {
                startup = elapsed.elapsed();
                wait.quit();
            }
        });
        elapsed.start();
        togglePlayback();
        QTimer::singleShot(5000, &wait, &QEventLoop::quit);
        wait.exec();
        if (startup < 0)
            return false;
        QEventLoop seekWait;
        bool positioned = false;
        connect(&paused, &PausedTimeline::picture, &seekWait, [&](const QImage& image, qint64 at, bool pending) {
            if (at == 7000 && !pending && !image.isNull()) {
                positioned = true;
                seekWait.quit();
            }
        });
        elapsed.restart();
        seek(7000);
        QTimer::singleShot(2000, &seekWait, &QEventLoop::quit);
        if (!positioned) seekWait.exec();
        std::fprintf(stderr, "Parked after direct playback in %lld ms\n", elapsed.elapsed());
        positioned = positioned && pausedPictureMatches(path, 7, false);
        std::fprintf(stderr, "Direct timeline first frame: %lld ms, seek verified: %d\n",
            static_cast<long long>(startup), int(positioned));
        return startup < 1000 && positioned && !player->isPlaying();
    }

    bool verifyLiveGameplay(const QString& gameplay, const QString& music, int edge)
    {
        EditProject fixture;
        fixture.canvas = {1920, 1080, 60};
        if (edge > 0) {
            previewSettings.longEdge = edge;
            pausedQuality = -3;
            refreshPreviewQualityControls();
        }
        EditClip first;
        first.path = gameplay;
        first.sourceDurationMs = 48683;
        first.startMs = 12000;
        first.endMs = 33000;
        auto second = first;
        second.startMs = 1000;
        second.endMs = 22000;
        second.timelineStartMs = 21000;
        second.creativeEffects.append({"style.mirror", 0});
        auto third = first;
        third.startMs = 22000;
        third.endMs = 42000;
        third.timelineStartMs = 42000;
        auto overlay = second;
        overlay.track = 1;
        overlay.timelineStartMs = 35000;
        overlay.endMs = 5000;
        overlay.transform.scale = 0.5;
        overlay.transform.opacity = 0.6;
        overlay.volume = 0;
        EditClip sound;
        sound.track = -1;
        sound.path = music;
        sound.volume = 0.5;
        sound.endMs = sound.sourceDurationMs = 62000;
        fixture.clips = {first, second, third, overlay, sound};
        setAttribute(Qt::WA_ShowWithoutActivating);
        resize(1640, 935);
        for (auto* screen : QGuiApplication::screens()) {
            if (screen == QGuiApplication::primaryScreen()) continue;
            move(screen->availableGeometry().center() - rect().center());
            break;
        }
        open(fixture, {});
        show();
        QApplication::processEvents();
        QElapsedTimer time;
        time.start();
        togglePlayback();
        if (!live)
            return false;
        live->measure = true;
        qint64 firstVideo = -1, firstAudio = -1, lastVideo = 0, lastAudio = 0;
        qint64 videoGap = 0, audioGap = 0, videoError = 0, audioError = 0;
        QEventLoop wait;
        connect(live, &LiveTimeline::delivered, &wait, [&](bool video, qint64 pts, qint64 now) {
            const auto wall = time.elapsed();
            auto& first = video ? firstVideo : firstAudio;
            auto& last = video ? lastVideo : lastAudio;
            auto& gap = video ? videoGap : audioGap;
            auto& error = video ? videoError : audioError;
            if (first < 0) first = wall;
            else {
                if (wall - last >= 130)
                    std::fprintf(stderr, "%s gap %lld ms at %lld (clock %lld)\n", video ? "Video" : "Audio",
                        wall - last, pts, now);
                gap = qMax(gap, wall - last);
            }
            last = wall;
            error = qMax(error, qAbs(pts - now));
        });
        connect(live, &LiveTimeline::ended, &wait, &QEventLoop::quit);
        connect(live, &LiveTimeline::failed, &wait, &QEventLoop::quit);
        auto* gl = qobject_cast<QOpenGLWidget*>(live->viewport());
        if (!gl) return false;
        int samples = 0;
        bool visibleColors = true;
        QImage previous;
        // QGraphicsView owns the viewport paint event. A later grabFramebuffer
        // can repaint an empty widget. Inspect the composed pixels before the
        // swap instead, without reading any windows on top of the application.
        connect(gl, &QOpenGLWidget::aboutToCompose, &wait, [&] {
            if (samples >= 3 || time.elapsed() < 2000 + samples*600 || !gl->isValid()) return;
            ++samples;
            auto* old = QOpenGLContext::currentContext();
            auto* surface = old ? old->surface() : nullptr;
            gl->makeCurrent();
            QImage field(gl->size() * gl->devicePixelRatioF(), QImage::Format_RGBA8888);
            gl->context()->functions()->glReadPixels(0, 0, field.width(), field.height(), GL_RGBA,
                GL_UNSIGNED_BYTE, field.bits());
            gl->doneCurrent();
            if (old && surface) old->makeCurrent(surface);
            const auto size = QSize(1920, 1080).scaled(field.size(), Qt::KeepAspectRatio);
            QRect bounds({}, size);
            bounds.moveCenter(field.rect().center());
            const auto image = field.copy(bounds).scaled(32, 18);
            QSet<QRgb> colors, farCorner;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x) {
                    colors.insert(image.pixel(x, y));
                    if (x >= 24 && y < 8) farCorner.insert(image.pixel(x, y));
                }
            visibleColors &= live->isVisible() && monitor->showingLive() && colors.size() > 20
                && farCorner.size() > 5 && image != previous;
            previous = image;
            std::fprintf(stderr, "Live surface at limit %d, colors %lld, lower right %lld\n",
                live->playbackLimit(), qint64(colors.size()), qint64(farCorner.size()));
        });
        QTimer::singleShot(68000, &wait, &QEventLoop::quit);
        wait.exec();
        visibleColors &= samples == 3;
        std::fprintf(stderr, "LIVE first video/audio %lld/%lld ms, span %lld/%lld ms, max gaps %lld/%lld ms, max PTS offsets %lld/%lld ms\n",
            firstVideo,firstAudio,lastVideo-firstVideo,lastAudio-firstAudio,videoGap,audioGap,videoError,audioError);
        QEventLoop seekWait;
        qint64 seekMs = -1;
        time.restart();
        connect(&paused, &PausedTimeline::picture, &seekWait, [&](const QImage& image, qint64 at, bool pending) {
            if (at == 25000 && !image.isNull() && !pending) { seekMs = time.elapsed(); seekWait.quit(); }
        });
        seek(25000);
        QTimer::singleShot(2000, &seekWait, &QEventLoop::quit);
        if (seekMs < 0) seekWait.exec();
        std::fprintf(stderr, "Live viewport image verified: %d, paused seek latency: %lld ms\n", visibleColors, seekMs);
        if (!pausedPictureMatches(gameplay, 5, true)) return false;
        return visibleColors && seekMs >= 0 && seekMs < 1000 && firstVideo >= 0 && firstVideo < 1000 && firstAudio >= 0 && firstAudio < 1000
            && lastVideo-firstVideo > 60000 && lastAudio-firstAudio > 60000 && videoGap < 200 && audioGap < 150;
    }

    bool verifyTimelineLoop()
    {
        EditClip clip;
        clip.title = "Loop fixture";
        clip.endMs = 3000;
        EditProject fixture;
        fixture.canvas = {640, 360, 30};
        fixture.clips = {clip};
        open(fixture, {});
        show();
        copilotContext.rangeStartMs = 500;
        copilotContext.rangeEndMs = 1500;
        loopMarkedRange = true;
        seek(2000);
        togglePlayback();
        QEventLoop wait;
        QTimer poll;
        bool advanced = false;
        bool wrapped = false;
        connect(&poll, &QTimer::timeout, &wait, [&] {
            if (playhead > 900 && playhead <= 1500 && monitor->transport()->isPlaying())
                advanced = true;
            if (advanced && playhead >= 500 && playhead < 750 && monitor->transport()->isPlaying()) {
                wrapped = true;
                wait.quit();
            }
        });
        QTimer::singleShot(12'000, &wait, &QEventLoop::quit);
        poll.start(20);
        wait.exec();
        if (!wrapped || proxyStart != 500 || proxyDuration != 1000)
            return false;
        togglePlayback();
        return !playback && !monitor->transport()->isPlaying() && project == fixture;
    }

    bool verifyEditorShortcuts()
    {
        if (!verifyRippleShortcuts()) return false;
        // Regression: S with no event selected must split both halves of a
        // linked recording on the target track and preserve the two pairs.
        EditClip linkedVideo;
        linkedVideo.path = "linked-fixture.mp4";
        linkedVideo.endMs = linkedVideo.sourceDurationMs = 3000;
        linkedVideo.audioLink = "linked-fixture";
        auto linkedAudio = linkedVideo;
        linkedAudio.track = -1;
        EditProject linkedFixture;
        linkedFixture.clips = {linkedVideo, linkedAudio};
        open(linkedFixture, {});
        seek(1000);
        splitSelection();
        if (project.clips.size() != 4
            || project.clips[0].endMs != 1000 || project.clips[2].endMs != 1000
            || project.clips[1].startMs != 1000 || project.clips[3].startMs != 1000
            || project.clips[0].audioLink == project.clips[1].audioLink
            || linkedEvents(0).size() != 2 || linkedEvents(1).size() != 2)
            return false;
        history.undo();
        if (project != linkedFixture)
            return false;
        // Both halves retime from either event; independent music retimes alone.
        changeClipSpeed(1, .5);
        if (project.clips[0].speed != .5 || project.clips[1].speed != .5
            || project.clips[0].durationMs() != 6000 || project.clips[1].durationMs() != 6000)
            return false;
        history.undo();
        if (project != linkedFixture)
            return false;
        auto musicFixture = linkedFixture;
        EditClip music;
        music.path = "music-fixture.wav";
        music.track = -2;
        music.endMs = music.sourceDurationMs = 3000;
        musicFixture.clips.append(music);
        open(musicFixture, {});
        changeClipSpeed(2, 1.5);
        if (project.clips[2].speed != 1.5 || project.clips[2].durationMs() != 2000
            || project.clips[0] != linkedVideo || project.clips[1] != linkedAudio)
            return false;
        history.undo();
        if (project != musicFixture)
            return false;
        EditClip a;
        a.title = "First";
        a.endMs = 3000;
        auto b = a;
        b.title = "Second";
        b.track = 1;
        b.timelineStartMs = 3000;
        EditProject fixture;
        fixture.canvas.fps = 60;
        fixture.clips = {a, b};
        open(fixture, {});
        show();
        activateWindow();
        timeline->setFocus();
        QApplication::processEvents();
        const auto send = [](QWidget* target, int key, Qt::KeyboardModifiers mods = Qt::NoModifier,
            const QString& text = {}) {
            QKeyEvent event(QEvent::KeyPress, key, mods, text);
            QCoreApplication::sendEvent(target, &event);
        };
        selectClip(0);
        seek(1000);
        send(timeline, Qt::Key_Right);
        if (playhead != 1017)
            return false;
        send(timeline, Qt::Key_S, Qt::NoModifier, "s");
        if (project.clips.size() != 3)
            return false;
        send(timeline, Qt::Key_Z, Qt::ControlModifier);
        if (project != fixture)
            return false;
        send(timeline, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        if (project.clips.size() != 3)
            return false;
        send(timeline, Qt::Key_Z, Qt::ControlModifier);
        send(timeline, Qt::Key_A, Qt::ControlModifier);
        if (selectedClipIndices().size() != 2)
            return false;
        send(timeline, Qt::Key_C, Qt::ControlModifier);
        seek(7000);
        send(timeline, Qt::Key_V, Qt::ControlModifier);
        if (project.clips.size() != 4 || project.clips.at(2).timelineStartMs != 7000
            || project.clips.at(3).timelineStartMs != 10000 || project.clips.at(3).track != 1)
            return false;
        send(timeline, Qt::Key_Delete);
        if (project != fixture)
            return false;
        send(timeline, Qt::Key_Z, Qt::ControlModifier);
        send(timeline, Qt::Key_Y, Qt::ControlModifier);
        if (project != fixture)
            return false;
        for (auto* input : director->findChildren<QPlainTextEdit*>()) {
            if (input->accessibleName() != "AI Director instruction")
                continue;
            input->setFocus();
            input->setPlainText({});
            send(input, Qt::Key_S, Qt::NoModifier, "s");
            if (input->toPlainText() != "s" || project != fixture)
                return false;
            playbackQuality->setCurrentIndex(playbackQuality->findData(0));
            if (previewSettings.longEdge != 0)
                return false;
            seek(0);
            for (int i = 0; i < 4; ++i) {
                togglePlayback();
                if (!playback || scrub.isActive() || play->text() != "Cancel playback")
                    return false;
                togglePlayback();
                if (playback || monitor->transport()->isPlaying() || !scrub.isActive() || play->text() != "Play")
                    return false;
            }
            return true;
        }
        return false;
    }

    bool verifyCanvasSelection()
    {
        EditClip video;
        video.path = "fixture.mp4";
        video.endMs = video.sourceDurationMs = 2000;
        EditProject plain;
        plain.clips = {video};
        open(plain, {});
        const auto motion = [this](const QString& choice) {
            QTimer::singleShot(0, this, [choice] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                if (!choice.isEmpty()) {
                    auto* preset = dialog->findChild<QComboBox*>();
                    const int row = preset ? preset->findText(choice) : -1;
                    if (row < 0) { dialog->reject(); return; }
                    preset->setCurrentIndex(row);
                    emit preset->activated(row);
                }
                dialog->accept();
            });
            editStudioMotion();
        };
        motion({});
        if (project != plain || history.count() || !LiveTimeline::supports(project)) return false;
        motion("Smooth");
        if (!activeStudioMotion(project.studioMotion) || LiveTimeline::supports(project)) return false;
        motion("Off");
        if (activeStudioMotion(project.studioMotion) || !LiveTimeline::supports(project)) return false;
        history.undo();
        if (!activeStudioMotion(project.studioMotion)) return false;
        history.redo();
        if (!LiveTimeline::supports(project)) return false;
        EditClip overlay = video;
        overlay.track = 1;
        overlay.transform.scale = 2.;
        overlay.keyframes = {{0, overlay.transform}, {1250, overlay.transform}};
        overlay.keyframes.last().transform.scale = 1.;
        EditClip audio = video;
        audio.track = -1;
        EditClip title = overlay;
        title.path.clear();
        title.title = "Title";
        EditProject fixture;
        fixture.clips = {video, overlay, audio, title};
        open(fixture, {});
        selectClip(2);
        selectAllClips();
        const auto group = multiSelection;
        if (group.size() != 4) return false;
        const auto apply = [this](int percent) {
            QTimer::singleShot(0, this, [this, percent] {
                auto* dialog = findChild<QDialog*>(QString(), Qt::FindDirectChildrenOnly);
                if (!dialog) return;
                if (percent) dialog->findChild<QSpinBox*>("projectForegroundSize")->setValue(percent);
                dialog->accept();
            });
            configureCanvas();
        };
        apply(0);
        if (project != fixture) return false;
        apply(5);
        if (project.clips[0].transform.scale != .05 || project.clips[1].transform.scale != .05
            || project.clips[2] != audio || project.clips[3] != title) return false;
        apply(25);
        if (project.clips[0].transform.scale != .25 || project.clips[1].transform.scale != .25) return false;
        history.undo();
        history.undo();
        if (project != fixture || multiSelection != group) return false;
        apply(150);
        const auto edited = project;
        if (edited.clips[0].transform.scale != 1.5 || edited.clips[1].transform.scale != 1.5
            || edited.clips[1].keyframes.last().transform.scale != .75
            || edited.clips[2] != audio || edited.clips[3] != title || multiSelection != group) return false;
        history.undo();
        if (project != fixture || multiSelection != group) return false;
        history.redo();
        if (project != edited || multiSelection != group) return false;
        multiSelection = {1, 2};
        focusClip(1, false);
        apply(125);
        if (project.clips[0] != edited.clips[0] || project.clips[1].transform.scale != 1.25
            || project.clips[2] != audio || project.clips[3] != title) return false;
        selectAllClips();
        modifyClipSelection(0, Qt::NoModifier);
        playhead = 500;
        sourceMode = false;
        framingButton->setChecked(true);
        const auto beforeZoom = project;
        canvasZoom->setValue(230);
        canvasZoom->editingFinished();
        for (int i : {0, 1, 3})
            if (!qFuzzyCompare(transformAt(project.clips[i], 500).scale, 2.3)) return false;
        if (project.clips[2] != audio || multiSelection != group) return false;
        history.undo();
        if (project != beforeZoom || multiSelection != group) return false;
        auto resized = project.clips[0].transform;
        resized.scale = 1.85;
        emit monitor->framingEdited(resized);
        for (int i : {0, 1, 3})
            if (!qFuzzyCompare(transformAt(project.clips[i], 500).scale, 1.85)) return false;
        auto inspectorEdit = project.clips[0];
        inspectorEdit.transform.scale = 1.7;
        emit inspector->settingsApplied(inspectorEdit);
        if (project.clips[0].transform.scale != 1.7 || project.clips[1].transform.scale != 1.7
            || project.clips[3].transform.scale != 1.7 || project.clips[2] != audio || multiSelection != group) return false;

        auto curves = fixture;
        for (const int i : {0, 1})
            curves.clips[i].keyframes = {{0, {0, 0, 1.12346, 0, .1}, {0, 1}}, {1000, {.65, .1, 1.12346, 65, 1}}};
        open(curves, {});
        selectClip(0);
        selectAllClips();
        seek(250);
        updateControls();
        canvasZoom->editingFinished();
        if (history.count() || project != curves) return false;
        canvasZoom->setValue(160.);
        canvasZoom->editingFinished();
        for (const int i : {0, 1}) {
            const auto& changed = project.clips.at(i);
            if (changed.keyframes.size() != 3 || transformAt(changed, 250).scale != 1.6) return false;
            for (int ms = 0; ms <= 1000; ++ms) {
                const auto a = transformAt(changed, ms), b = transformAt(curves.clips.at(i), ms);
                if (std::abs(a.x-b.x) > 1e-10 || std::abs(a.y-b.y) > 1e-10
                    || std::abs(a.rotation-b.rotation) > 1e-10 || std::abs(a.opacity-b.opacity) > 1e-10) return false;
            }
        }
        history.undo();
        return project == curves;
    }

    bool verifyFramingEdits()
    {
        EditProject fixture;
        EditClip title;
        title.title = "Editable title";
        title.endMs = 2000;
        title.track = 1;
        title.keyframes = {{0, title.transform}, {1500, title.transform}};
        fixture.clips = {title};
        open(fixture, {});
        selectClip(0);
        seek(500);
        scrub.stop();
        framingButton->setChecked(true);
        QImage backdrop(1280, 720, QImage::Format_RGB32);
        backdrop.fill(Qt::black);
        monitor->showStill(std::move(backdrop));
        auto* surface = monitor->findChild<QWidget*>("canvas-framing-surface");
        if (!surface || !surface->isVisible())
            return false;
        const QPointF from(surface->rect().center());
        const auto to = from + QPointF(37, 22);
        const auto send = [surface](QEvent::Type event, const QPointF& point, Qt::MouseButton button, Qt::MouseButtons buttons) {
            QMouseEvent motion(event, point, surface->mapToGlobal(point.toPoint()), button, buttons, Qt::NoModifier);
            QApplication::sendEvent(surface, &motion);
        };
        send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        const auto edited = project;
        const auto keys = edited.clips.first().keyframes;
        if (keys.size() != 3 || keys[1].timeMs != 500 || keys[1].transform.x <= 0 || keys[1].transform.y <= 0)
            return false;
        history.undo();
        if (project != fixture)
            return false;
        history.redo();
        if (project != edited)
            return false;
        history.undo();
        scrub.stop();
        QImage resizedBackdrop(1280, 720, QImage::Format_RGB32);
        resizedBackdrop.fill(Qt::black);
        monitor->showStill(std::move(resizedBackdrop));
        const auto drawing = surface->grab();
        const auto pixels = drawing.toImage();
        const auto ratio = drawing.devicePixelRatio();
        const auto ink = QColor("#d2bdff");
        QPointF handle;
        for (int y = qRound((from.y() + 6) * ratio); y + 2 < pixels.height() && handle.isNull(); ++y) {
            for (int x = qRound((from.x() + 15) * ratio); x + 2 < pixels.width() && handle.isNull(); ++x) {
                if (pixels.pixelColor(x, y) == ink && pixels.pixelColor(x + 2, y) == ink
                    && pixels.pixelColor(x, y + 2) == ink && pixels.pixelColor(x + 2, y + 2) == ink)
                    handle = QPointF(x + 1, y + 1) / ratio;
            }
        }
        if (handle.isNull())
            return false;
        const auto outward = from + 1.5 * (handle - from);
        send(QEvent::MouseButtonPress, handle, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, outward, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, outward, Qt::LeftButton, Qt::NoButton);
        const auto resized = project.clips.first().keyframes;
        if (resized.size() != 3 || resized[1].transform.scale <= 1 || resized[1].transform.x != 0)
            return false;
        QWheelEvent wheel(from, surface->mapToGlobal(from.toPoint()), {}, QPoint(0, 120), Qt::NoButton,
            Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(surface, &wheel);
        return project.clips.first().keyframes.at(1).transform.scale > resized.at(1).transform.scale;
    }

    bool verifyVision(const QString& asset, qint64 start, qint64 end, const QString& instruction, const QString& report,
        const QStringList& references = {})
    {
        EditProject fixture;
        EditClip clip;
        clip.path = asset;
        clip.startMs = start;
        clip.endMs = end;
        auto unrelated = clip;
        unrelated.title = "Keep this title";
        unrelated.path.clear();
        unrelated.startMs = 0;
        unrelated.endMs = end - start;
        unrelated.track = 1;
        fixture.media = {asset};
        fixture.clips = {clip, unrelated};
        open(fixture, {});
        selectClip(0);
        requestDirector(instruction, references, false);
        if (!directorVision)
            return false;
        QEventLoop loop;
        connect(directorVision, &VisionScan::evaluated, &loop, &QEventLoop::quit);
        connect(directorVision, &VisionScan::failed, &loop, &QEventLoop::quit);
        QTimer::singleShot(150000, &loop, &QEventLoop::quit);
        loop.exec();
        QJsonArray messages;
        for (const auto& message : directorMessages)
            messages.append(QJsonObject{{"role", message.role}, {"text", message.text}});
        const auto actions = directorProposal;
        bool editVerified = false;
        if (!actions.isEmpty()) {
            applyDirectorProposal();
            const auto edited = project;
            const bool changed = edited != fixture && edited.clips.last() == unrelated;
            history.undo();
            editVerified = changed && project == fixture;
            history.redo();
            editVerified = editVerified && project == edited;
        }
        bool reviewVerified = gameplayEvents.isEmpty();
        if (!gameplayEvents.isEmpty()) {
            bool usedControls = false;
            QTimer::singleShot(0, this, [this, &usedControls] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog || dialog->windowTitle() != "Gameplay events")
                    return;
                auto* stamp = dialog->findChild<QSpinBox*>();
                auto* list = dialog->findChild<QComboBox*>();
                if (!stamp || !list) {
                    dialog->reject();
                    return;
                }
                list->setCurrentIndex(list->count() - 1);
                const auto starting = stamp->value();
                bool stepped = false;
                for (auto* button : dialog->findChildren<QPushButton*>())
                    if (button->text() == "Next source frame") {
                        button->click();
                        stepped = stamp->value() > starting || starting == stamp->maximum();
                    }
                for (auto* button : dialog->findChildren<QPushButton*>())
                    if (stepped && button->text() == "Confirm timing") {
                        button->click();
                        usedControls = project.clips.first().gameplayMarkers.size() == 1;
                    }
                dialog->accept();
            });
            reviewGameplayEvents();
            if (usedControls && history.canUndo()) {
                const auto marked = project;
                history.undo();
                reviewVerified = project == fixture;
                history.redo();
                reviewVerified = reviewVerified && project == marked;
            }
        }
        QSaveFile output(report);
        const auto bytes = QJsonDocument(QJsonObject{{"history", messages}, {"proposed", actions},
            {"editVerified", editVerified}, {"reviewVerified", reviewVerified}, {"events", gameplayEvents}}).toJson();
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit())
            return false;
        const bool reviewed = !directorVision && directorMessages.size() >= 2
            && directorMessages.at(1).text.startsWith("Visual review") && (actions.isEmpty() || editVerified) && reviewVerified;
        if (!reviewed)
            return false;
        open(fixture, {});
        selectClip(0);
        const auto beforeCancel = project;
        requestDirector(instruction, references, true);
        if (!directorVision)
            return false;
        cancelDirector();
        return !directorVision && project == beforeCancel;
    }

    bool verifyBeatWorkflow(const QString& visual, const QString& soundtrack, const QString& report, bool ramp = false)
    {
        EditClip video;
        video.path = visual;
        video.endMs = 10000;
        video.volume = 0;
        if (ramp)
            video.timelineStartMs = 1000;
        EditClip music;
        music.path = soundtrack;
        music.endMs = 10000;
        music.track = -1;
        EditProject fixture;
        fixture.media = {visual, soundtrack};
        fixture.clips = {video, music};
        open(fixture, {});
        selectClip(0);
        constexpr qint64 focusTime = 4200;
        if (ramp)
            seek(focusTime);
        requestDirector(ramp ? "Slow this plunge down on the bass drop." : "Cut this clip on the beat.", {}, false);
        if (!musicJob)
            return false;
        QEventLoop wait;
        connect(musicJob, &QFutureWatcher<MusicAnalysisResult>::finished, &wait, &QEventLoop::quit);
        QTimer::singleShot(60000, &wait, &QEventLoop::quit);
        wait.exec();
        if (ramp) {
            if (directorProposal.isEmpty() || project != fixture || directorDraft.clips.size() != 2 || directorDraft.clips.at(1).music.beats.isEmpty()) {
                if (!directorMessages.isEmpty())
                    qWarning().noquote() << directorMessages.last().text;
                return false;
            }
            applyDirectorProposal();
            const auto& editedVideo = project.clips.first();
            if (editedVideo.velocity.size() != 3
                || !timelineBassHits(project).contains(editedVideo.timelineStartMs
                    + qRound64(editedVideo.localTimeForSource(focusTime - video.timelineStartMs))))
                return false;
        }
        const auto edited = project;
        const auto cuts = edited.clips.size() - 2;
        const auto musicResult = edited.clips.last().music;
        auto originalAudio = edited.clips.last();
        originalAudio.music = {};
        if ((!ramp && cuts < 2) || originalAudio != music || !history.canUndo())
            return false;
        history.undo();
        if (project != fixture)
            return false;
        history.redo();
        if (project != edited)
            return false;
        const auto directory = QFileInfo(report).dir();
        const auto rendered = directory.filePath(ramp ? "director-bass-ramp.mp4" : "director-beat-workflow.mp4");
        VideoExport render;
        QEventLoop renderWait;
        bool renderedOk = false;
        connect(&render, &VideoExport::finished, &renderWait, [&](bool ok, const QString&) {
            renderedOk = ok;
            renderWait.quit();
        });
        QTimer::singleShot(60000, &renderWait, &QEventLoop::quit);
        ExportSettings options{480, 270, 30, 20, true};
        render.start(edited.clips, rendered, options);
        if (render.isRunning())
            renderWait.exec();
        QSaveFile file(report);
        const auto result = QJsonDocument(QJsonObject{{"bpm", musicResult.bpm}, {"beats", musicResult.beats.size()},
            {"bassHits", musicResult.bassHits.size()}, {"ramp", ramp}, {"cuts", cuts}, {"exportVerified", renderedOk}}).toJson();
        return renderedOk && file.open(QIODevice::WriteOnly) && file.write(result) == result.size() && file.commit();
    }

    bool verifyReferenceLyricsWorkflow(const QString& projectFile, const QString& reference, const QString& output)
    {
        EditProject fixture;
        QString detail;
        if (!EditProject::load(projectFile, fixture, detail)) return false;
        fixture.directorHistory.clear();
        const auto originalCount = fixture.clips.size();
        int audio = -1;
        for (int i = 0; i < originalCount; ++i)
            if (fixture.clips.at(i).track < 0 && fixture.clips.at(i).volume > 0) audio = i;
        if (audio < 0) return false;
        open(fixture, {});
        selectClip(audio);
        requestDirector("Add synced lyrics like this reference; keep my cuts and effects", {reference}, false);
        if (!referenceJob) return false;
        QEventLoop wait;
        QTimer poll;
        poll.setInterval(100);
        connect(&poll, &QTimer::timeout, &wait, [this, &wait] {
            if (!referenceJob && !lyricsJob) wait.quit();
        });
        poll.start();
        QTimer::singleShot(600000, &wait, &QEventLoop::quit);
        wait.exec();
        if (directorProposal.isEmpty() || project != fixture) {
            if (!directorMessages.isEmpty()) qWarning().noquote() << directorMessages.last().text;
            return false;
        }
        const auto style = directorProposal.first().toObject().value("parameters").toObject().value("referenceStyle").toObject();
        if (style.isEmpty()) return false;
        applyDirectorProposal();
        const auto edited = project;
        if (edited.clips.size() <= originalCount || edited.clips.mid(0, originalCount) != fixture.clips || !history.canUndo()) return false;
        history.undo();
        if (project != fixture) return false;
        history.redo();
        if (project != edited) return false;
        const QDir directory(output);
        EditProject reopened;
        if (!edited.save(directory.filePath("reference-lyrics.cazyai"), detail)
            || !EditProject::load(directory.filePath("reference-lyrics.cazyai"), reopened, detail) || reopened != edited) return false;
        const auto& word = edited.clips.at(originalCount);
        ExportSettings settings{640, 360, 30, 18, false};
        settings.rangeStartMs = word.timelineStartMs;
        settings.rangeDurationMs = qMax(100LL, qMin(1000LL, word.durationMs()));
        VideoExport renderer;
        QEventLoop renderWait;
        bool rendered = false;
        connect(&renderer, &VideoExport::finished, &renderWait, [&](bool ok, const QString& error) {
            rendered = ok;
            if (!ok) qWarning().noquote() << error;
            renderWait.quit();
        });
        QTimer::singleShot(120000, &renderWait, &QEventLoop::quit);
        renderer.start(edited.clips, directory.filePath("reference-lyrics-sample.mp4"), settings);
        if (renderer.isRunning()) renderWait.exec();
        QSaveFile report(directory.filePath("report.json"));
        const auto bytes = QJsonDocument(QJsonObject{{"words", edited.clips.size() - originalCount}, {"style", style},
            {"originalClipsPreserved", true}, {"undoRedoVerified", true}, {"projectReopenVerified", true},
            {"sampleExportVerified", rendered}}).toJson();
        return rendered && report.open(QIODevice::WriteOnly) && report.write(bytes) == bytes.size() && report.commit();
    }

    bool verifyLyricsWorkflow(const QString& visual, const QString& soundtrack, const QString& output)
    {
        const QDir directory(output);
        EditClip video;
        video.path = visual;
        video.startMs = 16000;
        video.endMs = 32000;
        video.volume = 0;
        EditClip music;
        music.path = soundtrack;
        music.startMs = 38000;
        music.endMs = 54000;
        music.track = -1;
        EditProject fixture;
        fixture.media = {visual, soundtrack};
        fixture.canvas = {480, 270, 30};
        fixture.clips = {video, music};
        open(fixture, {});
        selectClip(0);
        requestDirector("Add animated lyrics to this section.", {}, false);
        if (!lyricsJob)
            return false;
        QEventLoop wait;
        connect(lyricsJob, &QFutureWatcher<LyricsAnalysisResult>::finished, &wait, &QEventLoop::quit);
        QTimer::singleShot(120000, &wait, &QEventLoop::quit);
        wait.exec();
        if (directorProposal.isEmpty() || project != fixture) {
            if (!directorMessages.isEmpty())
                qWarning().noquote() << directorMessages.last().text;
            return false;
        }
        applyDirectorProposal();
        const auto unstyled = project;
        const auto count = unstyled.clips.size() - 2;
        if (count < 4 || unstyled.clips.mid(0, 2) != fixture.clips || !history.canUndo())
            return false;
        history.undo();
        if (project != fixture)
            return false;
        history.redo();
        if (project != unstyled)
            return false;
        for (const auto& command : {QString("Give the lyrics a cinematic style"), QString("Change the font to Segoe UI and animate each word"),
            QString("Animate each character")}) {
            requestDirector(command, {}, false);
            if (directorProposal.isEmpty())
                return false;
            applyDirectorProposal();
        }
        const auto edited = project;
        const auto& styled = edited.clips.at(2).titleStyle;
        if (styled.family != "Segoe UI" || styled.revealMs != 600 || styled.gradientEnd.isEmpty() || !styled.glowRadius)
            return false;
        history.undo();
        if (project.clips.at(2).titleStyle.revealMs != 0)
            return false;
        history.redo();
        if (project != edited)
            return false;
        QString detail;
        EditProject reopened;
        const auto saved = directory.filePath("lyrics.cazyai");
        if (!edited.save(saved, detail) || !EditProject::load(saved, reopened, detail) || reopened != edited)
            return false;

        SequencePreview verificationPreview(cazyCacheDirectory());
        QEventLoop previewWait;
        bool previewReady = false;
        const auto& word = edited.clips.at(2);
        const auto sample = word.timelineStartMs + word.durationMs() / 2;
        connect(&verificationPreview, &SequencePreview::ready, &previewWait, [&](const QString& path, qint64 start, qint64, qint64, bool) {
            if (start != sample) {
                previewWait.quit();
                return;
            }
            previewReady = QFile::copy(path, directory.filePath("preview.mp4"));
            previewWait.quit();
        });
        connect(&verificationPreview, &SequencePreview::unavailable, &previewWait, [&](const QString& reason) {
            qWarning().noquote() << reason;
            previewWait.quit();
        });
        QTimer::singleShot(20000, &previewWait, &QEventLoop::quit);
        verificationPreview.request(edited.clips, edited.durationMs(), 1, sample, false, 1, {}, edited.canvas);
        if (!previewReady)
            previewWait.exec();
        if (!previewReady)
            return false;

        VideoExport render;
        QEventLoop renderWait;
        bool rendered = false;
        connect(&render, &VideoExport::finished, &renderWait, [&](bool ok, const QString& reason) {
            rendered = ok;
            if (!ok)
                qWarning().noquote() << reason;
            renderWait.quit();
        });
        QTimer::singleShot(60000, &renderWait, &QEventLoop::quit);
        render.start(edited.clips, directory.filePath("lyrics.mp4"), {480, 270, 30, 20, true});
        if (render.isRunning())
            renderWait.exec();
        QSaveFile report(directory.filePath("report.json"));
        const auto result = QJsonDocument(QJsonObject{{"wordCount", count}, {"sampleMs", sample},
            {"previewVerified", previewReady}, {"exportVerified", rendered}}).toJson();
        return rendered && report.open(QIODevice::WriteOnly) && report.write(result) == result.size() && report.commit();
    }

protected:
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        const auto urls = event->mimeData()->urls();
        if (std::any_of(urls.cbegin(), urls.cend(), [](const QUrl& url) {
            return url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile();
        }))
            event->acceptProposedAction();
    }

    void dropEvent(QDropEvent* event) override
    {
        QStringList paths;
        for (const auto& url : event->mimeData()->urls())
            if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile())
                paths.append(url.toLocalFile());
        if (!paths.isEmpty()) {
            addMedia(paths);
            event->acceptProposedAction();
        }
    }

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() != QEvent::KeyPress)
            return QMainWindow::eventFilter(watched, event);
        auto* widget = qobject_cast<QWidget*>(watched);
        if (!widget || widget->window() != this)
            return QMainWindow::eventFilter(watched, event);
        const auto* key = static_cast<QKeyEvent*>(event);
        const QKeySequence pressed(key->keyCombination());
        // Keep normal text entry and local undo in the editor, but allow
        // modified Save shortcuts even before a numeric field loses focus.
        if (inspector->isAncestorOf(widget) && key->modifiers().testFlag(Qt::ControlModifier)) {
            for (const auto& binding : shortcutBindings) {
                if ((binding.id == "project.save" || binding.id == "project.saveAs")
                    && binding.keys.contains(pressed) && binding.action->isEnabled()) {
                    if (!key->isAutoRepeat()) binding.action->trigger();
                    return true;
                }
            }
        }
        for (auto* focus = widget; focus && focus != this; focus = focus->parentWidget()) {
            const auto* combo = qobject_cast<QComboBox*>(focus);
            if (qobject_cast<QLineEdit*>(focus) || qobject_cast<QPlainTextEdit*>(focus)
                || qobject_cast<QTextEdit*>(focus) || qobject_cast<QAbstractSpinBox*>(focus)
                || qobject_cast<QKeySequenceEdit*>(focus) || (combo && combo->isEditable()))
                return QMainWindow::eventFilter(watched, event);
        }
        for (const auto& binding : shortcutBindings) {
            if (binding.keys.contains(pressed) && binding.action->isEnabled()
                && (!binding.timelineOnly || timeline->hasFocus())) {
                if (!key->isAutoRepeat() || (binding.timelineOnly && binding.action->autoRepeat()))
                    binding.action->trigger();
                return true;
            }
        }
        return QMainWindow::eventFilter(watched, event);
    }

    void showEvent(QShowEvent* event) override
    {
        QMainWindow::showEvent(event);
        if (std::exchange(initialDockSizing, false))
            QTimer::singleShot(0, this, &Studio::balanceEditor);
    }

    void closeEvent(QCloseEvent* event) override
    {
        if (confirmingUpdate) {
            event->ignore();
            return;
        }
        if (exporter.isRunning() || neuralExportActive)
            statusBar()->showMessage("Finish or cancel the export before closing.");
        else if (confirmDiscard() && (!fightStudio || fightStudio->closeForExit())) {
            releaseRecovery();
            event->accept();
            return;
        }
        event->ignore();
    }

private:
    void balanceEditor()
    {
        // Use the actual display after the first layout. Restored custom
        // workspaces bypass automatic sizing, even on a different monitor.
        auto* left = findChild<QDockWidget*>("MEDIA LIBRARY");
        auto* viewer = findChild<QDockWidget*>("VIDEO PREVIEW");
        auto* right = findChild<QDockWidget*>("CLIP INSPECTOR");
        auto* below = findChild<QDockWidget*>("TIMELINE");
        if (!left || !viewer || !right || !below) return;
        const int bin = qBound(295, qRound(width()*.235), 470);
        const int inspectorWidth = qBound(282, qRound(width()*.195), 420);
        resizeDocks({left,viewer,right}, {bin, qMax(360,width()-bin-inspectorWidth-10), inspectorWidth}, Qt::Horizontal);
        // Size both rows. Supplying only the timeline leaves Qt free to
        // expand it to fill all remaining height on tall screens.
        const int available = qMax(1, height() - menuBar()->height() - statusBar()->height() - 5);
        const int bottom = qBound(207, qRound(available*.355), 440);
        resizeDocks({viewer,below}, {qMax(1,available-bottom), bottom}, Qt::Vertical);
    }

    void toggleFocusView(bool focus)
    {
        if (focus) {
            auto* viewer = findChild<QDockWidget*>("VIDEO PREVIEW");
            if (!viewer || viewer->isFloating()) {
                focusViewAction->setChecked(false);
                statusBar()->showMessage("Dock the viewer before using Focus view.", 5000);
                return;
            }
            previousWorkspace = saveState(2);
            for (auto* pane : findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly)) {
                if (pane != viewer && pane->objectName() != "TIMELINE" && !pane->isFloating())
                    pane->hide();
            }
            viewer->show();
            viewer->raise();
            statusBar()->showMessage("Focus view. Choose Workspace → Focus view again to restore your panels.", 6500);
        } else if (!previousWorkspace.isEmpty()) {
            restoreState(std::exchange(previousWorkspace, QByteArray{}), 2);
        }
    }

    QDockWidget* dock(const QString& title, Qt::DockWidgetArea area, QWidget* body)
    {
        const auto visible = title == "CLIP INSPECTOR" ? QString("Inspector") : title == "VIDEO PREVIEW" ? QString("Viewer")
            : title == "MEDIA LIBRARY" ? QString("Library") : title == "TIMELINE" ? QString("Timeline") : title;
        auto* panel = new QDockWidget(visible, this);
        // Keep the saved layout keys from existing installations.
        panel->setObjectName(title);
        panel->setWidget(body);
        addDockWidget(area, panel);
        return panel;
    }

    void buildScopes()
    {
        auto* scopes = new VideoScopes;
        scopesDock = dock("Color scopes", Qt::RightDockWidgetArea, scopes);
        tabifyDockWidget(directorDock, scopesDock);
        scopesDock->hide();
        auto* throttle = new QTimer(scopes);
        throttle->setObjectName("scopeThrottle");
        throttle->setSingleShot(true);
        throttle->setInterval(145);
        const auto update = [this, scopes] {
            if (scopesActive && scopes->isVisible()) scopes->setFrame(monitor->scopeSample());
        };
        const auto schedule = [this, throttle, scopes] {
            if (scopesActive && scopes->isVisible() && !throttle->isActive()) throttle->start();
        };
        connect(throttle, &QTimer::timeout, scopes, update);
        connect(monitor, &PreviewMonitor::pictureChanged, scopes, schedule);
        connect(monitor, &PreviewMonitor::cueReady, scopes, schedule);
        connect(live, &LiveTimeline::sampleReady, scopes, schedule);
        connect(live, &LiveTimeline::positionChanged, scopes, schedule);
        connect(scopes, &VideoScopes::refreshRequested, scopes, update);
        // A dock tab behind another tab can still be QWidget::isVisible().
        connect(scopesDock, &QDockWidget::visibilityChanged, scopes, [this, throttle, update](bool visible) {
            scopesActive = visible;
            throttle->stop();
            if (visible) QTimer::singleShot(0, throttle, update);
        });
    }

    void openScopes()
    {
        scopesDock->show();
        scopesDock->raise();
    }

    void buildMonitor()
    {
        using EditorStyle::Symbol;
        auto* body = new QWidget;
        auto* layout = new QVBoxLayout(body);
        layout->setContentsMargins(9,5,9,6);
        layout->setSpacing(4);
        auto* controls = new QHBoxLayout;
        controls->setSpacing(5);
        monitor = new PreviewMonitor;
        previewTitle = EditorStyle::caption("Timeline preview",body);
        previewTitle->setObjectName("viewerCaption");
        framingButton = new QPushButton("Move / Zoom clip");
        framingButton->setCheckable(true);
        EditorStyle::decorate(framingButton, Symbol::Transform, "Move or resize the selected clip in the viewer",true);
        canvasZoom = new EditorNumberField<QDoubleSpinBox>(body);
        canvasZoom->setObjectName("canvasForegroundZoom");
        canvasZoom->setRange(5, 400);
        canvasZoom->setDecimals(1);
        canvasZoom->setSuffix("%");
        canvasZoom->setSingleStep(5);
        canvasZoom->setKeyboardTracking(false);
        canvasZoom->setAccessibleName("Selected clip scale");
        canvasZoom->setToolTip("Set the same scale on all selected visual clips.");
        canvasZoom->setValue(100);
        connect(canvasZoom, &QDoubleSpinBox::valueChanged, this, [this] { canvasZoomEdited = true; });
        connect(canvasZoom, &QDoubleSpinBox::editingFinished, this, [this] {
            if (!std::exchange(canvasZoomEdited, false) || !hasSelection() || project.clips.at(selected).track < 0) return;
            const auto zoom = canvasZoom->value() / 100.0;
            const auto clip = currentInspectorView();
            const auto at = qBound<qint64>(0, playhead - clip.timelineStartMs, clip.durationMs());
            if (qRound(zoom * 1000) == qRound(transformAt(clip, at).scale * 1000)) return;
            if (!finishInspectorEdit()) return;
            if (sourceMode || playback || playhead < clip.timelineStartMs || playhead >= clip.timelineEndMs())
                seek(clip.timelineStartMs);
            framingButton->setChecked(true);
            const auto& visible = project.clips.at(framingTarget());
            auto transform = transformAt(visible, playhead - visible.timelineStartMs);
            transform.scale = zoom;
            applyFraming(transform);
        });
        play = new QPushButton("Play");
        play->setProperty("primary",true);
        play->setObjectName("playMonitor");
        play->setMinimumWidth(76);
        EditorStyle::decorate(play,Symbol::Play,"Play or pause");
        slider = new QSlider(Qt::Horizontal);
        slider->setAccessibleName("Viewer position");
        slider->setFixedHeight(12);
        slider->setRange(0, 100000);
        clock = new QLabel;
        clock->setProperty("role","muted");
        clock->setAccessibleName("Position and duration");
        clock->setMinimumWidth(94);
        clock->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        clock->setAlignment(Qt::AlignCenter);
        auto numberFont = clock->font();
        numberFont.setFamilies({"Cascadia Mono","Consolas",numberFont.family()});
        numberFont.setPixelSize(12);
        clock->setFont(numberFont);
        EditorStyle::watchWidth(clock,[this](int) { updateClock(); });
        const auto frameButton = [this, controls, body](int direction) {
            auto* button = new QPushButton(body);
            EditorStyle::decorate(button,direction < 0 ? Symbol::Previous : Symbol::Next,
                direction < 0 ? "Previous frame (hold to repeat)" : "Next frame (hold to repeat)",true);
            button->setAccessibleName(direction < 0 ? "Previous frame" : "Next frame");
            button->setAutoRepeat(true);
            button->setAutoRepeatDelay(420);
            button->setAutoRepeatInterval(140);
            connect(button, &QPushButton::clicked, this, [this, direction] {
                const auto fps = qMax(1, project.canvas.fps);
                const auto position = qRound64((qRound64(playhead * fps / 1000.) + direction) * 1000. / fps);
                seek(qBound<qint64>(0, position, timelineDuration));
            });
            controls->addWidget(button);
        };
        frameButton(-1);
        controls->addWidget(play);
        frameButton(1);
        controls->addWidget(clock,1);
        controls->addWidget(framingButton);
        controls->addWidget(canvasZoom);
        auto* canvasButton = new QPushButton("Canvas");
        EditorStyle::decorate(canvasButton,Symbol::Canvas,"Canvas, Auto Fill, background and foreground size");
        connect(canvasButton, &QPushButton::clicked, this, &Studio::configureCanvas);
        auto* templatesButton = new QPushButton("Templates");
        auto* templateMenu = new QMenu(templatesButton);
        connect(templateMenu, &QMenu::aboutToShow, this, [this, templateMenu] {
            templateMenu->clear();
            templateMenu->addAction("Finishing presets…", this, &Studio::finishingPresets);
            templateMenu->addAction("TikTok · Auto Fill + Studio HQ", this, &Studio::applyQuickTikTokTemplate);
            templateMenu->addAction("Save current setup as named template…", this, &Studio::saveNamedStudioTemplate);
            templateMenu->addAction("Delete named editing template…", this, [this] {
                QSettings store;
                store.beginGroup("editorTemplates");
                QStringList names;
                for (const auto& key : store.childKeys())
                    names.append(QString::fromUtf8(QByteArray::fromHex(key.toLatin1())));
                if (names.isEmpty()) return;
                bool ok = false;
                const auto name = QInputDialog::getItem(this, "Delete editing template", "Template", names, 0, false, &ok);
                if (ok && QMessageBox::question(this, "Delete template", "Delete " + name + "?") == QMessageBox::Yes)
                    store.remove(QString::fromLatin1(name.toUtf8().toHex()));
            });
            templateMenu->addAction("Apply from original Studio library…", this, &Studio::applyEditingTemplateFromStudio);
            QSettings store;
            store.beginGroup("editorTemplates");
            if (!store.childKeys().isEmpty())
                templateMenu->addSeparator();
            for (const auto& key : store.childKeys()) {
                const auto name = QString::fromUtf8(QByteArray::fromHex(key.toLatin1()));
                templateMenu->addAction(name, this, [this, key] {
                    QSettings saved;
                    const auto bytes = saved.value("editorTemplates/" + key).toByteArray();
                    applyTemplateSettings(QJsonDocument::fromJson(bytes).object(), QDir::current(), "Saved editing template");
                });
            }
        });
        templatesButton->setMenu(templateMenu);
        auto* looksButton = new QPushButton("Filters");
        looksButton->setToolTip("Apply a Studio filter to the timeline");
        auto* looksMenu = new QMenu(looksButton);
        const auto profiles = studioFxProfiles();
        for (auto it = profiles.constBegin(); it != profiles.constEnd(); ++it) {
            const auto name = it.key();
            const auto stack = it.value().toArray();
            looksMenu->addAction(name, this, [this, name, stack] {
                auto next = project;
                next.studioFx = stack;
                commit("Studio filter: " + name, std::move(next), selected);
            });
        }
        looksButton->setMenu(looksMenu);
        auto* heading = new QHBoxLayout;
        heading->setSpacing(5);
        heading->addWidget(previewTitle, 1);
        heading->addWidget(canvasButton);
        heading->addWidget(templatesButton);
        heading->addWidget(looksButton);
        auto* more = EditorStyle::tool(body,Symbol::More,"Templates and Studio filters");
        auto* menu = new QMenu(more);
        templateMenu->setTitle("Templates");
        looksMenu->setTitle("Studio filters");
        menu->addMenu(templateMenu);
        menu->addMenu(looksMenu);
        more->setMenu(menu);
        more->setPopupMode(QToolButton::InstantPopup);
        heading->addWidget(more);
        heading->addWidget(EditorStyle::divider(body));
        playbackQuality = new QComboBox;
        playbackQuality->setAccessibleName("Timeline preview quality");
        playbackQuality->setObjectName("previewQuality");
        addPreviewQualities(playbackQuality);
        const QStringList concise{"Auto","360p","480p","720p","1080p","Native","Full FX","Smooth"};
        for (int i = 0; i < playbackQuality->count() && i < concise.size(); ++i) {
            if (playbackQuality->itemData(i).toInt() != PreviewSettings::smoothChoice)
                playbackQuality->setItemData(i,playbackQuality->itemText(i),Qt::ToolTipRole);
            playbackQuality->setItemText(i,concise.at(i));
        }
        playbackQuality->setToolTip("Set paused and playing timeline quality together. Export resolution is independent.");
        auto* previewOptions = new QPushButton;
        EditorStyle::decorate(previewOptions,Symbol::Settings,"Playback quality and preview settings",true);
        EditorStyle::watchWidth(body,[templatesButton,looksButton,more](int width) {
            const bool compact = width < 650;
            more->setVisible(compact);
            templatesButton->setVisible(!compact);
            looksButton->setVisible(!compact);
        });
        heading->addWidget(playbackQuality);
        heading->addWidget(previewOptions);
        auto* focusView = EditorStyle::tool(body, Symbol::Focus, "Focus view  ·  Hide or restore side panels");
        focusView->setCheckable(true);
        focusView->setObjectName("focusViewer");
        heading->addWidget(focusView);
        layout->addLayout(heading);
        layout->addWidget(monitor, 1);
        manualProgressPanel = new QWidget(body);
        manualProgressPanel->setObjectName("manualPrerenderProgress");
        auto* manualLayout = new QVBoxLayout(manualProgressPanel);
        manualLayout->setContentsMargins(0, 2, 0, 2);
        manualProgressText = new QLabel(manualProgressPanel);
        manualProgressText->setWordWrap(true);
        manualProgressText->setTextFormat(Qt::PlainText);
        manualLayout->addWidget(manualProgressText);
        auto* manualRow = new QHBoxLayout;
        manualProgressBar = new QProgressBar(manualProgressPanel);
        manualProgressBar->setRange(0, 100);
        manualProgressBar->setAccessibleName("Pre-render progress");
        manualRow->addWidget(manualProgressBar, 1);
        manualCancel = new QPushButton("Cancel pre-render", manualProgressPanel);
        connect(manualCancel, &QPushButton::clicked, this, [this] {
            if (manualRenderer.isRunning()) {
                manualCancel->setEnabled(false);
                manualProgressText->setText("Cancelling pre-render…");
                manualRenderer.cancel();
            } else {
                manualProgressPanel->hide();
            }
        });
        manualRow->addWidget(manualCancel);
        manualLayout->addLayout(manualRow);
        layout->addWidget(manualProgressPanel);
        manualProgressPanel->hide();
        layout->addWidget(slider);
        layout->addLayout(controls);
        auto* previewPanel = dock("VIDEO PREVIEW", Qt::TopDockWidgetArea, body);
        splitDockWidget(findChild<QDockWidget*>("MEDIA LIBRARY"), previewPanel, Qt::Horizontal);
        connect(previewOptions, &QPushButton::clicked, this, &Studio::configurePreview);
        const auto selectQuality = [this] {
            const auto prior = previewSettings;
            previewSettings.longEdge = playbackQuality->currentData().toInt();
            pausedQuality = -3;
            savePreviewSettings(prior);
        };
        connect(playbackQuality, &QComboBox::currentIndexChanged, this, selectQuality);
        connect(playbackQuality, &QComboBox::activated, this, [this, selectQuality] {
            // Activating the current value also clears a separate paused override.
            if (pausedQuality != -3) selectQuality();
        });
        connect(play, &QPushButton::clicked, this, &Studio::togglePlayback);
        connect(framingButton, &QPushButton::toggled, this, [this](bool enabled) {
            if (enabled && hasSelection()) {
                const auto& clip = project.clips.at(framingTarget());
                if (sourceMode || playhead < clip.timelineStartMs || playhead >= clip.timelineEndMs())
                    seek(clip.timelineStartMs);
                else if (playback)
                    seek(playhead);
            }
            refreshFraming();
        });
        connect(monitor, &PreviewMonitor::framingEdited, this, &Studio::applyFraming);
        monitor->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(monitor, &QWidget::customContextMenuRequested, this, [this](const QPoint& position) {
            if (!hasSelection() || project.clips.at(selected).track < 0)
                return;
            QMenu menu(this);
            if (project.clips.at(selected).isTitle())
                menu.addAction("Edit title generator…", this, &Studio::editTitleTypography);
            menu.addAction("Color scopes", this, &Studio::openScopes);
            menu.addAction("Move / zoom selected clip", this, [this] {
                framingButton->setChecked(true);
                if (sourceMode || playhead < project.clips.at(selected).timelineStartMs
                    || playhead >= project.clips.at(selected).timelineEndMs())
                    seek(project.clips.at(selected).timelineStartMs);
                else if (playback) seek(playhead);
                refreshFraming();
            });
            menu.addAction("Reset selected clip framing", this, [this] {
                framingButton->setChecked(true);
                if (sourceMode || playhead < project.clips.at(selected).timelineStartMs
                    || playhead >= project.clips.at(selected).timelineEndMs())
                    seek(project.clips.at(selected).timelineStartMs);
                else if (playback)
                    seek(playhead);
                applyFraming(ClipTransform{});
            });
            menu.exec(monitor->mapToGlobal(position));
        });
        connect(slider, &QSlider::valueChanged, this, [this](int value) {
            const auto position = qRound64(displayDuration() * (value / double(slider->maximum())));
            if (sourceMode)
                monitor->transport()->setPosition(position);
            else if (slider->isSliderDown())
                dragPlayhead(position);
            else
                seek(position);
        });
        connect(slider, &QSlider::sliderReleased, this, [this] {
            if (!sourceMode && nextDragPosition) seek(*nextDragPosition);
            dragInFlight = false;
        });
    }

    void buildLibrary()
    {
        auto* body = new QWidget;
        auto* layout = new QVBoxLayout(body);
        body->setMinimumWidth(195);
        auto* add = new QPushButton("Import");
        add->setProperty("primary", true);
        EditorStyle::decorate(add,EditorStyle::Symbol::Import,"Import media");
        append = new QPushButton("Add at playhead");
        auto* browse = new QPushButton("Large view");
        browse->setToolTip("Open large thumbnails and a source viewer");
        browse->setObjectName("browseImports");
        auto* buttons = new QHBoxLayout;
        buttons->addWidget(add, 1);
        buttons->addWidget(browse);
        layout->addLayout(buttons);
        library = new ProjectMedia(layout);
        EditorStyle::watchWidth(body,[add,browse](int width) {
            const bool wide = width >= 312;
            add->setText(wide ? "Import media…" : "Import");
            browse->setIcon(wide ? EditorStyle::icon(EditorStyle::Symbol::Grid) : QIcon{});
        });
        connect(browse, &QPushButton::clicked, this, [this] {
            if (project.media.isEmpty()) {
                statusBar()->showMessage("Import media to open large view.", 4000);
                return;
            }
            stopPlayback();
            monitor->pause();
            const auto row = browseImports(this, project.media, library->currentRow());
            if (row >= 0 && row < library->count()) {
                library->clearFilters();
                const bool same = row == library->currentRow();
                library->setCurrentRow(row);
                if (same) previewSource(project.media.at(row));
            }
        });
        layout->addWidget(library, 1);
        layout->addWidget(append);
        auto* resources = EditorStyle::resourceBrowser();
        resources->addTab(body, "Project Media");
        QList<CatalogTile> effects;
        for (const auto& style : impactStyles())
            effects.append({CatalogKind::Impact, style.id, style.name, "Impacts"});
        for (const auto& effect : creativeTools())
            effects.append({CatalogKind::Effect, QString::fromUtf8(effect.id), QString::fromUtf8(effect.description),
                QString::fromUtf8(effect.category)});
        for (const auto& name : studioFxNames()) {
            if (name.startsWith("3D LUT")) continue; // A LUT needs its file before it can be previewed.
            const QJsonArray stack{QJsonObject{{"name", name}, {"amount", 50}}};
            effects.append({CatalogKind::Studio, "studio." + name, name, "Project FX", {{"effects", stack}}});
        }
        QList<CatalogTile> transitions;
        for (const auto& style : libraryTransitions())
            transitions.append({CatalogKind::Transition, style, transitionLabel(style), transitionCategory(style)});
        resources->addTab(buildCatalogPage(effects, "favoriteEffects"), "Video FX");
        resources->addTab(buildCatalogPage(transitions, "favoriteTransitions"), "Transitions");

        auto* typography = buildCatalogPage({
            {CatalogKind::Text, "clean", "Clean title", "Titles"},
            {CatalogKind::Text, "editorial", "Editorial", "Titles"},
            {CatalogKind::Text, "neon", "Neon glow", "Titles"},
            {CatalogKind::Text, "outline", "Bold outline", "Titles"}});
        auto* titleActions = new QHBoxLayout;
        auto* addTitleButton = new QPushButton("Add title…");
        auto* editTypographyButton = new QPushButton("Edit title…");
        titleActions->addWidget(addTitleButton);
        titleActions->addWidget(editTypographyButton);
        static_cast<QVBoxLayout*>(typography->layout())->addLayout(titleActions);
        connect(addTitleButton, &QPushButton::clicked, this, &Studio::addTitle);
        connect(editTypographyButton, &QPushButton::clicked, this, &Studio::editTitleTypography);
        resources->addTab(typography, "Text");
        resources->addTab(buildCatalogPage({
            {CatalogKind::Generator, "black", "Black", "Solid colors"},
            {CatalogKind::Generator, "white", "White", "Solid colors"},
            {CatalogKind::Generator, "purple", "Purple gradient", "Gradients"}}), "Media Generators");

        auto presetFolder = std::make_shared<QString>(cazyProjectsDirectory());
        auto refreshProfiles = std::make_shared<std::function<void()>>();
        auto* profiles = buildCatalogPage({}, {}, [presetFolder] {
            QList<CatalogTile> tiles;
            const auto builtIn = studioFxProfiles();
            for (auto preset = builtIn.begin(); preset != builtIn.end(); ++preset) {
                if (!preset.value().toArray().isEmpty())
                    tiles.append({CatalogKind::Profile, preset.key(), preset.key(), "Studio visual profiles",
                        QJsonObject{{"effects", preset.value()}}});
            }
            for (const auto& file : QDir(*presetFolder).entryInfoList({"*.cazyfx.json"}, QDir::Files | QDir::Readable)) {
                QString error;
                const auto preset = readEffectPreset(file.absoluteFilePath(), error);
                auto name = file.fileName();
                name.chop(QString(".cazyfx.json").size());
                if (!preset.isEmpty())
                    tiles.append({CatalogKind::Preset, name, name, "Saved clip presets", preset});
            }
            return tiles;
        }, refreshProfiles.get());
        auto* choosePresetFolder = new QPushButton("Preset folder…");
        static_cast<QVBoxLayout*>(profiles->layout())->addWidget(choosePresetFolder);
        connect(choosePresetFolder, &QPushButton::clicked, this, [this, refreshProfiles, presetFolder] {
            const auto folder = QFileDialog::getExistingDirectory(this, "Browse effect presets", *presetFolder);
            if (!folder.isEmpty()) {
                *presetFolder = folder;
                (*refreshProfiles)();
            }
        });
        resources->addTab(profiles, "Presets");
        connect(resources, &QTabWidget::currentChanged, profiles, [resources, profiles, refreshProfiles](int index) {
            if (resources->widget(index) == profiles)
                (*refreshProfiles)();
        });
        const auto addCommands = [this, resources](const QString& title,
                std::initializer_list<std::pair<QString, std::function<void()>>> commands) {
            auto* page = new QWidget(resources);
            auto* column = new QVBoxLayout(page);
            for (const auto& [label, command] : commands) {
                auto* button = new QPushButton(label, page);
                connect(button, &QPushButton::clicked, this, command);
                column->addWidget(button);
            }
            column->addStretch();
            resources->addTab(page, title);
        };
        addCommands("Audio FX", {{"Track mix and audio effects…", [this] { adjustMix(); }}});
        addCommands("Templates", {{"Finishing presets…", [this] { finishingPresets(); }},
                                  {"TikTok Auto Fill + Studio HQ", [this] { applyQuickTikTokTemplate(); }},
                                  {"Save named template…", [this] { saveNamedStudioTemplate(); }},
                                  {"Apply template file…", [this] { applyEditingTemplate(false); }},
                                  {"Save template file…", [this] { saveEditingTemplate(); }},
                                  {"Apply from Studio library…", [this] { applyEditingTemplate(true); }}});
        dock("MEDIA LIBRARY", Qt::LeftDockWidgetArea, resources);
        connect(add, &QPushButton::clicked, this, &Studio::importMedia);
        connect(append, &QPushButton::clicked, this, &Studio::appendClip);
        connect(library, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
            if (item)
                previewSource(item->data(Qt::UserRole).toString());
            else
                append->setEnabled(false);
        });
        connect(library, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
            const auto path = item->data(Qt::UserRole).toString();
            if (!sourceMode || path != previewedSource || !previewedFile.intact()
                || (previewedOriginal && !previewedOriginal->unchanged())
                || (isStillImage(path) ? stillSource != path : monitor->transport()->error() != QMediaPlayer::NoError))
                previewSource(path);
        });
        connect(library, &QListWidget::itemDoubleClicked, this, [this] { appendClip(); });
        library->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(library,&QWidget::customContextMenuRequested,this,[this](QPoint pos) {
            const auto* row = library->itemAt(pos);
            const auto path = row ? row->data(Qt::UserRole).toString() : QString{};
            QMenu actions(this);
            if (!path.isEmpty()) {
                const auto count = std::count_if(project.clips.cbegin(),project.clips.cend(),
                    [&](const EditClip& clip) { return clip.path == path; });
                if (count)
                    actions.addAction(QString("Select uses on timeline (%1)").arg(count),this,[this,path] { selectSourceUses(path); });
                else
                    actions.addAction("Remove unused source from project",this,[this,path] { removeUnusedSource(path); });
                actions.addAction("Open containing folder",this,[this,path] {
                    const QFileInfo file(resolveCazyAsset(path,cazyStorageConfig()));
                    if (!file.dir().exists() || !QDesktopServices::openUrl(QUrl::fromLocalFile(file.absolutePath())))
                        statusBar()->showMessage("Could not open the folder. Check the source location.",5000);
                });
                actions.addAction("Copy source path",this,[path] {
                    QApplication::clipboard()->setText(QDir::toNativeSeparators(path));
                });
                actions.addSeparator();
            }
            actions.addAction("Refresh thumbnails",library,&ProjectMedia::invalidateThumbnails);
            actions.exec(library->viewport()->mapToGlobal(pos));
        });
    }

    void selectSourceUses(const QString& path)
    {
        if (path.isEmpty() || !finishInspectorEdit()) return;
        int first = -1;
        QSet<int> uses;
        for (int i=0;i<project.clips.size();++i) {
            const auto& clip = project.clips.at(i);
            if (clip.path != path) continue;
            uses.insert(i);
            if (first < 0 || clip.timelineStartMs < project.clips.at(first).timelineStartMs) first = i;
        }
        if (first < 0) return;
        multiSelection = std::move(uses);
        focusClip(first,true);
        timeline->setFocus();
        statusBar()->showMessage(QString("Selected %1 uses of %2").arg(multiSelection.size()).arg(QFileInfo(path).fileName()),4500);
    }

    void removeUnusedSource(const QString& path)
    {
        if (path.isEmpty() || !finishInspectorEdit() || !project.media.contains(path)) return;
        for (const auto& clip : std::as_const(project.clips))
            if (clip.path == path) return;
        auto next = project;
        next.media.removeAll(path);
        commit("Remove unused source",std::move(next),selected,multiSelection);
        statusBar()->showMessage("Removed from this project. The file remains on disk.",4500);
    }

    QWidget* buildCatalogPage(const QList<CatalogTile>& fixed, const QString& favoriteKey = {},
        std::function<QList<CatalogTile>()> dynamic = {}, std::function<void()>* refresh = nullptr)
    {
        auto* page = new QWidget;
        auto* layout = new QVBoxLayout(page);
        auto* search = new QLineEdit(page);
        search->setObjectName("catalogSearch");
        search->setPlaceholderText("Search names and categories");
        search->addAction(EditorStyle::icon(EditorStyle::Symbol::Search),QLineEdit::LeadingPosition);
        search->setAccessibleName("Search names and categories");
        search->setClearButtonEnabled(true);
        layout->addWidget(search);
        const bool effectPage = favoriteKey == "favoriteEffects";
        if (effectPage) {
            search->setPlaceholderText("Search FX, slow motion, glow…");
            auto* shortcuts = new QWidget(page);
            shortcuts->setObjectName("speedSearchResults");
            auto* access = new QVBoxLayout(shortcuts);
            access->setContentsMargins(0, 0, 0, 0);
            auto* smooth = new QPushButton("Smooth slow motion…", shortcuts);
            smooth->setObjectName("openClipSpeed");
            smooth->setToolTip("Change clip speed or generate intermediate frames with optical flow.");
            auto* ramp = new QPushButton("Speed ramp…", shortcuts);
            ramp->setObjectName("openClipRamp");
            ramp->setToolTip("Edit speed keyframes or insert a timed slow section.");
            auto* flow = new QPushButton("Optical flow / Selected clips…", shortcuts);
            flow->setObjectName("openFrameInterpolation");
            flow->setToolTip("Set frame interpolation across selected videos without changing their speed.");
            auto* lab = new QPushButton("Frame generation / Final output…", shortcuts);
            lab->setToolTip("RIFE frame generation for the finished timeline");
            lab->setObjectName("openFrameGeneration");
            for (auto* action : {smooth, ramp, flow, lab}) access->addWidget(action);
            connect(smooth, &QPushButton::clicked, this, &Studio::editSimpleSpeed);
            connect(ramp, &QPushButton::clicked, this, &Studio::editVelocityCurve);
            connect(flow, &QPushButton::clicked, this, &Studio::editFrameInterpolation);
            connect(lab, &QPushButton::clicked, this, &Studio::openQualityLab);
            shortcuts->hide();
            connect(search, &QLineEdit::textChanged, shortcuts, [shortcuts](const QString& query) {
                shortcuts->setVisible(isSpeedQuery(query));
            });
            layout->addWidget(shortcuts);
        }
        auto* categoryLine = new QHBoxLayout;
        auto* categories = new QComboBox(page);
        categories->setObjectName("presetCategory");
        categories->setAccessibleName("Preset categories");
        categories->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        categories->setMinimumContentsLength(7);
        categoryLine->addWidget(categories,1);
        auto* total = new QLabel;
        total->setProperty("role","muted");
        total->setAccessibleName("Matching presets");
        categoryLine->addWidget(total);
        auto* favorite = new QPushButton(page);
        favorite->setCheckable(true);
        favorite->setObjectName("favoriteToggle");
        EditorStyle::decorate(favorite, EditorStyle::Symbol::Star, "Add to favorites", true);
        favorite->setVisible(!favoriteKey.isEmpty());
        favorite->setEnabled(false);
        categoryLine->addWidget(favorite);
        layout->addLayout(categoryLine);
        auto* grid = new CatalogGrid(page);
        grid->setObjectName("visualGrid");
        grid->setAccessibleName("Visual presets");
        layout->addWidget(grid, 1);
        const auto settingsKey = "browser/" + favoriteKey;
        auto favorites = std::make_shared<QStringList>(
            persistent && !favoriteKey.isEmpty() ? QSettings().value(settingsKey).toStringList() : QStringList{});
        if (effectPage) {
            if (persistent) {
                *favorites += QSettings().value("effects/favorites").toStringList();
                favorites->removeDuplicates();
            }
            effectFavorites = favorites;
            auto* editStack = new QPushButton("Effects and keyframes", page);
            EditorStyle::decorate(editStack,EditorStyle::Symbol::Preset,"Edit the selected clip’s effects and keyframes");
            editStack->setObjectName("editClipStack");
            connect(editStack, &QPushButton::clicked, this, &Studio::manageEffects);
            layout->addWidget(editStack);
        }
        const auto updateFavorite = [grid, favorite, favorites] {
            const auto* item = grid->currentItem();
            favorite->setEnabled(item);
            const bool pinned = item && favorites->contains(grid->tile(item).id);
            favorite->setChecked(pinned);
            favorite->setToolTip(pinned ? "Remove from favorites" : "Add to favorites");
            favorite->setAccessibleName(favorite->toolTip());
        };
        const auto entries = std::make_shared<QList<CatalogTile>>(fixed);
        const auto keywords = std::make_shared<QStringList>();
        const auto filter = [entries, categories, grid, search, favorites, keywords, total, effectPage] {
            if (categories->currentIndex() < 0)
                return;
            const auto category = categories->currentText();
            const auto query = search->text().trimmed();
            QList<CatalogTile> visible;
            for (qsizetype i = 0; i < entries->size(); ++i) {
                const auto& entry = entries->at(i);
                if (category != "All" && (category == "Favorites" ? !favorites->contains(entry.id) : entry.category != category))
                    continue;
                if (query.isEmpty() || matchesCatalogQuery(keywords->at(i), query))
                    visible.append(entry);
            }
            const int matches = int(visible.size()) + (effectPage && isSpeedQuery(query) ? 4 : 0);
            total->setText(matches ? QString::number(matches) : "0");
            total->setAccessibleName(matches ? QString("%1 results").arg(matches) : "No results");
            grid->setTiles(visible);
        };
        const auto reload = [entries, categories, favoriteKey, filter, dynamic, keywords] {
            const auto previous = categories->currentText();
            if (dynamic)
                *entries = dynamic();
            keywords->clear();
            for (const auto& entry : *entries) keywords->append(catalogKeywords(entry));
            QStringList groups;
            for (const auto& entry : *entries)
                if (!groups.contains(entry.category))
                    groups.append(entry.category);
            groups.sort(Qt::CaseInsensitive);
            {
                const QSignalBlocker block(categories);
                categories->clear();
                categories->addItem("All");
                if (!favoriteKey.isEmpty())
                    categories->addItem("Favorites");
                categories->addItems(groups);
                categories->setCurrentIndex(qMax(0,categories->findText(previous)));
            }
            filter();
        };
        connect(search, &QLineEdit::textChanged, page, filter);
        if (effectPage) refreshEffectFavorites = [categories, filter, updateFavorite] {
            if (categories->currentText() == "Favorites") filter();
            updateFavorite();
        };
        connect(categories, &QComboBox::currentIndexChanged, page, filter);
        connect(grid, &QListWidget::currentItemChanged, page, updateFavorite);
        connect(favorite, &QPushButton::clicked, page, [this, grid, favorites, settingsKey, filter, updateFavorite, categories] {
            if (!grid->currentItem())
                return;
            const auto id = grid->tile(grid->currentItem()).id;
            if (!favorites->removeAll(id))
                favorites->append(id);
            if (persistent) {
                QSettings().setValue(settingsKey, *favorites);
                if (settingsKey == "browser/favoriteEffects") QSettings().setValue("effects/favorites", *favorites);
            }
            if (categories->currentText() == "Favorites")
                filter();
            updateFavorite();
        });
        connect(grid, &QListWidget::itemDoubleClicked, this, [this, grid](QListWidgetItem* row) {
            applyVisualPreset(grid->tile(row));
        });
        if (refresh)
            *refresh = reload;
        else
            reload();
        return page;
    }

    void applyVisualPreset(const CatalogTile& tile, qint64 dropTime = -1, int dropTrack = 0)
    {
        if (!finishInspectorEdit()) return;
        if (tile.kind == CatalogKind::Impact) {
            addImpactAt(selected, tile.id, playhead);
            return;
        }
        if (tile.kind == CatalogKind::Studio) {
            editStudioFxWith(tile.name);
            return;
        }
        if (tile.kind == CatalogKind::Effect || tile.kind == CatalogKind::Transition) {
            applyCatalogItem(selected, tile.id, tile.kind == CatalogKind::Transition);
            return;
        }
        auto next = project;
        if (tile.kind == CatalogKind::Profile) {
            next.studioFx = tile.data.value("effects").toArray();
            commit("Apply Studio visual profile", std::move(next), selected);
            return;
        }
        if (tile.kind == CatalogKind::Preset) {
            QString error;
            if (!hasSelection() || !applyCreativePreset(next.clips[selected], tile.data, error)) {
                statusBar()->showMessage(error.isEmpty() ? "Select a timeline clip first." : error, 6000);
                return;
            }
            commit("Apply effect preset", std::move(next), selected);
            return;
        }
        if (tile.kind == CatalogKind::Text && dropTime < 0 && hasSelection() && !next.clips[selected].title.isEmpty()) {
            applyCatalogTypography(next.clips[selected], tile.id);
            commit("Apply typography preset", std::move(next), selected);
            return;
        }
        const auto position = dropTime < 0 ? playhead : dropTime;
        if (position > EditProject::maxTimelineMs - 3000)
            return;
        EditClip clip;
        clip.endMs = clip.sourceDurationMs = 3000;
        clip.timelineStartMs = position;
        clip.track = dropTime < 0 ? qMax(0, targetTrack) : dropTrack;
        if (tile.kind == CatalogKind::Text) {
            clip.title = "Sample Title";
            if (dropTime < 0 && clip.track == 0 && next.videoTracks > 1)
                clip.track = 1;
            applyCatalogTypography(clip, tile.id);
        } else {
            const auto folder = QDir(cazyProjectsDirectory()).filePath("Generated Media");
            const QSize size(next.canvas.width, next.canvas.height);
            clip.path = QDir(folder).filePath(QString("Cazy-%1-%2x%3.png").arg(tile.id).arg(size.width()).arg(size.height()));
            if (!QFileInfo::exists(clip.path)) {
                QDir().mkpath(folder);
                QSaveFile file(clip.path);
                if (!file.open(QIODevice::WriteOnly) || !catalogGenerator(tile.id, size).save(&file, "PNG") || !file.commit()) {
                    statusBar()->showMessage("Could not save generated media.", 6000);
                    return;
                }
            }
            if (!next.media.contains(clip.path))
                next.media.append(clip.path);
        }
        next.clips.append(clip);
        commit(tile.kind == CatalogKind::Text ? "Add styled title" : "Add generated media", std::move(next), int(project.clips.size()));
    }

    void addImpactAt(int index, const QString& id, qint64 time)
    {
        if (!finishInspectorEdit()) return;
        const auto* style = findImpactStyle(id);
        if (!style || index < 0 || index >= project.clips.size() || project.clips.at(index).track < 0
            || project.clips.at(index).isTitle()) {
            statusBar()->showMessage("Select a video or image, or drag the impact onto a clip.", 5500);
            return;
        }
        const auto& clip = project.clips.at(index);
        const bool outside = time < clip.timelineStartMs || time >= clip.timelineEndMs();
        const auto offset = outside ? clip.durationMs() / 2 : time - clip.timelineStartMs;
        const auto position = clip.timelineStartMs + offset;
        auto next = project;
        QString error;
        if (!applyImpact(next.clips[index], id, offset, style->durationMs, 100, true, error)) {
            statusBar()->showMessage(error, 7000);
            return;
        }
        stopPlayback();
        commit("Add " + style->name, std::move(next), index);
        seek(position);
        statusBar()->showMessage(style->name + (outside ? " added at the clip midpoint." : " added at the cursor.")
            + " Adjust its layers in Manage selected clip effects.", 7000);
    }

    void applyCatalogItem(int index, const QString& id, bool transition)
    {
        if (!finishInspectorEdit()) return;
        const auto duration = transition && intactTransition(project, index) ? project.clips.at(index).transitionMs
            : transition ? qMin<qint64>(400, maximumTransition(project, index)) : 0;
        auto action = transition
            ? QJsonObject{{"tool", "transition.library"}, {"parameters", QJsonObject{{"style", id}, {"durationMs", duration}}}}
            : QJsonObject{{"tool", id}};
        action.insert("clipIndex", index);
        QString error;
        if (!applyCreativeActions({action}, &error))
            statusBar()->showMessage(error, 7000);
    }

    void buildTimeline()
    {
        using EditorStyle::Symbol;
        auto* body = new QWidget;
        auto* layout = new QVBoxLayout(body);
        layout->setContentsMargins(7,4,7,6);
        layout->setSpacing(5);
        auto* row = new QHBoxLayout;
        row->setSpacing(5);
        auto* trackMenu = new QMenu(this);
        trackMenu->addAction("Add video track", this, [this] { changeTracks(true, 1); });
        trackMenu->addAction("Add audio track", this, [this] { changeTracks(false, 1); });
        trackMenu->addAction("Remove outermost empty video track", this, [this] { changeTracks(true, -1); });
        trackMenu->addAction("Remove outermost empty audio track", this, [this] { changeTracks(false, -1); });
        trackMenu->addSeparator();
        markerMenu = trackMenu->addMenu(tr("Markers and highlights"));
        filmstrips = trackMenu->addAction(EditorStyle::icon(Symbol::Video), tr("Show timeline filmstrips"));
        filmstrips->setObjectName("timelineFilmstrips");
        filmstrips->setToolTip(tr("Show source frames along video clips. Thumbnails follow trims and speed changes."));
        filmstrips->setCheckable(true);
        auto* stripToggle = EditorStyle::tool(body, Symbol::Video, filmstrips->text());
        stripToggle->setObjectName("toggleTimelineFilmstrips");
        stripToggle->setDefaultAction(filmstrips);
        auto* tracks = new QPushButton("Tracks");
        tracks->setMenu(trackMenu);
        auto* title = new QPushButton("Add title…");
        auto* transition = new QPushButton("Transition…");
        cut = new QPushButton("Split");
        duplicate = new QPushButton("Duplicate");
        remove = new QPushButton("Remove");
        ripple = new QPushButton("Ripple delete");
        ripple->setCheckable(true);
        auto* snap = new QPushButton("Snap");
        snap->setCheckable(true);
        snap->setChecked(true);
        tracks->setText("Tracks");
        title->setText("Title");
        transition->setText("Transition");
        ripple->setText("Ripple");
        EditorStyle::decorate(tracks,Symbol::Tracks,"Add or remove video and audio tracks");
        EditorStyle::decorate(title,Symbol::Text,"Add a title");
        EditorStyle::decorate(transition,Symbol::Transition,"Add, adjust or remove a transition");
        EditorStyle::decorate(cut,Symbol::Split,"Split selected clips at the playhead");
        EditorStyle::decorate(duplicate,Symbol::Duplicate,"Duplicate selected clips");
        EditorStyle::decorate(remove,Symbol::Remove,"Remove selected clips",true);
        EditorStyle::decorate(ripple,Symbol::Ripple,"Ripple delete closes the gap after removal");
        EditorStyle::decorate(snap,Symbol::Snap,"Snap to clips, beats and markers");
        auto* velocity = new QPushButton("Speed");
        velocity->setObjectName("timelineSpeed");
        EditorStyle::decorate(velocity,Symbol::Clock,"Speed ramp and smooth slow motion");
        auto* speeds = new QMenu(velocity);
        speeds->addAction("Speed ramp…",this,&Studio::editVelocityCurve);
        speeds->addAction("Speed / Smooth slow motion…",this,&Studio::editSimpleSpeed);
        speeds->addAction("Frame interpolation for selection…",this,&Studio::editFrameInterpolation);
        velocity->setMenu(speeds);
        auto* impact = new QPushButton("Impact");
        impact->setObjectName("timelineImpact");
        EditorStyle::decorate(impact,Symbol::Effects,"Create an impact at the playhead or sync to music");
        connect(impact,&QPushButton::clicked,this,&Studio::designImpact);
        exportButton = new QPushButton("Export");
        exportButton->setProperty("primary", true);
        EditorStyle::decorate(exportButton, EditorStyle::Symbol::Export, "Export or render this timeline");
        for (auto* button : {tracks,title,transition,velocity,impact}) {
            button->setFlat(true);
            row->addWidget(button);
        }
        row->addWidget(EditorStyle::divider(body));
        for (auto* button : {cut,duplicate,remove}) { button->setFlat(true); row->addWidget(button); }
        row->addWidget(EditorStyle::divider(body));
        for (auto* button : {ripple,snap}) row->addWidget(button);
        row->addStretch();
        auto* zoom = new QSlider(Qt::Horizontal);
        zoom->setRange(0, 100);
        zoom->setFixedWidth(105);
        zoom->setAccessibleName("Timeline zoom");
        auto* fit = new QPushButton("Fit");
        EditorStyle::decorate(fit,Symbol::Fit,"Fit the timeline in view");
        fit->setFlat(true);
        EditorStyle::watchWidth(body,[title,transition,velocity,impact,tracks,fit,copy=duplicate,split=cut](int width) {
            const bool compact = width < 1110;
            const auto name = [compact](QPushButton* button,const char* label) {
                const QString desired = compact ? QString{} : QString::fromUtf8(label);
                if (button->text() != desired) button->setText(desired);
            };
            name(tracks,"Tracks"); name(title,"Title"); name(transition,"Transition"); name(velocity,"Speed");
            name(impact,"Impact"); name(copy,"Duplicate"); name(split,"Split"); name(fit,"Fit");
        });
        auto* addMarker = EditorStyle::tool(body, Symbol::Marker, tr("Mark moment (M) · Shift+M for highlights"));
        addMarker->setObjectName("markTimelineMoment");
        connect(addMarker, &QToolButton::clicked, this, [this] { placeMarker(playhead); });
        EditorStyle::watchWidth(body, [addMarker](int width) { addMarker->setVisible(width >= 850); });
        row->addWidget(addMarker);
        row->addWidget(stripToggle);
        row->addWidget(zoom);
        row->addWidget(fit);
        layout->addLayout(row);
        timeline = new TimelineView;
        connect(filmstrips, &QAction::toggled, timeline, &TimelineView::setFilmstrips);
        filmstrips->setChecked(persistent && QSettings().value("timeline/filmstrips", false).toBool());
        connect(filmstrips, &QAction::toggled, this, [this](bool enabled) {
            if (persistent) QSettings().setValue("timeline/filmstrips", enabled);
        });
        layout->addWidget(timeline, 1);
        dock("TIMELINE", Qt::BottomDockWidgetArea, body);
        connect(title, &QPushButton::clicked, this, &Studio::addTitle);
        connect(transition, &QPushButton::clicked, this, &Studio::addTransition);
        connect(cut, &QPushButton::clicked, this, &Studio::splitSelection);
        connect(duplicate, &QPushButton::clicked, this, &Studio::duplicateSelection);
        connect(remove, &QPushButton::clicked, this, &Studio::deleteSelection);
        connect(snap, &QPushButton::toggled, timeline, &TimelineView::setSnapping);
        connect(exportButton, &QPushButton::clicked, this, &Studio::exportProject);
        connect(timeline, &TimelineView::clipSelected, this, &Studio::selectClip);
        connect(timeline, &TimelineView::clipDoubleClicked, this, &Studio::selectClipPlaybackRange);
        connect(timeline, &TimelineView::editSpeedRequested, this, [this](int index, bool ramp) {
            if (index != selected) selectClip(index);
            if (index != selected) return;
            if (ramp) editVelocityCurve();
            else editSimpleSpeed();
        });
        connect(timeline, &TimelineView::editEffectsRequested, this, [this](int index) {
            if (index != selected) selectClip(index);
            if (index != selected) return;
            manageEffects();
        });
        connect(timeline, &TimelineView::pasteAttributesRequested, this, [this](int index) {
            if (index != selected && !multiSelection.contains(index)) selectClip(index);
            if (index == selected || multiSelection.contains(index)) pasteAttributes();
        });
        connect(timeline, &TimelineView::editTransitionRequested, this, [this](int index) {
            if (index != selected) selectClip(index);
            if (index == selected) addTransition();
        });
        connect(timeline, &TimelineView::editTitleRequested, this, [this](int index) {
            selectClip(index);
            if (index != selected || inspector->hasDraft()) return;
            editTitleTypography();
        });
        timeline->setAcceptDrops(true);
        timeline->viewport()->setAcceptDrops(true);
        connect(timeline, &TimelineView::effectDropped, this, &Studio::applyCatalogItem);
        connect(timeline, &TimelineView::impactDropped, this, &Studio::addImpactAt);
        connect(timeline, &TimelineView::generatedPresetDropped, this,
            [this](const QString& id, bool title, qint64 position, int track) {
                const QStringList known = title ? QStringList{"clean", "editorial", "neon", "outline"}
                    : QStringList{"black", "white", "purple"};
                if (known.contains(id))
                    applyVisualPreset({title ? CatalogKind::Text : CatalogKind::Generator, id, {}, {}}, position, track);
            });
        connect(zoom, &QSlider::valueChanged, timeline, &TimelineView::setZoomPercent);
        connect(fit, &QPushButton::clicked, timeline, [timeline = timeline, zoom] {
            zoom->setValue(0);
            timeline->setZoomPercent(0);
        });
        connect(timeline, &TimelineView::clipSelectionModified, this, &Studio::modifyClipSelection);
        connect(timeline, &TimelineView::seekRequested, this, [this](qint64 position) {
            playSelectedRange = false;
            if (timeline->draggingPlayhead()) dragPlayhead(position);
            else seek(position);
        });
        connect(timeline, &TimelineView::editRangeRequested, this, [this](qint64 start, qint64 end) {
            copilotContext.rangeStartMs = start;
            copilotContext.rangeEndMs = end;
            playSelectedRange = end > start;
            rangeFollowsClips = false;
            showCopilotRange();
        });
        connect(timeline, &TimelineView::trackSelected, this, [this](int track) { targetTrack = track; });
        connect(timeline, &TimelineView::trackDeletionRequested, this, &Studio::deleteTimelineTrack);
        connect(timeline, &TimelineView::trackGainRequested, this, &Studio::setTimelineTrackGain);
        connect(timeline, &TimelineView::trackMuteRequested, this, [this](int track) {
            const double gain = project.trackVolumes.value(track, 1.);
            setTimelineTrackGain(track, gain > 0 ? 0. : project.mutedTrackGains.value(track, 1.));
        });
        connect(timeline, &TimelineView::clipPlacementRequested, this, &Studio::placeClip);
        connect(timeline, &TimelineView::clipTrimRequested, this, &Studio::trimSelection);
        connect(timeline, &TimelineView::clipSpeedRequested, this, &Studio::changeClipSpeed);
        connect(timeline, &TimelineView::clipBoxSelectionRequested, this, [this](const QSet<int>& indices) {
            if (!finishInspectorEdit()) return;
            multiSelection = indices;
            if (indices.isEmpty()) {
                selected = -1;
                timeline->setSelectedClip(-1);
                timeline->setSelectedClips({});
                inspector->clear();
                updateControls();
            } else focusClip(*std::min_element(indices.cbegin(), indices.cend()), false);
        });
        connect(timeline, &TimelineView::clipFadeRequested, this, [this](int index, bool in, qint64 duration) {
            if (index < 0 || index >= project.clips.size() || !finishInspectorEdit()) return;
            auto next = project;
            for (const int item : linkedEvents(index)) {
                auto& clip = next.clips[item];
                const auto span = qBound(0LL, duration, clip.durationMs());
                if (clip.track >= 0) {
                    (in ? clip.fadeInMs : clip.fadeOutMs) = span;
                    (in ? clip.videoInFade : clip.videoOutFade) = {};
                }
                if (clip.track < 0 || clip.builtInAudioEnabled()) {
                    (in ? clip.audioFadeInMs : clip.audioFadeOutMs) = span;
                    (in ? clip.audioInFade : clip.audioOutFade) = {};
                }
            }
            commit(in ? "Set fade in" : "Set fade out", std::move(next), index);
        });
    }

    void stageAsset()
    {
        const auto source = QFileDialog::getOpenFileName(this, "Choose a file to stage");
        if (!source.isEmpty() && !assetTransfer)
            startAssetTransfer(source, true);
    }

    void startNextArchiveTransfer()
    {
        if (!assetTransfer && !pendingArchiveAssets.isEmpty()) {
            const auto source = pendingArchiveAssets.takeFirst();
            startAssetTransfer(source, false);
        }
    }

    void queueArchiveAssets(const QList<EditClip>& clips)
    {
        const auto config = cazyStorageConfig();
        if (!config.autoCache || config.primary.isEmpty() || config.secondary.isEmpty())
            return;
        for (const auto& clip : clips)
            if (!clip.isTitle() && !clip.path.isEmpty() && clip.path != transferringAsset
                && !pendingArchiveAssets.contains(clip.path))
                pendingArchiveAssets.append(clip.path);
        startNextArchiveTransfer();
    }

    void startAssetTransfer(const QString& source, bool manual)
    {
        transferringAsset = source;
        const auto config = cazyStorageConfig();
        auto* watcher = new QFutureWatcher<CazyStagedAsset>(this);
        assetTransfer = watcher;
        stageAction->setEnabled(false);
        cancelStageAction->setEnabled(true);
        transferLabel->setText("Checking media cache…");
        transferLabel->show();
        connect(watcher, &QFutureWatcher<CazyStagedAsset>::progressValueChanged, this, [this, source](int percent) {
            transferLabel->setText(QString("Staging %1 · %2%").arg(QFileInfo(source).fileName()).arg(percent));
        });
        connect(watcher, &QFutureWatcher<CazyStagedAsset>::finished, this, [this, watcher, manual] {
            const bool cancelled = watcher->isCanceled();
            const auto result = cancelled ? CazyStagedAsset{} : watcher->result();
            watcher->deleteLater();
            assetTransfer = nullptr;
            transferringAsset.clear();
            stageAction->setEnabled(true);
            cancelStageAction->setEnabled(false);
            transferLabel->hide();
            if (manual && !cancelled) {
                if (result.error.isEmpty()) {
                    statusBar()->showMessage(result.reused ? "Asset already available on the primary drive." : "Verified asset staged.", 8000);
                    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(result.file).absolutePath()));
                } else {
                    QMessageBox::warning(this, "Stage asset", result.error);
                }
            } else if (!result.error.isEmpty()) {
                statusBar()->showMessage("Using the original media. " + result.error, 6000);
            }
            startNextArchiveTransfer();
        });
        watcher->setFuture(QtConcurrent::run([source, config, manual](QPromise<CazyStagedAsset>& job) {
            if (manual || cazyArchiveAsset(source, config))
                job.addResult(stageCazyAsset(source, config, &job));
            else
                job.addResult(CazyStagedAsset{});
        }));
    }


    void editStorage()
    {
        const auto current = cazyStorageConfig();
        QDialog dialog(this);
        dialog.setWindowTitle("Storage and Resources");
        auto* form = new QFormLayout(&dialog);
        auto* primary = new QLineEdit(current.primary, &dialog);
        auto* secondary = new QLineEdit(current.secondary, &dialog);
        auto* automatic = new QCheckBox("Stage archive media used on the timeline", &dialog);
        automatic->setChecked(current.autoCache);
        auto* minimum = new EditorNumberField<QSpinBox>(&dialog);
        minimum->setRange(0, 2 * 1024 * 1024);
        minimum->setValue(int(qMin<qint64>(minimum->maximum(), current.minimumCacheBytes / (1024LL * 1024))));
        minimum->setSuffix(" MiB");
        minimum->setEnabled(current.autoCache);
        connect(automatic, &QCheckBox::toggled, minimum, &QSpinBox::setEnabled);
        auto* reserve = new EditorNumberField<QSpinBox>(&dialog);
        reserve->setRange(0, 100000);
        reserve->setValue(int(qMin<qint64>(100000, current.reserveBytes / (1024LL * 1024 * 1024))));
        reserve->setSuffix(" GiB");
        auto* status = new QLabel(&dialog);
        status->setWordWrap(true);
        const auto update = [primary, secondary, reserve, status] {
            const auto line = [](const QString& folder) {
                if (folder.trimmed().isEmpty())
                    return QString("System default");
                const QStorageInfo info(folder.trimmed());
                if (!QFileInfo(folder.trimmed()).isDir() || !info.isValid() || !info.isReady())
                    return QString("Drive or directory unavailable");
                constexpr auto gib = 1024.0 * 1024 * 1024;
                const auto mediaType = cazyStorageMedia(folder.trimmed());
                return (mediaType.isEmpty() ? QString() : mediaType + " · ")
                    + QString("%1 GiB free of %2 GiB%3").arg(info.bytesAvailable() / gib, 0, 'f', 1)
                    .arg(info.bytesTotal() / gib, 0, 'f', 1).arg(info.isReadOnly() ? " · read-only" : "");
            };
            const QStorageInfo primaryDrive(primary->text().trimmed());
            const bool belowReserve = !primary->text().trimmed().isEmpty() && primaryDrive.isValid() && primaryDrive.isReady()
                && primaryDrive.bytesAvailable() < reserve->value() * 1024LL * 1024 * 1024;
            status->setText("Primary · " + line(primary->text()) + "\nSecondary · " + line(secondary->text())
                + (belowReserve ? "\nPrimary is below the configured free-space reserve." : ""));
        };
        const auto row = [this, &dialog, form](const QString& title, QLineEdit* field) {
            auto* widgets = new QWidget(&dialog);
            auto* layout = new QHBoxLayout(widgets);
            layout->setContentsMargins(0, 0, 0, 0);
            auto* browse = new QPushButton("Browse…", widgets);
            auto* openPath = new QPushButton("Open", widgets);
            layout->addWidget(field, 1);
            layout->addWidget(browse);
            layout->addWidget(openPath);
            form->addRow(title, widgets);
            connect(browse, &QPushButton::clicked, &dialog, [this, field] {
                const auto path = QFileDialog::getExistingDirectory(this, "Choose a storage folder", field->text());
                if (!path.isEmpty())
                    field->setText(path);
            });
            connect(openPath, &QPushButton::clicked, &dialog, [field] {
                if (QFileInfo(field->text()).isDir())
                    QDesktopServices::openUrl(QUrl::fromLocalFile(field->text()));
            });
        };
        row("Primary workspace", primary);
        row("Secondary archive", secondary);
        form->addRow("Primary free-space reserve", reserve);
        form->addRow(automatic);
        form->addRow("Minimum automatic staging size", minimum);
        auto* transferStatus = new QLabel(&dialog);
        transferStatus->setTextFormat(Qt::PlainText);
        form->addRow("Asset transfer", transferStatus);
        form->addRow(status);
        auto* scan = new QPushButton("Measure folder usage", &dialog);
        auto* usage = new QPlainTextEdit(&dialog);
        usage->setReadOnly(true);
        usage->setVisible(false);
        form->addRow(scan);
        form->addRow(usage);
        connect(scan, &QPushButton::clicked, &dialog, [scan, usage, primary, secondary] {
            scan->setEnabled(false);
            usage->setVisible(true);
            usage->setPlainText("Measuring storage…");
            auto* watcher = new QFutureWatcher<QList<CazyResourceUsage>>(usage);
            connect(watcher, &QFutureWatcher<QList<CazyResourceUsage>>::finished, usage, [watcher, scan, usage] {
                constexpr auto gib = 1024.0 * 1024 * 1024;
                QStringList lines;
                qint64 total = 0;
                bool partial = false;
                for (const auto& item : watcher->result()) {
                    total += qMax<qint64>(0, item.bytes);
                    partial |= item.partial;
                    lines.append(item.category + " · " + (item.bytes < 0 ? QString("Unavailable")
                        : QString("%1 GiB%2").arg(item.bytes / gib, 0, 'f', 2).arg(item.partial ? " (partial)" : "")));
                }
                lines.prepend(QString("Measured folder usage · %1 GiB%2").arg(total / gib, 0, 'f', 2)
                    .arg(partial ? " (partial)" : ""));
                usage->setPlainText(lines.join('\n'));
                scan->setEnabled(true);
                watcher->deleteLater();
            });
            const CazyStorageConfig config{primary->text().trimmed(), secondary->text().trimmed()};
            if (!config.primary.isEmpty() && !QDir::isAbsolutePath(config.primary)) {
                usage->setPlainText("Use an absolute primary workspace path.");
                scan->setEnabled(true);
                watcher->deleteLater();
                return;
            }
            if (!config.secondary.isEmpty() && !QDir::isAbsolutePath(config.secondary)) {
                usage->setPlainText("Use an absolute secondary archive path.");
                scan->setEnabled(true);
                watcher->deleteLater();
                return;
            }
            watcher->setFuture(QtConcurrent::run(cazyResourceUsage, config, QCoreApplication::applicationDirPath()));
        });
        form->addRow(createCazyModelInventory(&dialog));
        auto* timer = new QTimer(&dialog);
        const auto showTransfer = [this, transferStatus] {
            transferStatus->setText(assetTransfer ? transferLabel->text() : QString("Idle"));
        };
        connect(timer, &QTimer::timeout, &dialog, update);
        connect(timer, &QTimer::timeout, &dialog, showTransfer);
        showTransfer();
        connect(primary, &QLineEdit::textChanged, &dialog, update);
        connect(secondary, &QLineEdit::textChanged, &dialog, update);
        connect(reserve, &QSpinBox::valueChanged, &dialog, update);
        timer->start(2000);
        update();
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        EditorDefaults::add(buttons, [automatic, minimum, reserve] {
            const CazyStorageConfig defaults;
            automatic->setChecked(defaults.autoCache);
            minimum->setValue(int(defaults.minimumCacheBytes / (1024LL * 1024)));
            reserve->setValue(int(defaults.reserveBytes / (1024LL * 1024 * 1024)));
        })->setToolTip("Reset the reserve and automatic staging rules. Keep both folders.");
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            QString error;
            if (saveCazyStorageConfig({primary->text().trimmed(), secondary->text().trimmed(),
                reserve->value() * 1024LL * 1024 * 1024, automatic->isChecked(), minimum->value() * 1024LL * 1024}, error))
                dialog.accept();
            else
                QMessageBox::warning(&dialog, "Storage and Resources", error);
        });
        if (dialog.exec() == QDialog::Accepted) {
            paused.clear();
            if (!sourceMode) stopPlayback();
            if (live) live->release();
            preview.clear();
            draftPlayer.clear();
            invalidateManualPreviews();
            if (!sourceMode) requestPreview(false);
            if (!automatic->isChecked())
                pendingArchiveAssets.clear();
            else
                queueArchiveAssets(project.clips);
            library->invalidateThumbnails();
            statusBar()->showMessage("Storage settings saved. Restart to move the preview cache.", 8000);
        }
    }

    void buildDirector()
    {
        director = new DirectorChat;
        directorDock = dock("AI Director", Qt::RightDockWidgetArea, director);
        connect(directorDock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
            directorVisible = visible;
            if (visible) updateDirectorContext();
        });
        if (auto* clipDock = findChild<QDockWidget*>("CLIP INSPECTOR"))
            tabifyDockWidget(clipDock, directorDock);
        connect(director, &DirectorChat::instructionSent, this, [this](const QString& prompt, const QStringList& files) {
            requestDirector(prompt, files, false);
        });
        connect(director, &DirectorChat::applyRequested, this, &Studio::applyDirectorProposal);
        connect(director, &DirectorChat::rejectRequested, this, [this] {
            if (directorProposal.isEmpty())
                return;
            addDirectorMessage("assistant", "Proposal rejected.");
            clearDirectorProposal();
            director->setActivity("Proposal rejected.");
        });
        connect(director, &DirectorChat::regenerateRequested, this, [this] {
            if (!directorLastInstruction.isEmpty())
                requestDirector(directorLastInstruction, directorLastAttachments, true);
        });
        connect(director, &DirectorChat::analyzeRequested, this, &Studio::analyzeSelectedMusic);
        connect(director, &DirectorChat::undoRequested, this, [this] { runDirectorHistory("Undo"); });
        connect(director, &DirectorChat::redoRequested, this, [this] { runDirectorHistory("Redo"); });
        connect(director, &DirectorChat::cancelRequested, this, &Studio::cancelDirector);
    }

    struct ShortcutBinding {
        QString id;
        QString label;
        QAction* action;
        QList<QKeySequence> defaults;
        QList<QKeySequence> keys;
        bool timelineOnly;
    };

    void registerShortcut(const QString& id, QAction* action, const QStringList& defaults, bool timelineOnly = false)
    {
        ShortcutBinding binding{id, action->text(), action, {}, {}, timelineOnly};
        for (const auto& key : defaults)
            binding.defaults.append(QKeySequence::fromString(key, QKeySequence::PortableText));
        binding.keys = binding.defaults;
        if (persistent) {
            const QSettings settings;
            if (settings.contains("shortcuts/" + id)) {
                binding.keys.clear();
                for (const auto& text : settings.value("shortcuts/" + id).toStringList()) {
                    const auto key = QKeySequence::fromString(text, QKeySequence::PortableText);
                    if (key.count() == 1)
                        binding.keys.append(key);
                }
            }
        }
        shortcutBindings.append(binding);
    }

    void resetWorkspaceLayout()
    {
        previousWorkspace.clear();
        focusViewAction->setChecked(false);
        restoreState(defaultWorkspaceState, 2);
        if (auto* panel = findChild<QDockWidget*>("CLIP INSPECTOR")) { panel->show(); panel->raise(); }
        balanceEditor();
    }

    void resetPreferences()
    {
        using Group = EditorDefaults::Group;
        const auto groups = EditorDefaults::choose(this);
        if (groups.isEmpty()) return;
        const auto warn = [this](const QString& detail) { QMessageBox::warning(this, tr("Reset to defaults"), detail); };
        // Check all the blocking conditions before touching a preference.
        if (groups.contains(Group::Director) && director->busy())
            return warn(tr("AI Director is working. Finish the request or uncheck AI Director."));
        if (groups.contains(Group::Quality) && qualityLab && (qualityLab->busy() || !qualityLab->isEnabled()))
            return warn(tr("Quality Lab is working. Finish the job or uncheck Quality Lab."));
        if (groups.contains(Group::Resources) && (exporter.isRunning() || neuralExportActive
                || manualRenderer.isRunning() || (qualityLab && qualityLab->busy())))
            return warn(tr("Finish the render or uncheck the render and storage rules."));

        QSettings store;
        const bool processorReset = persistent && groups.contains(Group::Resources)
            && store.contains(ProcessorPolicy::key);
        // Only named preferences are reset. Never clear the settings tree.
        const auto forget = [&](const QString& key) { if (persistent) store.remove(key); };
        if (groups.contains(Group::Quality)) {
            if (qualityLab && !qualityLab->resetToDefaults())
                return warn(tr("Could not reset Quality Lab. Check that preferences can be saved."));
            if (!qualityLab) forget("qualityLab/lastRecipe");
        }
        if (groups.contains(Group::Director)) {
            if (!director->resetToDefaults())
                return warn(tr("Could not reset AI Director. Check that preferences can be saved."));
            automaticRampsAction->setChecked(false);
            forget("director/automaticConfirmedRamps");
        }
        if (groups.contains(Group::Resources)) {
            forget(ProcessorPolicy::key);
            for (const auto* key : {"render/ramBudgetGiB", "storage/autoCache",
                    "storage/reserveBytes", "storage/minimumCacheBytes"}) forget(key);
        }
        if (groups.contains(Group::Import)) {
            forget("mediaPicker/view");
            forget("mediaPicker/sort");
        }
        if (groups.contains(Group::Keyboard)) {
            for (auto& binding : shortcutBindings) {
                binding.keys = binding.defaults;
                forget("shortcuts/" + binding.id);
            }
        }
        if (groups.contains(Group::Updates)) {
            const QSignalBlocker block(updateChannelAction);
            updateChannelAction->setChecked(bool(CAZY_EXPERIMENTAL));
            forget("updates/experimental");
        }
        if (groups.contains(Group::Layout)) {
            filmstrips->setChecked(false);
            forget("timeline/filmstrips");
            resetWorkspaceLayout();
            if (persistent) store.setValue("window/state", saveState(2));
        }
        if (groups.contains(Group::Preview)) {
            autoProxies->setChecked(false);
            gpuProxies->setChecked(false);
            usePreviewProxies->setChecked(false);
            warm->setChecked(true);
            previewSettings = {PreviewSettings::smoothChoice, 30};
            pausedQuality = -3;
            pausedFps = -1;
            quickSeek = true;
            savePreviewSettings();
        }
        if (persistent) {
            store.sync();
            if (store.status() != QSettings::NoError)
                return warn(tr("Some preferences could not be saved. Check folder permissions and try again."));
        }
        statusBar()->showMessage(processorReset
            ? tr("Selected settings restored. Restart Cazy AI to restore processor defaults.")
            : tr("Selected settings restored to defaults. Your project is unchanged."), 6000);
    }

    void configureShortcuts()
    {
        QDialog dialog(this);
        dialog.setWindowTitle("Keyboard Shortcuts");
        EditorViewport::fit(&dialog, {760, 570});
        auto* layout = new QVBoxLayout(&dialog);
        auto* search = new QLineEdit(&dialog);
        search->setPlaceholderText("Search commands or keybindings");
        layout->addWidget(search);
        auto* table = new QTableWidget(shortcutBindings.size(), 4, &dialog);
        table->setHorizontalHeaderLabels({"Command", "Primary", "Alternate", "Alternate 2"});
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        // Leave space for the clear button alongside multi-modifier bindings.
        table->horizontalHeader()->setDefaultSectionSize(qMax(130, table->fontMetrics().horizontalAdvance("Ctrl+Shift+S") + 44));
        for (int row = 0; row < shortcutBindings.size(); ++row) {
            const auto& binding = shortcutBindings.at(row);
            auto* name = new QTableWidgetItem(binding.label);
            name->setFlags(name->flags() & ~Qt::ItemIsEditable);
            table->setItem(row, 0, name);
            for (int column = 1; column <= 3; ++column) {
                auto* key = new QKeySequenceEdit(binding.keys.value(column - 1), table);
                key->setMaximumSequenceLength(1);
                key->setClearButtonEnabled(true);
                table->setCellWidget(row, column, key);
            }
        }
        layout->addWidget(table);
        const auto editor = [table](int row, int column) { return qobject_cast<QKeySequenceEdit*>(table->cellWidget(row, column)); };
        connect(search, &QLineEdit::textChanged, &dialog, [this, table, editor](const QString& query) {
            for (int row = 0; row < shortcutBindings.size(); ++row) {
                QString match = shortcutBindings[row].label;
                for (int column = 1; column <= 3; ++column)
                    match += " " + editor(row, column)->keySequence().toString();
                table->setRowHidden(row, !match.contains(query.trimmed(), Qt::CaseInsensitive));
            }
        });
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, &dialog);
        layout->addWidget(buttons);
        EditorDefaults::add(buttons, [this, editor] {
            for (int row = 0; row < shortcutBindings.size(); ++row)
                for (int column = 1; column <= 3; ++column)
                    editor(row, column)->setKeySequence(shortcutBindings[row].defaults.value(column - 1));
        });
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [this, editor, &dialog] {
            QHash<QKeySequence, QString> owners;
            QList<QList<QKeySequence>> changed;
            for (int row = 0; row < shortcutBindings.size(); ++row) {
                QList<QKeySequence> keys;
                for (int column = 1; column <= 3; ++column) {
                    const auto key = editor(row, column)->keySequence();
                    if (key.isEmpty())
                        continue;
                    if (owners.contains(key)) {
                        QMessageBox::warning(&dialog, "Shortcut conflict", QString("%1 is already assigned to %2.")
                            .arg(key.toString(), owners.value(key)));
                        return;
                    }
                    owners.insert(key, shortcutBindings[row].label);
                    keys.append(key);
                }
                changed.append(keys);
            }
            QSettings settings;
            for (int row = 0; row < shortcutBindings.size(); ++row) {
                auto& binding = shortcutBindings[row];
                binding.keys = changed[row];
                if (persistent) {
                    QStringList serialized;
                    for (const auto& key : binding.keys)
                        serialized.append(key.toString(QKeySequence::PortableText));
                    settings.setValue("shortcuts/" + binding.id, serialized);
                }
            }
            dialog.accept();
        });
        dialog.exec();
    }

    void findCommand()
    {
        QHash<QAction*, QString> keys;
        for (const auto& binding : std::as_const(shortcutBindings)) {
            QStringList names;
            for (const auto& key : binding.keys) names << key.toString(QKeySequence::NativeText);
            keys.insert(binding.action, names.join("  /  "));
        }
        if (auto* action = chooseEditorCommand(this, menuBar(), keys)) action->trigger();
    }

    void buildMenus()
    {
        auto* file = menuBar()->addMenu("&File");
        registerShortcut("project.new", file->addAction("New project", this, [this] { if (confirmDiscard()) open({}, {}); }), {"Ctrl+N"});
        registerShortcut("project.open", file->addAction("Open project…", this, &Studio::openProject), {"Ctrl+O"});
        file->addAction("Import Cazy Studio project…", this, &Studio::openStudioProject);
        auto* templates = file->addMenu("Editing templates");
        auto* finishing = templates->addAction("Finishing presets…", this, &Studio::finishingPresets);
        finishing->setObjectName("finishingPresets");
        finishing->setProperty("searchTerms", "look grade color master audio mix quality lab delivery");
        templates->addAction("Save current setup…", this, &Studio::saveEditingTemplate);
        templates->addAction("Apply template…", this, [this] { applyEditingTemplate(false); });
        templates->addAction("Apply from Studio template library…", this, [this] { applyEditingTemplate(true); });
        file->addAction("Recover autosaved project...", this, &Studio::openRecovery);
        file->addAction("Relink missing media...", this, &Studio::relinkMissingMedia);
        registerShortcut("project.save", file->addAction("Save project", this, [this] { saveProject(); }), {"Ctrl+S"});
        registerShortcut("project.saveAs", file->addAction("Save project as…", this, [this] { saveProject(true); }), {"Ctrl+Shift+S"});
        file->addSeparator();
        registerShortcut("project.import", file->addAction("Import media…", this, &Studio::importMedia), {"Ctrl+I"});
        registerShortcut("project.export", file->addAction("Export / Render…", this, &Studio::exportProject), {"Ctrl+E"});
        auto* edit = menuBar()->addMenu("&Edit");
        auto* undo = edit->addAction("Undo", &history, &QUndoStack::undo);
        auto* redo = edit->addAction("Redo", &history, &QUndoStack::redo);
        const auto refreshHistory = [this, undo, redo] {
            undo->setText(("Undo " + history.undoText()).trimmed());
            redo->setText(("Redo " + history.redoText()).trimmed());
            undo->setEnabled(history.canUndo() && !inspector->hasDraft());
            redo->setEnabled(history.canRedo() && !inspector->hasDraft());
        };
        connect(&history, &QUndoStack::indexChanged, this, refreshHistory);
        connect(inspector, &ClipInspector::draftChanged, this, refreshHistory);
        refreshHistory();
        registerShortcut("edit.undo", undo, {"Ctrl+Z"});
        registerShortcut("edit.redo", redo, {"Ctrl+Y", "Ctrl+Shift+Z"});
        registerShortcut("edit.split", edit->addAction("Split selected clips", this, &Studio::splitSelection), {"S", "Shift+S", "Ctrl+K"});
        registerShortcut("edit.splitAll", edit->addAction("Split all tracks at playhead", this,
            [this] { splitAtPlayhead(true); }), {"Ctrl+Alt+K"});
        registerShortcut("edit.duplicate", edit->addAction("Duplicate selected clips", this, &Studio::duplicateSelection), {"Ctrl+D"});
        registerShortcut("edit.delete", edit->addAction("Remove selected clips", this, &Studio::deleteSelection), {"Delete"});
        registerShortcut("edit.copy", edit->addAction("Copy selected clips", this, &Studio::copySelection), {"Ctrl+C"});
        registerShortcut("edit.paste", edit->addAction("Paste clips at playhead", this, &Studio::pasteSelection), {"Ctrl+V"});
        registerShortcut("edit.pasteAttributes", edit->addAction("Paste attributes…", this, &Studio::pasteAttributes), {"Ctrl+Shift+V"});
        registerShortcut("edit.selectAll", edit->addAction("Select all timeline clips", this, &Studio::selectAllClips), {"Ctrl+A"}, true);
        edit->addAction("Detach gameplay audio", this, &Studio::detachSelectedAudio);
        registerShortcut("timeline.unlinkAudio", edit->addAction("Unlink gameplay events", this, &Studio::unlinkSelectedAudio), {"U"}, true);
        edit->addAction("Merge gameplay audio back into video", this, &Studio::relinkSelectedAudio);
        auto* slow = edit->addAction("Speed / Smooth slow motion…", this, &Studio::editSimpleSpeed);
        slow->setProperty("searchTerms","rife optical flow slowmo interpolation fps retime");
        slow->setProperty("quickRank",9);
        edit->addAction("Natural slow motion (source FPS → project FPS)", this, &Studio::naturalSlowMotion);
        auto* curve = edit->addAction("Speed ramp / Velocity curve…", this, &Studio::editVelocityCurve);
        curve->setProperty("searchTerms","rife optical flow slowmo 20 burst retime time remapping speed keyframes");
        curve->setProperty("quickRank",10);
        auto* frames = edit->addAction("Frame interpolation for selection…", this, &Studio::editFrameInterpolation);
        frames->setProperty("searchTerms","optical flow rife smooth slow motion all selected clips frame generation");
        edit->addAction("Slip clip source...", this, &Studio::slipClipSource);
        edit->addAction("Slide clip between neighbors...", this, &Studio::slideClip);
        edit->addAction("Ripple trim clip end...", this, &Studio::rippleTrimEnd);
        const auto rippleAction = [this, edit](RippleEdge edge, const QString& id, const QString& name, const QString& key) {
            auto* command = edit->addAction(name, this, [this, edge] { rippleTrimAtCursor(edge); });
            command->setProperty("searchTerms", edge == RippleEdge::Head
                ? "Q ripple trim previous edit remove head before playhead close gap"
                : "W ripple trim next edit remove tail after playhead close gap");
            command->setAutoRepeat(false);
            registerShortcut(id, command, {key}, true);
        };
        rippleAction(RippleEdge::Head, "timeline.rippleHead", "Ripple trim start to playhead", "Q");
        rippleAction(RippleEdge::Tail, "timeline.rippleTail", "Ripple trim end to playhead", "W");
        edit->addAction("Lyrics and title timing...", this, &Studio::editTitleTiming);
        edit->addAction("Transform keyframe graph...", this, &Studio::editTransformGraph);
        auto* changeCut = edit->addAction("Transition editor…", this, &Studio::addTransition);
        changeCut->setProperty("searchTerms","cut wipe dissolve crossfade blend");
        changeCut->setProperty("quickRank",7);
        edit->addAction("Edit title / typography…", this, &Studio::editTitleTypography);
        auto* envelope = edit->addAction("Clip gain envelope...", this, &Studio::editGainEnvelope);
        envelope->setProperty("searchTerms", "audio volume duck dip boost mute gain automation waveform keyframes");
        edit->addAction("Audio mixer…", this, &Studio::adjustMix);
        auto* copilot = menuBar()->addMenu("&Copilot");
        auto* automatic = automaticRampsAction = copilot->addAction("Automatically apply confirmed impact ramps");
        automatic->setCheckable(true);
        automaticDirectorRamps = persistent && QSettings().value("director/automaticConfirmedRamps", false).toBool();
        automatic->setChecked(automaticDirectorRamps);
        connect(automatic, &QAction::toggled, this, [this](bool enabled) {
            automaticDirectorRamps = enabled;
            if (persistent)
                QSettings().setValue("director/automaticConfirmedRamps", enabled);
        });
        registerShortcut("workspace.directorOpen", copilot->addAction("Edit with local AI…", this, &Studio::planCreativeEdits), {"Ctrl+Shift+K"});
        setupMarkers(copilot);
        copilot->addAction("Analyze selected clip audio…", this, &Studio::analyzeSelectedMusic);
        copilot->addAction("Review gameplay events…", this, &Studio::reviewGameplayEvents);
        copilot->addAction("Clear edit range", this, [this] {
            copilotContext.rangeStartMs = copilotContext.rangeEndMs = -1;
            showCopilotRange();
        });
        auto* effects = menuBar()->addMenu("&Effects");
        effects->addAction("Browse effects…", this, &Studio::browseEffects);
        auto* design = effects->addAction("Impact designer…", this, &Studio::designImpact);
        design->setProperty("searchTerms","sync beats music bass hit shake blur glow punch zoom");
        design->setProperty("quickRank",8);
        design->setObjectName("impactDesigner");
        auto* impacts = effects->addMenu("Impact at playhead");
        for (const auto& style : impactStyles()) {
            auto* hit = impacts->addAction(style.name, this, [this, id = style.id] { addImpactAt(selected, id, playhead); });
            hit->setStatusTip(style.description);
            hit->setObjectName(style.id);
        }
        effects->addAction("Studio Visual FX…", this, &Studio::editStudioFx);
        effects->addAction("Studio Vector Motion…", this, &Studio::editStudioMotion);
        effects->addAction("Apply JSON actions…", this, &Studio::applyCreativeJson);
        effects->addAction("Copy tool manifest", this, [] {
            QApplication::clipboard()->setText(QString::fromUtf8(QJsonDocument(creativeManifest()).toJson()));
        });
        auto* stack = effects->addAction("Manage selected clip effects…", this, &Studio::manageEffects);
        stack->setProperty("quickRank",6);
        stack->setProperty("searchTerms","effect stack layer bypass keys keyframe animation");
        effects->addAction("Save effect stack as preset…", this, &Studio::saveEffectPreset);
        effects->addAction("Apply effect preset…", this, &Studio::loadEffectPreset);
        effects->addAction("Plan edits with local AI…", this, &Studio::planCreativeEdits);
        auto* studios = menuBar()->addMenu("&Studios");
        auto* compositionAction=studios->addAction("Composition Studio", this, [this] {
            if (!finishInspectorEdit()) return;
            stopPlayback();
            auto scene=project.composition;
            QString rendered;
            if (!editComposition(this,scene,rendered)) return;
            auto next=project;
            next.composition=scene;
            int index=selected;
            if (!rendered.isEmpty()) {
                EditClip clip;
                clip.path=rendered;
                clip.endMs=clip.sourceDurationMs=scene.value("duration").toInt(6000);
                clip.timelineStartMs=playhead;
                clip.track=qMax(0,targetTrack);
                if (!next.media.contains(rendered)) next.media.append(rendered);
                next.clips.append(clip);
                index=int(next.clips.size()-1);
            }
            commit("Edit composition",std::move(next),index,multiSelection);
        });
        compositionAction->setObjectName("compositionWorkspace");
        studios->addAction("MMD Studio", this, &Studio::showMmdStudio)
            ->setObjectName("mmdStudioWorkspace");
        auto* fights=studios->addAction("Fight Studio…",this,&Studio::showFightStudio);
        fights->setObjectName("fightStudioWorkspace");
        fights->setProperty("searchTerms", "director direction anime combat fight timing reference exchange render");
        fights->setToolTip("Choreograph two characters, check contacts and render an editable fight in Blender.");
        studios->addAction("Montage Replicator", this, [this] { showMontage(); });
        auto* motionAction = studios->addAction("3D Studio", this, [this] {
            if (!motionStudio) {
                motionStudio = new MotionStudio(this);
                connect(motionStudio, &MotionStudio::sendToTimeline, this, &Studio::addMotionRender);
            }
            motionStudio->show();
            motionStudio->raise();
            motionStudio->activateWindow();
        });
        motionAction->setObjectName("motionStudioWorkspace");
        auto* qualityMenu = menuBar()->addMenu("&Quality Lab");
        qualityMenu->setObjectName("qualityLabMenu");
        auto* qualityAction = qualityMenu->addAction("Export / Render…", this, &Studio::openQualityLab);
        qualityAction->setProperty("searchTerms", "RIFE ultra frame generation upscale frame rate");
        qualityAction->setProperty("quickRank",5);
        registerShortcut("workspace.qualityLab", qualityAction, {"Ctrl+L"});
        auto* player = menuBar()->addMenu("&Playback");
        player->addMenu(markerMenu);
        player->addAction(filmstrips);
        registerShortcut("timeline.filmstrips", filmstrips, {"Ctrl+Alt+F"});
        player->addAction("Create preview proxy for selected source...", this, &Studio::createPreviewProxy);
        usePreviewProxies = player->addAction("Use preview proxies");
        usePreviewProxies->setCheckable(true);
        connect(usePreviewProxies, &QAction::toggled, this, [this] {
            ++revision;
            if (!sourceMode) seek(playhead);
        });
        setupPreviewTools(player);
        auto* loopRange = player->addAction("Loop marked timeline range");
        loopRange->setCheckable(true);
        connect(loopRange, &QAction::toggled, this, [this](bool enabled) {
            if (!sourceMode && playback)
                stopPlayback();
            loopMarkedRange = enabled;
            updateControls();
        });
        player->addAction("Clear marked timeline range", this, [this] {
            copilotContext.rangeStartMs = copilotContext.rangeEndMs = -1;
            showCopilotRange();
        });
        registerShortcut("playback.prerender", player->addAction("Pre-render selected clips / range", this, &Studio::prerenderSelection), {"Shift+B"});
        player->addAction("Cancel pre-render", this, [this] {
            if (manualRenderer.isRunning()) manualCancel->click();
        });
        player->addAction("Clear pre-render cache", this, [this] {
            stopPlayback();
            invalidateManualPreviews();
            seek(playhead);
        });
        registerShortcut("playback.toggle", player->addAction("Play / pause", this, &Studio::togglePlayback), {"Space"});
        registerShortcut("playback.first", player->addAction("Go to timeline start", this, [this] { seek(0); }), {"Home"}, true);
        registerShortcut("playback.last", player->addAction("Go to timeline end", this, [this] { seek(project.durationMs()); }), {"End"}, true);
        const auto navigation = [this, player](const char* id, const char* label, const char* shortcut, int key,
            Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            registerShortcut(id, player->addAction(label, this, [this, key, modifiers] { timeline->keyboardNavigation(key, modifiers); }),
                {shortcut}, true);
        };
        navigation("timeline.fit", "Fit timeline", "F", Qt::Key_F);
        navigation("timeline.previousFrame", "Previous frame", "Left", Qt::Key_Left);
        navigation("timeline.nextFrame", "Next frame", "Right", Qt::Key_Right);
        navigation("timeline.previousSecond", "Back one second", "Shift+Left", Qt::Key_Left, Qt::ShiftModifier);
        navigation("timeline.nextSecond", "Forward one second", "Shift+Right", Qt::Key_Right, Qt::ShiftModifier);
        navigation("timeline.previousClip", "Previous clip on track", "[", Qt::Key_BracketLeft);
        navigation("timeline.nextClip", "Next clip on track", "]", Qt::Key_BracketRight);
        navigation("timeline.upTrack", "Select track above", "Up", Qt::Key_Up);
        navigation("timeline.downTrack", "Select track below", "Down", Qt::Key_Down);
        navigation("timeline.nudgeEarlier", "Nudge clip earlier", "Alt+Left", Qt::Key_Left, Qt::AltModifier);
        navigation("timeline.nudgeLater", "Nudge clip later", "Alt+Right", Qt::Key_Right, Qt::AltModifier);
        navigation("timeline.nudgeEarlierSecond", "Nudge clip back one second", "Alt+Shift+Left", Qt::Key_Left, Qt::AltModifier | Qt::ShiftModifier);
        navigation("timeline.nudgeLaterSecond", "Nudge clip ahead one second", "Alt+Shift+Right", Qt::Key_Right, Qt::AltModifier | Qt::ShiftModifier);
        navigation("timeline.moveUpTrack", "Move clip to track above", "Alt+Up", Qt::Key_Up, Qt::AltModifier);
        navigation("timeline.moveDownTrack", "Move clip to track below", "Alt+Down", Qt::Key_Down, Qt::AltModifier);
        registerShortcut("timeline.zoomIn", player->addAction("Zoom in on timeline", this, [this] { timeline->zoomAtPlayhead(1); }), {"=", "Ctrl+="}, true);
        registerShortcut("timeline.zoomOut", player->addAction("Zoom out on timeline", this, [this] { timeline->zoomAtPlayhead(-1); }), {"-", "Ctrl+-"}, true);
        auto* previewRates = player->addAction("Preview quality and frame rate…", this, &Studio::configurePreview);
        previewRates->setProperty("searchTerms", "smooth playback draft preview 720p auto paused fps");
        auto* workspaces = menuBar()->addMenu("&Workspace");
        auto* commands = workspaces->addAction("Find a command…", this, &Studio::findCommand);
        commands->setObjectName("showEditorCommands");
        registerShortcut("workspace.commands", commands, {"Ctrl+Shift+P"});
        workspaces->addSeparator();
        workspaces->addAction("Editor", this, [this] { timeline->setFocus(); });
        focusViewAction = workspaces->addAction("Focus view");
        focusViewAction->setObjectName("focusView");
        focusViewAction->setCheckable(true);
        focusViewAction->setProperty("searchTerms", "maximize preview hide side panels theater");
        registerShortcut("workspace.focusView", focusViewAction, {"F11"});
        auto* focusButton = findChild<QToolButton*>("focusViewer");
        connect(focusButton,&QToolButton::clicked,focusViewAction,&QAction::trigger);
        connect(focusViewAction,&QAction::toggled,focusButton,&QToolButton::setChecked);
        connect(focusViewAction,&QAction::triggered,this,&Studio::toggleFocusView);
        auto* showScopes = workspaces->addAction("Color scopes", this, &Studio::openScopes);
        showScopes->setObjectName("showVideoScopes");
        showScopes->setProperty("searchTerms", "vectorscope waveform histogram rgb parade");
        workspaces->addAction("Reset workspace layout", this, &Studio::resetWorkspaceLayout);
        auto* panels = workspaces->addMenu("Panels");
        for (auto* panel : findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly))
            panels->addAction(panel->toggleViewAction());
        workspaces->addAction("Project canvas…", this, &Studio::configureCanvas);
        workspaces->addAction("Match canvas to source", this, &Studio::matchCanvas);
        auto* studioTools = workspaces->addMenu("Original Studio tools");
        studioTools->addAction("AutoDirector / Abyss full-run scanner", this, [this] { launchStudioTools("director"); });
        studioTools->addAction("Creative Lab / Montage / Thumbnail / Music sync", this, [this] { launchStudioTools("creative"); });
        studioTools->addAction("Highlight Finder", this, [this] { launchStudioTools("highlights"); });
        studioTools->addAction("Music Hunter", this, [this] { launchStudioTools("music"); });
        workspaces->addAction("Effects…", this, &Studio::browseEffects);
        workspaces->addAction("Resources…", this, &Studio::editStorage);
        auto* settingsMenu = menuBar()->addMenu("&Settings");
        settingsMenu->addAction("Timeline preview…", this, &Studio::configurePreview);
        settingsMenu->addAction("Keyboard Shortcuts…", this, &Studio::configureShortcuts);
        settingsMenu->addAction("Storage and Resources…", this, &Studio::editStorage);
        settingsMenu->addAction("Render RAM protection…", this, [this] {
            const auto u = CazyRam::usage();
            QDialog page(this);
            page.setWindowTitle("Render RAM protection");
            auto* form = new QFormLayout(&page);
            form->addRow(new QLabel(QString("Using %1 of %2 GiB of system RAM.\n"
                "Stop exports, previews and Quality Lab jobs at this limit.\n"
                "Windows can briefly exceed the limit.").arg(double(u.used) / CazyRam::GiB, 0, 'f', 1)
                .arg(double(u.total) / CazyRam::GiB, 0, 'f', 1), &page));
            auto* limit = new EditorNumberField<QSpinBox>(&page);
            limit->setRange(1, 1024);
            limit->setSuffix(" GiB");
            limit->setValue(CazyRam::budgetGiB());
            form->addRow("Total RAM limit", limit);
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &page);
            EditorDefaults::add(buttons, [limit] { limit->setValue(CazyRam::defaultBudget()); });
            form->addRow(buttons);
            connect(buttons, &QDialogButtonBox::accepted, &page, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &page, &QDialog::reject);
            if (page.exec() == QDialog::Accepted && persistent) QSettings().setValue("render/ramBudgetGiB", limit->value());
        });
        stageAction = settingsMenu->addAction("Stage an asset on primary storage…", this, &Studio::stageAsset);
        cancelStageAction = settingsMenu->addAction("Cancel pending asset transfers", this, [this] {
            pendingArchiveAssets.clear();
            if (assetTransfer)
                assetTransfer->cancel();
        });
        cancelStageAction->setEnabled(false);
        auto* processors = settingsMenu->addAction(tr("Processor compatibility…"), this, [this] {
            QSettings store;
            if (ProcessorPolicy::configure(this, store))
                statusBar()->showMessage(tr("Processor selection saved. Restart Cazy AI to use it."), 9000);
        });
        processors->setObjectName("processorCompatibility");
        processors->setProperty("searchTerms", "cpu logical processor affinity compatibility stability");
        settingsMenu->addSeparator();
        auto* reset = settingsMenu->addAction("Reset to defaults…", this, &Studio::resetPreferences);
        reset->setObjectName("resetPreferences");
        reset->setProperty("searchTerms", "restore all settings factory defaults preferences");
        transferLabel = new QLabel(this);
        transferLabel->setTextFormat(Qt::PlainText);
        transferLabel->hide();
        statusBar()->addPermanentWidget(transferLabel);
        auto* help = menuBar()->addMenu("&Help");
        auto* experimentalChannel = updateChannelAction = help->addAction("Include experimental updates");
        experimentalChannel->setCheckable(true);
        experimentalChannel->setChecked(QSettings().value("updates/experimental", bool(CAZY_EXPERIMENTAL)).toBool());
        connect(experimentalChannel, &QAction::toggled, this, [](bool enabled) {
            QSettings().setValue("updates/experimental", enabled);
        });
        help->addAction("Check for updates", this, [this] { updater.check(true); });
        help->addAction("About Cazy AI", this, [this] {
            QMessageBox::information(this, "About", "Cazy AI v" CAZY_VERSION "\nNative C++ video editor");
        });
        // An existing remap always wins over a newly introduced default.
        if (persistent && !QSettings().contains("shortcuts/edit.splitAll")) {
            QSet<QKeySequence> occupied;
            for (const auto& binding : std::as_const(shortcutBindings))
                if (binding.id != "edit.splitAll")
                    for (const auto& key : binding.keys) occupied.insert(key);
            for (auto& binding : shortcutBindings)
                if (binding.id == "edit.splitAll")
                    binding.keys.removeIf([&](const auto& key) { return occupied.contains(key); });
        }
        menuBar()->setCornerWidget(EditorStyle::brand(menuBar()), Qt::TopLeftCorner);
        auto* actions = new QWidget(menuBar());
        auto* row = new QHBoxLayout(actions);
        row->setContentsMargins(5,3,10,3);
        row->setSpacing(6);
        using EditorStyle::Symbol;
        const auto historyTool = [actions,row](Symbol id, QAction* command) {
            auto* button = EditorStyle::tool(actions,id,command->text());
            const auto sync = [button,command] {
                button->setEnabled(command->isEnabled());
                button->setToolTip(command->text());
                button->setAccessibleName(command->text());
            };
            connect(command,&QAction::changed,button,sync);
            connect(button,&QToolButton::clicked,command,&QAction::trigger);
            sync();
            row->addWidget(button);
        };
        historyTool(Symbol::Undo,undo);
        historyTool(Symbol::Redo,redo);
        row->addWidget(EditorStyle::divider(actions));
        auto* search = new QPushButton("Find a command",actions);
        search->setObjectName("openCommands");
        EditorStyle::decorate(search,Symbol::Search,"Find a command or keyboard shortcut");
        connect(search,&QPushButton::clicked,commands,&QAction::trigger);
        row->addWidget(search);
        row->addSpacing(4);
        row->addWidget(exportButton);
        menuBar()->setCornerWidget(actions,Qt::TopRightCorner);
    }

    void analyzeSelectedMusic()
    {
        if (!finishInspectorEdit()) return;
        analyzeMusicTrack(selected, {});
    }

    void analyzeMusicTrack(int index, const QJsonObject& beatEdit)
    {
        if (index < 0 || index >= project.clips.size() || project.clips[index].isTitle()
            || musicJob || lyricsJob || referenceJob || directorPlanner || directorVision) {
            const QString message = "Select a clip with audio. Only one analysis can run at a time.";
            statusBar()->showMessage(message, 5000);
            director->setActivity(message);
            return;
        }
        const auto clip = project.clips[index];
        const auto snapshot = project;
        auto* watcher = new QFutureWatcher<MusicAnalysisResult>(this);
        musicJob = watcher;
        director->setBusy(true);
        director->setActivity("Analyzing local audio for tempo, beats and transients…");
        statusBar()->showMessage("Analyzing the selected clip's music…");
        connect(watcher, &QFutureWatcher<MusicAnalysisResult>::finished, this, [this, watcher, index, clip, snapshot, beatEdit] {
            if (!watcher->isCanceled()) {
                const auto result = watcher->result();
                if (!result.error.isEmpty()) {
                    statusBar()->showMessage(result.error, 10000);
                    director->setActivity(result.error);
                    addDirectorMessage("assistant", result.error);
                } else if (inspector->hasDraft()) {
                    const auto message = tr("Clip settings changed during analysis. Apply or revert them, then retry.");
                    statusBar()->showMessage(message, 7000);
                    director->setActivity(message);
                } else if (index < project.clips.size() && project.clips[index] == clip && (beatEdit.isEmpty() || project == snapshot)) {
                    auto next = project;
                    next.clips[index].music = result.music;
                    auto message = QString("%1 BPM, %2 beats, %3 transients and %4 bass hits.")
                        .arg(result.music.bpm, 0, 'f', 1).arg(result.music.beats.size())
                        .arg(result.music.transients.size()).arg(result.music.bassHits.size());
                    if (beatEdit.value("tool") == QStringLiteral("clip.beatRamp")) {
                        const int focus = beatEdit.value("clipIndex").toInt();
                        offerBeatRamp(next, focus, beatEdit, message);
                    } else {
                        auto focus = selected;
                        bool cut = false;
                        if (!beatEdit.isEmpty()) {
                            focus = beatEdit.value("clipIndex").toInt();
                            QString error;
                            cut = applyCreativeBatch(next, focus, {beatEdit}, error);
                            if (cut)
                                message += QString(" Applied %1 cuts to the selected footage.").arg(next.clips.size() - project.clips.size());
                            else {
                                focus = selected;
                                message += " " + error;
                            }
                        }
                        commit(cut ? "Analyze music and cut on beats" : "Analyze music", std::move(next), focus);
                        director->setActivity(message);
                        addDirectorMessage("assistant", message);
                        statusBar()->showMessage(message, 8500);
                    }
                } else {
                    statusBar()->showMessage("The music clip changed during analysis. Run analysis again.", 7000);
                    director->setActivity("The music clip changed during analysis. Run analysis again.");
                }
            } else if (!directorPlanner && !directorVision) {
                director->setActivity("Ready");
            }
            musicJob = nullptr;
            director->setBusy(directorPlanner != nullptr || directorVision != nullptr);
            watcher->deleteLater();
        });
        watcher->setFuture(QtConcurrent::run([clip](QPromise<MusicAnalysisResult>& job) {
            job.addResult(analyzeMusic(clip, job));
        }));
    }

    void showCopilotRange()
    {
        if (copilotContext.rangeStartMs < 0 || copilotContext.rangeEndMs <= copilotContext.rangeStartMs)
            playSelectedRange = false;
        if (playback && (loopMarkedRange || playSelectedRange))
            stopPlayback();
        timeline->setEditRange(copilotContext.rangeStartMs, copilotContext.rangeEndMs);
        updateDirectorContext();
        if (copilotContext.rangeStartMs >= 0 && copilotContext.rangeEndMs > copilotContext.rangeStartMs)
            statusBar()->showMessage("Edit range " + timeText(copilotContext.rangeStartMs)
                + " to " + timeText(copilotContext.rangeEndMs), 6000);
    }

    bool applyCreativeActions(const QJsonArray& actions, QString* reason = nullptr, int capturedSelection = -2)
    {
        const auto first = actions.isEmpty() ? QJsonObject{} : actions.first().toObject();
        const auto tool = first.value("tool").toString();
        if (inspector->hasDraft() && (tool.startsWith("history.") || !finishInspectorEdit())) {
            if (reason) *reason = "Apply or revert pending clip settings first.";
            statusBar()->showMessage("Apply or revert pending clip settings first.", 5000);
            return false;
        }
        if (actions.size() == 1 && (tool == "history.undo" || tool == "history.redo")
            && (first.size() == 1 || (first.size() == 2 && first.value("parameters").isObject()
                && first.value("parameters").toObject().isEmpty()))) {
            if (tool == "history.undo" && history.canUndo()) {
                history.undo();
                statusBar()->showMessage("Undid the last change.", 5000);
            } else if (tool == "history.redo" && history.canRedo()) {
                history.redo();
                statusBar()->showMessage("Redid the last change.", 5000);
            } else {
                if (reason)
                    *reason = "No eligible history change.";
                statusBar()->showMessage("No eligible history change.", 5000);
                return false;
            }
            return true;
        }
        auto next = project;
        auto selection = capturedSelection == -2 ? selected : capturedSelection;
        QString error;
        if (!applyCreativeBatch(next, selection, actions, error)) {
            if (reason)
                *reason = error;
            else
                QMessageBox::warning(this, "Creative actions", error);
            return false;
        }
        commit("Apply creative actions", std::move(next), selection);
        return true;
    }

    bool executeDirectCopilot(const QString& prompt, const CopilotContext& editor)
    {
        const auto actions = directCopilotCommand(prompt, editor);
        if (actions.isEmpty())
            return false;
        applyCreativeActions(actions);
        return true;
    }

    void planCreativeEdits()
    {
        directorDock->show();
        directorDock->raise();
        director->focusInstruction();
    }

    void updateDirectorContext()
    {
        if (!directorVisible) return;
        auto context = QString("Playhead %1").arg(timeText(playhead));
        if (hasSelection()) {
            const auto& clip = project.clips.at(selected);
            context += QString(" · Clip %1 · %2").arg(selected + 1).arg(
                clip.isTitle() ? clip.title.left(80) : QFileInfo(clip.path).fileName().left(80));
        }
        if (copilotContext.rangeStartMs >= 0 && copilotContext.rangeEndMs > copilotContext.rangeStartMs)
            context += " · " + timeText(copilotContext.rangeStartMs) + "–" + timeText(copilotContext.rangeEndMs);
        director->setContext(context);
    }

    void addDirectorMessage(const QString& role, const QString& text, const QStringList& files = {})
    {
        DirectorMessage message{role, text.left(DirectorMessage::maxText), files};
        if (!message.valid()) {
            statusBar()->showMessage("Could not add an empty or invalid message to Director history.", 5000);
            return;
        }
        if (directorMessages.size() >= DirectorMessage::maxHistory)
            directorMessages.removeFirst();
        directorMessages.append(std::move(message));
        director->showHistory(directorMessages);
        updateTitle();
    }

    void clearDirectorProposal()
    {
        directorProposal = {};
        directorDraft = {};
        directorSnapshot = {};
        director->setProposal({});
    }

    bool stageDirectorDraft(const QJsonArray& actions, const EditProject& base, int focus)
    {
        const bool stale = project != directorSnapshot;
        auto draft = base;
        QString error;
        if (stale || !applyCreativeBatch(draft, focus, actions, error) || draft == directorSnapshot) {
            if (stale)
                error = "The timeline changed during planning. Regenerate this proposal.";
            else if (error.isEmpty())
                error = "This proposal would leave the timeline unchanged.";
            clearDirectorProposal();
            director->setActivity(error);
            addDirectorMessage("assistant", error);
            return false;
        }
        auto summary = QString("Timeline events %1 to %2 | Duration %3 to %4")
            .arg(directorSnapshot.clips.size()).arg(draft.clips.size())
            .arg(timeText(directorSnapshot.durationMs()), timeText(draft.durationMs()));
        const auto byTrack = [](const EditProject& edit) {
            QMap<int, QList<const EditClip*>> tracks;
            for (const auto& clip : edit.clips)
                tracks[clip.track].append(&clip);
            return tracks;
        };
        const auto before = byTrack(directorSnapshot);
        const auto after = byTrack(draft);
        for (int track = -EditProject::maxTracks; track < EditProject::maxTracks; ++track) {
            const auto oldEvents = before.value(track);
            const auto newEvents = after.value(track);
            qsizetype first = 0, oldEnd = oldEvents.size(), newEnd = newEvents.size();
            while (first < oldEnd && first < newEnd && *oldEvents[first] == *newEvents[first])
                ++first;
            while (oldEnd > first && newEnd > first && *oldEvents[oldEnd - 1] == *newEvents[newEnd - 1]) {
                --oldEnd;
                --newEnd;
            }
            if (first == oldEnd && first == newEnd)
                continue;
            qint64 start = EditProject::maxTimelineMs, end = 0;
            const auto include = [&](const EditClip* clip) {
                start = qMin(start, clip->timelineStartMs);
                end = qMax(end, clip->timelineEndMs());
            };
            for (auto i = first; i < oldEnd; ++i)
                include(oldEvents[i]);
            for (auto i = first; i < newEnd; ++i)
                include(newEvents[i]);
            summary += QString("\n%1%2  %3 - %4")
                .arg(track < 0 ? "A" : "V").arg(track < 0 ? -track : track + 1)
                .arg(timeText(start), timeText(end));
        }
        directorDraft = std::move(draft);
        directorDraftSelection = focus;
        directorProposal = actions;
        director->setProposal(actions, summary);
        return true;
    }

    void runDirectorHistory(const QString& instruction)
    {
        if (directorPlanner || directorVision || musicJob || lyricsJob || referenceJob)
            return;
        addDirectorMessage("user", instruction);
        QString error;
        const auto actions = directCopilotCommand(instruction, {});
        if (applyCreativeActions(actions, &error)) {
            addDirectorMessage("assistant", instruction == "Undo" ? "Undid the last change." : "Redid the last change.");
            director->setActivity("Ready");
        } else {
            addDirectorMessage("assistant", error);
            director->setActivity(error);
        }
    }

    void cancelDirector()
    {
        if (!directorVision && !directorPlanner && !musicJob && !lyricsJob && !referenceJob)
            return;
        delete directorVision;
        directorVision = nullptr;
        delete directorPlanner;
        directorPlanner = nullptr;
        if (musicJob)
            musicJob->cancel();
        if (lyricsJob)
            lyricsJob->cancel();
        if (referenceJob)
            referenceJob->cancel();
        director->setBusy(musicJob || lyricsJob || referenceJob);
        director->setActivity(musicJob || lyricsJob || referenceJob ? "Stopping local analysis." : "Ready");
        addDirectorMessage("assistant", "Stopped the current Director request.");
    }

#include "montage_integration.inc"
#include "marker_commands.inc"
    void requestDirector(const QString& prompt, const QStringList& files, bool regenerate)
    {
        const auto montageInstruction = prompt.toLower();
        if ((montageInstruction.contains("montage") || montageInstruction.contains("reference edit")) &&
            (montageInstruction.contains("recreate") || montageInstruction.contains("replicate") || montageInstruction.contains("rebuild"))) {
            showMontage();
            if (montageJob.isEmpty()) montage->seed(prompt, files);
            return;
        }
        if (directorPlanner || directorVision || musicJob || lyricsJob || referenceJob)
            return;
        if (FightDirection::matches(prompt)) {
            if (!regenerate) addDirectorMessage("user",prompt,files);
            showFightStudio();
            QString timing;
            const QStringList videos{"mp4","mov","mkv","avi","m4v","webm","mts","m2ts","mpg","mpeg"};
            for (const auto& file:files) {
                if (videos.contains(QFileInfo(file).suffix().toLower()) && QFileInfo(file).isFile()) {
                    timing=file;
                    break;
                }
            }
            fightStudio->stageDirection(prompt.compare("Fight Studio",Qt::CaseInsensitive)==0?QString():prompt,timing);
            addDirectorMessage("assistant",fightStudio->rendering()
                ? tr("Fight Studio is rendering. Finish or stop it first, then retry.")
                : tr("Review your direction in Fight Studio. Choose Propose to draft moves, then Use exchange to edit the take."));
            return;
        }
        if (!directorProposal.isEmpty())
            addDirectorMessage("assistant", "Previous proposal set aside while preparing another edit.");
        clearDirectorProposal();
        auto editor = copilotContext;
        editor.playheadMs = playhead;
        editor.model = director->selectedModel();
        editor.port = director->selectedPort();
        editor.attachments = files;
        for (int i = qMax(0, int(directorMessages.size()) - 6); i < directorMessages.size(); ++i) {
            const auto& message = directorMessages[i];
            editor.conversation.append(QJsonObject{{"role", message.role}, {"text", message.text.left(320)}});
            for (const auto& path : message.attachments)
                if (editor.attachments.size() < DirectorMessage::maxAttachments && !editor.attachments.contains(path))
                    editor.attachments.append(path);
        }

        if (!regenerate)
            addDirectorMessage("user", prompt, files);
        directorLastInstruction = prompt;
        directorLastAttachments = files;
        director->setCanRegenerate(true);
        if (inspector->hasDraft()) {
            director->setActivity("Apply or revert the pending clip settings, then retry this request.");
            return;
        }
        const auto command = prompt.simplified().toLower().remove(QRegularExpression("[.!?]+$"));
        if (command == "analyze music" || command == "detect beats" || command == "analyze this track") {
            analyzeSelectedMusic();
            return;
        }
        static const QRegularExpression lyricRequest(
            R"(^(?:(?:add|generate|create) (?:animated )?lyrics|transcribe (?:the )?(?:vocals|lyrics|selected audio))(?: (?:to|for|from) (?:this|the selected) (?:section|clip|song))?(?: without vocal separation)?$)");
        if (requestsReferenceLyrics(prompt)) {
            // Explicit attachments take precedence over references from the recent conversation.
            auto referenceEditor = editor;
            if (!files.isEmpty()) referenceEditor.attachments = files;
            startReferenceLyrics(referenceEditor, !command.contains("without vocal separation"));
            return;
        }
        if (lyricRequest.match(command).hasMatch()) {
            startDirectorLyrics(editor, !command.endsWith("without vocal separation"));
            return;
        }
        bool includeSelection = false;
        auto direct = directCopilotCommand(prompt, editor, &includeSelection);
        if (direct.isEmpty() && hasSelection() && project.clips.at(selected).track >= 0
            && editor.rangeStartMs < 0 && editor.rangeEndMs < 0) {
            auto fullClip = editor;
            const auto& clip = project.clips.at(selected);
            fullClip.rangeStartMs = clip.timelineStartMs;
            fullClip.rangeEndMs = clip.timelineEndMs();
            const auto fallback = directCopilotCommand(prompt, fullClip);
            if (!fallback.isEmpty() && fallback.first().toObject().value("tool") == QStringLiteral("clip.cutAtBeats"))
                direct = fallback;
        }
        if (!direct.isEmpty()) {
            if (direct.first().toObject().value("tool") == QStringLiteral("clip.cutAtBeats")) {
                startDirectorBeatCut(direct.first().toObject());
                return;
            }
            const auto tool = direct.first().toObject().value("tool").toString();
            if (tool.startsWith("impact.") && tool.endsWith(".sync")) {
                const auto settings = direct.first().toObject().value("parameters").toObject();
                if (const int every = settings.value("every").toInt(); every < 1 || every > 16) {
                    addDirectorMessage("assistant", "Choose a marker interval from 1 to 16.");
                    return;
                }
                if (impactTarget() < 0) {
                    addDirectorMessage("assistant", "Select the video or image that should receive the accents.");
                    return;
                }
                const bool added = openImpactDesigner(tool.chopped(5), settings, includeSelection);
                addDirectorMessage("assistant", added ? "Added editable effect keys at the reviewed times."
                                                      : "No accents were added.");
                return;
            }
            if (tool == "clip.beatRamp") {
                auto action = direct.first().toObject();
                action.insert("clipIndex", selected);
                startDirectorBeatRamp(action);
                return;
            }
            if (tool == "clip.velocity" || tool == "clip.velocityMotion" || tool == "text.style") {
                QString error;
                if (!validateCopilotPlan(project, selected, direct, error)) {
                    addDirectorMessage("assistant", error);
                    director->setActivity(error);
                    return;
                }
                directorSelection = selected;
                directorSnapshot = project;
                if (!stageDirectorDraft(direct, project, selected))
                    return;
                const QString message = tool == "clip.velocity" ? "Review the proposed velocity reset." : describeDirectorActions(direct);
                addDirectorMessage("assistant", message);
                director->setActivity("Review proposed edit.");
                return;
            }
            QString error;
            const bool applied = applyCreativeActions(direct, &error);
            addDirectorMessage("assistant", applied ? describeDirectorActions(direct) : error);
            director->setActivity(applied ? "Ready" : error);
            return;
        }

        if (const auto intent = visualIntent(prompt); intent != VisualIntent::None) {
            startDirectorVision(prompt, editor, intent);
            return;
        }

        auto* planner = new LocalEditPlanner(this);
        directorPlanner = planner;
        directorSnapshot = project;
        directorSelection = selected;
        director->setBusy(true);
        director->setActivity("Preparing the editing request…");
        connect(planner, &LocalEditPlanner::activity, director, &DirectorChat::setActivity);
        connect(planner, &LocalEditPlanner::planned, this, [this, planner](const QJsonArray& actions, const QString& model) {
            directorPlanner = nullptr;
            planner->deleteLater();
            director->setBusy(false);
            if (!stageDirectorDraft(actions, directorSnapshot, directorSelection))
                return;
            director->setActivity("Review " + QString::number(actions.size()) + " proposed actions from " + model + ".");
            addDirectorMessage("assistant", model + " proposed these edits.\n" + describeDirectorActions(actions));
        });
        connect(planner, &LocalEditPlanner::failed, this, [this, planner](const QString& error) {
            directorPlanner = nullptr;
            planner->deleteLater();
            director->setBusy(false);
            director->setActivity(error);
            addDirectorMessage("assistant", error);
        });
        planner->request(project, selected, regenerate ? prompt + "\nMake a fresh proposal against the current timeline." : prompt, editor);
    }

    bool offerBeatRamp(const EditProject& available, int focus, const QJsonObject& action, const QString& summary = {})
    {
        QJsonArray actions{action};
        directorSelection = focus;
        directorSnapshot = project;
        if (!stageDirectorDraft(actions, available, focus))
            return false;
        const auto params = action.value("parameters").toObject();
        const auto marker = params.value("bassHit").toBool() ? "bass hit" : "beat";
        const auto& source = available.clips.at(focus);
        const auto assetImpact = qRound64(source.sourceForLocalTime(params.value("impactMs").toInteger() - source.timelineStartMs));
        const auto automatic = automaticDirectorRamps && std::any_of(source.gameplayMarkers.cbegin(),
            source.gameplayMarkers.cend(), [assetImpact](const auto& confirmed) {
                return qAbs(confirmed.sourceMs - assetImpact) <= 2;
            });
        const auto& ramp = directorDraft.clips.at(focus);
        const auto destination = ramp.timelineStartMs + qRound64(ramp.localTimeForSource(assetImpact));
        auto message = QString("Apply will move the selected clip to %1 and land the impact on a detected %2 at %3.")
            .arg(timeText(ramp.timelineStartMs), marker, timeText(destination));
        if (!summary.isEmpty())
            message.prepend(summary + "\n");
        addDirectorMessage("assistant", message);
        director->setActivity(automatic ? "Applying confirmed impact ramp…" : "Review the proposed speed ramp.");
        if (automatic)
            QTimer::singleShot(0, this, [this, actions] {
                if (automaticDirectorRamps && directorProposal == actions)
                    applyDirectorProposal();
            });
        return true;
    }

    void startDirectorBeatRamp(const QJsonObject& action)
    {
        const auto focus = action.value("clipIndex").toInt(-1);
        const auto params = action.value("parameters").toObject();
        const auto impact = params.value("impactMs").toInteger(-1);
        if (focus < 0 || focus >= project.clips.size() || project.clips.at(focus).isTitle()
            || project.clips.at(focus).track < 0 || impact <= project.clips.at(focus).timelineStartMs
            || impact >= project.clips.at(focus).timelineEndMs()) {
            addDirectorMessage("assistant", "Select a video clip and place the playhead on the impact within it.");
            return;
        }
        const auto markers = params.value("bassHit").toBool() ? timelineBassHits(project) : timelineBeats(project);
        if (!markers.isEmpty()) {
            offerBeatRamp(project, focus, action);
            return;
        }
        int audio = -1;
        qint64 overlapMs = 0;
        const auto& video = project.clips.at(focus);
        for (int i = 0; i < project.clips.size(); ++i) {
            const auto& clip = project.clips.at(i);
            const auto overlap = qMin(video.timelineEndMs(), clip.timelineEndMs()) - qMax(video.timelineStartMs, clip.timelineStartMs);
            if (clip.track < 0 && clip.volume > 0 && project.trackVolumes.value(clip.track, 1) > 0 && overlap > overlapMs) {
                audio = i;
                overlapMs = overlap;
            }
        }
        if (audio < 0 && video.volume > 0 && video.builtInAudioEnabled())
            audio = focus;
        if (audio < 0) {
            addDirectorMessage("assistant", "Add an audible soundtrack overlapping the selected video.");
            return;
        }
        analyzeMusicTrack(audio, action);
    }

    void startDirectorBeatCut(QJsonObject action)
    {
        const auto parameters = action.value("parameters").toObject();
        const auto start = parameters.value("startMs").toInteger();
        const auto end = parameters.value("endMs").toInteger();
        if (!hasSelection() || project.clips.at(selected).track < 0 || start < project.clips.at(selected).timelineStartMs
            || end > project.clips.at(selected).timelineEndMs()) {
            addDirectorMessage("assistant", "Select the footage to cut and keep the edit range inside that clip.");
            return;
        }
        action.insert("clipIndex", selected);
        const auto beats = timelineBeats(project);
        if (std::any_of(beats.cbegin(), beats.cend(), [start, end](qint64 beat) { return beat > start && beat < end; })) {
            QString error;
            if (applyCreativeActions({action}, &error))
                addDirectorMessage("assistant", "Cut the footage at the existing beat markers.");
            else
                addDirectorMessage("assistant", error);
            return;
        }
        int audio = -1;
        qint64 coverage = 0;
        for (int i = 0; i < project.clips.size(); ++i) {
            const auto& candidate = project.clips.at(i);
            const auto overlap = qMin(end, candidate.timelineEndMs()) - qMax(start, candidate.timelineStartMs);
            if (candidate.track < 0 && !candidate.path.isEmpty() && candidate.volume > 0
                && project.trackVolumes.value(candidate.track, 1.0) > 0 && overlap > coverage) {
                audio = i;
                coverage = overlap;
            }
        }
        if (audio < 0 && project.clips.at(selected).builtInAudioEnabled() && !project.clips.at(selected).isTitle())
            audio = selected;
        if (audio < 0) {
            addDirectorMessage("assistant", "Add music or select footage with audio before asking for beat cuts.");
            return;
        }
        analyzeMusicTrack(audio, action);
    }

    void startReferenceLyrics(const CopilotContext& editor, bool isolateVocals)
    {
        if (!hasSelection() || project.clips.at(selected).isTitle()) {
            addDirectorMessage("assistant", "Select the music or video section to receive lyrics first.");
            return;
        }
        QStringList videos;
        const QStringList extensions{"mp4", "mov", "mkv", "webm", "avi", "m4v"};
        for (const auto& file : editor.attachments)
            if (extensions.contains(QFileInfo(file).suffix().toLower()) && !videos.contains(file))
                videos.append(file);
        if (videos.size() != 1) {
            addDirectorMessage("assistant", "Attach one example video, then ask: Add lyrics like this reference.");
            return;
        }
        const auto snapshot = project;
        const auto focus = selected;
        auto* watcher = new QFutureWatcher<ReferenceStyleResult>(this);
        referenceJob = watcher;
        director->setBusy(true);
        director->setActivity("Checking the local reference video and vision model.");
        connect(watcher, &QFutureWatcher<ReferenceStyleResult>::progressValueChanged, this, [this](int progress) {
            if (progress == 1) director->setActivity("Sampling reference frames and enlarged lyric details.");
            if (progress >= 2 && progress <= 7)
                director->setActivity(QString("Analyzing reference frame %1 of 6 with the local vision model.").arg(progress - 1));
        });
        connect(watcher, &QFutureWatcher<ReferenceStyleResult>::finished, this,
            [this, watcher, editor, isolateVocals, snapshot, focus] {
                referenceJob = nullptr;
                director->setBusy(false);
                if (watcher->isCanceled()) {
                    director->setActivity("Ready");
                } else {
                    const auto result = watcher->result();
                    auto error = result.error;
                    if (error.isEmpty() && project != snapshot)
                        error = "The timeline changed during reference analysis. Request lyrics again for the current edit.";
                    if (error.isEmpty()) {
                        const auto summary = QString("Estimated reference style from %1 frames with %2 (%3% model confidence):\n%4\n%5")
                            .arg(result.frames).arg(result.model).arg(qRound(result.confidence * 100))
                            .arg(describeLyricReferenceStyle(result.style), result.evidence);
                        addDirectorMessage("assistant", summary);
                        startDirectorLyrics(editor, isolateVocals, result.style, focus);
                    } else {
                        director->setActivity(error);
                        addDirectorMessage("assistant", error);
                    }
                }
                watcher->deleteLater();
            });
        watcher->setFuture(QtConcurrent::run([path = videos.first(), editor](QPromise<ReferenceStyleResult>& job) {
            job.addResult(analyzeLyricReference(path, editor.model, editor.port, job));
        }));
    }

    void startDirectorLyrics(const CopilotContext& editor, bool isolateVocals,
        const QJsonObject& referenceStyle = {}, int requestedSelection = -1)
    {
        const auto focusIndex = requestedSelection >= 0 ? requestedSelection : selected;
        if (focusIndex < 0 || focusIndex >= project.clips.size() || project.clips.at(focusIndex).isTitle()) {
            addDirectorMessage("assistant", "Select a music or audio clip in the timeline first.");
            return;
        }
        const auto& focus = project.clips.at(focusIndex);
        const bool marked = editor.rangeStartMs >= 0 && editor.rangeEndMs > editor.rangeStartMs;
        const auto from = marked ? editor.rangeStartMs : focus.timelineStartMs;
        const auto to = marked ? editor.rangeEndMs : focus.timelineEndMs();
        int target = focusIndex;
        if (focus.track >= 0) {
            qint64 coverage = 0;
            for (int i = 0; i < project.clips.size(); ++i) {
                const auto& audio = project.clips.at(i);
                const auto overlap = qMin(to, audio.timelineEndMs()) - qMax(from, audio.timelineStartMs);
                if (audio.track < 0 && audio.volume > 0 && project.trackVolumes.value(audio.track, 1) > 0 && overlap > coverage) {
                    coverage = overlap;
                    target = i;
                }
            }
        }
        const auto audio = project.clips.at(target);
        const auto start = qMax(from, audio.timelineStartMs);
        const auto end = qMin(to, audio.timelineEndMs());
        if (end <= start || (target == focusIndex && !audio.builtInAudioEnabled())) {
            addDirectorMessage("assistant", "Select a range that overlaps an audible music or audio clip.");
            return;
        }
        const auto sourceIn = qRound64(audio.sourceForLocalTime(start - audio.timelineStartMs));
        const auto sourceOut = qMin(audio.endMs, qRound64(audio.sourceForLocalTime(end - audio.timelineStartMs)));
        const auto snapshot = project;
        auto* watcher = new QFutureWatcher<LyricsAnalysisResult>(this);
        lyricsJob = watcher;
        director->setBusy(true);
        director->setActivity(isolateVocals ? "Preparing audio for local vocal separation…" : "Preparing audio for local transcription…");
        connect(watcher, &QFutureWatcher<LyricsAnalysisResult>::progressValueChanged, this, [this, isolateVocals](int progress) {
            if (progress == 1 && isolateVocals)
                director->setActivity("Separating vocals on the local GPU…");
            if (progress == 2)
                director->setActivity("Recognizing words and timestamps with local Whisper…");
        });
        connect(watcher, &QFutureWatcher<LyricsAnalysisResult>::finished, this, [this, watcher, target, snapshot, referenceStyle] {
            lyricsJob = nullptr;
            director->setBusy(false);
            if (watcher->isCanceled()) {
                director->setActivity("Ready");
            } else {
                const auto result = watcher->result();
                QString error = result.error;
                if (error.isEmpty() && project != snapshot)
                    error = "The timeline changed during transcription. Request lyrics again for the current edit.";
                QJsonObject parameters{{"words", result.words}, {"animated", true}};
                if (!referenceStyle.isEmpty()) parameters.insert("referenceStyle", referenceStyle);
                QJsonArray actions{QJsonObject{{"tool", "text.placeLyrics"}, {"clipIndex", target}, {"parameters", parameters}}};
                if (error.isEmpty()) {
                    directorSnapshot = snapshot;
                    directorSelection = target;
                    if (!stageDirectorDraft(actions, project, target)) {
                        watcher->deleteLater();
                        return;
                    }
                    director->setActivity("Review the editable lyric proposal.");
                    addDirectorMessage("assistant", QString("Found %1 timed words. Apply to add editable lyric clips above the footage.%2")
                        .arg(result.words.size()).arg(referenceStyle.isEmpty() ? QString{} :
                            "\nEstimated reference style: " + describeLyricReferenceStyle(referenceStyle)
                            + ". Sampled layouts repeat across the new words. Existing cuts, speed, audio and effects are preserved."));
                } else {
                    director->setActivity(error);
                    addDirectorMessage("assistant", error);
                }
            }
            watcher->deleteLater();
        });
        watcher->setFuture(QtConcurrent::run([audio, sourceIn, sourceOut, isolateVocals](QPromise<LyricsAnalysisResult>& job) {
            job.addResult(analyzeLyrics(audio, sourceIn, sourceOut, isolateVocals, job));
        }));
    }

    void startDirectorVision(const QString& prompt, const CopilotContext& editor, VisualIntent intent)
    {
        if (!hasSelection() || project.clips.at(selected).track < 0 || project.clips.at(selected).isTitle()
            || isStillImage(project.clips.at(selected).path)) {
            addDirectorMessage("assistant", "Select a video clip on the timeline so I can inspect its footage.");
            return;
        }
        const auto clip = project.clips.at(selected);
        auto examined = clip;
        static const QRegularExpression wholeRange(R"(\b(?:entire|whole|full)\s+(?:clip|video|footage)\b)",
            QRegularExpression::CaseInsensitiveOption);
        const bool party = intent == VisualIntent::KeepParty || intent == VisualIntent::InspectParty;
        if (intent != VisualIntent::KeepMatches && intent != VisualIntent::KeepParty && !wholeRange.match(prompt).hasMatch()
            && editor.rangeStartMs >= 0 && editor.rangeEndMs > editor.rangeStartMs) {
            const auto start = qMax(clip.timelineStartMs, editor.rangeStartMs);
            const auto end = qMin(clip.timelineEndMs(), editor.rangeEndMs);
            if (end <= start) {
                addDirectorMessage("assistant", "The marked range does not overlap the selected video.");
                return;
            }
            examined.startMs = qRound64(clip.sourceForLocalTime(start - clip.timelineStartMs));
            examined.endMs = qMin(clip.endMs, qRound64(clip.sourceForLocalTime(end - clip.timelineStartMs)));
        }
        auto* scan = new VisionScan(this);
        directorVision = scan;
        directorSnapshot = project;
        directorSelection = selected;
        director->setBusy(true);
        connect(scan, &VisionScan::activity, director, &DirectorChat::setActivity);
        connect(scan, &VisionScan::failed, this, [this, scan](const QString& error) {
            directorVision = nullptr;
            scan->deleteLater();
            director->setBusy(false);
            director->setActivity(error);
            addDirectorMessage("assistant", error);
        });
        connect(scan, &VisionScan::evaluated, this, [this, scan, intent, clip, party, focus = editor.playheadMs](
            const QJsonArray& spans, int frames, qint64 strideMs, const QString& evidence, const QJsonArray& events) {
            directorVision = nullptr;
            scan->deleteLater();
            director->setBusy(false);
            const bool keep = intent == VisualIntent::KeepMatches || intent == VisualIntent::KeepParty;
            const bool motion = intent == VisualIntent::InspectAction || intent == VisualIntent::RampAction;
            QString review = QString("Visual review of %1 %2, initially every %3 seconds.")
                .arg(frames).arg(party ? "HUD observations" : motion ? "motion samples" : "sampled frames")
                .arg(strideMs / 1000.0, 0, 'f', 2);
            const auto timelineMs = [&clip](qint64 time) {
                return clip.timelineStartMs + qRound64(clip.localTimeForSource(time));
            };
            for (const auto& value : spans) {
                const auto span = value.toObject();
                const auto state = span.value("state").toString();
                QStringList roster;
                for (const auto& name : span.value("party").toArray())
                    roster.append(name.toString());
                const auto label = party ? (roster.isEmpty() ? "Party uncertain" : "Party " + roster.join(", "))
                    : keep || motion ? state : state == "uncertain" ? "uncertain" : "readable";
                review += QString("\n%1–%2  %3").arg(timeText(timelineMs(span.value("startMs").toInteger())),
                    timeText(timelineMs(span.value("endMs").toInteger())), label);
            }
            if (!evidence.isEmpty())
                review += "\n\n" + evidence;
            qint64 closest = -1;
            for (const auto& value : events) {
                const auto event = value.toObject();
                const auto at = timelineMs(event.value("sourceMs").toInteger());
                if (event.value("confidence") == QStringLiteral("likely") && at > clip.timelineStartMs && at < clip.timelineEndMs()
                    && (closest < 0 || qAbs(at - focus) < qAbs(closest - focus)))
                    closest = at;
            }
            for (qsizetype i = 0; i < qMin<qsizetype>(6, events.size()); ++i) {
                const auto event = events.at(i).toObject();
                review += (event.value("confidence") == QStringLiteral("likely") ? QString("\nLikely event at ") : QString("\nCandidate at "))
                    + timeText(timelineMs(event.value("sourceMs").toInteger()))
                    + "  " + event.value("evidence").toString();
            }
            if (!events.isEmpty() && project == directorSnapshot) {
                gameplayEvents = events;
                gameplayClip = clip;
                gameplayClipIndex = directorSelection;
                review += "\nOpen Copilot → Review gameplay events to inspect source frames and confirm timing.";
            }
            if (party && project == directorSnapshot) {
                partyFootage = clip.path;
                confirmedPartyContext = spans;
            }
            const auto retained = keep ? confirmedVisualKeepRanges(clip, spans) : QJsonArray{};
            if (project != directorSnapshot) {
                review += "\nThe timeline changed during analysis. Regenerate to use these findings for edits.";
            } else if (!retained.isEmpty()) {
                QJsonArray actions{QJsonObject{{"tool", "clip.keepRanges"}, {"clipIndex", directorSelection},
                    {"parameters", QJsonObject{{"ranges", retained}}}}};
                if (stageDirectorDraft(actions, project, directorSelection)) {
                    review += party
                        ? "\nApply will remove footage assigned to a different confirmed party. Burst and uncertain sections are retained."
                        : "\nApply will remove the sampled absent sections and compact this clip. Uncertain sections are retained.";
                }
            } else if (keep) {
                review += "\nThe scan did not identify both matching and clearly absent sections. The timeline is unchanged.";
            } else if (intent == VisualIntent::RampAction && closest >= 0) {
                if (clip.gameplayMarkers.isEmpty()) {
                    director->setActivity("Confirm an event before aligning it to music.");
                    addDirectorMessage("assistant", review + "\nConfirm the impact frame in Gameplay events to prepare the ramp.");
                    return;
                }
                const auto confirmed = std::min_element(clip.gameplayMarkers.cbegin(), clip.gameplayMarkers.cend(),
                    [&timelineMs, closest](const auto& a, const auto& b) {
                        return qAbs(timelineMs(a.sourceMs) - closest) < qAbs(timelineMs(b.sourceMs) - closest);
                    });
                const auto confirmedTime = timelineMs(confirmed->sourceMs);
                if (qAbs(confirmedTime - closest) > 400) {
                    director->setActivity("Confirm the sampled impact frame first.");
                    addDirectorMessage("assistant", review);
                    return;
                }
                addDirectorMessage("assistant", review);
                startDirectorBeatRamp(QJsonObject{{"tool", "clip.beatRamp"}, {"clipIndex", directorSelection},
                    {"parameters", QJsonObject{{"impactMs", confirmedTime}}}});
                return;
            } else if (motion && events.isEmpty()) {
                review += "\nNo event had enough visible evidence to return a timestamp.";
            }
            director->setActivity(directorProposal.isEmpty() ? "Visual review ready." : "Review the proposed visual edit.");
            addDirectorMessage("assistant", review);
        });
        const auto describe = intent == VisualIntent::Inspect && prompt.contains("describe", Qt::CaseInsensitive);
        scan->start(examined, prompt, editor.attachments, director->selectedModel(), director->selectedPort(), describe,
            director->visionQuality(), partyFootage == clip.path ? confirmedPartyContext : QJsonArray{});
    }

    void reviewGameplayEvents()
    {
        if (!finishInspectorEdit()) return;
        if ((gameplayEvents.isEmpty() || gameplayClipIndex < 0 || gameplayClipIndex >= project.clips.size()
            || project.clips.at(gameplayClipIndex) != gameplayClip) && hasSelection()
            && !project.clips.at(selected).gameplayMarkers.isEmpty()) {
            gameplayClipIndex = selected;
            gameplayClip = project.clips.at(selected);
            gameplayEvents = {};
            for (const auto& marker : gameplayClip.gameplayMarkers)
                if (marker.sourceMs >= gameplayClip.startMs && marker.sourceMs < gameplayClip.endMs)
                    gameplayEvents.append(QJsonObject{{"sourceMs", marker.sourceMs}, {"sourceFps", marker.sourceFps},
                        {"confidence", "confirmed"}, {"evidence", marker.evidence}});
        }
        if (gameplayEvents.isEmpty() || gameplayClipIndex < 0 || gameplayClipIndex >= project.clips.size()
            || project.clips.at(gameplayClipIndex) != gameplayClip) {
            director->setActivity("Run a gameplay action scan on the current edit to review source events.");
            return;
        }
        QDialog dialog(this);
        dialog.setWindowTitle("Gameplay events");
        dialog.resize(820, 630);
        auto* layout = new QVBoxLayout(&dialog);
        auto* list = new QComboBox(&dialog);
        for (const auto& value : gameplayEvents) {
            const auto event = value.toObject();
            const auto at = event.value("sourceMs").toInteger();
            const auto timelineTime = gameplayClip.timelineStartMs + qRound64(gameplayClip.localTimeForSource(at));
            list->addItem(timeText(timelineTime) + "  " + event.value("confidence").toString());
        }
        layout->addWidget(list);
        auto* evidence = new QLabel(&dialog);
        evidence->setWordWrap(true);
        layout->addWidget(evidence);
        auto* image = new QLabel(&dialog);
        image->setAlignment(Qt::AlignCenter);
        image->setMinimumSize(400, 260);
        layout->addWidget(image, 1);
        auto* controls = new QHBoxLayout;
        auto* previous = new QPushButton("Previous source frame", &dialog);
        auto* next = new QPushButton("Next source frame", &dialog);
        auto* stamp = new EditorNumberField<QSpinBox>(&dialog);
        stamp->setRange(int(gameplayClip.startMs), int(gameplayClip.endMs - 1));
        stamp->setSuffix(" ms source");
        auto* confirm = new QPushButton("Confirm timing", &dialog);
        auto* align = new QPushButton("Confirm and ramp to beat", &dialog);
        for (auto* button : {previous, next})
            controls->addWidget(button);
        controls->addWidget(stamp);
        controls->addStretch();
        controls->addWidget(confirm);
        controls->addWidget(align);
        layout->addLayout(controls);
        QProcess reader;
#ifdef Q_OS_WIN
        reader.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
#endif
        QTimer load;
        load.setSingleShot(true);
        load.setInterval(65);
        const auto media = resolveCazyAsset(gameplayClip.path, cazyStorageConfig());
        connect(&load, &QTimer::timeout, &dialog, [&] {
            if (reader.state() != QProcess::NotRunning) {
                load.start();
                return;
            }
            reader.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-nostdin", "-ss",
                QString::number(stamp->value() / 1000.0, 'f', 3), "-protocol_whitelist", "file", "-i", media,
                "-map", "0:v:0", "-frames:v", "1", "-vf", "scale=w=960:h=540:force_original_aspect_ratio=decrease",
                "-f", "image2pipe", "-c:v", "mjpeg", "pipe:1"});
        });
        connect(&reader, &QProcess::finished, &dialog, [&](int code) {
            const auto data = reader.readAllStandardOutput();
            if (!code && !load.isActive()) {
                const auto picture = QPixmap::fromImage(QImage::fromData(data));
                if (!picture.isNull())
                    image->setPixmap(picture.scaled(image->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }
        });
        const auto select = [&] {
            const auto event = gameplayEvents.at(list->currentIndex()).toObject();
            evidence->setText(event.value("evidence").toString());
            stamp->setValue(int(event.value("sourceMs").toInteger()));
            load.start();
        };
        connect(list, &QComboBox::currentIndexChanged, &dialog, select);
        connect(stamp, &QSpinBox::valueChanged, &dialog, [&] { load.start(); });
        const auto step = [&](int direction) {
            const auto fps = qMax(1, gameplayEvents.at(list->currentIndex()).toObject().value("sourceFps").toInt(120));
            stamp->setValue(int(qRound64((qRound64(stamp->value() * fps / 1000.0) + direction) * 1000.0 / fps)));
        };
        connect(previous, &QPushButton::clicked, &dialog, [&] { step(-1); });
        connect(next, &QPushButton::clicked, &dialog, [&] { step(1); });
        const auto store = [&] {
            auto event = gameplayEvents.at(list->currentIndex()).toObject();
            const auto former = event.value("sourceMs").toInteger();
            const auto wasConfirmed = event.value("confidence") == QStringLiteral("confirmed");
            event.insert("sourceMs", stamp->value());
            event.insert("confidence", "confirmed");
            auto modified = project;
            auto& markers = modified.clips[gameplayClipIndex].gameplayMarkers;
            markers.erase(std::remove_if(markers.begin(), markers.end(), [&](const GameplayMarker& marker) {
                return marker.sourceMs == stamp->value() || (wasConfirmed && marker.sourceMs == former);
            }), markers.end());
            if (markers.size() >= 512) {
                QMessageBox::information(&dialog, "Gameplay events", "This clip already contains 512 confirmed markers.");
                return qint64(-1);
            }
            markers.append({stamp->value(), event.value("evidence").toString().left(320),
                event.value("sourceFps").toInt(120)});
            std::sort(markers.begin(), markers.end(), [](const auto& left, const auto& right) {
                return left.sourceMs < right.sourceMs;
            });
            commit("Confirm gameplay marker", std::move(modified), gameplayClipIndex);
            gameplayClip = project.clips.at(gameplayClipIndex);
            gameplayEvents.replace(list->currentIndex(), event);
            const auto at = gameplayClip.timelineStartMs + qRound64(gameplayClip.localTimeForSource(stamp->value()));
            list->setItemText(list->currentIndex(), timeText(at) + "  confirmed");
            return at;
        };
        connect(confirm, &QPushButton::clicked, &dialog, [&] { store(); });
        connect(align, &QPushButton::clicked, &dialog, [&] {
            const auto impact = store();
            if (impact < 0)
                return;
            dialog.accept();
            clearDirectorProposal();
            startDirectorBeatRamp(QJsonObject{{"tool", "clip.beatRamp"}, {"clipIndex", gameplayClipIndex},
                {"parameters", QJsonObject{{"impactMs", impact}}}});
        });
        select();
        dialog.exec();
        if (reader.state() != QProcess::NotRunning) {
            reader.kill();
            reader.waitForFinished(1000);
        }
    }

    void applyDirectorProposal()
    {
        if (directorProposal.isEmpty() || directorPlanner || directorVision)
            return;
        if (inspector->hasDraft()) {
            director->setActivity("Apply or revert pending clip settings before applying this proposal.");
            return;
        }
        if (project != directorSnapshot) {
            director->setActivity("The timeline changed after planning. Regenerate this proposal.");
            return;
        }
        const auto actions = directorProposal;
        commit("Apply Director draft", directorDraft, directorDraftSelection);
        addDirectorMessage("assistant", QString("Applied %1 actions.").arg(actions.size()));
        director->setActivity("Edits applied.");
        clearDirectorProposal();
    }

    void applyCreativeJson()
    {
        if (!finishInspectorEdit()) return;
        bool accepted = false;
        const auto input = QInputDialog::getMultiLineText(this, "Apply creative actions", "JSON action or array",
            {}, &accepted);
        if (!accepted)
            return;
        const auto doc = QJsonDocument::fromJson(input.toUtf8());
        if (doc.isNull()) {
            QMessageBox::warning(this, "Creative actions", "Enter a valid JSON object or array.");
            return;
        }
        applyCreativeActions(doc.isArray() ? doc.array() : QJsonArray{doc.object()});
    }

    void browseEffects()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection()) {
            statusBar()->showMessage("Select a clip on the timeline first.", 5000);
            return;
        }
        QDialog browser(this);
        browser.setWindowTitle("Creative effects");
        auto* layout = new QVBoxLayout(&browser);
        auto* search = new QLineEdit(&browser);
        search->setPlaceholderText("Search effects");
        auto* list = new QListWidget(&browser);
        auto& favorites = *effectFavorites;
        const auto& tools = creativeTools();
        for (int i = 0; i < tools.size(); ++i) {
            const auto& tool = tools[i];
            auto* row = new QListWidgetItem(QString("%1 · %2").arg(tool.category, tool.description), list);
            row->setData(Qt::UserRole, i);
        }
        auto* favoriteOnly = new QCheckBox("Favorites only", &browser);
        auto* favorite = new QPushButton("Toggle favorite", &browser);
        layout->addWidget(search);
        layout->addWidget(favoriteOnly);
        layout->addWidget(list);
        layout->addWidget(favorite);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &browser);
        layout->addWidget(buttons);
        const auto filter = [&] {
            int first = -1;
            for (int i = 0; i < list->count(); ++i) {
                auto* item = list->item(i);
                const auto& tool = tools[item->data(Qt::UserRole).toInt()];
                const bool saved = favorites.contains(tool.id);
                const auto description = QString("%1 · %2").arg(tool.category, tool.description);
                item->setText(saved ? QStringLiteral("★ ") + description : description);
                const auto labels = catalogKeywords({CatalogKind::Effect, tool.id, tool.description, tool.category});
                item->setHidden(!matchesCatalogQuery(labels, search->text())
                    || (favoriteOnly->isChecked() && !saved));
                if (!item->isHidden() && first == -1) first = i;
            }
            if (!list->currentItem() || list->currentItem()->isHidden()) list->setCurrentRow(first);
            buttons->button(QDialogButtonBox::Ok)->setEnabled(first >= 0);
            favorite->setEnabled(first >= 0);
        };
        connect(search, &QLineEdit::textChanged, &browser, filter);
        connect(favoriteOnly, &QCheckBox::toggled, &browser, filter);
        connect(favorite, &QPushButton::clicked, &browser, [&] {
            if (!list->currentItem() || list->currentItem()->isHidden())
                return;
            const QString id = tools[list->currentItem()->data(Qt::UserRole).toInt()].id;
            if (!favorites.removeOne(id))
                favorites.append(id);
            if (persistent) {
                QSettings().setValue("effects/favorites", favorites);
                QSettings().setValue("browser/favoriteEffects", favorites);
            }
            if (refreshEffectFavorites) refreshEffectFavorites();
            filter();
        });
        filter();
        connect(buttons, &QDialogButtonBox::accepted, &browser, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &browser, &QDialog::reject);
        connect(list, &QListWidget::itemDoubleClicked, &browser, &QDialog::accept);
        list->setCurrentRow(0);
        if (browser.exec() != QDialog::Accepted || !list->currentItem() || list->currentItem()->isHidden())
            return;
        const auto& tool = tools[list->currentItem()->data(Qt::UserRole).toInt()];
        QJsonObject settings;
        if (*tool.parameter) {
            bool accepted = false;
            const auto value = QInputDialog::getDouble(this, tool.description, tool.parameter, tool.defaultValue,
                tool.minimum, tool.maximum, tool.integral ? 0 : 4, &accepted);
            if (!accepted)
                return;
            settings.insert(tool.parameter, value);
        }
        applyCreativeActions({QJsonObject{{"tool", tool.id}, {"parameters", settings}}});
    }

    void saveEffectPreset()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection() || project.clips[selected].creativeEffects.isEmpty()) {
            statusBar()->showMessage("Select a clip with a creative effect stack.", 5000);
            return;
        }
        const auto clip = project.clips.at(selected);
        const auto file = chooseOutput("Save effect preset", cazyProjectsDirectory(),
            "Cazy AI effect preset (*.cazyfx.json)", "cazyfx.json");
        if (file.isEmpty())
            return;
        QString error;
        if (!writeEffectPreset(file, clip, error))
            QMessageBox::warning(this, "Save effect preset", error);
    }

    void loadEffectPreset()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection()) {
            statusBar()->showMessage("Select a clip on the timeline first.", 5000);
            return;
        }
        const auto file = QFileDialog::getOpenFileName(this, "Apply effect preset", cazyProjectsDirectory(),
            "Cazy AI effect preset (*.cazyfx.json)");
        if (file.isEmpty())
            return;
        auto next = project;
        QString error;
        const auto preset = readEffectPreset(file, error);
        if (preset.isEmpty() || !applyCreativePreset(next.clips[selected], preset, error)) {
            QMessageBox::warning(this, "Apply effect preset", error);
            return;
        }
        commit("Apply effect preset", std::move(next), selected);
    }

    void designImpact() { openImpactDesigner({}, {}); }

    int impactTarget() const
    {
        const auto visual = [this](int i) {
            return i >= 0 && i < project.clips.size() && project.clips.at(i).track >= 0
                && !project.clips.at(i).isTitle();
        };
        if (visual(selected)) return selected;
        // Select All can leave the audio bed or a title as the primary.
        int first = -1;
        for (int i : multiSelection)
            if (visual(i) && (first < 0 || i < first)) first = i;
        return first;
    }

    bool openImpactDesigner(const QString& style, const QJsonObject& settings, bool includeSelection = false)
    {
        if (!finishInspectorEdit()) return false;
        const int index = impactTarget();
        if (index < 0) {
            statusBar()->showMessage("Select a video or image clip to place an impact.", 5500);
            return false;
        }
        const int primary = selected;
        const auto snapshot = project;
        const auto start = project.clips.at(index).timelineStartMs;
        stopPlayback();
        const auto selection = multiSelection;
        ImpactDialog dialog(snapshot, index, playhead - start, this, selection);
        if (!style.isEmpty())
            dialog.selectRhythm(style, RhythmSource(settings.value("rhythm").toInt(1)), settings.value("every").toInt(1),
                                settings.value("flash").toBool(false), includeSelection);
        if (dialog.exec() != QDialog::Accepted) return false;
        if (project != snapshot || selected != primary || selection != multiSelection || inspector->hasDraft()) {
            statusBar()->showMessage("The timeline changed. Reopen the impact designer.", 6500);
            return false;
        }
        const auto focus = dialog.previewIndex();
        const auto position = project.clips.at(focus).timelineStartMs + dialog.localPeak();
        commit("Design impact", dialog.resultProject(), focus, dialog.grouped() ? selection : QSet<int>{}, position);
        seek(position);
        return true;
    }

    void manageEffects()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection() || project.clips.at(selected).isTitle() || project.clips.at(selected).track < 0) {
            statusBar()->showMessage("Select a video clip to edit its effect stack.", 5000);
            return;
        }
        const int index = selected;
        const auto original = project.clips.at(index);
        stopPlayback();
        EffectStackDialog dialog(original, playhead - original.timelineStartMs, this, project.canvas);
        if (dialog.exec() != QDialog::Accepted || dialog.effects() == original.creativeEffects) return;
        if (index >= project.clips.size() || original != project.clips.at(index)) {
            statusBar()->showMessage("The clip changed. Reopen the effect stack.", 6500);
            return;
        }
        auto next = project;
        next.clips[index].creativeEffects = dialog.effects();
        commit("Edit effect stack", std::move(next), index);
    }

    void updateManualPreviewMarkers()
    {
        QList<QPair<qint64, qint64>> ranges;
        for (const auto& cache : manualPreviews)
            ranges.append({cache.start, cache.end});
        timeline->setPreRenderedRanges(ranges);
    }

    bool isManualPreviewSource() const
    {
        const auto source = monitor->transport()->source().toLocalFile();
        for (const auto& cache : manualPreviews)
            if (cache.path == source) return true;
        return false;
    }

    void discardStaleManualPreviews()
    {
        QStringList stale;
        manualPreviews.removeIf([&](const auto& cache) {
            if (cache.output.intact() && cache.sameInputs(project)) return false;
            stale.append(cache.path);
            return true;
        });
        if (stale.isEmpty()) return;
        if (stale.contains(monitor->transport()->source().toLocalFile())) monitor->clear();
        for (const auto& path : stale) QFile::remove(path);
        updateManualPreviewMarkers();
        if (!manualPendingValid && stale.contains(manualPending.path)) {
            manualProgressPanel->hide();
            statusBar()->showMessage("The pre-render expired. Use Shift+B to refresh it.", 5000);
        }
    }

    void invalidateManualPreviews(bool keepPictures = false)
    {
        manualRemixDelay.stop();
        awaitingManualPlayback = false;
        manualPendingValid = false;
        manualProgressTimer.stop();
        if (manualProgressPanel) manualProgressPanel->hide();
        if (manualRenderer.isRunning()) manualRenderer.cancel();
        if (isManualPreviewSource()) monitor->clear();
        // Never expose stale sound. A picture-only seed has no green
        // marker and cannot play until its new mix has been validated.
        manualPictures.append(manualPreviews);
        manualPreviews.clear();
        manualPictures.removeIf([&](const auto& cache) {
            if (keepPictures && cache.canRemix(project)) {
                if (!cache.sameInputs(project)) return false;
                manualPreviews.append(cache);
            } else {
                QFile::remove(cache.path);
            }
            return true;
        });
        while (manualPictures.size() + manualPreviews.size() > 4)
            QFile::remove(manualPictures.takeFirst().path);
        updateManualPreviewMarkers();
        if (!manualPictures.isEmpty() && warm->isChecked()) manualRemixDelay.start(450);
    }

    void prerenderSelection()
    {
        if (manualRenderer.isRunning() || exporter.isRunning() || neuralExportActive) {
            statusBar()->showMessage("Finish or cancel the active render first.", 5000);
            return;
        }
        if (!finishInspectorEdit()) return;
        qint64 start = project.durationMs(), end = 0;
        for (const int index : selectedClipIndices()) {
            const auto& clip = project.clips.at(index);
            start = qMin(start, clip.timelineStartMs);
            end = qMax(end, clip.timelineEndMs());
        }
        if (copilotContext.rangeStartMs >= 0 && copilotContext.rangeEndMs > copilotContext.rangeStartMs) {
            start = qMax<qint64>(0, copilotContext.rangeStartMs);
            end = qMin(project.durationMs(), copilotContext.rangeEndMs);
        }
        if (end <= start || !manualCacheDirectory.isValid() || !VideoExport::isAvailable()) {
            statusBar()->showMessage("Select timeline clips or mark a range to pre-render; media tools and cache must be available.", 6000);
            return;
        }
        discardStaleManualPreviews();
        for (const auto& cache : manualPreviews) {
            if (cache.start <= start && cache.end >= end) {
                statusBar()->showMessage("This range is already pre-rendered.", 5000);
                seek(start);
                return;
            }
        }
        stopPlayback();
        sourceMode = false;
        if (live) live->release();
        startManualRange(start, end, true, true);
    }

    void startManualRange(qint64 start, qint64 end, bool allowMix, bool explicitRequest)
    {
        manualRemixDelay.stop();
        QString picture;
        if (allowMix) {
            for (auto i = manualPictures.crbegin(); i != manualPictures.crend(); ++i) {
                if (i->start == start && i->end == end && i->canRemix(project)) {
                    picture = i->path;
                    break;
                }
            }
        }
        if (!explicitRequest && picture.isEmpty()) return;
        manualMixOnly = !picture.isEmpty();
        manualRetry = manualMixOnly && explicitRequest;
        ExportSettings settings;
        settings.width = project.canvas.width;
        settings.height = project.canvas.height;
        settings.fps = project.canvas.fps;
        settings.canvas = project.canvas;
        settings.quality = 16;
        settings.preview = false;
        settings.timelinePlayback = true;
        // Full project resolution/FPS and effects, but use the native encoder
        // fallback chain for preview cache files. HQ export can require an
        // encoder that is not available in the bundled LGPL media tools.
        settings.setTimelineRange(start, end);
        settings.masterVolume = project.masterVolume;
        settings.trackVolumes = project.trackVolumes;
        settings.trackAudioEffects = project.trackAudioEffects;
        settings.studioFx = project.studioFx;
        settings.studioMotion = project.studioMotion;
        manualPending = {start, end, manualCacheDirectory.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".mp4")};
        manualPending.sources = PreviewSources::capture(project.clips, project.studioFx, start, end, settings.fps);
        manualPending.studioFx = project.studioFx;
        manualPending.studioMotion = project.studioMotion;
        manualPending.canvas = project.canvas;
        manualPending.clips = project.clips;
        manualPending.volume = project.masterVolume;
        manualPending.trackVolumes = project.trackVolumes;
        manualPending.trackAudioEffects = project.trackAudioEffects;
        manualPendingValid = true;
        manualElapsed.start();
        manualPercent = 0;
        manualStage = manualMixOnly ? "Refreshing audio" : "Preparing media";
        manualCancel->setText("Cancel pre-render");
        manualCancel->setEnabled(true);
        manualProgressBar->setRange(0, 0);
        manualProgressPanel->show();
        updateManualProgress();
        manualProgressTimer.start(1000);
        if (manualMixOnly) {
            statusBar()->showMessage("Refreshing pre-render audio using cached video…", 4000);
            manualRenderer.startPreviewRemix(project.clips, manualPending.path, settings, picture);
        } else {
            previewTitle->setText("Pre-rendering selected range…");
            statusBar()->showMessage("Pre-rendering full-quality timeline preview · Shift+B");
            manualRenderer.start(project.clips, manualPending.path, settings);
        }
    }

    bool useManualPreview(bool playing, qint64 limit)
    {
        if (sourceMode || manualPreviews.isEmpty() || inspector->hasDraft()) return false;
        discardStaleManualPreviews();
        for (auto it = manualPreviews.crbegin(); it != manualPreviews.crend(); ++it) {
            if (playhead < it->start || playhead >= qMin(it->end, limit)
                || (playing && previewSettings.singleMovie(limit) && it->end < limit))
                continue;
            if (live) live->release();
            preview.cancel();
            proxyStart = it->start;
            proxyDuration = qMin(it->end, limit) - it->start;
            proxyRate = project.canvas.fps;
            timelineTransport = true;
            const int quality = !playing && pausedQuality != -3 ? pausedQuality : previewSettings.displayEdge();
            monitor->setPlaybackLimit(qMax(0, quality));
            monitor->load(it->path, movieOffset(playhead), 1, 1, ClipLook::Normal, playing);
            previewTitle->setText("Pre-rendered timeline preview");
            updateControls();
            return true;
        }
        return false;
    }

    void updateManualProgress()
    {
        if (!manualPendingValid || !manualElapsed.isValid() || !manualCancel->isEnabled())
            return;
        const auto elapsed = manualElapsed.elapsed();
        const auto eta = manualPercent >= 3 && manualPercent < 100
            ? timeText(elapsed * (100 - manualPercent) / manualPercent) : QString("estimating…");
        manualProgressBar->setFormat(QString("%p% · ETA %1").arg(eta));
        manualProgressText->setText(QString("Pre-render · %1 · %2 · ETA %3 · elapsed %4")
            .arg(manualStage, QString::number(manualPercent) + "%", eta, timeText(elapsed)));
    }

    void wirePreview()
    {
        draftMeter.setInterval(100);
        connect(&draftMeter, &QTimer::timeout, this, [this] {
            timeline->setBufferedRange(draftPlayer.bufferedRange());
            if (!draftPlayer.busy()) draftMeter.stop();
        });
        draftWarm.setSingleShot(true);
        connect(&draftWarm, &QTimer::timeout, this, [this] {
            if (!sourceMode && !playback && previewSettings.longEdge == PreviewSettings::smoothChoice
                && warm->isChecked() && !inspector->hasDraft() && !manualPendingValid
                && !loopingRange() && !playSelectedRange && manualPreviews.isEmpty()
                && !dragInFlight && !slider->isSliderDown() && !timeline->draggingPlayhead()
                && !exporter.isRunning() && !neuralExportActive && !LiveTimeline::supports(project))
                requestPreview(true, true);
        });
        connect(&draftPlayer, &ReviewTransport::startingPicture, this, [this](const QImage& image, qint64 at, int rate) {
            const EditFrameGrid grid{rate};
            if (playback && !sourceMode && draftPlayer.requested() && !draftPlayer.playing()
                && grid.index(at) == grid.index(playhead)) monitor->showTimelineFrame(image);
        });
        connect(&draftPlayer, &ReviewTransport::picture, this, [this](const QImage& image, qint64 at, int rate) {
            if (!playback || sourceMode || !draftPlayer.requested()) return;
            if (loopingRange() || playSelectedRange) at = qMax(at, copilotContext.rangeStartMs);
            playhead = at;
            timeline->setPlayhead(playhead);
            monitor->showTimelineFrame(image);
            setTransportLabel("Pause");
            const auto label = tr("Smooth \u00b7 %1\u00d7%2").arg(image.width()).arg(image.height());
            if (previewTitle->text() != label) previewTitle->setText(label);
            countFrame(-1, at * 1000, 1000000 / rate);
            updateTime();
        });
        connect(&draftPlayer, &ReviewTransport::audioWarning, this, [this](const QString& message) {
            statusBar()->showMessage(message, 6000);
        });
        connect(&draftPlayer, &ReviewTransport::unavailable, this, [this](const QString& message) {
            if (sourceMode || !playback) return;
            statusBar()->showMessage(tr("%1 Preparing a complete preview.").arg(message), 7000);
            requestPreview(true, false, false);
        });
        connect(&draftPlayer, &ReviewTransport::ended, this, [this] {
            if (!playback || sourceMode) return;
            playhead = loopingRange() ? copilotContext.rangeStartMs : previewPlaybackEnd();
            timeline->setPlayhead(playhead);
            if (loopingRange()) requestPreview(true);
            else {
                stopPlayback();
                previewTitle->setText(tr("Timeline preview"));
            }
            updateControls();
        });
        manualRemixDelay.setSingleShot(true);
        connect(&manualRemixDelay, &QTimer::timeout, this, [this] {
            if (manualRenderer.isRunning() || playback || sourceMode || inspector->hasDraft()
                || !warm->isChecked() || exporter.isRunning() || neuralExportActive) return;
            // The range under the playhead is most useful after a sound edit.
            for (auto it = manualPictures.crbegin(); it != manualPictures.crend(); ++it) {
                if (playhead >= it->start && playhead < it->end && it->canRemix(project)) {
                    startManualRange(it->start, it->end, true, false);
                    return;
                }
            }
            if (!manualPictures.isEmpty())
                startManualRange(manualPictures.last().start, manualPictures.last().end, true, false);
        });
        connect(&manualProgressTimer, &QTimer::timeout, this, &Studio::updateManualProgress);
        connect(&manualRenderer, &VideoExport::stageChanged, this, [this](const QString& stage) {
            manualStage = stage;
            updateManualProgress();
        });
        connect(&manualRenderer, &VideoExport::progressChanged, this, [this](int percent) {
            if (!manualPendingValid || !manualCancel->isEnabled()) return;
            manualPercent = qBound(0, percent, 100);
            if (manualPercent > 0) {
                manualProgressBar->setRange(0, 100);
                manualProgressBar->setValue(manualPercent);
            } else {
                manualProgressBar->setRange(0, 0);
            }
            updateManualProgress();
        });
        connect(&manualRenderer, &VideoExport::finished, this, [this](bool success, QString detail) {
            const bool valid = manualPendingValid;
            const bool cancelled = !manualCancel->isEnabled();
            const bool waiting = std::exchange(awaitingManualPlayback, false) && playback && !sourceMode;
            manualPendingValid = false;
            manualProgressTimer.stop();
            if (valid && !success && manualMixOnly && !cancelled) {
                // A valid file stamp alone cannot prove this codec or render
                // layout can be copied. Do not retry a rejected seed on Play.
                manualPictures.removeIf([&](const auto& item) {
                    if (item.start != manualPending.start || item.end != manualPending.end) return false;
                    QFile::remove(item.path);
                    return true;
                });
            }
            if (valid && !success && manualRetry && !cancelled && manualPending.sameInputs(project)) {
                // Rejected caches only trigger a full render on an explicit
                // Shift+B. Never promote a failed background mix to Full FX.
                awaitingManualPlayback = waiting;
                startManualRange(manualPending.start, manualPending.end, false, true);
                return;
            }
            if (valid && success) {
                manualPending.output = PreviewFileStamp::read(QFileInfo(manualPending.path));
                if (manualPending.output.bytes <= 0 || !manualPending.sameInputs(project)) {
                    success = false;
                    detail = "The source or LUT changed during pre-render. Try again.";
                }
            }
            if (valid) {
                manualProgressBar->setRange(0, 100);
                manualProgressBar->setValue(success ? 100 : 0);
                manualProgressBar->setFormat(success ? "100% · Complete" : "Stopped");
                manualProgressText->setText(success
                    ? QString("Pre-render ready · %1 · cached range marked green").arg(timeText(manualElapsed.elapsed()))
                    : QString("Pre-render stopped: %1").arg(detail));
                manualCancel->setText("Dismiss");
                manualCancel->setEnabled(true);
            }
            if (!success || !valid) {
                QFile::remove(manualPending.path);
                if (valid) {
                    statusBar()->showMessage(detail, 8000);
                    if (waiting && manualMixOnly && !cancelled) {
                        requestPreview(true);
                    } else if (waiting) {
                        stopPlayback();
                        updateControls();
                    }
                }
                return;
            }
            if (manualMixOnly) ++manualRemixes;
            manualPictures.removeIf([&](const auto& item) {
                if (item.start != manualPending.start || item.end != manualPending.end) return false;
                QFile::remove(item.path);
                return true;
            });
            manualPreviews.append(manualPending);
            while (manualPreviews.size() + manualPictures.size() > 4) {
                if (!manualPictures.isEmpty()) {
                    QFile::remove(manualPictures.takeFirst().path);
                    continue;
                }
                const auto old = manualPreviews.takeFirst();
                if (monitor->transport()->source().toLocalFile() == old.path) monitor->clear();
                QFile::remove(old.path);
            }
            updateManualPreviewMarkers();
            statusBar()->showMessage("Pre-render ready · green range on timeline", 8000);
            if (!sourceMode && playhead >= manualPending.start && playhead < manualPending.end
                && (!playback || waiting))
                requestPreview(playback);
            if (manualMixOnly && !manualPictures.isEmpty() && warm->isChecked())
                manualRemixDelay.start(450);
        });
        scrub.setSingleShot(true);
        scrub.setInterval(0);
        connect(&scrub, &QTimer::timeout, this, [this] {
            if (!playback && !sourceMode)
                requestPreview(false);
        });
        connect(&paused, &PausedTimeline::picture, this, [this](const QImage& image, qint64 position, bool refining) {
            if (sourceMode || playback || playhead != position) return;
            // Don't regress a composited memory frame to a bare decoder
            // frame on the way to the final still.
            if (draftVisible && refining) return;
            draftVisible = false;
            monitor->showTimelineFrame(image);
            const auto caption = paused.sharpening() ? tr("Seek preview") : refining ? tr("Draft · refining FX") :
                inspector->hasDraft() ? tr("Clip preview") : tr("Timeline");
            previewTitle->setText(QString("%1×%2 · %3").arg(image.width()).arg(image.height()).arg(caption));
            previewTitle->setToolTip(paused.sharpening() ? tr("Showing the indexed frame while the original decodes.") : refining
                ? tr("At the playhead. Applying the complete effects stack to this frame.")
                : tr("Timeline picture at %1. The export uses your project settings.").arg(timeText(position)));
            const bool dragging = dragInFlight || slider->isSliderDown() || timeline->draggingPlayhead();
            receivedDragSample();
            if (!dragging && !refining && warm->isChecked() && !inspector->hasDraft() && !manualPendingValid
                && !loopingRange() && !playSelectedRange && manualPreviews.isEmpty()
                && !exporter.isRunning() && !neuralExportActive && !LiveTimeline::supports(project))
                requestPreview(true, true);
        });
        connect(&paused, &PausedTimeline::unavailable, this, [this](const QString& error) {
            if (sourceMode || playback) return;
            receivedDragSample();
            previewTitle->setText("Frame unavailable");
            monitor->showTimelineFrame({});
            statusBar()->showMessage(error, 8000);
        });
        previewResize.setSingleShot(true);
        previewResize.setInterval(180);
        connect(monitor, &PreviewMonitor::monitorResized, this, [this] {
            if ((pausedQuality == -3 ? previewSettings.longEdge : pausedQuality) == -1)
                previewResize.start();
        });
        connect(&previewResize, &QTimer::timeout, this, [this] {
            if (!playback && !sourceMode && (pausedQuality == -3 ? previewSettings.longEdge : pausedQuality) == -1)
                requestPreview(false);
        });
        smoothShortcut = new QPushButton(tr("Switch to Smooth"));
        smoothShortcut->setObjectName("smoothPlaybackShortcut");
        smoothShortcut->setToolTip(smoothHint());
        statusBar()->addPermanentWidget(smoothShortcut);
        smoothShortcut->hide();
        connect(smoothShortcut, &QPushButton::clicked, this, [this] {
            if (!sourceMode && playback)
                playbackQuality->setCurrentIndex(playbackQuality->findData(PreviewSettings::smoothChoice));
        });
        slowPlayback.setSingleShot(true);
        connect(&slowPlayback, &QTimer::timeout, this, [this] {
            if (!sourceMode && playback && !timelineTransport && !awaitingManualPlayback
                && previewSettings.longEdge != PreviewSettings::smoothChoice) {
                smoothShortcut->show();
                statusBar()->showMessage(tr("Preparing effects. Smooth uses a faster playback draft."), 4500);
            }
        });
        connect(&preview, &SequencePreview::rendering, this, [this] {
            if (sourceMode || !playback) return;
            if (previewSettings.longEdge != PreviewSettings::smoothChoice)
                slowPlayback.start(1400);
            previewTitle->setText(previewSettings.singleMovie(previewPlaybackEnd())
                ? tr("Preparing continuous preview…") : tr("Buffering timeline preview…"));
        });
        connect(&preview, &SequencePreview::renderProgress, this, [this](int percent) {
            if (!sourceMode && playback)
                previewTitle->setText((previewSettings.singleMovie(previewPlaybackEnd())
                    ? tr("Preparing continuous preview (%1%)") : tr("Buffering timeline preview (%1%)")).arg(percent));
        });
        connect(&preview, &SequencePreview::unavailable, this, [this](const QString& reason) {
            clearPlaybackShortcut();
            playback = false;
            previewTitle->setText("Timeline preview unavailable");
            statusBar()->showMessage(reason, 10000);
            updateControls();
        });
        connect(&preview, &SequencePreview::ready, this,
            [this](const QString& path, qint64 start, qint64 duration, qint64 position, bool playing) {
                if (sourceMode || (playing && !playback))
                    return;
                clearPlaybackShortcut();
                proxyStart = start;
                proxyDuration = duration;
                proxyRate = effectivePreviewSettings.maxFps > 0
                    ? qMin(project.canvas.fps, effectivePreviewSettings.maxFps) : project.canvas.fps;
                previewTitle->setText(playing ? "Buffering timeline preview…" : "Timeline preview");
                timelineTransport = true;
                monitor->setPlaybackLimit(0);
                monitor->load(path, movieOffset(position), 1, 1, ClipLook::Normal, playing);
                updateControls();
            });
        auto* player = monitor->transport();
        connect(monitor, &PreviewMonitor::cueReady, this, &Studio::updateControls);
        connect(player, &QMediaPlayer::durationChanged, this, &Studio::updateControls);
        connect(player, &QMediaPlayer::seekableChanged, this, &Studio::updateControls);
        connect(player, &QMediaPlayer::hasAudioChanged, this, &Studio::updateControls);
        connect(player, &QMediaPlayer::hasVideoChanged, this, &Studio::updateControls);
        connect(player, &QMediaPlayer::playbackStateChanged, this, [this, player] {
            if (!sourceMode && player->isPlaying())
                previewTitle->setText(isManualPreviewSource() ? tr("Pre-rendered timeline preview") :
                    previewSettings.longEdge == PreviewSettings::smoothChoice && timelineTransport
                        && !directSizes.contains(player->source().toLocalFile())
                    ? tr("Smooth · draft playback") : tr("Timeline preview"));
            updateControls();
        });
        connect(player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString& error) {
            if (!sourceMode && !timelineTransport) return;
            if (!sourceMode)
                playback = false;
            statusBar()->showMessage(error, 8000);
            updateControls();
        });
        connect(player, &QMediaPlayer::positionChanged, this, [this](qint64 position) {
            if (!sourceMode && playback && timelineTransport && !monitor->showingLive()
                && !monitor->isLoading() && monitor->transport()->isPlaying()) {
                const auto limit = previewPlaybackEnd();
                playhead = qMin(limit, proxyStart + qMin(position, proxyDuration));
                timeline->setPlayhead(playhead);
                // A cached movie may extend beyond the selected playback range.
                // Stop (or wrap) at the actual selected end rather than EOF.
                if (playhead >= limit) {
                    timelineTransport = false;
                    QTimer::singleShot(0, this, [this] {
                        if (sourceMode || !playback || timelineTransport || playhead < previewPlaybackEnd()) return;
                        monitor->pause();
                        if (loopingRange()) {
                            playhead = copilotContext.rangeStartMs;
                            timeline->setPlayhead(playhead);
                            requestPreview(true);
                        } else {
                            stopPlayback();
                            previewTitle->setText("Timeline preview paused");
                        }
                        updateControls();
                    });
                }
            }
            updateTime();
        });
        connect(player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus state) {
            updateControls();
            if (state != QMediaPlayer::EndOfMedia || sourceMode || !playback || !timelineTransport || monitor->isLoading())
                return;
            QTimer::singleShot(0, this, [this] {
                if (sourceMode || !playback || !timelineTransport || monitor->transport()->mediaStatus() != QMediaPlayer::EndOfMedia)
                    return;
                const auto limit = previewPlaybackEnd();
                playhead = qMin(limit, proxyStart + proxyDuration);
                if (playhead >= limit && loopingRange())
                    playhead = copilotContext.rangeStartMs;
                timeline->setPlayhead(playhead);
                if (playhead < limit)
                    requestPreview(true);
                else
                    playback = false;
                updateControls();
            });
        });
    }

    void updateExportProgress()
    {
        if (!exportElapsed.isValid() || !exportDialog) return;
        const auto elapsed = exportElapsed.elapsed();
        const auto eta = exportPercent >= 3 && exportPercent < 100
            ? timeText(elapsed * (100 - exportPercent) / exportPercent) : QString("estimating…");
        const auto label = QString("%1 · %2% · ETA %3 · elapsed %4")
            .arg(exportStage).arg(exportPercent).arg(eta, timeText(elapsed));
        statusBar()->showMessage(label);
        progress->setFormat(QString("%p% · ETA %1").arg(eta));
        exportDialog->setLabelText(label);
        if (auto* bar = exportDialog->findChild<QProgressBar*>())
            bar->setFormat(QString("%p% · ETA %1").arg(eta));
        exportDialog->setValue(exportPercent);
    }

    bool updateCanProceed()
    {
        QString reason;
        if (QApplication::activeModalWidget())
            reason = tr("Finish the open dialog first.");
        else if (exporter.isRunning() || neuralExportActive || manualRenderer.isRunning()
                 || (qualityLab && (qualityLab->busy() || !qualityLab->isEnabled())))
            reason = tr("Finish or cancel the export, pre-render or Quality Lab task first.");
        else if ((fightStudio && fightStudio->rendering()) || (motionStudio && motionStudio->busy())
                 || !mmdJob.isEmpty() || !montageJob.isEmpty())
            reason = tr("Finish or cancel the active studio job first.");
        else if (tracking.isRunning() || assetTransfer || director->busy() || musicJob || lyricsJob || referenceJob)
            reason = tr("Finish or cancel the active analysis or transfer first.");
        if (reason.isEmpty()) return true;
        statusBar()->showMessage(tr("%1 Retry with Help > Check for updates.").arg(reason), 10000);
        return false;
    }

    bool confirmUpdateInstall(const std::function<bool()>& launch)
    {
        if (confirmingUpdate || !updateCanProceed()) return false;
        const QScopedValueRollback<bool> guard(confirmingUpdate, true);
        // Modal event loops can start work between prompts. Never hand off
        // to Setup until every editor has consented and the last check passes.
        if (QMessageBox::question(this, tr("Install update"), tr("Install the verified update and close Cazy AI?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes
            || !updateCanProceed() || !confirmDiscard() || !updateCanProceed()
            || (fightStudio && !fightStudio->closeForExit(false)) || !updateCanProceed() || !launch())
            return false;
        releaseRecovery();
        if (fightStudio) fightStudio->finishUpdateExit();
        return true;
    }

    void wireJobs()
    {
        progress = new QProgressBar;
        progress->setRange(0, 100);
        progress->setFixedWidth(240);
        progress->hide();
        cancelExport = new QPushButton("Cancel export");
        cancelExport->hide();
        statusBar()->addPermanentWidget(progress);
        statusBar()->addPermanentWidget(cancelExport);
        connect(cancelExport, &QPushButton::clicked, &exporter, &VideoExport::cancel);
        connect(&exporter, &VideoExport::progressChanged, progress, &QProgressBar::setValue);
        connect(&exportProgressTimer, &QTimer::timeout, this, &Studio::updateExportProgress);
        connect(&exporter, &VideoExport::stageChanged, this, [this](const QString& stage) {
            exportStage = stage;
            updateExportProgress();
        });
        connect(&exporter, &VideoExport::progressChanged, this, [this](int percent) {
            exportPercent = qBound(0, percent, 100);
            updateExportProgress();
        });
        connect(&exporter, &VideoExport::finished, this, [this](bool success, const QString& detail) {
            exportProgressTimer.stop();
            progress->hide();
            cancelExport->hide();
            if (exportDialog) {
                exportDialog->hide();
                exportDialog->deleteLater();
                exportDialog = nullptr;
            }
            updateControls();
            if (!timelineMasterPath.isEmpty()) {
                const auto master = std::exchange(timelineMasterPath, QString{});
                const auto destination = std::exchange(timelineNeuralDestination, QString{});
                if (timelineQualityMode && qualityLab) qualityLab->setEnabled(true);
                if (!success) {
                    QFile::remove(master);
                    statusBar()->showMessage(detail, 8000);
                    if (!detail.contains("cancel", Qt::CaseInsensitive)) QMessageBox::warning(this, "Timeline master failed", detail);
                    return;
                }
                if (timelineQualityMode) {
                    if (!qualityLab) {
                        qualityLab = createQualityLab();
                        qualityLab->setEditorEffectsProvider([this] { return project.studioFx; });
                    }
                    qualityLab->show();
                    qualityLab->loadTimelineMaster(master);
                    qualityLab->raise();
                    return;
                }
                neuralExportActive = true;
                auto* lab = createQualityLab();
                lab->show();
                updateControls();
                lab->renderTimelineMaster(master, destination, timelineNeuralRecipe, [this, lab, master](bool ok, const QString& message) {
                    neuralExportActive = false;
                    QFile::remove(master);
                    statusBar()->showMessage(ok ? "Neural timeline export saved to " + message : message, 10000);
                    updateControls();
                    if (ok) showRenderComplete(this, "Neural timeline export complete", message);
                    else QMessageBox::warning(this, "Neural timeline export failed", message);
                    lab->deleteLater();
                });
                return;
            }
            statusBar()->showMessage(success ? "Export saved to " + detail : detail, 8000);
            if (success)
                showRenderComplete(this, "Export complete", detail);
            else if (!detail.contains("cancel", Qt::CaseInsensitive))
                QMessageBox::warning(this, "Export failed", detail);
        });
        connect(&updater, &Updater::status, this, [this](const QString& text) { statusBar()->showMessage(text); });
        connect(&updater, &Updater::updateAvailable, this, [this](const QString& version) {
            if (QMessageBox::question(this, "Update available", "Download Cazy AI " + version + "?") == QMessageBox::Yes)
                updater.download();
        });
        connect(&updater, &Updater::progress, this, [this](qint64 bytes, qint64 total) {
            if (total > 0)
                statusBar()->showMessage(QString("Downloading update · %1%").arg(100 * bytes / total));
        });
        connect(&updater, &Updater::failed, this, [this](const QString& message, bool interactive) {
            if (interactive)
                QMessageBox::warning(this, "Update", message);
        });
        connect(&updater, &Updater::ready, this, [this] {
            // All close decisions precede launch. Avoid a second Discard
            // dialog (and a possible veto) while Setup is already running.
            if (confirmUpdateInstall([this] { return updater.install(); }))
                QCoreApplication::exit(0);
        });
        inspector->setTrackingAvailable(MotionTracking::isAvailable());
        connect(inspector, &ClipInspector::trackRequested, this, &Studio::trackMotion);
        connect(&tracking, &MotionTracking::finished, this, &Studio::applyMotion);
        connect(&tracking, &MotionTracking::progressChanged, this, [this](int percent) {
            statusBar()->showMessage(QString("Tracking motion · %1%").arg(percent));
        });
    }

    bool placeStudioRender(const QString& path, qint64 duration, int fps, const QJsonArray& beats, QString& error)
    {
        if (inspector->hasDraft()) {
            error = "The 3D render is saved. Apply or revert clip settings, then send it again.";
            return false;
        }
        if (duration <= 0 || duration > EditProject::maxTimelineMs-playhead || !QFileInfo(path).isFile()) {
            error = "Could not place the saved 3D render at the current playhead.";
            return false;
        }
        EditClip clip;
        clip.path = path;
        clip.endMs = clip.sourceDurationMs = duration;
        clip.timelineStartMs = playhead;
        clip.track = qMax(0, targetTrack);
        auto next = project;
        if (!next.media.contains(path)) next.media.append(path);
        next.clips.append(clip);
        if (!beats.isEmpty()) {
            if (fps <= 0 || beats.size()+next.markers.size()>TimelineMarker::limit) {
                error = "There is no room for these markers. Clear Markers to send just the clip.";
                return false;
            }
            const EditFrameGrid grid{project.canvas.fps};
            for (const auto& item : beats) {
                const auto beat=item.toObject();
                const auto when=playhead+qRound64(1000.*beat["frame"].toInt()/fps);
                const auto at=grid.time(grid.index(when));
                const auto index=TimelineMarker::find(next.markers,at);
                if (index<next.markers.size() && next.markers.at(index).at==at) {
                    error="A marker already exists there. Move the playhead or clear Markers to send just the clip.";
                    return false;
                }
                const auto response=beat["response"].toString();
                const auto kind=response=="block"?TimelineMarker::Block:response=="hit"?TimelineMarker::Contact:TimelineMarker::Note;
                const auto label=QString("%1  %2  ·  %3").arg(beat["actor"].toInt()?"B":"A",
                    beat["move"].toString().replace('_',' '),response);
                next.markers.insert(index,TimelineMarker{at,-1,label,kind});
            }
        }
        QByteArray check;
        if (!next.encodeForSave(check,error)) return false;
        commit(fps>0?"Add Fight Studio render":"Add 3D Studio render", std::move(next), int(project.clips.size()));
        queueArchiveAssets({clip});
        return true;
    }

    void addMotionRender(const QString& path, qint64 duration)
    {
        QString reason;
        if (!placeStudioRender(path,duration,0,{},reason)) {
            statusBar()->showMessage(reason,8000);
            return;
        }
        if (sender() == motionStudio && motionStudio) motionStudio->hide();
        raise();
        activateWindow();
    }

    void importMedia()
    {
        const auto paths = pickMediaFiles(this, "Import media", {},
            "Media (*.mp4 *.mov *.mkv *.avi *.m4v *.webm *.wav *.mp3 *.m4a *.aac *.flac *.ogg *.jpg *.jpeg *.png *.bmp *.webp);;Video (*.mp4 *.mov *.mkv *.avi *.m4v *.webm *.ts *.mts *.m2ts *.mpg *.mpeg *.wmv);;Audio (*.mp3 *.wav *.m4a *.aac *.flac *.ogg);;Images (*.jpg *.jpeg *.png *.bmp *.webp);;All files (*)", true);
        addMedia(paths);
    }

    void addMedia(const QStringList& paths)
    {
        if (paths.isEmpty())
            return;
        if (!finishInspectorEdit()) return;
        auto next = project;
        for (const auto& path : paths)
            if (!next.media.contains(path))
                next.media.append(path);
        commit("Import media", std::move(next), selected, multiSelection);
        library->invalidateThumbnails();
        library->clearFilters();
        const QSignalBlocker blocked(library);
        library->setCurrentRow(project.media.indexOf(paths.first()));
        previewSource(paths.first());
    }

    void previewSource(const QString& path)
    {
        stopPlayback();
        monitor->setPlaybackLimit(0);
        previewTitle->setToolTip({});
        sourceMode = true;
        stillSource.clear();
        previewTitle->setText("Source · " + QFileInfo(path).fileName());
        previewedSource = path;
        previewedMedia = resolveCazyAsset(path, cazyStorageConfig());
        const auto media = PreviewFileStamp::read(QFileInfo(previewedMedia));
        library->validateThumbnail(path, media);
        auto* player = monitor->transport();
        if (player->source().toLocalFile() == previewedMedia
            && (previewedFile != media || player->error() != QMediaPlayer::NoError))
            monitor->clear();
        previewedFile = media;
        previewedOriginal.reset();
        if (path != previewedMedia) previewedOriginal = PreviewFileStamp::read(QFileInfo(path));
        if (isStillImage(path)) {
            QImageReader reader(previewedMedia);
            reader.setAutoTransform(true);
            const auto size = reader.size();
            if (qMax(size.width(), size.height()) > 1280)
                reader.setScaledSize(size.scaled(1280, 1280, Qt::KeepAspectRatio));
            auto frame = reader.read();
            if (frame.isNull()) {
                monitor->clear();
                statusBar()->showMessage("Could not open the image: " + reader.errorString(), 8000);
            } else {
                stillSource = path;
                monitor->showStill(std::move(frame));
            }
        } else {
            monitor->load(previewedMedia, 0, 1, 1, ClipLook::Normal, false);
        }
        updateControls();
    }

    void appendClip()
    {
        if (!finishInspectorEdit()) return;
        if (!append->isEnabled() || !library->currentItem() || library->currentItem()->isHidden())
            return;
        const auto* player = monitor->transport();
        EditClip clip;
        clip.path = library->currentItem()->data(Qt::UserRole).toString();
        const bool still = clip.path == stillSource;
        clip.endMs = still ? 5000 : player->duration();
        clip.sourceDurationMs = still ? 0 : clip.endMs;
        clip.track = still ? qMax(0, targetTrack)
            : player->hasVideo() && targetTrack >= 0 ? targetTrack : qMin(-1, targetTrack);
        clip.timelineStartMs = playhead;
        if (clip.timelineEndMs() > EditProject::maxTimelineMs)
            return;
        if (project.canvas.mode == CanvasMode::Blurred || project.templateStyle.value("frame_all_modes").toBool())
            applyTemplateFraming(clip, project.templateStyle);
        auto next = project;
        next.clips.append(clip);
        if (!still && clip.track >= 0 && player->hasAudio()
            && detachGameplayAudio(next, int(project.clips.size())) < 0)
            statusBar()->showMessage("No audio track is available. Gameplay audio remains in the video event.", 6000);
        if (const auto title = templateTitleFor(next, clip))
            next.clips.append(*title);
        commit("Add clip", std::move(next), int(project.clips.size()));
        queueArchiveAssets({clip});
    }

    void addTitle()
    {
        if (!finishInspectorEdit()) return;
        bool accepted = false;
        const auto text = QInputDialog::getMultiLineText(this, "Add title", "Title text", {}, &accepted).trimmed();
        if (!accepted || text.isEmpty() || text.size() > 4096 || playhead + 3000 > EditProject::maxTimelineMs)
            return;
        EditClip clip;
        clip.title = text;
        clip.endMs = 3000;
        clip.timelineStartMs = playhead;
        clip.track = targetTrack <= 0 && project.videoTracks > 1 ? 1 : qMax(0, targetTrack);
        auto style = project.templateStyle;
        style.remove("caption");
        applyTemplateCaption(clip, project.canvas, style);
        auto next = project;
        next.clips.append(clip);
        commit("Add title", std::move(next), int(project.clips.size()));
    }

    void addTransition()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection() || project.clips.at(selected).track < 0 || precedingClip(project, selected) < 0) {
            statusBar()->showMessage("Select the second of two clips on the same video track.", 5500);
            return;
        }
        if (maximumTransition(project, selected) < 100 && !intactTransition(project, selected)) {
            statusBar()->showMessage("Both clips need at least 0.2 seconds for a transition.", 5000);
            return;
        }

        stopPlayback();
        const auto original = project;
        const auto current = selected;
        const auto favorites = persistent ? QSettings().value("browser/favoriteTransitions").toStringList() : QStringList{};
        TransitionDialog editor(original, current, favorites, this);
        if (editor.exec() != QDialog::Accepted) return;
        if (project != original || current != selected || inspector->hasDraft()) {
            statusBar()->showMessage("The timeline changed. Reopen the transition editor.", 6000);
            return;
        }
        const auto& next = editor.editedProject();
        const auto target = editor.resultIndex();
        const auto start = next.clips.at(target).timelineStartMs;
        commit(editor.straightCut() ? "Remove transition" : "Edit transition", next, target);
        seek(start);
    }
    void deleteTimelineTrack(int track)
    {
        if (!finishInspectorEdit()) return;
        if (!project.containsTrack(track) || (track < 0 ? project.audioTracks : project.videoTracks) <= 1)
            return;
        const auto occupants = std::count_if(project.clips.cbegin(), project.clips.cend(),
            [track](const EditClip& clip) { return clip.track == track; });
        if (occupants && QMessageBox::question(this, "Delete track",
                QString("Delete this track and its %1 clip(s)? You can undo this edit.").arg(occupants),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
            return;

        auto next = project;
        const auto shift = [track](int value) {
            if (track >= 0 && value > track) return value - 1;
            if (track < 0 && value < track) return value + 1;
            return value;
        };
        QList<EditClip> remaining;
        QSet<int> remainingSelection;
        int focus = -1;
        for (int i = 0; i < next.clips.size(); ++i) {
            auto clip = next.clips.at(i);
            if (clip.track == track) continue;
            clip.track = shift(clip.track);
            if (i == selected) focus = int(remaining.size());
            if (multiSelection.contains(i)) remainingSelection.insert(int(remaining.size()));
            remaining.append(std::move(clip));
        }
        next.clips = std::move(remaining);
        const auto moveTrackSettings = [&shift, track](auto& settings) {
            const auto previous = std::exchange(settings, {});
            for (auto it = previous.cbegin(); it != previous.cend(); ++it)
                if (it.key() != track) settings.insert(shift(it.key()), it.value());
        };
        moveTrackSettings(next.trackVolumes);
        moveTrackSettings(next.mutedTrackGains);
        moveTrackSettings(next.trackAudioEffects);
        if (track < 0) --next.audioTracks;
        else --next.videoTracks;
        targetTrack = targetTrack == track ? (track < 0 ? qMax(track, -next.audioTracks) : qMin(track, next.videoTracks - 1))
            : shift(targetTrack);
        commit("Delete track", std::move(next), focus, remainingSelection);
    }

    void changeTracks(bool video, int adjustment)
    {
        auto next = project;
        auto& count = video ? next.videoTracks : next.audioTracks;
        if (count + adjustment < 1 || count + adjustment > EditProject::maxTracks)
            return;
        if (adjustment < 0) {
            const int outermost = video ? count - 1 : -count;
            for (const auto& clip : next.clips) {
                if (clip.track == outermost) {
                    statusBar()->showMessage("Move or remove the clips on the outermost track first.", 5000);
                    return;
                }
            }
            next.trackVolumes.remove(outermost);
            next.mutedTrackGains.remove(outermost);
            next.trackAudioEffects.remove(outermost);
        }
        count += adjustment;
        commit(adjustment > 0 ? "Add track" : "Remove track", std::move(next), selected);
    }

    QList<int> linkedEvents(int index) const
    {
        return linkedClipGroup(project, index);
    }

    void placeClip(int index, int track, qint64 position)
    {
        if (!finishInspectorEdit()) return;
        if (index < 0 || index >= project.clips.size() || !project.containsTrack(track))
            return;
        auto next = project;
        if (multiSelection.size() > 1 && multiSelection.contains(index)) {
            const auto delta = position - next.clips.at(index).timelineStartMs;
            const auto trackDelta = track - next.clips.at(index).track;
            const bool movingVideo = next.clips.at(index).track >= 0;
            for (const int item : selectedClipIndices()) {
                auto& clip = next.clips[item];
                const auto destinationTrack = (clip.track >= 0) == movingVideo
                    ? clip.track + trackDelta : clip.track;
                const auto destinationTime = clip.timelineStartMs + delta;
                if (!project.containsTrack(destinationTrack) || destinationTime < 0
                    || destinationTime > EditProject::maxTimelineMs - clip.durationMs()
                    || (destinationTrack < 0) != (clip.track < 0)) {
                    statusBar()->showMessage("Keep grouped video and audio on matching tracks and within the timeline.", 5000);
                    return;
                }
                clip.timelineStartMs = destinationTime;
                clip.track = destinationTrack;
            }
            commit("Move selected clips", std::move(next), index, multiSelection, position);
            return;
        }
        auto& clip = next.clips[index];
        if (!clip.audioLink.isEmpty() && (track < 0) != (clip.track < 0)) {
            statusBar()->showMessage("Relink audio before moving a linked clip to a different track type.", 5000);
            return;
        }
        if ((clip.isTitle() && track < 0) || position < 0 || position > EditProject::maxTimelineMs - clip.durationMs())
            return;
        const auto delta = position - clip.timelineStartMs;
        for (int item : linkedEvents(index)) {
            auto& event = next.clips[item];
            const auto destination = event.timelineStartMs + delta;
            if (destination < 0 || destination > EditProject::maxTimelineMs - event.durationMs())
                return;
            event.timelineStartMs = destination;
        }
        clip.track = track;
        commit("Move clip", std::move(next), index, {}, position);
    }

    void changeClipSpeed(int index, double speed)
    {
        if (!finishInspectorEdit()) return;
        applyClipSpeed(index, speed, -1, -1);
    }

    void applyClipSpeed(int index, double speed, int interpolation, int shutter,
                        FollowMode follow = FollowMode::KeepPositions)
    {
        if (index < 0 || index >= project.clips.size()) return;
        const auto& current = project.clips.at(index);
        if (!current.velocity.isEmpty()) {
            statusBar()->showMessage("Change this clip in the speed ramp editor.", 5000);
            return;
        }
        auto next = project;
        QString error;
        if (!retimeClip(next, index, speed, {}, current.timelineStartMs, follow, error)) {
            statusBar()->showMessage(error, 7000);
            return;
        }
        for (int item : linkedEvents(index)) {
            auto& clip = next.clips[item];
            if (clip.track < 0 || isStillImage(clip.path)) continue;
            if (interpolation >= 0) {
                clip.motionInterpolation = interpolation != 0;
                clip.rifeInterpolation = interpolation == 2;
            }
            if (shutter >= 0) clip.velocityShutter = shutter;
        }
        if (next != project)
            commitRetiming(QString("Change speed to %1%").arg(qRound(speed * 100)), std::move(next), index);
    }

    void commitRetiming(const QString& title, EditProject next, int index)
    {
        const auto& clip = project.clips.at(index);
        std::optional<qint64> head;
        if (!sourceMode && playhead >= clip.timelineStartMs && playhead < clip.timelineEndMs()) {
            const auto source = clip.sourceForLocalTime(playhead - clip.timelineStartMs);
            const auto& updated = next.clips.at(index);
            head = updated.timelineStartMs + qBound<qint64>(0, qRound64(updated.localTimeForSource(source)), updated.durationMs() - 1);
        }
        commit(title, std::move(next), index, multiSelection.contains(index) ? multiSelection : QSet<int>{}, head);
    }

    void trimSelection(int index, qint64 sourceIn, qint64 sourceOut, qint64 position)
    {
        if (!finishInspectorEdit()) return;
        if (index < 0 || index >= project.clips.size() || sourceIn < 0 || sourceOut <= sourceIn
            || sourceOut > EditProject::maxMediaMs || position < 0)
            return;
        auto next = project;
        auto& clip = next.clips[index];
        if ((clip.sourceDurationMs && sourceOut > clip.sourceDurationMs)
            || position > EditProject::maxTimelineMs - qRound64(clip.sourceSpan(sourceIn, sourceOut)))
            return;
        for (const auto item : linkedEvents(index)) {
            auto& member = next.clips[item];
            if (!member.visibleTrim(sourceIn, sourceOut, position, project.canvas.fps)
                || (member.sourceDurationMs && sourceOut > member.sourceDurationMs)) {
                statusBar()->showMessage(tr("Leave at least one project frame within the linked sources."), 5000);
                return;
            }
            trimClip(member, sourceIn, sourceOut, position);
        }
        commit("Trim clip", std::move(next), index, {}, position);
    }

    void editTitleTypography()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection() || !project.clips.at(selected).isTitle()) {
            statusBar()->showMessage("Select a title or lyric word on the timeline.", 5000);
            return;
        }
        const auto openedProject = project;
        const int index = selected;
        TitleEditorDialog dialog(openedProject, index, playhead, this);
        if (dialog.exec() != QDialog::Accepted) return;
        if (project != openedProject || inspector->hasDraft()) {
            statusBar()->showMessage("The timeline changed. Reopen the title editor to keep both edits.", 6500);
            return;
        }
        if (dialog.editedProject() != project)
            commit("Edit title generator", dialog.editedProject(), index);
    }

    void launchStudioTools(const QString& mode)
    {
        auto python = QStandardPaths::findExecutable("pythonw");
        if (python.isEmpty()) python = QStandardPaths::findExecutable("python");
        const auto root = QDir(cazyCacheDirectory()).filePath("StudioTools-0.4.29");
        if (python.isEmpty() || !QDir().mkpath(root) || !VideoExport::isAvailable()) {
            QMessageBox::warning(this, "Studio tools", "A local Python runtime and writable cache are required.");
            return;
        }
        for (const auto* name : {"engine.py", "quality_engine.py", "install_ai_addons.py", "studio_tools.py",
                "studio_tools_launcher.py", "quality_ui.py", "quality_compat.py", "version.py"}) {
            QFile input(QString(":/quality-lab/") + name);
            if (!input.open(QIODevice::ReadOnly)) {
                QMessageBox::warning(this, "Studio tools", "Bundled Studio tools are incomplete.");
                return;
            }
            const auto bytes = input.readAll();
            const auto path = QDir(root).filePath(name);
            QFile previous(path);
            if (previous.open(QIODevice::ReadOnly) && previous.readAll() == bytes) continue;
            previous.close();
            QSaveFile output(path);
            if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
                QMessageBox::warning(this, "Studio tools", "Could not prepare the Studio tools runtime.");
                return;
            }
        }
        QString source;
        if (hasSelection() && project.clips.at(selected).track >= 0 && !project.clips.at(selected).isTitle())
            source = resolveCazyAsset(project.clips.at(selected).path, cazyStorageConfig());
        const auto state = QDir(cazyCacheDirectory()).filePath("StudioToolsState");
        if (!QProcess::startDetached(python, {"-B", QDir(root).filePath("studio_tools_launcher.py"), "--mode", mode,
                "--ffmpeg", VideoExport::ffmpegExecutable(), "--ffprobe", VideoExport::ffprobeExecutable(),
                "--primary", cazyStorageConfig().primary, "--state", state, "--source", source}, root)) {
            QMessageBox::warning(this, "Studio tools", "Could not launch the original Studio utilities.");
        }
    }

    void naturalSlowMotion()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection() || project.clips.at(selected).track < 0 || project.clips.at(selected).isTitle()
            || isStillImage(project.clips.at(selected).path)) return;
        const auto clip = project.clips.at(selected);
        const auto source = readSourceFormat({clip.path}, cazyStorageConfig());
        if (source.fps <= project.canvas.fps) {
            statusBar()->showMessage("Natural slow motion requires a source FPS higher than the project FPS.", 6000);
            return;
        }
        const auto speed = project.canvas.fps / source.fps;
        if (speed < .10) {
            statusBar()->showMessage("Source FPS exceeds the supported slow-motion range.", 6000);
            return;
        }
        applyClipSpeed(selected, speed, 0, -1);
    }

    void editFrameInterpolation()
    {
        // A mixed selection can have a title as focus. The operation targets
        // eligible videos in the selection, independent of the inspector tab.
        if (!finishInspectorEdit()) return;
        const auto targets = selectedClipIndices();
        if (targets.isEmpty()) {
            statusBar()->showMessage("Select one or more videos to change frame interpolation.", 5000);
            return;
        }
        stopPlayback();
        const auto before = project;
        const auto group = multiSelection;
        const int focus = selected;
        FrameInterpolationDialog dialog(before, targets, this);
        if (dialog.exec() != QDialog::Accepted) return;
        if (project != before || selected != focus || multiSelection != group || inspector->hasDraft()) {
            statusBar()->showMessage("The selection changed. Reopen frame interpolation to keep both edits.", 6500);
            return;
        }
        auto next = dialog.resultProject();
        if (next != before) commit("Change frame interpolation", std::move(next), focus, group);
    }

    void editSimpleSpeed()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection() || project.clips.at(selected).isTitle()) {
            statusBar()->showMessage("Select a media clip to change its speed.", 5000);
            return;
        }
        if (!inspector->canEditSpeedRamp()) {
            statusBar()->showMessage("Apply your pending inspector changes before editing speed.", 6000);
            return;
        }
        const int index = selected;
        const auto clip = project.clips.at(index);
        if (!clip.velocity.isEmpty()) {
            editVelocityCurve();
            return;
        }
        const auto before = project;
        const auto group = multiSelection;
        QDialog dialog(this);
        dialog.setWindowTitle("Speed / Smooth slow motion");
        auto* form = new QFormLayout(&dialog);
        auto* speed = new EditorNumberField<QSpinBox>(&dialog);
        speed->setObjectName("simpleSpeedPercent");
        speed->setRange(10, 400);
        speed->setSuffix("%");
        speed->setValue(qRound(clip.speed * 100));
        auto* rate = new QSlider(Qt::Horizontal, &dialog);
        rate->setRange(10, 400);
        rate->setValue(speed->value());
        connect(speed, &QSpinBox::valueChanged, rate, &QSlider::setValue);
        connect(rate, &QSlider::valueChanged, speed, &QSpinBox::setValue);
        form->addRow("Playback speed", speed);
        form->addRow(rate);
        auto* presets = new QHBoxLayout;
        for (const int percent : {10, 20, 25, 50, 75, 100, 200}) {
            auto* button = new QPushButton(QString("%1%").arg(percent), &dialog);
            connect(button, &QPushButton::clicked, speed, [speed, percent] { speed->setValue(percent); });
            presets->addWidget(button);
        }
        form->addRow(presets);
        auto* duration = new QLabel(&dialog);
        const auto refreshDuration = [=](int percent) {
            duration->setText(QString("%1 seconds · %2x").arg((clip.endMs - clip.startMs) / (10.0 * percent), 0, 'f', 2)
                .arg(percent / 100., 0, 'f', 2));
        };
        connect(speed, &QSpinBox::valueChanged, &dialog, refreshDuration);
        refreshDuration(speed->value());
        form->addRow("New duration", duration);
        int videoIndex = -1;
        for (int item : linkedEvents(index))
            if (project.clips.at(item).track >= 0 && !isStillImage(project.clips.at(item).path)) videoIndex = item;
        auto* interpolation = new QComboBox(&dialog);
        interpolation->setObjectName("speedInterpolation");
        const bool rifeReady = videoIndex >= 0 && !studioRifeExecutable().isEmpty() && !studioMotionPython().isEmpty();
        interpolation->addItems({"Native / Duplicate", "Optical flow", rifeReady ? "RIFE AI · GPU" : "RIFE AI · Setup needed"});
        interpolation->setCurrentIndex(videoIndex >= 0 && project.clips.at(videoIndex).motionInterpolation
            ? (project.clips.at(videoIndex).rifeInterpolation ? 2 : 1) : 0);
        interpolation->setEnabled(videoIndex >= 0);
        form->addRow("Frame interpolation", interpolation);
        auto* setupHint = new QLabel("Install RIFE v4.6 in Quality Lab and the Vector Motion runtime, or choose Optical flow.", &dialog);
        setupHint->setWordWrap(true);
        form->addRow(setupHint);
        auto* rippleAfter = new QCheckBox("Ripple following clips and their linked audio", &dialog);
        rippleAfter->setObjectName("simpleRipple");
        form->addRow(rippleAfter);
        auto* shutter = new EditorNumberField<QSpinBox>(&dialog);
        shutter->setObjectName("simpleShutter");
        shutter->setRange(0, 360);
        shutter->setSpecialValueText("Off");
        shutter->setSuffix("°");
        shutter->setValue(videoIndex >= 0 ? project.clips.at(videoIndex).velocityShutter : 0);
        shutter->setEnabled(videoIndex >= 0);
        form->addRow("Vector motion blur", shutter);
        if (videoIndex >= 0) {
            auto* silky = new QPushButton("Silky slow motion · 25% + optical flow + 180°", &dialog);
            connect(silky, &QPushButton::clicked, &dialog, [=] {
                speed->setValue(25);
                interpolation->setCurrentIndex(1);
                shutter->setValue(180);
            });
            form->addRow(silky);
        }
        bool resetSpeed = false;
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        EditorDefaults::add(buttons, [&] {
            resetSpeed = true;
            speed->setValue(100);
            interpolation->setCurrentIndex(0);
            shutter->setValue(0);
            rippleAfter->setChecked(false);
        });
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        const bool existingRife = videoIndex >= 0 && before.clips.at(videoIndex).rifeInterpolation;
        const auto checkMethod = [=] {
            const bool unavailable = interpolation->currentIndex() == 2 && !rifeReady;
            setupHint->setVisible(unavailable);
            buttons->button(QDialogButtonBox::Ok)->setEnabled(!unavailable || existingRife);
        };
        connect(interpolation, &QComboBox::currentIndexChanged, &dialog, checkMethod);
        checkMethod();
        auto* ramp = buttons->addButton("Speed ramp…", QDialogButtonBox::ActionRole);
        ramp->setObjectName("openAdvancedSpeed");
        ramp->setToolTip("Carry these settings into the speed curve without applying them yet.");
        connect(ramp, &QPushButton::clicked, &dialog, [&dialog] { dialog.done(2); });
        const auto choice = dialog.exec();
        if (choice != QDialog::Rejected && (project != before || selected != index
            || multiSelection != group || inspector->hasDraft())) {
            statusBar()->showMessage("The timeline changed. Reopen the speed editor to keep both edits.", 6500);
            return;
        }
        const double pending = !resetSpeed && speed->value() == qRound(clip.speed * 100) ? clip.speed : speed->value() / 100.;
        if (choice == 2)
            editVelocityCurveFrom(SpeedDraft{pending, interpolation->currentIndex(), shutter->value(), rippleAfter->isChecked()});
        else if (choice == QDialog::Accepted)
            applyClipSpeed(index, pending,
                interpolation->currentIndex(), shutter->value(),
                rippleAfter->isChecked() ? FollowMode::RippleTrack : FollowMode::KeepPositions);
    }

    void editVelocityCurve()
    {
        editVelocityCurveFrom(std::nullopt);
    }

    void editVelocityCurveFrom(std::optional<SpeedDraft> draft)
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection() || project.clips.at(selected).isTitle() || isStillImage(project.clips.at(selected).path)) {
            statusBar()->showMessage("Select a video or audio clip to edit its speed ramp.", 5000);
            return;
        }
        if (!inspector->canEditSpeedRamp()) {
            statusBar()->showMessage("Apply your pending inspector changes before editing the speed ramp.", 6000);
            return;
        }
        stopPlayback();
        const auto before = project;
        const auto index = selected;
        const auto group = multiSelection;
        SpeedRampDialog dialog(before, index, sourceMode ? -1 : playhead, true, this, draft);
        if (dialog.exec() != QDialog::Accepted) return;
        if (project != before || index != selected || multiSelection != group || inspector->hasDraft()) {
            statusBar()->showMessage("The project changed. Reopen the speed editor to keep both edits.", 6500);
            return;
        }
        auto next = dialog.resultProject();
        if (next == project) return;
        commitRetiming("Change speed ramp", std::move(next), index);
    }

    void splitSelection() { splitAtPlayhead(false); }
    void splitAtPlayhead(bool allTracks)
    {
        if (!finishInspectorEdit()) return;
        auto next = project;
        QList<int> candidates;
        if (allTracks) {
            for (int i = 0; i < project.clips.size(); ++i) candidates.append(i);
        } else if (!multiSelection.isEmpty()) {
            candidates = multiSelection.values();
        } else if (hasSelection()) candidates = {selected};
        QSet<int> right;
        const auto focus = splitTimelineSelection(next, candidates, playhead, selected, targetTrack, right);
        if (focus < 0) {
            statusBar()->showMessage(allTracks || candidates.isEmpty()
                ? "Place the playhead inside a clip with room on both sides."
                : "Move inside a selected clip or use Split all tracks at playhead.", 5000);
            return;
        }
        commit(allTracks ? "Split all tracks" : "Split clips", std::move(next), focus, right);
    }

    void duplicateSelection()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection()) return;
        auto next = project;
        QSet<int> inserted;
        QString error;
        if (!duplicateTimelineGroup(next, selectedClipIndices(), inserted, error)) {
            statusBar()->showMessage(error, 6000);
            return;
        }
        const auto first = *std::min_element(inserted.cbegin(), inserted.cend());
        commit(inserted.size() > 1 ? "Duplicate clips" : "Duplicate clip", std::move(next), first, inserted);
    }
    void deleteSelection()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection())
            return;
        auto next = project;
        removeTimelineClips(next, selectedClipIndices(), ripple->isChecked());
        commit(ripple->isChecked() ? "Ripple delete" : "Remove clip", std::move(next), -1);
    }

    QList<int> selectedClipIndices() const
    {
        return expandedClipSelection(project, multiSelection, selected);
    }

    void copySelection()
    {
        if (!finishInspectorEdit()) return;
        const auto indices = selectedClipIndices();
        if (indices.isEmpty())
            return;
        // Remove the unselected side of each cut from the clipboard as
        // well. Keep manual fades, and complete selected pairs, intact.
        auto subset = project;
        const QSet<int> keep(indices.cbegin(), indices.cend());
        QList<int> excluded;
        for (int i = 0; i < project.clips.size(); ++i)
            if (!keep.contains(i)) excluded.append(i);
        removeTimelineClips(subset, excluded, false);
        clipClipboard = std::move(subset.clips);
        statusBar()->showMessage(QString("Copied %1 timeline clips.").arg(clipClipboard.size()), 3500);
    }

    void pasteSelection()
    {
        if (!finishInspectorEdit()) return;
        insertCopiedClips(clipClipboard, playhead, "Paste clips");
    }

    void pasteAttributes()
    {
        if (!finishInspectorEdit()) return;
        const auto visual = [](const EditClip& clip) { return clip.track >= 0 && !clip.path.isEmpty(); };
        if (std::none_of(clipClipboard.cbegin(), clipClipboard.cend(), visual)) {
            statusBar()->showMessage("Copy a video or image clip first, then select the shots to change.", 5500);
            return;
        }
        const auto indices = selectedClipIndices();
        if (std::none_of(indices.cbegin(), indices.cend(), [&](int i) { return visual(project.clips.at(i)); })) {
            statusBar()->showMessage("Select one or more video or image clips to receive the attributes.", 5500);
            return;
        }
        stopPlayback();
        const auto base = project;
        const auto group = multiSelection;
        const int focus = selected;
        AttributeDialog dialog(base, clipClipboard, indices, this);
        if (dialog.exec() != QDialog::Accepted) return;
        if (project != base || selected != focus || multiSelection != group || inspector->hasDraft()) {
            statusBar()->showMessage("The timeline changed. Review the selection and paste attributes again.", 6500);
            return;
        }
        commit("Paste attributes", dialog.resultProject(), focus, group);
        statusBar()->showMessage(dialog.changeCount() == 1 ? QString("Updated 1 clip.")
            : QString("Updated %1 clips.").arg(dialog.changeCount()), 3500);
    }

    void insertCopiedClips(const QList<EditClip>& copies, qint64 position, const QString& label)
    {
        if (copies.isEmpty())
            return;
        auto next = project;
        const auto origin = std::min_element(copies.cbegin(), copies.cend(), [](const auto& a, const auto& b) {
            return a.timelineStartMs < b.timelineStartMs;
        })->timelineStartMs;
        QHash<QString, QString> links;
        for (const auto& clip : copies)
            if (!clip.audioLink.isEmpty() && std::any_of(copies.cbegin(), copies.cend(), [&clip](const auto& other) {
                return other.audioLink == clip.audioLink && (clip.track < 0) != (other.track < 0);
            }) && !links.contains(clip.audioLink))
                links.insert(clip.audioLink, QUuid::createUuid().toString(QUuid::WithoutBraces));
        const int first = int(next.clips.size());
        QSet<int> inserted;
        for (auto clip : copies) {
            clip.timelineStartMs = position + clip.timelineStartMs - origin;
            if (clip.timelineEndMs() > EditProject::maxTimelineMs) {
                statusBar()->showMessage("The copied clips would extend beyond the timeline.", 5000);
                return;
            }
            next.videoTracks = qMax(next.videoTracks, clip.track + 1);
            next.audioTracks = qMax(next.audioTracks, -clip.track);
            if (links.contains(clip.audioLink))
                clip.audioLink = links.value(clip.audioLink);
            else if (!clip.audioLink.isEmpty()) {
                clip.audioLink = QUuid::createUuid().toString(QUuid::Id128);
                clip.audioUnlinked = true;
            }
            if (!clip.path.isEmpty() && !next.media.contains(clip.path))
                next.media.append(clip.path);
            inserted.insert(int(next.clips.size()));
            next.clips.append(std::move(clip));
        }
        commit(label, std::move(next), first, inserted);
    }

    void setTimelineTrackGain(int track, double gain)
    {
        if (track >= 0 || !project.containsTrack(track) || project.trackVolumes.value(track, 1.) == gain)
            return;
        auto next = project;
        next.setTrackGain(track, gain);
        commit("Change audio track volume", std::move(next), selected, multiSelection);
    }

    void detachSelectedAudio() { separateSelectedAudio(false); }

    void separateSelectedAudio(bool unlink)
    {
        if (!finishInspectorEdit()) return;
        if (checkingGameplayAudio)
            return;
        if (!hasSelection() || project.clips[selected].track < 0 || project.clips[selected].path.isEmpty()
            || !project.clips[selected].audioLink.isEmpty()) {
            statusBar()->showMessage("Select a video clip with its audio still attached.", 5000);
            return;
        }
        const auto path = resolveCazyAsset(project.clips[selected].path, cazyStorageConfig());
        const auto target = selected;
        const auto capturedRevision = revision;
        auto* probe = new QFutureWatcher<bool>(this);
        checkingGameplayAudio = true;
        statusBar()->showMessage("Checking the selected video's audio…");
        connect(probe, &QFutureWatcher<bool>::finished, this, [this, probe, target, capturedRevision, unlink] {
            checkingGameplayAudio = false;
            const auto hasAudio = probe->result();
            probe->deleteLater();
            if (target != selected || capturedRevision != revision || inspector->hasDraft()) {
                statusBar()->showMessage("The selection changed while checking its audio.", 5000);
                return;
            }
            if (!hasAudio) {
                statusBar()->showMessage("The selected clip has no readable gameplay audio.", 5000);
                return;
            }
            auto next = project;
            const auto result = detachGameplayAudio(next, target);
            if (result < 0) {
                statusBar()->showMessage("There is no free audio track for this clip.", 5000);
                return;
            }
            if (unlink) {
                next.clips[target].audioUnlinked = true;
                next.clips[result].audioUnlinked = true;
            }
            commit(unlink ? "Unlink gameplay events" : "Detach gameplay audio", std::move(next), result);
        });
        probe->setFuture(QtConcurrent::run(hasGameplayAudio, path));
    }

    void unlinkSelectedAudio()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection()) return;
        const auto& clip = project.clips.at(selected);
        if (clip.audioUnlinked) return;
        if (clip.audioLink.isEmpty()) {
            if (clip.track >= 0) separateSelectedAudio(true);
            return;
        }
        auto next = project;
        int focus = selected;
        for (const int item : linkedEvents(selected)) {
            next.clips[item].audioUnlinked = true;
            if (next.clips[item].track < 0) focus = item;
        }
        commit("Unlink gameplay events", std::move(next), focus);
    }

    void relinkSelectedAudio()
    {
        if (!finishInspectorEdit()) return;
        const auto review = inspectGameplayAudio(project, selected);
        auto mode = AudioMergeMode::KeepEdits;
        if (review.videoCount && review.needsReview()) {
            const auto rev = revision;
            const auto index = selected;
            QMessageBox question(QMessageBox::Warning, "Restore original audio?",
                QString("Merge sound into %1 video clip(s) and remove %2 detached audio clip(s)?")
                    .arg(review.videoCount).arg(review.audioCount),
                QMessageBox::Yes | QMessageBox::Cancel, this);
            QStringList reasons;
            if (review.unmatched)
                reasons << "The audio and video sections no longer match. Independent cuts, timing and mix edits on unmatched sections will be lost.";
            if (review.trackMix)
                reasons << "The sound will use the video track’s volume and effects instead of the audio track’s mix.";
            question.setInformativeText(reasons.join("\n"));
            question.setDefaultButton(QMessageBox::Cancel);
            question.button(QMessageBox::Yes)->setText("Restore and merge");
            if (question.exec() != QMessageBox::Yes || revision != rev || selected != index || inspector->hasDraft()) return;
            mode = AudioMergeMode::RestoreOriginal;
        }
        auto next = project;
        const auto result = relinkGameplayAudio(next, selected, mode);
        if (result < 0) {
            statusBar()->showMessage("Select a linked clip with its original video in the timeline.", 5000);
            return;
        }
        commit("Relink gameplay audio", std::move(next), result);
    }

    void editGainEnvelope()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection()) return;
        int index = selected;
        for (int item : linkedEvents(selected))
            if (project.clips.at(item).track < 0) index = item;
        const auto current = project.clips.at(index);
        if (current.path.isEmpty() || !current.builtInAudioEnabled()) {
            statusBar()->showMessage("Select an audio event or a clip with embedded audio.", 5000);
            return;
        }
        stopPlayback();
        const auto before = project;
        const auto group = multiSelection;
        const int focus = selected;
        const bool muted = !current.volume || !project.masterVolume || !project.trackVolumes.value(current.track, 1.);
        GainDialog dialog(current, sourceMode ? -1 : playhead, muted, this);
        if (dialog.exec() != QDialog::Accepted) return;
        if (project != before || selected != focus || multiSelection != group || inspector->hasDraft()) {
            statusBar()->showMessage("The timeline changed. Reopen clip gain to keep both edits.", 6500);
            return;
        }
        if (dialog.points() == current.audioGainKeys) return;
        auto next = project;
        next.clips[index].audioGainKeys = dialog.points();
        commit("Edit clip gain envelope", std::move(next), focus, group);
    }

    void adjustMix()
    {
        if (!finishInspectorEdit()) return;
        const auto before = project;
        const auto file = projectPath;
        const int focus = selected;
        const auto group = multiSelection;
        const auto current = [&] {
            return projectPath == file && project == before && selected == focus
                && multiSelection == group && !inspector->hasDraft();
        };
        QAudioOutput speakers;
        MixerDialog dialog(before, current, [this] { stopPlayback(); return playhead; }, &speakers, this);
        connect(&dialog, &MixerDialog::monitorRequested, &dialog, [this] { togglePlayback(); });
        auto* transport = monitor->transport();
        // An existing tap may belong to another consumer. On Qt 6.8 a
        // temporary replacement can detach it again when destroyed.
        auto* meter = transport->audioBufferOutput();
        if (!meter) {
            meter = monitor->mixerMeter();
            transport->setAudioBufferOutput(meter);
        }
        float pendingPeak = 0.f;
        connect(&draftPlayer, &ReviewTransport::soundPeak, &dialog, [&](float value) {
            pendingPeak = qMax(pendingPeak, value);
        });
        connect(meter, &QAudioBufferOutput::audioBufferReceived, &dialog, [&](const QAudioBuffer& buffer) {
            const auto* output = transport->audioOutput();
            if (!monitor->showingLive() && output && !output->isMuted())
                pendingPeak = qMax(pendingPeak, audioPeak(buffer) * output->volume());
        });
        QTimer meterRefresh;
        meterRefresh.setInterval(90);
        connect(&meterRefresh, &QTimer::timeout, &dialog, [&] {
            dialog.updateMeters(monitor->showingLive(), pendingPeak, livePeaks);
            pendingPeak = 0.f;
            livePeaks.clear();
        });
        mixerMeterActive = true;
        if (live) live->meterAudio = true;
        meterRefresh.start();
        const auto accepted = dialog.exec() == QDialog::Accepted;
        meterRefresh.stop();
        mixerMeterActive = false;
        if (live) live->meterAudio = false;
        if (transport->audioBufferOutput() == monitor->mixerMeter())
            transport->setAudioBufferOutput(nullptr);
        livePeaks.clear();
        if (!accepted) return;
        if (!current()) {
            statusBar()->showMessage("The timeline changed. Reopen the mixer to keep both edits.", 6500);
            return;
        }
        commit("Audio mixer", dialog.draft(), focus, group);
    }

    void trackMotion()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection() || tracking.isRunning())
            return;
        const auto before = project;
        const auto& reference = before.clips.at(selected);
        if (reference.track < 0 || reference.path.isEmpty())
            return;
        QDialog dialog(this);
        dialog.setWindowTitle("Track a point");
        auto* form = new QFormLayout(&dialog);
        auto* target = new QComboBox(&dialog);
        for (int i = 0; i < project.clips.size(); ++i) {
            const auto& candidate = project.clips[i];
            if (candidate.track > reference.track && candidate.timelineEndMs() > reference.timelineStartMs
                && candidate.timelineStartMs < reference.timelineEndMs())
                target->addItem(candidate.isTitle() ? candidate.title : QFileInfo(candidate.path).fileName(), i);
        }
        if (target->count() == 0) {
            QMessageBox::information(this, "Track a point", "Add a title or clip on a higher track overlapping this clip.");
            return;
        }
        auto* x = new EditorNumberField<QSpinBox>(&dialog);
        auto* y = new EditorNumberField<QSpinBox>(&dialog);
        for (auto* coordinate : {x, y}) {
            coordinate->setRange(5, 95);
            coordinate->setValue(50);
            coordinate->setSuffix("%");
        }
        form->addRow("Move this overlay", target);
        form->addRow("Point from left", x);
        form->addRow("Point from top", y);
        auto* consent = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        EditorDefaults::add(consent, [x, y] { x->setValue(50); y->setValue(50); });
        form->addRow(consent);
        connect(consent, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(consent, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        if (project != before || inspector->hasDraft()) {
            statusBar()->showMessage("The timeline changed. Reopen motion tracking to keep both edits.", 6500);
            return;
        }
        trackedTarget = target->currentData().toInt();
        trackedReferenceStart = reference.timelineStartMs;
        trackingRevision = revision;
        stopPlayback();
        tracking.start(reference, QPointF(x->value() / 100.0, y->value() / 100.0));
    }

    void applyMotion(bool success, const QList<MotionSample>& samples, const QString& detail)
    {
        if (inspector->hasDraft()) {
            statusBar()->showMessage("Clip settings changed during tracking. Apply or revert them, then retry.", 8000);
            return;
        }
        if (!success || samples.size() < 2 || trackingRevision != revision || trackedTarget < 0
            || trackedTarget >= project.clips.size()) {
            statusBar()->showMessage(detail.isEmpty() ? "No motion keyframes were added." : detail, 8000);
            return;
        }
        auto next = project;
        auto& clip = next.clips[trackedTarget];
        QList<MotionSample> positions;
        for (const auto& sample : samples) {
            const auto local = trackedReferenceStart + sample.timeMs - clip.timelineStartMs;
            if (local >= 0 && local <= clip.durationMs())
                positions.append({local, sample.position});
        }
        if (positions.size() < 2) {
            statusBar()->showMessage("The tracked motion and overlay have too little overlap.", 8000);
            return;
        }
        const auto original = clip;
        const auto anchor = positions.first().position;
        auto keys = original.keyframes;
        for (const auto& sample : positions) {
            auto transform = transformAt(original, sample.timeMs);
            const auto delta = sample.position - anchor;
            transform.x = qBound(-2.0, transform.x + delta.x(), 2.0);
            transform.y = qBound(-2.0, transform.y + delta.y(), 2.0);
            const auto existing = std::lower_bound(keys.begin(), keys.end(), sample.timeMs,
                [](const TransformKeyframe& key, qint64 time) { return key.timeMs < time; });
            if (existing != keys.end() && existing->timeMs == sample.timeMs)
                existing->transform = transform;
            else
                keys.insert(existing, {sample.timeMs, transform});
        }
        clip.keyframes = std::move(keys);
        commit("Track motion", std::move(next), trackedTarget);
        statusBar()->showMessage(detail.isEmpty() ? "Motion keyframes added." : detail, 8000);
    }

    void selectClip(int index)
    {
        if (index < 0 || index >= project.clips.size() || !finishInspectorEdit())
            return;
        multiSelection.clear();
        focusClip(index, true);
    }

    void focusClip(int index, bool followSelection)
    {
        selected = index;
        const auto& clip = project.clips.at(index);
        targetTrack = clip.track;
        timeline->setSelectedTrack(targetTrack);
        timeline->setSelectedClip(index);
        timeline->setSelectedClips(multiSelection);
        inspector->setClip(clip, clip.sourceDurationMs);
        if ((followSelection || (framingButton->isChecked() && clip.track >= 0 && framingTarget() == index))
            && (sourceMode || playhead < clip.timelineStartMs || playhead >= clip.timelineEndMs()))
            seek(clip.timelineStartMs);
        else
            updateControls();
    }

    void modifyClipSelection(int index, Qt::KeyboardModifiers modifiers)
    {
        if (index < 0 || index >= project.clips.size() || !finishInspectorEdit())
            return;
        if (modifiers == Qt::NoModifier) {
            focusClip(index, false);
            return;
        }
        if (multiSelection.isEmpty() && hasSelection())
            multiSelection.insert(selected);
        if (modifiers.testFlag(Qt::ShiftModifier) && hasSelection()) {
            const auto start = qMin(project.clips.at(selected).timelineStartMs, project.clips.at(index).timelineStartMs);
            const auto end = qMax(project.clips.at(selected).timelineStartMs, project.clips.at(index).timelineStartMs);
            for (int i = 0; i < project.clips.size(); ++i) {
                const auto at = project.clips.at(i).timelineStartMs;
                if (start <= at && at <= end)
                    multiSelection.insert(i);
            }
        } else if (multiSelection.contains(index)) {
            multiSelection.remove(index);
        } else {
            multiSelection.insert(index);
        }
        if (multiSelection.isEmpty()) {
            selected = -1;
            timeline->setSelectedClip(-1);
            timeline->setSelectedClips({});
            inspector->clear();
            updateControls();
        } else {
            focusClip(multiSelection.contains(index) ? index : *multiSelection.cbegin(), false);
        }
    }

    void selectClipPlaybackRange(int index)
    {
        if (index < 0 || index >= project.clips.size() || !finishInspectorEdit())
            return;
        if (!multiSelection.contains(index))
            selectClip(index);
        else
            focusClip(index, false);
        qint64 start = project.durationMs(), end = 0;
        for (const int item : selectedClipIndices()) {
            const auto& clip = project.clips.at(item);
            start = qMin(start, clip.timelineStartMs);
            end = qMax(end, clip.timelineEndMs());
        }
        if (end <= start) return;
        copilotContext.rangeStartMs = start;
        copilotContext.rangeEndMs = end;
        playSelectedRange = true;
        rangeFollowsClips = true;
        showCopilotRange();
        seek(start);
    }

    void selectAllClips()
    {
        if (project.clips.isEmpty() || !finishInspectorEdit())
            return;
        multiSelection.clear();
        for (int i = 0; i < project.clips.size(); ++i)
            multiSelection.insert(i);
        focusClip(hasSelection() ? selected : 0, false);
    }

    // Pointer events can arrive much faster than one frame can be decoded.
    // Keep one sample in flight and only the newest pointer position behind
    // it. Mouse release and discrete clicks bypass this path entirely.
    void dragPlayhead(qint64 position)
    {
        if (dragInFlight && paused.hasRequest()) {
            nextDragPosition = position;
            return;
        }
        seek(position);
        dragInFlight = !draftVisible && paused.hasRequest();
    }

    void receivedDragSample()
    {
        if (!std::exchange(dragInFlight, false) || !nextDragPosition) return;
        // Let the picture signal finish before starting another read. A
        // release, project change or a newer move can consume this first.
        QTimer::singleShot(0, this, [this] {
            if (nextDragPosition && !dragInFlight) dragPlayhead(*nextDragPosition);
        });
    }

    void cancelPausedRequest()
    {
        draftVisible = false;
        dragInFlight = false;
        nextDragPosition.reset();
        paused.cancel();
    }

    void seek(qint64 position)
    {
        stopPlayback();
        sourceMode = false;
        stillSource.clear();
        playhead = qBound<qint64>(0, position, EditProject::maxTimelineMs);
        timeline->setPlayhead(playhead);
        if (playhead < timelineDuration)
            requestPreview(false);
        else {
            monitor->clear();
            previewTitle->setText("Timeline preview");
        }
        updateControls();
    }

    void resetDraftMeter()
    {
        draftMeter.stop();
        timeline->setBufferedRange({});
    }

    void clearPlaybackShortcut()
    {
        slowPlayback.stop();
        if (smoothShortcut) smoothShortcut->hide();
    }

    void stopPlayback()
    {
        draftWarm.stop();
        // Canceling preparation before the first picture is different
        // from briefly pausing a playing movie for an immediate resume.
        const bool cancelledStart = draftPlayer.requested() && !draftPlayer.playing();
        draftPlayer.pause();
        if (cancelledStart && (!warm || !warm->isChecked())) draftPlayer.stopWarming();
        clearPlaybackShortcut();
        cancelPausedRequest();
        previewResize.stop();
        wantedDirectProbe.clear();
        if (live) live->pause();
        playback = false;
        awaitingManualPlayback = false;
        timelineTransport = false;
        scrub.stop();
        preview.cancel();
        monitor->pause();
    }

    // Video callbacks are more precise than the player's coarse progress
    // notifications. Capture the displayed sample before pausing or changing
    // settings, including when paused resolution or frame rate is independent.
    bool capturePlaybackFrame()
    {
        // Frames and playhead arrive together on the sample queue. Never
        // replace this value with a late timestamp from the movie player.
        if (draftPlayer.requested()) return draftPlayer.heldPosition() >= 0;
        const bool onLive = live && live->running();
        qint64 held = -1;
        if (onLive) {
            held = live->heldPosition(playhead);
        } else if (timelineTransport && !monitor->isLoading() && monitor->transport()->isPlaying()
                   && monitor->transport()->hasVideo() && !monitor->showingLive()) {
            const auto offset = monitor->heldPosition();
            if (offset >= 0 && offset < proxyDuration) {
                held = proxyStart + offset;
                if (proxyRate > 0) {
                    const EditFrameGrid grid{proxyRate};
                    held = qMax(proxyStart, grid.time(grid.index(proxyStart) + grid.index(offset)));
                }
            }
        }
        const auto first = loopingRange() || playSelectedRange ? copilotContext.rangeStartMs : 0;
        const auto fps = !onLive && proxyRate > 0 ? proxyRate : qMax(1, project.canvas.fps);
        const auto tolerance = (2000 + fps - 1) / fps;
        if (held < first || held >= previewPlaybackEnd() || !playbackClock.isValid()
            || held < playbackOrigin - tolerance || held > playbackOrigin + playbackClock.elapsed() + tolerance)
            return false;
        playhead = held;
        timeline->setPlayhead(playhead);
        return true;
    }

    qint64 movieOffset(qint64 position) const
    {
        const EditFrameGrid grid{proxyRate};
        return proxyRate > 0 ? qMax(0LL, grid.time(grid.index(position) - grid.index(proxyStart)))
                             : position - proxyStart;
    }

    void togglePlayback()
    {
        auto* player = monitor->transport();
        if (sourceMode) {
            if (player->isPlaying())
                player->pause();
            else if (!monitor->isLoading())
                player->play();
        } else if (playback) {
            const bool captured = capturePlaybackFrame();
            const bool refine = pausedQuality != -3 || pausedFps >= 0
                || ((timelineTransport || draftPlayer.requested()) && previewSettings.longEdge == PreviewSettings::smoothChoice);
            stopPlayback();
            previewTitle->setText("Timeline preview paused");
            // Space twice should resume a hot movie without decoding an FX
            // still in between. Seeking, editing and playback stop this timer.
            if (!captured || refine) scrub.start(captured ? 90 : 0);
        } else if (!project.clips.isEmpty()) {
            if (!finishInspectorEdit()) return;
            scrub.stop();
            if ((loopingRange() || playSelectedRange) && (playhead < copilotContext.rangeStartMs || playhead >= previewPlaybackEnd())) {
                playhead = copilotContext.rangeStartMs;
                timeline->setPlayhead(playhead);
            } else if (playhead >= timelineDuration) {
                playhead = 0;
            }
            playback = true;
            previewTitle->setText(previewSettings.continuous ? "Preparing continuous preview…" : "Buffering timeline preview…");
            requestPreview(true);
        }
        updateControls();
    }

    bool loopingRange() const
    {
        return loopMarkedRange && copilotContext.rangeStartMs >= 0
            && copilotContext.rangeStartMs < qMin(timelineDuration, copilotContext.rangeEndMs);
    }

    qint64 previewPlaybackEnd() const
    {
        return loopingRange() || playSelectedRange ? qMin(timelineDuration, copilotContext.rangeEndMs) : timelineDuration;
    }

    void prepareLiveMonitor()
    {
        if (live) return;
        live = new LiveTimeline(monitor);
        connect(live, &LiveTimeline::sampleReady, this, &Studio::countFrame);
        live->meterAudio = mixerMeterActive;
        connect(live, &LiveTimeline::audioPeakReady, this, [this](int track, float peak) {
            livePeaks[track] = qMax(livePeaks.value(track), peak);
        });
        static_cast<QStackedLayout*>(monitor->layout())->addWidget(live);
        connect(live, &LiveTimeline::positionChanged, this, [this](qint64 position) {
            if (playback && !sourceMode) {
                playhead = position;
                timeline->setPlayhead(playhead);
                setTransportLabel("Pause");
                updateTime();
            }
        });
        connect(live, &LiveTimeline::ended, this, [this] {
            if (!playback) return;
            if (playhead >= previewPlaybackEnd() && loopingRange())
                playhead = copilotContext.rangeStartMs;
            if (playhead < previewPlaybackEnd())
                requestPreview(true);
            else
                stopPlayback();
            updateControls();
        });
        connect(live, &LiveTimeline::failed, this, [this](const QString& message) {
            stopPlayback();
            statusBar()->showMessage(message, 8000);
            updateControls();
        });
    }

    bool livePreview(bool playing, qint64& end)
    {
        if (framingButton->isChecked() || (!playing && (pausedQuality != -3 || pausedFps >= 0)))
            return false;
        qint64 liveEnd = end;
        EditProject span = project;
        span.clips.clear();
        for (const auto& clip : project.clips) {
            if (clip.timelineEndMs() <= playhead || clip.timelineStartMs >= end)
                continue;
            EditProject check;
            check.canvas = project.canvas;
            check.masterVolume = project.masterVolume;
            check.trackVolumes = project.trackVolumes;
            check.trackAudioEffects = project.trackAudioEffects;
            check.clips = {clip};
            if (!LiveTimeline::supports(check)) {
                // Do not start a live prefix and stall on the first effect
                // if the user asked for one uninterrupted movie.
                if (previewSettings.singleMovie(end)) return false;
                if (clip.timelineStartMs > playhead)
                    liveEnd = qMin(liveEnd, clip.timelineStartMs);
                else {
                    // A rendered window can include several titles/FX events. Cutting it at
                    // every event end creates decoder handoffs for every lyric word.
                    return false;
                }
            } else
                span.clips.append(clip);
        }
        if (!LiveTimeline::supports(span))
            return false;
        end = liveEnd;
        prepareLiveMonitor();
        preview.cancel();
        live->setPlaybackLimit(qMax(0, previewSettings.displayEdge()));
        monitor->showLive(live);
        for (auto& clip : span.clips) clip.path = proxyMedia(clip.path, playing);
        live->cue(span, playhead, end, playing);
        previewTitle->setText("Live timeline");
        return true;
    }

    QString proxyMedia(const QString& path, bool playing)
    {
        if (!playing || path.isEmpty() || !usePreviewProxies->isChecked() || activeStudioMotion(project.studioMotion)
            || previewSettings.longEdge == -2)
            return path;
        const auto proxy = previewProxies.constFind(path);
        if (proxy == previewProxies.cend()) return path;
        const QFileInfo source(resolveCazyAsset(path, cazyStorageConfig()));
        if (proxy->matches(source)) return proxy->output.path;
        previewProxies.remove(path);
        proxyChecked.remove(path);
        ++revision;
        return path;
    }

    struct FrameStats {
        qint64 previous = -1;
        int frames = 0;
        int gaps = 0;
    };
    QHash<int, FrameStats> frameSamples;
    QLabel* performance = nullptr;
    QElapsedTimer sampleWindow;
    QString vram;
    QProcess gpuQuery;

    void countFrame(int stream, qint64 pts, qint64 duration)
    {
        if (!performance || performance->isHidden()) return;
        auto& stat = frameSamples[stream];
        ++stat.frames;
        const auto delta = pts - stat.previous;
        if (stat.previous >= 0 && duration > 0 && delta > duration && delta < 250000)
            stat.gaps += qMax(0, qRound(double(delta) / duration) - 1);
        stat.previous = pts;
    }

    void setupPerformance(QMenu* menu)
    {
        auto* action = menu->addAction("Show preview performance");
        action->setCheckable(true);
        performance = new QLabel(this);
        performance->hide();
        performance->setToolTip(tr("Busiest video stream per second. Gaps estimate missed frames from timestamps and can include seeks or variable frame rates. RAM counts filtered images. VRAM is system-wide on NVIDIA GPU 0."));
        statusBar()->addPermanentWidget(performance);
        auto* timer = new QTimer(this);
        connect(monitor, &PreviewMonitor::sampleReady, this, [this](qint64 pts, qint64 duration) {
            countFrame(-1, pts, duration);
        });
#ifdef Q_OS_WIN
        gpuQuery.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) { a->flags |= CREATE_NO_WINDOW; });
        connect(&gpuQuery, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            const auto line = QString::fromLatin1(gpuQuery.readAllStandardOutput()).trimmed();
            vram = !code && status == QProcess::NormalExit && line.toInt() > 0 ? tr(" | VRAM %1 MiB").arg(line) : QString{};
        });
#endif
        connect(timer, &QTimer::timeout, this, [this, tick = 0]() mutable {
            FrameStats best;
            for (const auto& s : std::as_const(frameSamples))
                if (s.frames > best.frames) best = s;
            frameSamples.clear();
            const auto elapsed = qMax<qint64>(1, sampleWindow.restart());
#ifdef Q_OS_WIN
            const auto tool = QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/nvidia-smi.exe");
            if ((tick++ % 4) == 0 && gpuQuery.state() == QProcess::NotRunning && QFileInfo::exists(tool))
                gpuQuery.start(tool, {"-i", "0", "--query-gpu=memory.used", "--format=csv,noheader,nounits"});
#endif
            const auto seekState = paused.seekCacheSummary();
            performance->setText(tr("%1 FPS | ~%2 gaps | RAM %3 MiB | %4 hits")
                .arg(qRound(best.frames * 1000. / elapsed)).arg(best.gaps)
                .arg((monitor->cachedBytes() + paused.cachedBytes() + draftPlayer.cachedBytes()) / 1048576)
                .arg(monitor->cacheHits() + preview.reuseCount + paused.cacheHits() + draftPlayer.stats.hits + draftPlayer.stats.seekHits)
                + vram + (proxyCandidate.isEmpty() ? QString{} : tr(" | Proxy"))
                + (seekState.isEmpty() ? QString{} : " | " + seekState));
        });
        connect(action, &QAction::toggled, this, [this, timer](bool enabled) {
            performance->setVisible(enabled);
            frameSamples.clear();
            sampleWindow.start();
            if (enabled) timer->start(1000);
            else timer->stop();
        });
    }

    void setupPreviewTools(QMenu* menu)
    {
        autoProxies = menu->addAction("Auto proxies (2560+ long edge or over 60 FPS)");
        autoProxies->setCheckable(true);
        gpuProxies = menu->addAction("Prefer NVIDIA for automatic proxies");
        gpuProxies->setCheckable(true);
        gpuProxies->setChecked(persistent && QSettings().value("preview/gpuProxies", false).toBool());
        gpuProxies->setEnabled(false);
        connect(autoProxies, &QAction::toggled, gpuProxies, &QAction::setEnabled);
        connect(gpuProxies, &QAction::toggled, this, [this](bool enabled) {
            if (persistent) QSettings().setValue("preview/gpuProxies", enabled);
        });
        proxyScan.setInterval(2000);
        connect(&proxyScan, &QTimer::timeout, this, &Studio::scanProxy);
        connect(autoProxies, &QAction::toggled, this, [this](bool enabled) {
            if (persistent) QSettings().setValue("preview/autoProxies", enabled);
            if (enabled) {
                usePreviewProxies->setChecked(true);
                proxyChecked.clear();
                proxyScan.start();
            } else {
                proxyScan.stop();
                if (proxyStop) *proxyStop = true;
            }
        });
        connect(usePreviewProxies, &QAction::toggled, this, [this](bool enabled) {
            if (!enabled) autoProxies->setChecked(false);
        });
        connect(&proxyTask, &QFutureWatcher<QString>::finished, this, [this] {
            const auto result = proxyTask.result();
            const auto path = proxyCandidate;
            proxyCandidate.clear();
            const QFileInfo now(resolveCazyAsset(path, cazyStorageConfig()));
            if (result.isEmpty()) return;
            if (*proxyStop || !autoProxies->isChecked() || !project.media.contains(path)
                || PreviewFileStamp::read(now) != proxyOriginal) {
                QFile::remove(result);
                return;
            }
            previewProxies.insert(path, {proxyOriginal, PreviewFileStamp::read(QFileInfo(result))});
            ++revision;
            statusBar()->showMessage(tr("Preview proxy ready for %1").arg(now.fileName()), 4000);
        });
        autoProxies->setChecked(persistent && QSettings().value("preview/autoProxies", false).toBool());
        warm = menu->addAction("Prepare effects preview while paused");
        warm->setCheckable(true);
        connect(warm, &QAction::toggled, this, [this](bool enabled) {
            if (!enabled) {
                draftWarm.stop();
                draftPlayer.stopWarming();
                // A settings or edit change may already have retired this range.
                if (draftMeter.isActive()) timeline->setBufferedRange(draftPlayer.bufferedRange());
                preview.stopWarming();
            }
            if (persistent) QSettings().setValue("preview/warm", enabled);
        });
        warm->setChecked(persistent && QSettings().value("preview/warm", true).toBool());
        setupPerformance(menu);
    }

    static QStringList proxyArgs(const QString& source, const QString& destination, bool gpu, const QString& display)
    {
        QStringList args{"-v", "error", "-nostdin", "-y", "-protocol_whitelist", "file"};
        // HDR must reach the same linear-light conversion as the timeline,
        // before a rescale or 8-bit conversion. NVENC can still encode it.
        const bool deviceScale = gpu && display.isEmpty();
        if (deviceScale) args << "-hwaccel" << "cuda" << "-hwaccel_output_format" << "cuda";
        args += {"-i", source, "-map", "0:V:0", "-map", "0:a?", "-vf"};
        const QString scale = "w='min(960,iw)':h='min(960,ih)':force_original_aspect_ratio=decrease:force_divisible_by=2";
        if (deviceScale) args << "scale_cuda=" + scale + ":format=nv12";
        else args += {(display.isEmpty() ? QString{} : display + ",") + "scale=" + scale, "-pix_fmt", "yuv420p"};
        if (gpu) args += {"-c:v", "h264_nvenc", "-preset", "p3"};
        else args += {"-c:v", "libopenh264"};
        if (!display.isEmpty()) {
            args += {"-map_metadata", "-1", "-color_range", "tv", "-colorspace", "bt709",
                "-color_primaries", "bt709", "-color_trc", "bt709",
                "-bsf:v", "h264_metadata=colour_primaries=1:transfer_characteristics=1:matrix_coefficients=1:video_full_range_flag=0"};
        }
        args += {"-fps_mode", "passthrough", "-b:v", "2800k", "-g", "30", "-c:a", "copy", destination};
        return args;
    }

    void scanProxy()
    {
        if (!autoProxies->isChecked() || previewSettings.longEdge == -2 || !proxyCandidate.isEmpty()
            || playback || monitor->transport()->isPlaying()
            || manualRenderer.isRunning() || exporter.isRunning() || neuralExportActive || activeStudioMotion(project.studioMotion)) return;
        for (const auto& path : std::as_const(project.media)) {
            if (path.isEmpty() || proxyChecked.contains(path)) continue;
            proxyChecked.insert(path);
            if (isStillImage(path) || proxyMedia(path, true) != path) continue;
            if (!previewProxyDirectory)
                previewProxyDirectory = std::make_unique<QTemporaryDir>(QDir(cazyCacheDirectory()).filePath("media-proxies-XXXXXX"));
            if (!previewProxyDirectory->isValid()) return;
            const auto output = previewProxyDirectory->filePath(QUuid::createUuid().toString(QUuid::Id128) + ".mkv");
            const auto config = cazyStorageConfig();
            proxyOriginal = PreviewFileStamp::read(QFileInfo(resolveCazyAsset(path, config)));
            if (proxyOriginal.bytes <= 0) return;
            proxyCandidate = path;
            proxyStop = std::make_shared<std::atomic_bool>(false);
            proxyTask.setFuture(QtConcurrent::run([path, output, config, stop = proxyStop,
                preferGpu = gpuProxies->isChecked(), source = proxyOriginal.path]() -> QString {
                const auto info = readSourceFormat({path}, config);
                if (!info.displayError.isEmpty() || info.size.isEmpty()
                    || (qMax(info.size.width(), info.size.height()) < 2560 && info.fps <= 60.1)) return {};
                const auto tool = VideoExport::ffmpegExecutable();
                if (tool.isEmpty()) return {};
                for (bool gpu : {true, false}) {
                    if (gpu && !preferGpu) continue;
                    QStorageInfo disk(QFileInfo(output).absolutePath());
                    if (*stop || disk.bytesAvailable() < 2LL * 1024 * 1024 * 1024) break;
                    QProcess encode;
#ifdef Q_OS_WIN
                    encode.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) {
                        a->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
                    });
#endif
                    encode.start(tool, proxyArgs(source, output, gpu, info.displayFilter));
                    if (!encode.waitForStarted()) break;
                    while (!encode.waitForFinished(500) && encode.state() != QProcess::NotRunning) {
                        disk.refresh();
                        if (*stop || disk.bytesAvailable() < 2LL * 1024 * 1024 * 1024) {
                            encode.kill();
                            encode.waitForFinished();
                            break;
                        }
                    }
                    if (!*stop && encode.exitStatus() == QProcess::NormalExit && !encode.exitCode()
                        && QFileInfo(output).size() > 0) return output;
                }
                QFile::remove(output);
                return {};
            }));
            return;
        }
    }

    void createPreviewProxy()
    {
        const auto* item = library->currentItem();
        const auto path = hasSelection() && project.clips.at(selected).track >= 0
            ? project.clips.at(selected).path : item ? item->data(Qt::UserRole).toString() : QString{};
        const QFileInfo source(resolveCazyAsset(path, cazyStorageConfig()));
        if (path.isEmpty() || !source.isFile() || isStillImage(path)) {
            statusBar()->showMessage("Select a video source or video clip first.", 5000);
            return;
        }
        const auto inputStamp = PreviewFileStamp::read(source);
        if (previewProxies.value(path).matches(source)) {
            usePreviewProxies->setChecked(true);
            statusBar()->showMessage("Preview proxy is already ready.", 5000);
            return;
        }
        if (!previewProxyDirectory)
            previewProxyDirectory = std::make_unique<QTemporaryDir>(QDir(cazyCacheDirectory()).filePath("media-proxies-XXXXXX"));
        const auto ffmpeg = VideoExport::ffmpegExecutable();
        if (ffmpeg.isEmpty() || !previewProxyDirectory->isValid()) {
            statusBar()->showMessage("Preview proxy tools or cache are unavailable.", 5000);
            return;
        }
        const auto destination = previewProxyDirectory->filePath(QUuid::createUuid().toString(QUuid::Id128) + ".mkv");
        QProcess process;
        QProgressDialog proxyProgress(tr("Creating a preview proxy for %1").arg(source.fileName()), tr("Cancel"), 0, 0, this);
        proxyProgress.setWindowModality(Qt::WindowModal);
        proxyProgress.setMinimumDuration(0);
        proxyProgress.setAutoClose(false);
#ifdef Q_OS_WIN
        process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
            args->flags |= CREATE_NO_WINDOW;
        });
#endif
        QEventLoop wait;
        bool complete = false;
        QFutureWatcher<SourceFormat> colorCheck;
        QString skipped;
        connect(&proxyProgress, &QProgressDialog::canceled, &wait, [&] {
            if (process.state() == QProcess::NotRunning) wait.quit();
            else process.kill();
        });
        connect(&colorCheck, &QFutureWatcher<SourceFormat>::finished, &wait, [&] {
            const auto info = colorCheck.result();
            if (proxyProgress.wasCanceled()) {
                wait.quit();
                return;
            }
            if (info.size.isEmpty() || !info.displayError.isEmpty()) {
                skipped = info.size.isEmpty() ? tr("Could not verify the video format for proxy creation.")
                    : info.displayError;
                wait.quit();
                return;
            }
            process.start(ffmpeg, proxyArgs(source.absoluteFilePath(), destination, false, info.displayFilter));
        });
        connect(&process, &QProcess::errorOccurred, &wait, [&](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) wait.quit();
        });
        connect(&process, &QProcess::finished, &wait, [&](int code, QProcess::ExitStatus status) {
            complete = status == QProcess::NormalExit && code == 0;
            wait.quit();
        });
        stopPlayback();
        proxyProgress.show();
        QTimer::singleShot(0, &wait, [&] {
            colorCheck.setFuture(QtConcurrent::run(readSourceFormat, QStringList{path}, cazyStorageConfig()));
        });
        wait.exec();
        proxyProgress.hide();
        if (!skipped.isEmpty()) {
            statusBar()->showMessage(skipped, 8000);
            return;
        }
        if (!complete || QFileInfo(destination).size() < 1) {
            QFile::remove(destination);
            if (!proxyProgress.wasCanceled()) {
                const auto error = QString::fromUtf8(process.readAllStandardError()).trimmed();
                QMessageBox::warning(this, "Preview proxy", error.isEmpty() ? process.errorString() : error.left(500));
            }
            return;
        }
        if (inputStamp != PreviewFileStamp::read(QFileInfo(resolveCazyAsset(path, cazyStorageConfig())))) {
            QFile::remove(destination);
            statusBar()->showMessage("The source changed during proxy creation. Try again.", 6000);
            return;
        }
        previewProxies.insert(path, {inputStamp, PreviewFileStamp::read(QFileInfo(destination))});
        usePreviewProxies->setChecked(true);
        ++revision;
        statusBar()->showMessage("Preview proxy ready for this editing session.", 6000);
    }

    bool directPreview(bool playing)
    {
        if (project.clips.isEmpty() || loopingRange() || playSelectedRange || (playing && !manualPreviews.isEmpty()) || project.canvas.mode != CanvasMode::Fit || !project.studioFx.isEmpty()
            || activeStudioMotion(project.studioMotion) || (!playing && (pausedQuality != -3 || pausedFps >= 0)))
            return false;
        const auto& clip = project.clips.first();
        if (clip.track < 0 || clip.path.isEmpty() || isStillImage(clip.path) || clip.sourceDurationMs <= 0
            || project.trackAudioEffects.value(clip.track) != TrackAudioEffect::None)
            return false;
        const auto gain = clip.volume * project.masterVolume * project.trackVolumes.value(clip.track, 1.);
        if (gain > 1.)
            return false;
        // Adjacent splits of one unaltered recording share the same source clock and decoder.
        qint64 previousEnd = 0;
        for (const auto& part : project.clips) {
            EditClip plain;
            plain.path = clip.path;
            plain.startMs = plain.timelineStartMs = previousEnd;
            plain.endMs = part.endMs;
            plain.sourceDurationMs = clip.sourceDurationMs;
            plain.track = clip.track;
            plain.volume = clip.volume;
            plain.music = part.music;
            plain.gameplayMarkers = part.gameplayMarkers;
            if (part != plain || part.endMs <= previousEnd)
                return false;
            previousEnd = part.endMs;
        }
        if (previousEnd != clip.sourceDurationMs)
            return false;
        // QMediaPlayer returns forward slashes for local URLs even when a
        // Windows project stores the source with native separators.
        const auto path = QDir::fromNativeSeparators(resolveCazyAsset(proxyMedia(clip.path, playing), cazyStorageConfig()));
        const auto current = PreviewFileStamp::read(QFileInfo(path));
        const auto cached = directSizes.constFind(path);
        if (cached == directSizes.cend() || cached->source != current) {
            if (cached != directSizes.cend()) {
                directSizes.remove(path);
                ++revision;
                if (monitor->transport()->source().toLocalFile() == path) monitor->clear();
            }
            if (current.bytes <= 0) return false;
            wantedDirectProbe = path;
            if (!pendingDirectProbes.contains(path)) {
                auto* watcher = new QFutureWatcher<SourceFormat>(this);
                pendingDirectProbes.insert(path, watcher);
                connect(watcher, &QFutureWatcher<SourceFormat>::finished, this, [this, watcher, path, current] {
                    watcher->deleteLater();
                    if (pendingDirectProbes.value(path) != watcher) return;
                    pendingDirectProbes.remove(path);
                    if (current.intact())
                        directSizes.insert(path, {current, watcher->result().size});
                    if (wantedDirectProbe == path && !sourceMode)
                        requestPreview(playback);
                });
                watcher->setFuture(QtConcurrent::run(readSourceFormat, QStringList{path}, cazyStorageConfig()));
            }
            return true;
        }
        const auto size = cached->size;
        if (size.isEmpty() || qint64(size.width()) * project.canvas.height != qint64(size.height()) * project.canvas.width)
            return false;
        preview.cancel();
        proxyStart = 0;
        proxyDuration = previousEnd;
        proxyRate = 0;
        timelineTransport = true;
        monitor->setPlaybackLimit(qMax(0, previewSettings.displayEdge()));
        monitor->load(path, playhead, 1, gain, ClipLook::Normal, playing, project.canvas.fps);
        previewTitle->setText(playing ? "Timeline playback" : "Timeline preview paused");
        return true;
    }

    void previewInspector()
    {
        if (applyingInspector || !hasSelection() || playback || monitor->transport()->isPlaying()) return;
        const auto& clip = project.clips.at(selected);
        if (clip.track < 0) return;
        if (inspector->hasDraft() && (sourceMode || playhead < clip.timelineStartMs || playhead >= clip.timelineEndMs())) {
            // Scale applies to every selected video. Let the user judge the
            // clip already in view, even when the inspector names another.
            EditClip draft;
            const bool group = framingTarget() != selected && inspector->readDraft(draft, false);
            if (group) draft.transform.scale = clip.transform.scale;
            if (!group || draft != clip) {
                seek(clip.timelineStartMs);
                return;
            }
        }
        if (sourceMode) return;
        // Do not commit, change the undo stack or seek the transport on a drag.
        requestPreview(false);
        refreshFraming();
    }

    void requestPreview(bool playing, bool warmOnly = false, bool permitStream = true)
    {
        if (!warmOnly) {
            draftWarm.stop();
            draftPlayer.pause();
            if (previewSettings.longEdge != PreviewSettings::smoothChoice || !permitStream)
                draftPlayer.stopWarming();
            clearPlaybackShortcut();
            awaitingManualPlayback = false;
            wantedDirectProbe.clear();
            timelineTransport = false;
            cancelPausedRequest();
            scrub.stop();
        }
        if (playing && !warmOnly) {
            playbackOrigin = playhead;
            playbackClock.start();
        }
        auto end = playing ? previewPlaybackEnd() : timelineDuration;
        if (!sourceMode && playhead < end) {
            if (playing && !warmOnly && !manualRenderer.isRunning() && !exporter.isRunning()
                && !neuralExportActive && !inspector->hasDraft()) {
                for (auto it = manualPictures.crbegin(); it != manualPictures.crend(); ++it) {
                    if (playhead < it->start || playhead >= it->end || (previewSettings.singleMovie(end) && it->end < end)
                        || !it->canRemix(project)) continue;
                    startManualRange(it->start, it->end, true, false);
                    break;
                }
            }
            if (!warmOnly && useManualPreview(playing, end))
                return;
            if (!playing) {
                preview.cancel();
                auto options = previewSettings;
                options.longEdge = pausedQuality != -3 ? pausedQuality : previewSettings.displayEdge();
                // Paused stepping uses the actual project sample, even when
                // real-time playback is capped at a lower rate.
                options.maxFps = qMax(0, pausedFps);
                options.maximum = options.longEdge == -2;
                if (options.longEdge == -1)
                    options.longEdge = automaticPreviewLongEdge(project.canvas, monitor->size() * monitor->devicePixelRatioF());
                auto scene = project;
                if (inspector->hasDraft()) {
                    EditClip edit;
                    QString reason;
                    if (!inspector->readDraft(edit, false) || !buildInspectorEdit(scene, edit, reason)) return;
                }
                if (previewSettings.longEdge == PreviewSettings::smoothChoice) {
                    const auto rate = options.maxFps ? qMin(options.maxFps, scene.canvas.fps) : scene.canvas.fps;
                    const auto picture = draftPlayer.cachedPicture(scene.clips, scene.canvas, playhead, rate);
                    if (!picture.isNull()) {
                        draftVisible = true;
                        monitor->showTimelineFrame(picture);
                        previewTitle->setText(tr("Smooth \u00b7 refining FX"));
                        previewTitle->setToolTip(tr("At %1. Replacing the playback picture with the paused quality.").arg(timeText(playhead)));
                    }
                }
                paused.request(scene, playhead, options);
                // Begin the two lightweight lanes without waiting for a
                // high quality still to finish its temporal effects pass.
                if (previewSettings.longEdge == PreviewSettings::smoothChoice && warm->isChecked())
                    draftWarm.start(180);
                return;
            }
            // Do not launch a competing effects render while the same range
            // is being pre-rendered. The completion handler honors Play.
            if (previewSettings.longEdge != PreviewSettings::smoothChoice
                && manualPendingValid && manualRenderer.isRunning() && manualCancel->isEnabled()
                && (!previewSettings.singleMovie(end) || manualPending.end >= end)
                && playhead >= manualPending.start && playhead < manualPending.end) {
                if (warmOnly) return;
                awaitingManualPlayback = true;
                preview.cancel();
                if (live) live->release();
                monitor->pause();
                previewTitle->setText(manualMixOnly ? tr("Refreshing audio before playback…")
                    : tr("Pre-rendering — playback will start when ready…"));
                return;
            }
            if (playing && !previewSettings.singleMovie(end))
                for (const auto& cache : manualPreviews)
                    if (cache.start > playhead)
                        end = qMin(end, cache.start);
            if (!warmOnly) {
                previewTitle->setToolTip({});
                if (directPreview(true)) return;
                if (livePreview(true, end)) return;
                if (live) live->release();
            }
            const auto options = previewSettings.forPlayback(
                automaticPreviewLongEdge(project.canvas, monitor->size() * monitor->devicePixelRatioF()));
            // Keep original-only stills separate from proxy playback in the segment cache.
            QHash<QString, QString> substitutes;
            PreviewSources::ProxyOrigins origins;
            if (usePreviewProxies->isChecked() && !options.maximum && !activeStudioMotion(project.studioMotion)
                && !previewProxies.isEmpty()) {
                // Repeated timeline cuts only need to validate each proxy once.
                for (const auto& clip : std::as_const(project.clips)) {
                    if (!previewProxies.contains(clip.path) || substitutes.contains(clip.path)) continue;
                    const auto proxy = proxyMedia(clip.path, true);
                    if (proxy == clip.path) continue;
                    substitutes.insert(clip.path, proxy);
                    origins.insert(proxy, previewProxies.value(clip.path).source);
                }
            }
            const bool hasProxies = !substitutes.isEmpty();
            const bool proxies = hasProxies;
            preview.warmOnPause = warm->isChecked() && !hasProxies
                && !loopingRange() && !playSelectedRange && manualPreviews.isEmpty()
                && manualPictures.isEmpty() && !manualRenderer.isRunning()
                && !exporter.isRunning() && !neuralExportActive;
            if (warmOnly && !preview.warmOnPause) return;
            // Never silently start a long neural or vector-motion export
            // simply because the user stopped moving the playhead.
            if (warmOnly && !options.smooth && (activeStudioMotion(project.studioMotion)
                || std::any_of(project.clips.cbegin(), project.clips.cend(), [](const EditClip& c) {
                    return c.velocityShutter || c.rifeInterpolation;
                }))) return;
            if (proxies != lastProxyMode) {
                lastProxyMode = proxies;
                ++revision;
            }
            if (options != effectivePreviewSettings || lastPreviewEnd != end) {
                effectivePreviewSettings = options;
                lastPreviewEnd = end;
                ++revision;
            }
            auto clips = project.clips;
            if (proxies)
                for (auto& clip : clips) clip.path = substitutes.value(clip.path, clip.path);
            if (options.smooth && permitStream && !exporter.isRunning() && !neuralExportActive) {
                const auto size = previewDimensions(project.canvas, options.longEdge);
                ExportSettings draft;
                draft.width = size.width();
                draft.height = size.height();
                draft.fps = options.maxFps > 0 ? qMin(options.maxFps, project.canvas.fps) : project.canvas.fps;
                draft.canvas = project.canvas;
                draft.masterVolume = project.masterVolume;
                draft.trackVolumes = project.trackVolumes;
                draft.trackAudioEffects = project.trackAudioEffects;
                if (draftPlayer.cue(clips, draft, origins, playhead, end, warmOnly)) {
                    if (!draftMeter.isActive()) draftMeter.start();
                    timeline->setBufferedRange(draftPlayer.bufferedRange());
                    preview.cancel();
                    if (!warmOnly) {
                        monitor->pause();
                        previewTitle->setText(tr("Starting Smooth preview\u2026"));
                        previewTitle->setToolTip(smoothHint());
                    }
                    return;
                }
            }
            if (!warmOnly) resetDraftMeter();
            preview.request(clips, end, project.masterVolume, playhead, playing,
                revision, project.trackVolumes, project.canvas, project.trackAudioEffects, options,
                project.studioFx, project.studioMotion, origins, warmOnly);
        }
    }

    qint64 displayDuration() const
    {
        return sourceMode ? monitor->transport()->duration() : timelineDuration;
    }

    void updateClock()
    {
        const auto current = timeText(sourceMode ? monitor->transport()->position() : playhead);
        const auto whole = timeText(displayDuration());
        const auto combined = current + " / " + whole;
        const bool compact = clock->fontMetrics().horizontalAdvance(combined) + 4 > clock->contentsRect().width();
        clock->setText(compact ? current : combined);
        const auto tip = compact ? "Duration " + whole : QString{};
        if (clock->toolTip() != tip) clock->setToolTip(tip);
    }

    void updateTime()
    {
        updateDirectorContext();
        const auto position = sourceMode ? monitor->transport()->position() : playhead;
        const auto duration = displayDuration();
        const QSignalBlocker block(slider);
        slider->setValue(duration > 0 ? qRound(qMin(1.0, position / double(duration)) * slider->maximum()) : 0);
        updateClock();
        if (hasSelection())
            inspector->setLocalPlayhead(sourceMode ? -1 : playhead - project.clips.at(selected).timelineStartMs);
    }

    bool hasSelection() const { return selected >= 0 && selected < project.clips.size(); }

    int framingTarget() const
    {
        const auto& primary = project.clips.at(selected);
        if (sourceMode || primary.track < 0 || multiSelection.size() < 2
            || (primary.timelineStartMs <= playhead && playhead < primary.timelineEndMs())) return selected;
        // Preserve the active layer preference across a cut. Use a stable
        // tie break so QSet iteration cannot switch targets on a dissolve.
        int active = -1;
        for (const int index : multiSelection) {
            if (index < 0 || index >= project.clips.size()) continue;
            const auto& c = project.clips.at(index);
            if (c.track != primary.track || c.timelineStartMs > playhead || c.timelineEndMs() <= playhead) continue;
            if (active < 0 || c.timelineStartMs > project.clips.at(active).timelineStartMs
                || (c.timelineStartMs == project.clips.at(active).timelineStartMs && index > active))
                active = index;
        }
        return active < 0 ? selected : active;
    }

    EditClip currentInspectorView() const
    {
        const auto& clip = project.clips.at(selected);
        EditClip draft;
        const auto& edited = inspector->hasDraft() && inspector->editing(clip)
            && inspector->readDraft(draft, false) ? draft : clip;
        const int active = framingTarget();
        if (active == selected) return edited;
        auto visible = project.clips.at(active);
        if (!qFuzzyCompare(edited.transform.scale, clip.transform.scale))
            resizeForeground(visible, edited.transform.scale);
        return visible;
    }

    void refreshFraming()
    {
        if (!hasSelection()) {
            monitor->clearFraming();
            return;
        }
        const auto clip = currentInspectorView();
        const auto local = playhead - clip.timelineStartMs;
        if (clip.track >= 0 && !canvasZoom->hasFocus()) {
            const QSignalBlocker blocker(canvasZoom);
            canvasZoom->setValue(transformAt(clip, qBound<qint64>(0, local, clip.durationMs())).scale * 100);
            canvasZoomEdited = false;
        }
        if (!framingButton->isChecked() || sourceMode || playback || clip.track < 0 || local < 0 || local >= clip.durationMs()) {
            monitor->clearFraming();
            return;
        }
        const auto path = clip.path;
        if (!clip.isTitle() && !framingSources.contains(path)) {
            framingSources.insert(path, QSize{});
            if (isStillImage(path)) {
                QImageReader reader(resolveCazyAsset(path, cazyStorageConfig()));
                framingSources.insert(path, reader.size());
            } else {
                auto* probe = new QFutureWatcher<SourceFormat>(this);
                connect(probe, &QFutureWatcher<SourceFormat>::finished, this, [this, probe, path] {
                    framingSources.insert(path, probe->result().size);
                    probe->deleteLater();
                    refreshFraming();
                });
                probe->setFuture(QtConcurrent::run(readSourceFormat, QStringList{path}, cazyStorageConfig()));
            }
        }
        monitor->setFraming(clip, transformAt(clip, local), project.canvas, framingSources.value(path));
    }

    void applyFraming(const ClipTransform& transform)
    {
        if (!framingButton->isChecked() || sourceMode || playback || !hasSelection())
            return;
        if (!finishInspectorEdit()) return;
        auto next = project;
        const int active = framingTarget();
        auto& clip = next.clips[active];
        const auto local = playhead - clip.timelineStartMs;
        if (clip.track < 0 || local < 0 || local >= clip.durationMs())
            return;
        const bool resized = !qFuzzyCompare(transformAt(clip, local).scale, transform.scale);
        writeFramingAt(clip, local, transform);
        if (resized) {
            for (const int index : multiSelection) {
                if (index == active || index < 0 || index >= next.clips.size()) continue;
                auto& other = next.clips[index];
                if (other.track < 0) continue;
                const auto time = qBound<qint64>(0, local, qMax<qint64>(0, other.durationMs() - 1));
                auto placement = transformAt(other, time);
                if (!qFuzzyCompare(placement.scale, transform.scale)) {
                    placement.scale = transform.scale;
                    writeFramingAt(other, time, placement);
                }
            }
        }
        if (next != project) {
            const QString action = resized && multiSelection.size() > 1 ? "Resize selected clips"
                : clip.isTitle() ? "Change text framing" : "Change foreground framing";
            commit(action, std::move(next), selected, multiSelection);
        }
    }

    static void writeFramingAt(EditClip& clip, qint64 local, const ClipTransform& transform)
    {
        if (clip.keyframes.isEmpty()) {
            clip.transform = transform;
        } else {
            const auto key = std::lower_bound(clip.keyframes.begin(), clip.keyframes.end(), local,
                [](const TransformKeyframe& keyframe, qint64 time) { return keyframe.timeMs < time; });
            if (key != clip.keyframes.end() && key->timeMs == local)
                key->transform = transform;
            else
                insertTransformKey(clip.keyframes, key - clip.keyframes.begin(), {local, transform});
        }
    }

    void setTransportLabel(const QString& label)
    {
        if (label == play->text()) return;
        using EditorStyle::Symbol;
        play->setText(label);
        play->setIcon(EditorStyle::icon(label == "Play" ? Symbol::Play : label == "Pause" ? Symbol::Pause : Symbol::Stop, true));
        play->setAccessibleName(label);
        play->setToolTip(label);
    }

    void updateControls()
    {
        refreshPreviewQualityControls();
        const auto* player = monitor->transport();
        const auto* item = library->currentItem();
        setTransportLabel((player->isPlaying() || draftPlayer.playing() || (live && live->running())) ? "Pause" : !sourceMode && playback ? "Cancel playback" : "Play");
        play->setEnabled(sourceMode ? player->duration() > 0 && !monitor->isLoading() : !project.clips.isEmpty());
        slider->setEnabled(displayDuration() > 0);
        const auto source = item ? item->data(Qt::UserRole).toString() : QString{};
        const bool stillReady = !source.isEmpty() && source == stillSource;
        const bool playableReady = !monitor->isLoading() && player->isSeekable() && player->duration() >= 40
            && player->duration() <= EditProject::maxMediaMs && (player->hasAudio() || player->hasVideo())
            && source == previewedSource && player->source() == QUrl::fromLocalFile(previewedMedia);
        append->setEnabled(sourceMode && item && !item->isHidden() && (stillReady || playableReady));
        cut->setEnabled(hasSelection());
        duplicate->setEnabled(hasSelection());
        remove->setEnabled(hasSelection());
        exportButton->setEnabled(!project.clips.isEmpty() && !exporter.isRunning() && !neuralExportActive);
        const bool canFrame = hasSelection() && project.clips.at(selected).track >= 0;
        framingButton->setEnabled(canFrame);
        canvasZoom->setEnabled(canFrame);
        refreshFraming();
        updateTime();
    }

    void matchCanvas()
    {
        if (matchingCanvas)
            return;
        QStringList candidates;
        if (hasSelection() && project.clips[selected].track >= 0)
            candidates.append(project.clips[selected].path);
        for (const auto& clip : project.clips)
            if (clip.track >= 0)
                candidates.append(clip.path);
        candidates.append(project.media);
        candidates.removeAll(QString{});
        candidates.removeDuplicates();
        matchingCanvas = true;
        statusBar()->showMessage("Reading the source video format…");
        const auto requestedRevision = revision;
        auto* watcher = new QFutureWatcher<SourceFormat>(this);
        connect(watcher, &QFutureWatcher<SourceFormat>::finished, this, [this, watcher, requestedRevision] {
            matchingCanvas = false;
            const auto source = watcher->result();
            watcher->deleteLater();
            if (revision != requestedRevision) {
                statusBar()->showMessage("The project changed while reading the source format.", 5000);
                return;
            }
            if (source.size.isEmpty()) {
                statusBar()->showMessage("Import a video to match its canvas format.", 5000);
                return;
            }
            auto next = project;
            const auto format = matchCanvasToSource(next.canvas, source.size, source.fps);
            next.canvas = format;
            commit("Match source canvas", std::move(next), selected);
            statusBar()->showMessage(QString("Canvas matched to %1 × %2 at %3 fps (%4).")
                .arg(format.width).arg(format.height).arg(format.fps).arg(QFileInfo(source.path).fileName()), 7000);
        });
        watcher->setFuture(QtConcurrent::run(readSourceFormat, candidates, cazyStorageConfig()));
    }

    QString smoothHint() const
    {
        return tr("Smooth streams up to 60 fps. The draft adapts from 720p down to about 240p for heavy layers or effects. Higher rates need a rendered preview. Enabled interpolation uses frame blending. "
                  "Studio FX and vector shutter wait for pause or export. Blue under the ruler shows the mix and pictures in memory. "
                  "Green marks a manual pre-render. Export settings stay intact.");
    }

    void addPreviewQualities(QComboBox* quality, bool playing = true)
    {
        quality->addItem("Auto", -1);
        quality->addItem("Performance — 360p", 640);
        quality->addItem("Low — 480p", 854);
        quality->addItem("Balanced — 720p", 1280);
        quality->addItem("High — 1080p", 1920);
        quality->addItem("Native — project resolution", 0);
        quality->addItem("Maximum — full-quality effects", -2);
        if (playing) {
            quality->addItem("Smooth — up to 720p", PreviewSettings::smoothChoice);
            quality->setItemData(quality->count() - 1, smoothHint(), Qt::ToolTipRole);
        }
    }

    void refreshPreviewQualityControls()
    {
        const QSignalBlocker block(playbackQuality);
        if (playbackQuality->findData(previewSettings.longEdge) < 0)
            previewSettings.longEdge = -1;
        if (pausedQuality == PreviewSettings::smoothChoice
            || (pausedQuality != -3 && playbackQuality->findData(pausedQuality) < 0))
            pausedQuality = -3;
        const bool separate = !playback && !sourceMode && pausedQuality != -3;
        const int active = separate ? pausedQuality : previewSettings.longEdge;
        playbackQuality->setCurrentIndex(playbackQuality->findData(active));
        playbackQuality->setToolTip(separate
            ? tr("Paused at %1. Play uses %2. Choosing a quality here sets both.")
                .arg(playbackQuality->currentText(), playbackQuality->itemText(playbackQuality->findData(previewSettings.longEdge)))
            : active == PreviewSettings::smoothChoice ? smoothHint()
            : tr("Set paused and playing quality. Choose Smooth to review demanding edits faster. Export is independent."));
    }

    void savePreviewSettings(std::optional<PreviewSettings> prior = {})
    {
        refreshPreviewQualityControls();
        if (prior && *prior != previewSettings) resetDraftMeter();
        paused.setSeekCacheEnabled(persistent && quickSeek);
        if (persistent) {
            QSettings settings;
            settings.setValue("preview/longEdge", previewSettings.longEdge);
            settings.setValue("preview/maxFps", previewSettings.maxFps);
            settings.setValue("preview/continuous", previewSettings.continuous);
            settings.setValue("preview/pausedQuality", pausedQuality);
            settings.setValue("preview/pausedFps", pausedFps);
            settings.setValue("preview/quickSeek", quickSeek);
        }
        if (sourceMode || (playback && prior && *prior == previewSettings)) return;
        // For an already playing source, only the display sampling changes.
        // Do not tear down the transport or seek backwards to a keyframe.
        // Rendered windows and changes of proxy source must still re-cue.
        if (playback && prior && prior->maxFps == previewSettings.maxFps
            && prior->continuous == previewSettings.continuous
            && (!usePreviewProxies->isChecked() || previewProxies.isEmpty()
                || (prior->longEdge == -2) == (previewSettings.longEdge == -2))) {
            const int size = qMax(0, previewSettings.displayEdge());
            if (live && live->running() && monitor->showingLive()) {
                live->setPlaybackLimit(size);
                return;
            }
            if (timelineTransport && monitor->transport()->isPlaying() && !monitor->isLoading()) {
                const auto file = directSizes.constFind(monitor->transport()->source().toLocalFile());
                if ((file != directSizes.cend() && file->source.intact()) || isManualPreviewSource()) {
                    monitor->setPlaybackLimit(size);
                    return;
                }
            }
        }
        if (playback) {
            capturePlaybackFrame();
            // Stop the previous sound and clear pending autoplay before
            // waiting for the replacement movie at the same timeline frame.
            timelineTransport = false;
            monitor->pause();
            if (live) live->pause();
        }
        requestPreview(playback);
    }

    void configurePreview()
    {
        QDialog dialog(this);
        dialog.setWindowTitle("Timeline preview");
        auto* form = new QFormLayout(&dialog);
        auto* quality = new QComboBox(&dialog);
        addPreviewQualities(quality);
        quality->setCurrentIndex(qMax(0, quality->findData(previewSettings.longEdge)));
        auto* still = new QComboBox(&dialog);
        still->addItem("Match playback", -3);
        addPreviewQualities(still, false);
        still->setCurrentIndex(qMax(0, still->findData(pausedQuality)));
        const auto addRates = [&dialog](int current, bool paused) {
            auto* rate = new QComboBox(&dialog);
            rate->addItem("Project frame rate", paused ? -1 : 0);
            for (const int fps : {24, 30, 60, 120, 240})
                rate->addItem(QString("Up to %1 fps").arg(fps), fps);
            rate->setCurrentIndex(qMax(0, rate->findData(current)));
            return rate;
        };
        auto* rate = addRates(previewSettings.maxFps, false);
        auto* stillRate = addRates(pausedFps, true);
        form->addRow("Playback quality", quality);
        auto* draftNote = new QLabel(smoothHint(), &dialog);
        draftNote->setWordWrap(true);
        form->addRow(draftNote);
        const auto showDraftNote = [quality, draftNote] {
            draftNote->setVisible(quality->currentData().toInt() == PreviewSettings::smoothChoice);
        };
        connect(quality, &QComboBox::currentIndexChanged, &dialog, showDraftNote);
        showDraftNote();
        form->addRow("Playback frame rate", rate);
        form->addRow("Paused quality", still);
        form->addRow("Paused frame rate", stillRate);
        auto* continuous = new QCheckBox("Render ahead for uninterrupted playback", &dialog);
        continuous->setChecked(previewSettings.continuous);
        continuous->setToolTip("Build one preview file when streaming is unavailable. Smooth streams when possible and always uses one file for short fallback previews.");
        form->addRow(continuous);
        auto* quick = new QCheckBox("Accelerate jumps in demanding clips (NVIDIA)", &dialog);
        quick->setObjectName("quickSeek");
        quick->setChecked(quickSeek);
        quick->setToolTip("Build a temporary seek cache for slow H.264 or HEVC clips. Uses up to 1.5 GiB "
            "of cache space per project. The settled frame and export always use original media.");
        form->addRow(quick);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        EditorDefaults::add(buttons, [=] {
            quality->setCurrentIndex(quality->findData(-1));
            rate->setCurrentIndex(rate->findData(30));
            still->setCurrentIndex(still->findData(-3));
            stillRate->setCurrentIndex(stillRate->findData(-1));
            continuous->setChecked(false);
            quick->setChecked(true);
        });
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        const auto prior = previewSettings;
        previewSettings.longEdge = quality->currentData().toInt();
        previewSettings.maxFps = rate->currentData().toInt();
        previewSettings.continuous = continuous->isChecked();
        quickSeek = quick->isChecked();
        pausedQuality = still->currentData().toInt();
        pausedFps = stillRate->currentData().toInt();
        refreshPreviewQualityControls();
        savePreviewSettings(prior);
    }

    void editStudioFx() { editStudioFxWith({}); }

    void editStudioFxWith(const QString& suggestion)
    {
        QDialog dialog(this);
        dialog.setWindowTitle("Studio Visual FX · Entire project");
        EditorViewport surface(&dialog, {610, 520});
        auto stack = project.studioFx;
        auto* layout = surface.body;
        if (!suggestion.isEmpty()) {
            if (stack.size() >= 24) {
                statusBar()->showMessage("The project stack is full. Remove an effect before adding another.", 6500);
                return;
            }
            stack.append(QJsonObject{{"name", suggestion}, {"amount", 50}});
            auto* scope = new QLabel("This effect covers the entire project. Apply to keep it or cancel to discard.", &dialog);
            scope->setWordWrap(true);
            layout->addWidget(scope);
        }
        auto* presets = new QComboBox(&dialog);
        const auto profiles = studioFxProfiles();
        presets->addItem("Choose a Studio profile…");
        presets->addItems(profiles.keys());
        layout->addWidget(presets);
        auto* list = new QListWidget(&dialog);
        list->setAccessibleName("Project effect stack");
        layout->addWidget(list, 1);
        auto* actions = new QHBoxLayout;
        auto* picker = new QComboBox(&dialog);
        picker->addItems(studioFxNames());
        actions->addWidget(picker, 1);
        auto* add = new QPushButton("Add effect", &dialog);
        auto* removeEffect = new QPushButton("Remove", &dialog);
        auto* earlier = new QPushButton("Move up", &dialog);
        auto* later = new QPushButton("Move down", &dialog);
        for (auto* button : {add, removeEffect, earlier, later})
            actions->addWidget(button);
        layout->addLayout(actions);
        auto* parameters = new QWidget(&dialog);
        auto* form = new QFormLayout(parameters);
        auto* enabled = new QCheckBox("Enabled", parameters);
        form->addRow(enabled);
        QHash<QString, QDoubleSpinBox*> fields;
        for (const auto& field : QList<QPair<QString, QString>>{{"amount", "Amount"}, {"red", "Red midpoint"},
                 {"green", "Green midpoint"}, {"blue", "Blue midpoint"}, {"shadows", "Shadows"}, {"highlights", "Highlights"}}) {
            auto* spin = new EditorNumberField<QDoubleSpinBox>(parameters);
            spin->setDecimals(2);
            spin->setRange(field.first == "amount" ? 0 : -100, 100);
            fields.insert(field.first, spin);
            form->addRow(field.second, spin);
        }
        auto* lut = new QPushButton("Choose a .cube LUT…", parameters);
        form->addRow("LUT file", lut);
        layout->addWidget(parameters);
        const auto updateSelection = [&](int row) {
            parameters->setVisible(row >= 0);
            removeEffect->setEnabled(row >= 0);
            earlier->setEnabled(row > 0);
            later->setEnabled(row >= 0 && row + 1 < stack.size());
            add->setEnabled(stack.size() < 24);
            if (row < 0)
                return;
            const auto item = stack.at(row).toObject();
            const auto name = item.value("name").toString();
            const QSignalBlocker checked(enabled);
            enabled->setChecked(item.value("enabled").toBool(true));
            for (auto field = fields.cbegin(); field != fields.cend(); ++field) {
                const auto key = field.key();
                const QSignalBlocker blocked(field.value());
                const auto fallback = key == "amount" ? 50 : key == "shadows" ? 20 : key == "highlights" ? -10 : 0;
                field.value()->setValue(item.value(key).toDouble(fallback));
                const bool color = key == "red" || key == "green" || key == "blue";
                const bool show = key == "amount" || (color ? name == "RGB Color Curves" : name == "Highlights & Shadows");
                form->setRowVisible(field.value(), show);
            }
            form->setRowVisible(lut, name == "3D LUT Import (.cube)");
            const auto path = item.value("lut").toString();
            lut->setText(path.isEmpty() ? "Choose a .cube LUT…" : QFileInfo(path).fileName());
            lut->setToolTip(path);
        };
        const auto fill = [&](int selection) {
            const QSignalBlocker blocked(list);
            list->clear();
            for (const auto& item : stack)
                list->addItem(item.toObject().value("name").toString());
            list->setCurrentRow(selection);
            updateSelection(list->currentRow());
        };
        const auto edit = [&](const QString& name, const QJsonValue& value) {
            const auto row = list->currentRow();
            if (row < 0)
                return;
            auto item = stack.at(row).toObject();
            item.insert(name, value);
            stack.replace(row, item);
        };
        connect(list, &QListWidget::currentRowChanged, &dialog, updateSelection);
        connect(enabled, &QCheckBox::toggled, &dialog, [&](bool on) { edit("enabled", on); });
        for (auto field = fields.cbegin(); field != fields.cend(); ++field)
            connect(field.value(), &QDoubleSpinBox::valueChanged, &dialog,
                [&, key = field.key()](double value) { edit(key, value); });
        connect(lut, &QPushButton::clicked, &dialog, [&] {
            const auto path = QFileDialog::getOpenFileName(&dialog, "Choose a color LUT", {}, "Cube LUT (*.cube)");
            if (!path.isEmpty()) {
                edit("lut", path);
                updateSelection(list->currentRow());
            }
        });
        connect(add, &QPushButton::clicked, &dialog, [&] {
            stack.append(QJsonObject{{"name", picker->currentText()}});
            fill(int(stack.size()) - 1);
        });
        connect(removeEffect, &QPushButton::clicked, &dialog, [&] {
            const auto row = list->currentRow();
            stack.removeAt(row);
            fill(qMin(row, int(stack.size()) - 1));
        });
        const auto move = [&](int offset) {
            const auto row = list->currentRow();
            const auto item = stack.takeAt(row);
            stack.insert(row + offset, item);
            fill(row + offset);
        };
        connect(earlier, &QPushButton::clicked, &dialog, [&] { move(-1); });
        connect(later, &QPushButton::clicked, &dialog, [&] { move(1); });
        connect(presets, &QComboBox::activated, &dialog, [&](int index) {
            if (index > 0) {
                stack = profiles.value(presets->currentText()).toArray();
                fill(0);
            }
        });
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, &dialog);
        EditorDefaults::add(buttons, [&] {
            presets->setCurrentIndex(0);
            picker->setCurrentIndex(0);
            stack = {};
            fill(-1);
        })->setToolTip("Clear the project-wide Studio effect stack. Apply or OK commits the change.");
        surface.frame->addWidget(buttons);
        const auto apply = [&] {
            for (const auto& entry : stack) {
                const auto item = entry.toObject();
                if (item.value("name").toString() != "3D LUT Import (.cube)"
                    || !item.value("enabled").toBool(true) || item.value("amount").toDouble(50) <= 0)
                    continue;
                const QFileInfo info(item.value("lut").toString());
                if (info.suffix().compare("cube", Qt::CaseInsensitive) != 0 || !info.isFile() || info.size() > 32 * 1024 * 1024) {
                    QMessageBox::warning(&dialog, "Studio Visual FX", "Choose a valid .cube LUT file (up to 32 MB).");
                    return false;
                }
            }
            auto next = project;
            next.studioFx = stack;
            commit("Change Studio Visual FX", std::move(next), selected);
            return true;
        };
        connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, [&] { apply(); });
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] { if (apply()) dialog.accept(); });
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        fill(suggestion.isEmpty() ? 0 : int(stack.size()) - 1);
        dialog.exec();
    }

#include "finishing_workflow.inc"

    void applyTemplateSettings(const QJsonObject& settings, const QDir& base, const QString& label)
    {
        auto next = project;
        QString error;
        if (!applyStudioTemplate(next, settings, base, error)) {
            QMessageBox::warning(this, "Apply editing template", error);
            return;
        }
        commit(label, std::move(next), selected);
        statusBar()->showMessage(label, 5000);
    }

    void applyQuickTikTokTemplate()
    {
        // Preserve the current effects and motion recipe, not replace it with a guessed filter.
        auto recipe = captureStudioTemplate(project, -1, false);
        auto style = recipe.value("style").toObject();
        style.insert("foreground_scale", 1.65);
        style.insert("foreground_x", .5);
        style.insert("foreground_y", .5);
        style.insert("frame_all_modes", false);
        recipe.insert("style", style);
        recipe.insert("format", QJsonObject{{"width", 1080}, {"height", 1920}, {"fps", 60}});
        recipe.insert("canvas", QJsonObject{{"mode", "blur"}, {"blur", 50}, {"brightness", 85}});
        recipe.insert("render", QJsonObject{{"pipeline", "NVIDIA Fast"}, {"sampling", "Every output frame"},
            {"quality", "TikTok Maximum"}});
        applyTemplateSettings(recipe, QDir::current(), "Apply TikTok Auto Fill template");
    }

    void saveNamedStudioTemplate()
    {
        if (!finishInspectorEdit()) return;
        bool accepted = false;
        const auto name = QInputDialog::getText(this, "Save editing template", "Template name", QLineEdit::Normal,
            "My TikTok Template", &accepted).trimmed();
        if (!accepted || name.isEmpty() || name.size() > 100)
            return;
        auto recipe = captureStudioTemplate(project, selected, false);
        if (recipe.value("render").toObject().isEmpty())
            recipe.insert("render", QJsonObject{{"pipeline", "NVIDIA Fast"}, {"sampling", "Every output frame"}, {"quality", "High"}});
        QSettings store;
        const auto key = "editorTemplates/" + QString::fromLatin1(name.toUtf8().toHex());
        if (store.contains(key) && QMessageBox::question(this, "Replace template", "Replace " + name + "?") != QMessageBox::Yes)
            return;
        store.setValue(key, QJsonDocument(recipe).toJson(QJsonDocument::Compact));
        statusBar()->showMessage("Saved template: " + name, 5000);
    }

    void applyEditingTemplateFromStudio()
    {
        applyEditingTemplate(true);
    }

    void saveEditingTemplate()
    {
        if (!finishInspectorEdit()) return;
        const auto folder = QDir(cazyStorageConfig().secondary).filePath("Templates");
        const auto chosen = chooseOutput("Save editing template",
            QDir::isAbsolutePath(folder) && QFileInfo(folder).isDir() ? QDir(folder).filePath("Editing template.json") : QString{},
            "Editing template (*.json)", "json");
        if (chosen.isEmpty())
            return;
        const auto keepCaption = hasSelection() && project.clips.at(selected).isTitle()
            && QMessageBox::question(this, "Save editing template", "Include the selected caption's wording?") == QMessageBox::Yes;
        const auto bytes = QJsonDocument(captureStudioTemplate(project, selected, keepCaption)).toJson();
        QSaveFile file(chosen);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            QMessageBox::warning(this, "Save editing template", "Could not write the editing template.");
            return;
        }
        statusBar()->showMessage("Editing template saved.", 5000);
    }

    void applyEditingTemplate(bool studioLibrary)
    {
        if (!finishInspectorEdit()) return;
        const auto initial = studioLibrary
            ? QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath("CazyStudio/editor_templates.json")
            : QDir(cazyStorageConfig().secondary).filePath("Templates");
        const auto chosen = QFileDialog::getOpenFileName(this, "Apply editing template", initial, "Editing template (*.json)");
        if (chosen.isEmpty())
            return;
        QFile file(chosen);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024) {
            QMessageBox::warning(this, "Apply editing template", "Could not read the editing template.");
            return;
        }
        auto settings = QJsonDocument::fromJson(file.readAll()).object();
        QString name = QFileInfo(file).completeBaseName();
        if (studioLibrary) {
            const auto entries = settings.value("templates").toObject();
            if (settings.value("version").toInt() != 1 || entries.isEmpty()) {
                QMessageBox::warning(this, "Apply editing template", "This Studio library has no supported templates.");
                return;
            }
            bool accepted = false;
            name = QInputDialog::getItem(this, "Apply editing template", "Studio template", entries.keys(), 0, false, &accepted);
            if (!accepted)
                return;
            settings = entries.value(name).toObject();
        }
        auto next = project;
        QString error;
        if (!applyStudioTemplate(next, settings, QFileInfo(file).dir(), error)) {
            QMessageBox::warning(this, "Apply editing template", error);
            return;
        }
        commit("Apply editing template", std::move(next), selected);
        statusBar()->showMessage("Applied editing template " + name + ".", 5000);
    }

    void editStudioMotion()
    {
        QDialog dialog(this);
        dialog.setWindowTitle("Studio Vector Motion");
        auto* form = new QFormLayout(&dialog);
        const auto presets = studioMotionPresets();
        auto* preset = new QComboBox(&dialog);
        preset->addItems({"Custom", "Off", "Smooth", "TikTok Silky", "Anime Ultra", "Extreme"});
        form->addRow("Preset", preset);
        auto* enabled = new QCheckBox("Enable Vector Motion", &dialog);
        form->addRow(enabled);
        QMap<QString, QDoubleSpinBox*> fields;
        struct Field { const char* key; const char* label; int minimum; int maximum; };
        for (const auto& spec : {Field{"amount", "Amount (%)", 0, 200}, Field{"shutter", "Shutter (degrees)", 0, 360},
                 Field{"sensitivity", "Sensitivity (%)", 0, 100}, Field{"max_distance", "Maximum distance", 1, 120},
                 Field{"ghost_guard", "Ghost guard (%)", 0, 100}}) {
            auto* field = new EditorNumberField<QDoubleSpinBox>(&dialog);
            field->setDecimals(2);
            field->setRange(spec.minimum, spec.maximum);
            fields.insert(spec.key, field);
            form->addRow(spec.label, field);
        }
        auto* quality = new QComboBox(&dialog);
        quality->addItems({"Fast", "Balanced", "High", "Ultra"});
        form->addRow("Optical flow quality", quality);
        auto* scene = new QCheckBox("Protect scene cuts", &dialog);
        form->addRow(scene);
        auto* edges = new QCheckBox("Protect frame edges", &dialog);
        form->addRow(edges);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        const auto load = [&](const QJsonObject& values) {
            const auto defaults = presets.value("Off").toObject();
            enabled->setChecked(values.value("enabled").toBool(defaults.value("enabled").toBool()));
            scene->setChecked(values.value("scene_guard").toBool(defaults.value("scene_guard").toBool()));
            edges->setChecked(values.value("edge_protection").toBool(defaults.value("edge_protection").toBool()));
            quality->setCurrentText(values.value("quality").toString(defaults.value("quality").toString()));
            for (auto field = fields.cbegin(); field != fields.cend(); ++field)
                field.value()->setValue(values.value(field.key()).toDouble(defaults.value(field.key()).toDouble()));
        };
        const auto controls = [&] {
            QJsonObject values{{"enabled", enabled->isChecked()}, {"scene_guard", scene->isChecked()},
                {"edge_protection", edges->isChecked()}, {"quality", quality->currentText()}};
            for (auto field = fields.cbegin(); field != fields.cend(); ++field)
                values.insert(field.key(), field.value()->value());
            return values;
        };
        load(project.studioMotion);
        const auto initial = controls();
        EditorDefaults::add(buttons, [&] {
            load(presets.value("Off").toObject());
            preset->setCurrentIndex(qMax(0, preset->findText("Off")));
        });
        for (auto field : fields)
            connect(field, &QDoubleSpinBox::valueChanged, &dialog, [preset] { preset->setCurrentIndex(0); });
        connect(quality, &QComboBox::activated, &dialog, [preset] { preset->setCurrentIndex(0); });
        for (auto* checkbox : {enabled, scene, edges})
            connect(checkbox, &QCheckBox::clicked, &dialog, [preset] { preset->setCurrentIndex(0); });
        connect(preset, &QComboBox::activated, &dialog, [&](int index) {
            if (index > 0) {
                load(presets.value(preset->itemText(index)).toObject());
                preset->setCurrentIndex(index);
            }
        });
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        const auto values = controls();
        if (values == initial) return;
        auto next = project;
        next.studioMotion = values;
        commit("Change Studio Vector Motion", std::move(next), selected);
    }

    QList<int> canvasForegroundSelection() const
    {
        QList<int> targets;
        for (int i = 0; i < project.clips.size(); ++i) {
            const auto& clip = project.clips.at(i);
            const bool included = multiSelection.isEmpty() ? i == selected : multiSelection.contains(i);
            if (included && clip.track >= 0 && !clip.isTitle()) targets.append(i);
        }
        return targets;
    }

    static void resizeForeground(EditClip& clip, double size)
    {
        if (qFuzzyCompare(size, clip.transform.scale)) return;
        const double ratio = size / clip.transform.scale;
        clip.transform.scale = size;
        for (auto& key : clip.keyframes)
            key.transform.scale = qBound(.05, key.transform.scale * ratio, 4.);
    }

    void configureCanvas()
    {
        if (!finishInspectorEdit()) return;
        static const QList<QSize> formats{{1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160},
            {1080, 1920}, {1440, 2560}, {2160, 3840}};
        QDialog dialog(this);
        dialog.setWindowTitle("Project properties");
        dialog.resize(540, 420);
        auto* outer = new QVBoxLayout(&dialog);
        auto* tabs = new QTabWidget(&dialog);
        auto* videoPage = new QWidget(tabs);
        auto* canvasPage = new QWidget(tabs);
        auto* form = new QFormLayout(videoPage);
        auto* canvasForm = new QFormLayout(canvasPage);
        tabs->addTab(videoPage, "Video");
        tabs->addTab(canvasPage, "Canvas");
        outer->addWidget(tabs, 1);
        auto* size = new QComboBox(&dialog);
        int chosen = -1;
        for (const auto& format : formats) {
            size->addItem(QString("%1 × %2").arg(format.width()).arg(format.height()), format);
            if (format == QSize(project.canvas.width, project.canvas.height))
                chosen = size->count() - 1;
        }
        if (chosen < 0) {
            size->addItem(QString("%1 × %2").arg(project.canvas.width).arg(project.canvas.height),
                QSize(project.canvas.width, project.canvas.height));
            chosen = size->count() - 1;
        }
        size->setCurrentIndex(chosen);
        auto* width = new EditorNumberField<QSpinBox>(&dialog);
        auto* height = new EditorNumberField<QSpinBox>(&dialog);
        width->setRange(16, 7680);
        height->setRange(16, 4320);
        width->setSingleStep(2);
        height->setSingleStep(2);
        width->setValue(project.canvas.width);
        height->setValue(project.canvas.height);
        const auto applySizePreset = [=](int) {
            const auto dimensions = size->currentData().toSize();
            if (dimensions.isValid()) {
                width->setValue(dimensions.width());
                height->setValue(dimensions.height());
            }
        };
        connect(size, &QComboBox::currentIndexChanged, &dialog, applySizePreset);
        auto* fit = new QComboBox(&dialog);
        fit->addItems({"Normal / Black (fit)", "Fill / Crop", "Auto Fill / Blurred video"});
        fit->setCurrentIndex(int(project.canvas.mode));
        auto* rate = new EditorNumberField<QSpinBox>(&dialog);
        rate->setRange(1, 240);
        rate->setValue(project.canvas.fps);
        auto* blur = new EditorNumberField<QSpinBox>(&dialog);
        blur->setRange(0, 100);
        blur->setValue(project.canvas.blur);
        auto* brightness = new EditorNumberField<QSpinBox>(&dialog);
        brightness->setRange(0, 150);
        brightness->setValue(project.canvas.brightness);
        auto* foreground = new EditorNumberField<QSpinBox>(&dialog);
        foreground->setRange(5, 400);
        foreground->setSuffix("%");
        auto targets = canvasForegroundSelection();
        if (targets.isEmpty() && multiSelection.isEmpty() && !hasSelection()) {
            for (int i = 0; i < project.clips.size(); ++i) {
                const auto& clip = project.clips.at(i);
                if (clip.track == 0 && !clip.isTitle() && playhead >= clip.timelineStartMs && playhead < clip.timelineEndMs()) {
                    targets.append(i);
                    break;
                }
            }
        }
        const auto reference = targets.contains(selected) ? selected : targets.value(0, -1);
        const int initialSize = reference >= 0 ? qRound(project.clips.at(reference).transform.scale * 100) : 165;
        const bool mixed = std::any_of(targets.begin(), targets.end(), [&](int i) {
            return !qFuzzyCompare(project.clips.at(i).transform.scale, project.clips.at(reference).transform.scale);
        });
        const int keepSizes = foreground->minimum() - 1;
        foreground->setObjectName("projectForegroundSize");
        if (mixed) {
            foreground->setMinimum(keepSizes);
            foreground->setSpecialValueText("Mixed (keep sizes)");
        }
        foreground->setValue(mixed ? keepSizes : initialSize);
        foreground->setEnabled(reference >= 0);
        bool applySize = false;
        connect(foreground, &QSpinBox::valueChanged, &dialog, [&](int) { applySize = true; });
        auto* quick = new QPushButton("TikTok • 1080 × 1920 / 60 FPS • Auto Fill", &dialog);
        connect(quick, &QPushButton::clicked, &dialog, [=, &applySize] {
            applySize = true;
            size->setCurrentIndex(size->findData(QSize(1080, 1920)));
            width->setValue(1080);
            height->setValue(1920);
            rate->setValue(60);
            fit->setCurrentIndex(int(CanvasMode::Blurred));
            blur->setValue(50);
            brightness->setValue(85);
            foreground->setValue(165);
        });
        auto* templates = new QComboBox(&dialog);
        templates->addItem("Custom project");
        QSettings saved;
        saved.beginGroup("projectPropertiesTemplates");
        for (const auto& key : saved.childKeys())
            templates->addItem(QString::fromUtf8(QByteArray::fromHex(key.toLatin1())), key);
        auto* saveTemplate = new QPushButton("Save template…", &dialog);
        auto* templateRow = new QHBoxLayout;
        templateRow->addWidget(templates, 1);
        templateRow->addWidget(saveTemplate);
        auto* deleteTemplate = new QPushButton("Delete", &dialog);
        templateRow->addWidget(deleteTemplate);
        connect(deleteTemplate, &QPushButton::clicked, &dialog, [=, &dialog] {
            if (templates->currentIndex() <= 0) return;
            if (QMessageBox::question(&dialog, "Delete template", "Delete " + templates->currentText() + "?") != QMessageBox::Yes) return;
            QSettings store;
            store.remove("projectPropertiesTemplates/" + templates->currentData().toString());
            templates->removeItem(templates->currentIndex());
            templates->setCurrentIndex(0);
        });
        form->addRow("Template", templateRow);
        form->addRow("Resolution preset", size);
        form->addRow("Width", width);
        form->addRow("Height", height);
        form->addRow("Frame rate (FPS)", rate);
        canvasForm->addRow(quick);
        canvasForm->addRow("Canvas mode", fit);
        canvasForm->addRow("Background blur", blur);
        canvasForm->addRow("Background brightness (%)", brightness);
        canvasForm->addRow(QString("Foreground size (%1 visual %2)").arg(targets.size())
            .arg(targets.size() == 1 ? "clip" : "clips"), foreground);
        connect(templates, &QComboBox::activated, &dialog, [=, &applySize](int index) {
            if (!index) return;
            QSettings store;
            const auto data = store.value("projectPropertiesTemplates/" + templates->currentData().toString()).toList();
            if (data.size() != 6) return;
            const auto dimensions = data[0].toSize();
            if (!dimensions.isValid()) return;
            if (size->findData(dimensions) < 0)
                size->addItem(QString("%1 × %2").arg(dimensions.width()).arg(dimensions.height()), dimensions);
            size->setCurrentIndex(size->findData(dimensions));
            width->setValue(dimensions.width());
            height->setValue(dimensions.height());
            rate->setValue(data[1].toInt());
            fit->setCurrentIndex(qBound(0, data[2].toInt(), 2));
            blur->setValue(data[3].toInt());
            brightness->setValue(data[4].toInt());
            if (data[5].isValid() && !data[5].isNull()) {
                foreground->setValue(data[5].toInt());
                applySize = true;
            } else {
                foreground->setValue(mixed ? keepSizes : initialSize);
                applySize = false;
            }
        });
        connect(saveTemplate, &QPushButton::clicked, &dialog, [=, &dialog] {
            bool ok = false;
            const auto name = QInputDialog::getText(&dialog, "Save project properties", "Template name",
                QLineEdit::Normal, "", &ok).trimmed();
            if (!ok || name.isEmpty() || name.size() > 100) return;
            const auto key = QString::fromLatin1(name.toUtf8().toHex());
            QSettings store;
            const auto path = "projectPropertiesTemplates/" + key;
            if (store.contains(path) && QMessageBox::question(&dialog, "Replace template", "Replace " + name + "?") != QMessageBox::Yes)
                return;
            if (width->value() % 2 || height->value() % 2) {
                QMessageBox::warning(&dialog, "Project properties", "Use even dimensions.");
                return;
            }
            store.setValue(path, QVariantList{QSize(width->value(), height->value()), rate->value(), fit->currentIndex(),
                blur->value(), brightness->value(), foreground->value() == keepSizes ? QVariant{} : QVariant(foreground->value())});
            if (templates->findData(key) < 0) templates->addItem(name, key);
            templates->setCurrentIndex(templates->findData(key));
        });
        auto* note = new QLabel("Apply, then use Edit framing in the preview to drag or scroll to resize the foreground.", &dialog);
        note->setWordWrap(true);
        canvasForm->addRow(note);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        EditorDefaults::add(buttons, [&] {
            const ProjectCanvas defaults;
            templates->setCurrentIndex(0);
            size->setCurrentIndex(size->findData(QSize(defaults.width, defaults.height)));
            width->setValue(defaults.width);
            height->setValue(defaults.height);
            rate->setValue(defaults.fps);
            fit->setCurrentIndex(int(defaults.mode));
            blur->setValue(defaults.blur);
            brightness->setValue(defaults.brightness);
            foreground->setValue(100);
            applySize = reference >= 0;
        })->setToolTip("Restore project video and canvas defaults, including 100% foreground size for the selected clips.");
        outer->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            if (width->value() % 2 || height->value() % 2) {
                QMessageBox::warning(&dialog, "Project properties", "Use even dimensions.");
                tabs->setCurrentIndex(0);
                return;
            }
            dialog.accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        auto next = project;
        const auto dimensions = QSize(width->value(), height->value());
        next.canvas = {dimensions.width(), dimensions.height(), rate->value(), CanvasMode(fit->currentIndex()),
            blur->value(), brightness->value()};
        if (applySize && foreground->value() != keepSizes)
            for (int index : targets)
                resizeForeground(next.clips[index], foreground->value() / 100.);
        const int focus = hasSelection() ? selected : reference;
        commit("Change project canvas", std::move(next), focus, multiSelection);
        if (reference >= 0) {
            framingButton->setChecked(true);
            refreshFraming();
        }
    }

    QPair<qint64, qint64> qualityTimelineRange(int scope = 1) const
    {
        if (scope == 0) return {project.firstEventMs(), project.durationMs()};
        const auto markedStart = qMax<qint64>(0, copilotContext.rangeStartMs);
        const auto markedEnd = qMin(project.durationMs(), copilotContext.rangeEndMs);
        if (scope == 1)
            return copilotContext.rangeStartMs >= 0 && markedEnd > markedStart
                ? QPair<qint64, qint64>{markedStart, markedEnd} : QPair<qint64, qint64>{0, 0};
        qint64 first = project.durationMs(), last = 0;
        for (int index : selectedClipIndices()) {
            if (index < 0 || index >= project.clips.size()) continue;
            first = qMin(first, project.clips[index].timelineStartMs);
            last = qMax(last, project.clips[index].timelineEndMs());
        }
        if (last <= first) return {0, 0};
        return {first, last};
    }

    bool isProjectSource(const QString& path) const
    {
        if (path.isEmpty()) return false;
        const QFileInfo destination(path);
        const auto canonical = destination.canonicalFilePath();
        const auto storage = cazyStorageConfig();
        const auto samePath = [&](const QString& asset) {
            const QFileInfo original(asset);
            return destination.absoluteFilePath().compare(original.absoluteFilePath(), Qt::CaseInsensitive) == 0
                || (!canonical.isEmpty() && canonical.compare(original.canonicalFilePath(), Qt::CaseInsensitive) == 0);
        };
        const auto matches = [&](const QString& asset) {
            if (asset.isEmpty()) return false;
            if (samePath(asset)) return true;
            if (canonical.isEmpty()) return false;
            const auto resolved = resolveCazyAsset(asset, storage);
            return resolved != asset && samePath(resolved);
        };
        for (const auto& clip : project.clips)
            if (matches(clip.path)) return true;
        for (const auto& asset : project.media)
            if (matches(asset)) return true;
        return false;
    }

    QualityLab* createQualityLab()
    {
        auto* lab = new QualityLab(this);
        lab->setSourceGuard([this](const QString& path) { return isProjectSource(path); });
        return lab;
    }

    void configureQualityLab()
    {
        const bool initial = !qualityLab || !qualityLab->hasTimelineProvider();
        if (!qualityLab) qualityLab = createQualityLab();
        qualityLab->setTestSource([this] {
            if (!finishInspectorEdit()) return QualityTest::Source{};
            return QualityTest::Source{project.clips, qualityTimelineRange(qualityLab->timelineScope()),
                project.canvas.fps, playhead};
        });
        qualityLab->setTimelineProvider([this](std::function<void(bool, const QString&)> done) {
            if (!finishInspectorEdit()) {
                done(false, "Fix or revert the pending clip settings before rendering.");
                return;
            }
            if (project.clips.isEmpty() || !timelineQualityDirectory.isValid()) {
                done(false, "Add clips to the timeline first.");
                return;
            }
            ExportSettings settings;
            settings.width = project.canvas.width;
            settings.height = project.canvas.height;
            settings.fps = project.canvas.fps;
            settings.canvas = project.canvas;
            settings.masterVolume = project.masterVolume;
            settings.trackVolumes = project.trackVolumes;
            settings.trackAudioEffects = project.trackAudioEffects;
            settings.studioFx = project.studioFx;
            settings.studioMotion = project.studioMotion;
            settings.studioEncodeProfile = "High";
            settings.quality = 12;
            const auto [first, last] = qualityLab->renderRange(qualityTimelineRange(qualityLab->timelineScope()));
            if (last <= first) { done(false, "Choose a nonempty timeline export range."); return; }
            settings.setTimelineRange(first, last);
            const auto storage = cazyStorageConfig();
            for (const auto& clip : project.clips) {
                if (clip.path.isEmpty() || clip.timelineEndMs() <= first || clip.timelineStartMs >= last)
                    continue;
                if (!QFileInfo(resolveCazyAsset(clip.path, storage)).isFile()) {
                    done(false, tr("Missing media: %1. Use File > Relink missing media.")
                        .arg(QFileInfo(clip.path).fileName()));
                    return;
                }
            }
            const auto path = timelineQualityDirectory.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".mp4");
            auto* job = new VideoExport(this);
            auto* dialog = new QProgressDialog("Preparing edited timeline…", "Cancel", 0, 100, qualityLab);
            dialog->setWindowTitle("Quality Lab");
            dialog->setAutoClose(false);
            dialog->setMinimumDuration(0);
            connect(dialog, &QProgressDialog::canceled, job, &VideoExport::cancel);
            connect(job, &VideoExport::progressChanged, dialog, &QProgressDialog::setValue);
            connect(job, &VideoExport::stageChanged, dialog, &QProgressDialog::setLabelText);
            connect(job, &VideoExport::finished, this, [job, dialog, path, done](bool ok, const QString& detail) {
                dialog->deleteLater();
                job->deleteLater();
                if (!ok) QFile::remove(path);
                done(ok, ok ? path : detail);
            });
            stopPlayback();
            dialog->show();
            job->start(project.clips, path, settings);
        }, [this] {
            const auto [first, last] = qualityLab->renderRange(qualityTimelineRange(qualityLab->timelineScope()));
            if (last <= first) return tr("Edited timeline export range is empty");
            return tr("Edited timeline  |  %1 to %2  |  %3 duration  |  %4 x %5, %6 fps")
                .arg(timeText(first), timeText(last), timeText(last - first))
                .arg(project.canvas.width).arg(project.canvas.height).arg(project.canvas.fps);
        }, [this] {
            // The Lab can stay open while the clip changes. Commit before
            // capturing its expected length as well as before rendering.
            if (!finishInspectorEdit()) return QJsonObject{};
            const auto [first, last] = qualityLab->renderRange(qualityTimelineRange(qualityLab->timelineScope()));
            return QJsonObject{{"width", project.canvas.width}, {"height", project.canvas.height},
                {"durationMs", last - first}};
        }, [this] { return project.canvas.fps; });
        if (initial && !project.finishingRecipe.isEmpty())
            qualityLab->changeDelivery(qualityLab->deliveryState(), qualityLab->deliveryFor(project.finishingRecipe));
    }

    void openQualityLab()
    {
        if (!finishInspectorEdit()) return;
        configureQualityLab();
        qualityLab->show();
        qualityLab->raise();
        qualityLab->activateWindow();

    }

    void exportProject() { openQualityLab(); }

    void exportTimeline(bool qualityTimeline, bool preferSelection = false)
    {
        if (project.clips.isEmpty() || !finishInspectorEdit()) return;
        if (exporter.isRunning() || neuralExportActive) {
            statusBar()->showMessage("Finish or cancel the active render first.", 5000);
            return;
        }
        if (qualityTimeline && qualityLab && qualityLab->busy()) {
            statusBar()->showMessage("Quality Lab is busy.", 5000);
            return;
        }
        if (manualRenderer.isRunning()) {
            statusBar()->showMessage("Finish or cancel the pre-render before exporting.", 5000);
            return;
        }
        if (!VideoExport::isAvailable()) {
            QMessageBox::warning(this, "Export MP4", "The bundled media tools could not be opened.");
            return;
        }
        QDialog dialog(this);
        dialog.setWindowTitle(qualityTimeline ? "Prepare timeline for Quality Lab" : "MP4 export settings");
        auto* form = new QFormLayout(&dialog);
        if (qualityTimeline) {
            auto* explanation = new QLabel("Render an edited timeline snapshot first, preserving speed, velocity curves, titles, transitions, audio and effects. Quality Lab will process this snapshot, not the original footage.", &dialog);
            explanation->setWordWrap(true);
            form->addRow(explanation);
        }
        auto options = [&dialog, form](const QString& label, const QStringList& entries, int chosen) {
            auto* box = new QComboBox(&dialog);
            box->addItems(entries);
            box->setCurrentIndex(chosen);
            form->addRow(label, box);
            return box;
        };
        auto* size = options("Resolution", {"720p", "1080p", "1440p", "2160p (4K)", "1080 × 1920 (vertical)", "Project canvas"},
            project.canvas == ProjectCanvas{} ? 1 : 5);
        auto* rate = options("Frames per second", {"24", "25", "30", "50", "60", "120", "240"}, 2);
        const auto canvasRate = QString::number(project.canvas.fps);
        if (rate->findText(canvasRate) < 0)
            rate->addItem(canvasRate);
        rate->setCurrentText(canvasRate);
        auto* quality = options("Quality", {"High", "Balanced", "Small file"}, 1);
        const auto studioQuality = project.templateRender.value("quality").toString();
        for (const auto& profile : {QString("High"), QString("Balanced"), QString("Smaller File"),
                QString("TikTok Optimized"), QString("TikTok Ultra"), QString("TikTok Maximum")}) {
            quality->addItem("Studio HQ · " + profile, profile);
            if (profile == studioQuality)
                quality->setCurrentIndex(quality->count() - 1);
        }
        auto* recipeHint = new QLabel(&dialog);
        recipeHint->setWordWrap(true);
        form->addRow(recipeHint);
        const auto applyQuality = [quality, size, rate, recipeHint] {
            const auto profile = quality->currentData().toString();
            const bool tiktok = profile.startsWith("TikTok");
            size->setEnabled(!tiktok);
            rate->setEnabled(!tiktok);
            if (tiktok) {
                size->setCurrentIndex(4);
                rate->setCurrentText("60");
                const int mbps = profile == "TikTok Optimized" ? 12 : profile == "TikTok Ultra" ? 20 : 35;
                recipeHint->setText(QString("Studio HQ H.264 · %1 Mbps target · 1080 × 1920 / 60 FPS").arg(mbps));
            } else if (!profile.isEmpty())
                recipeHint->setText("Studio HQ H.264 · quality-based encoding with adaptive quantization.");
            else
                recipeHint->setText("Native Cazy AI encoding.");
        };
        connect(quality, &QComboBox::currentIndexChanged, &dialog, [applyQuality](int) { applyQuality(); });
        applyQuality();
        auto* framing = options("Canvas framing", {"Normal / Black (fit)", "Fill / Crop", "Auto Fill / Blurred video"}, int(project.canvas.mode));
        auto* framingHint = new QLabel("Use Auto Fill to keep the full landscape image over a blurred portrait background.", &dialog);
        framingHint->setWordWrap(true);
        form->addRow(framingHint);
        bool framingExplicit = false;
        const auto suggestFraming = [&, this] {
            if (framingExplicit) return;
            const bool portrait = size->currentIndex() == 4 || (size->currentIndex() == 5 && project.canvas.height > project.canvas.width);
            const bool landscapeProject = project.canvas.width > project.canvas.height;
            framing->setCurrentIndex(portrait && landscapeProject && project.canvas.mode == CanvasMode::Fit
                ? int(CanvasMode::Blurred) : int(project.canvas.mode));
        };
        connect(framing, &QComboBox::activated, &dialog, [&](int) { framingExplicit = true; });
        connect(size, &QComboBox::currentIndexChanged, &dialog, [suggestFraming](int) { suggestFraming(); });
        suggestFraming();
        auto* encoder = options("Encoder", {"Automatic (NVIDIA if available)", "Software"}, 0);
        auto* pipeline = options("Processing pipeline", {"NVIDIA Fast", "Standard editor", "AI Anime (Real-ESRGAN)",
            "AI General (Real-ESRGAN)", "RIFE AI + Anime"}, 0);
        auto* sampling = options("AI sampling", {"Fast (30 FPS)", "Balanced (60 FPS)", "Every output frame"}, 2);
        pipeline->setCurrentText(project.templateRender.value("pipeline").toString("NVIDIA Fast"));
        sampling->setCurrentText(project.templateRender.value("sampling").toString("Every output frame"));
        if (qualityTimeline) {
            pipeline->setCurrentIndex(0);
            pipeline->setEnabled(false);
            quality->setCurrentIndex(0);
            quality->setEnabled(false);
            recipeHint->setText("High-quality timeline master for further processing; final encoding is chosen in Quality Lab.");
        }
        const auto toggleSampling = [=] { sampling->setEnabled(pipeline->currentIndex() >= 2); };
        connect(pipeline, &QComboBox::currentIndexChanged, &dialog, [=](int) { toggleSampling(); });
        toggleSampling();
        const auto start = qMax<qint64>(0, copilotContext.rangeStartMs);
        const auto end = qMin(project.durationMs(), copilotContext.rangeEndMs);
        auto* region = options("Range", {"Entire timeline"}, 0);
        region->setObjectName("exportRange");
        qint64 contentStart = project.durationMs();
        for (const auto& clip : project.clips)
            contentStart = qMin(contentStart, clip.timelineStartMs);
        if (contentStart > 0 && contentStart < project.durationMs()) {
            region->addItem("Content only — skip leading empty space (" + timeText(contentStart) + ")", "content");
            region->setCurrentIndex(region->findData("content"));
        }
        if (end > start)
            region->addItem("Marked range - " + timeText(start) + " to " + timeText(end), "marked");
        qint64 selectionStart = project.durationMs(), selectionEnd = 0;
        auto selection = multiSelection;
        if (hasSelection()) selection.insert(selected);
        for (int index : selection) {
            const auto& clip = project.clips.at(index);
            selectionStart = qMin(selectionStart, clip.timelineStartMs);
            selectionEnd = qMax(selectionEnd, clip.timelineEndMs());
        }
        if (selectionEnd > selectionStart) {
            region->addItem("Selected clip time range - " + timeText(selectionStart) + " to " + timeText(selectionEnd), "selection");
            if (qualityTimeline && preferSelection) region->setCurrentIndex(region->findData("selection"));
        }
        if (qualityTimeline && !preferSelection) region->setCurrentIndex(0);
        auto* estimate = new QLabel(&dialog);
        estimate->setWordWrap(true);
        form->addRow(estimate);
        const auto updateEstimate = [=, this] {
            const auto profile = quality->currentData().toString();
            const double seconds = (region->currentData() == "content" ? project.durationMs() - contentStart :
                region->currentData() == "marked" ? end - start :
                region->currentData() == "selection" ? selectionEnd - selectionStart : project.durationMs()) / 1000.;
            const int mbps = profile == "TikTok Optimized" ? 12 : profile == "TikTok Ultra" ? 20 : profile == "TikTok Maximum" ? 35 : 0;
            estimate->setText(QString("Duration %1 s · ").arg(seconds, 0, 'f', 2) +
                (mbps ? QString("Estimated %1 MB").arg(seconds * (mbps + .192) / 8., 0, 'f', 1) : "File size depends on source complexity"));
        };
        connect(region, &QComboBox::currentIndexChanged, &dialog, [=](int) { updateEstimate(); });
        connect(quality, &QComboBox::currentIndexChanged, &dialog, [=](int) { updateEstimate(); });
        updateEstimate();
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        const int initialRange = region->currentIndex();
        EditorDefaults::add(buttons, [&] {
            framingExplicit = false;
            quality->setCurrentIndex(qualityTimeline ? 0 : 1);
            size->setCurrentIndex(project.canvas == ProjectCanvas{} ? 1 : 5);
            rate->setCurrentText(canvasRate);
            encoder->setCurrentIndex(0);
            pipeline->setCurrentIndex(0);
            sampling->setCurrentIndex(2);
            region->setCurrentIndex(initialRange);
            suggestFraming();
            updateEstimate();
        });
        auto* saveOnly = buttons->addButton("Save settings only", QDialogButtonBox::ActionRole);
        saveOnly->setVisible(!qualityTimeline);
        bool saveSettingsOnly = false;
        connect(saveOnly, &QPushButton::clicked, &dialog, [&] { saveSettingsOnly = true; dialog.accept(); });
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        const int heights[] = {720, 1080, 1440, 2160};
        const int qualities[] = {16, 20, 27};
        ExportSettings settings;
        if (size->currentIndex() == 5) {
            settings.width = project.canvas.width;
            settings.height = project.canvas.height;
        } else if (size->currentIndex() == 4) {
            settings.width = 1080;
            settings.height = 1920;
        } else {
            settings.height = heights[size->currentIndex()];
            settings.width = 16 * settings.height / 9;
        }
        settings.fps = rate->currentText().toInt();
        settings.studioEncodeProfile = quality->currentData().toString();
        settings.quality = settings.studioEncodeProfile.isEmpty() ? qualities[quality->currentIndex()]
            : studioTemplateQuality(settings.studioEncodeProfile);
        settings.preferHardware = encoder->currentIndex() == 0;
        if (region->currentData() == "content") {
            settings.setTimelineRange(contentStart, project.durationMs());
        } else if (region->currentData() == "selection") {
            settings.setTimelineRange(selectionStart, selectionEnd);
        } else if (region->currentData() == "marked") {
            settings.setTimelineRange(start, end);
        }
        settings.masterVolume = project.masterVolume;
        settings.canvas = project.canvas;
        settings.canvas.width = settings.width;
        settings.canvas.height = settings.height;
        settings.canvas.fps = settings.fps;
        settings.canvas.mode = CanvasMode(framing->currentIndex());
        settings.trackVolumes = project.trackVolumes;
        settings.trackAudioEffects = project.trackAudioEffects;
        settings.studioFx = project.studioFx;
        settings.studioMotion = project.studioMotion;
        const bool neural = !qualityTimeline && pipeline->currentIndex() >= 2;
        if (neural && (settings.studioEncodeProfile.startsWith("TikTok") || activeStudioMotion(settings.studioMotion))) {
            QMessageBox::warning(this, "Neural pipeline", "Use NVIDIA Fast or Standard editor for TikTok bitrate profiles and project vector motion blur, as in Cazy Studio.");
            return;
        }
        if (saveSettingsOnly) {
            auto next = project;
            next.canvas = settings.canvas;
            next.templateRender.insert("quality", settings.studioEncodeProfile);
            next.templateRender.insert("pipeline", pipeline->currentText());
            next.templateRender.insert("sampling", sampling->currentText());
            commit("Save export settings", std::move(next), selected, multiSelection);
            return;
        }
        if (pipeline->currentIndex() == 1) settings.preferHardware = false;
        QString path;
        if (!qualityTimeline)
            path = chooseOutput("Export timeline as MP4",
            QDir(cazyExportsDirectory()).filePath(projectPath.isEmpty() ? "Cazy Edit.mp4" : QFileInfo(projectPath).completeBaseName() + ".mp4"),
            "MP4 video (*.mp4)", "mp4");
        if (!qualityTimeline && path.isEmpty())
            return;
        if (!qualityTimeline && isProjectSource(path)) {
            QMessageBox::warning(this, "Export", "Choose an output different from the original footage.");
            return;
        }
        if (qualityTimeline || neural) {
            if (!timelineQualityDirectory.isValid()) {
                QMessageBox::warning(this, "Quality Lab", "Could not create timeline master cache.");
                return;
            }
            timelineMasterPath = timelineQualityDirectory.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".mp4");
            timelineQualityMode = qualityTimeline;
            timelineNeuralDestination = neural ? path : QString{};
            const int targetFps = settings.fps;
            int baseFps = targetFps;
            if (neural && pipeline->currentIndex() == 4) {
                double sourceRate = 0;
                for (const auto& clip : project.clips)
                    if (clip.track >= 0 && !clip.isTitle() && !isStillImage(clip.path))
                        sourceRate = qMax(sourceRate, readSourceFormat({clip.path}, cazyStorageConfig()).fps * clip.speed);
                if (sourceRate > 0) baseFps = qBound(1, qRound(sourceRate), targetFps);
                if (baseFps < targetFps && !QList<int>{30,60,120,240}.contains(targetFps)) {
                    QMessageBox::warning(this, "RIFE", "RIFE output must be 30, 60, 120 or 240 FPS.");
                    timelineMasterPath.clear();
                    timelineNeuralDestination.clear();
                    return;
                }
            }
            timelineNeuralRecipe = QJsonObject{{"preset", "Clean"}, {"resolution", "Source"},
                {"fps", baseFps < targetFps ? targetFps : 0},
                {"frame_method", baseFps < targetFps ? "RIFE AI" : "Native / Duplicate"},
                {"upscale", pipeline->currentIndex() == 3 ? "Real-ESRGAN General" : "Real-ESRGAN Anime"},
                {"ai_speed", sampling->currentText()}, {"encoder", "Auto / NVIDIA NVENC"},
                {"quality", "Maximum"}, {"fit", "Fit / black bars"}, {"sharpen", 0},
                {"saturation", 100}, {"contrast", 100}, {"denoise", 0}, {"motion_blur", 0},
                {"restoration_model", "Off"}, {"start", 0}, {"duration", 0}};
            settings.fps = baseFps;
            settings.canvas.fps = baseFps;
            settings.studioEncodeProfile = "High";
            settings.quality = 12;
            path = timelineMasterPath;
            // Prevent another Quality Lab job from replacing the snapshot while
            // the editor is rendering it. Re-enable in the completion handler.
            if (qualityTimeline && qualityLab) qualityLab->setEnabled(false);
        }
        stopPlayback();
        draftPlayer.stopWarming();
        exportElapsed.restart();
        exportPercent = 0;
        exportStage = "Preparing render";
        exportDialog = new QProgressDialog("Preparing render…", "Cancel", 0, 100, this);
        exportDialog->setWindowTitle("Cazy AI render progress");
        exportDialog->setWindowModality(Qt::NonModal);
        exportDialog->setAutoClose(false);
        exportDialog->setAutoReset(false);
        exportDialog->setMinimumDuration(0);
        exportDialog->resize(520, 150);
        connect(exportDialog, &QProgressDialog::canceled, &exporter, &VideoExport::cancel);
        exportDialog->setValue(0);
        exportDialog->show();
        updateExportProgress();
        exportProgressTimer.start(1000);
        progress->setValue(0);
        progress->show();
        cancelExport->show();
        statusBar()->showMessage("Exporting timeline…");
        exporter.start(project.clips, path, settings);
        updateControls();
    }

    // Explicit Apply, leaving the inspector and autosave must use identical
    // timing and group rules. A recovery snapshot never changes selection,
    // playback, the undo stack or the inspector's current keyframe.
    bool buildInspectorEdit(EditProject& next, const EditClip& edit, QString& error) const
    {
        if (!hasSelection() || !inspector->editing(project.clips.at(selected))) {
            error = "This clip changed. Review the current settings before applying.";
            return false;
        }
        if (edit.timelineEndMs() > EditProject::maxTimelineMs) {
            error = "Shorten the clip to keep it inside the timeline.";
            return false;
        }
        if (!edit.isTitle() && edit.endMs != project.clips.at(selected).endMs) {
            for (const int index : linkedClipGroup(project, selected)) {
                const auto available = project.clips.at(index).sourceDurationMs;
                if (available > 0 && edit.endMs > available) {
                    error = "Choose an out point within the duration of all linked clips.";
                    return false;
                }
            }
        }
        if (!applyInspectorTiming(next, selected, edit, error)) return false;
        if (edit.track >= 0 && !qFuzzyCompare(project.clips.at(selected).transform.scale, edit.transform.scale)) {
            for (const int index : multiSelection) {
                if (index != selected && index >= 0 && index < next.clips.size() && next.clips.at(index).track >= 0)
                    resizeForeground(next.clips[index], edit.transform.scale);
            }
        }
        return true;
    }

    bool reportInspectorError(const QString& error = {})
    {
        if (!error.isEmpty()) inspector->showDraftError(error);
        statusBar()->showMessage(error.isEmpty() ? "Fix or revert your pending clip settings first." : error, 8000);
        timeline->setSelectedClip(selected);
        timeline->setSelectedClips(multiSelection);
        return false;
    }

    bool applyInspectorEdit(const EditClip& edit)
    {
        if (applyingInspector) return false;
        auto next = project;
        QString error;
        if (!buildInspectorEdit(next, edit, error)) return reportInspectorError(error);
        if (next == project) {
            const auto& clip = project.clips.at(selected);
            inspector->setClip(clip, clip.sourceDurationMs);
            return true;
        }
        const QScopedValueRollback<bool> guard(applyingInspector, true);
        commit("Clip settings", std::move(next), selected, multiSelection);
        return true;
    }

    bool finishInspectorEdit()
    {
        if (applyingInspector) return false;
        if (!inspector->hasDraft()) return true;
        EditClip edit;
        if (!inspector->readDraft(edit, true)) return reportInspectorError();
        return applyInspectorEdit(edit);
    }

    void commit(const QString& title, EditProject next, int newSelection, const QSet<int>& group = {},
                std::optional<qint64> newHead = {}, std::function<void(bool)> updateDelivery = {})
    {
        if (next == project && !updateDelivery)
            return;
        if (!applyingInspector && inspector->hasDraft()) {
            // An unrelated operation may have been prepared from the old
            // project. Never let it write stale clips over a newer edit.
            if (next.clips != project.clips) {
                reportInspectorError("Apply or revert the pending clip settings, then retry this edit.");
                return;
            }
            if (!finishInspectorEdit()) return;
            next.clips = project.clips;
        }
        const int oldSelection = selected;
        const auto oldHead = newHead ? std::optional<qint64>(playhead) : std::nullopt;
        history.push(new Change(title, [this, before = project, oldSelection, beforeGroup = multiSelection, oldHead, updateDelivery] {
            project = before;
            selected = oldSelection;
            multiSelection = beforeGroup;
            if (oldHead) playhead = *oldHead;
            if (updateDelivery) updateDelivery(false);
            refresh();
        }, [this, after = std::move(next), newSelection, group, newHead, updateDelivery] {
            project = after;
            selected = newSelection;
            multiSelection = group;
            if (newHead) playhead = *newHead;
            if (updateDelivery) updateDelivery(true);
            refresh();
        }));
    }

    void refresh(bool reset = false)
    {
        if (reset) {
            paused.clear();
            preview.clear();
            draftPlayer.clear();
        }
        timelineDuration = project.durationMs();
        resetDraftMeter();
        stopPlayback();
        invalidateManualPreviews(!reset);
        ++revision;
        library->sync(project,reset);
        if (!project.containsTrack(targetTrack))
            targetTrack = 0;
        timeline->setTrackCounts(project.videoTracks, project.audioTracks);
        timeline->setTrackVolumes(project.trackVolumes);
        timeline->setClips(project.clips);
        timeline->setFrameRate(project.canvas.fps);
        timeline->setBeatMarkers(timelineBeats(project));
        QList<qint64> confirmedEvents;
        for (const auto& clip : std::as_const(project.clips))
            if (clip.track >= 0)
                for (const auto& marker : clip.gameplayMarkers)
                    if (marker.sourceMs >= clip.startMs && marker.sourceMs < clip.endMs)
                        confirmedEvents.append(clip.timelineStartMs + qRound64(clip.localTimeForSource(marker.sourceMs)));
        timeline->setGameplayMarkers(confirmedEvents);
        timeline->setTimelineMarkers(project.markers);
        timeline->setSelectedClip(hasSelection() ? selected : -1);
        timeline->setSelectedClips(multiSelection);
        if (hasSelection()) {
            const auto& clip = project.clips.at(selected);
            targetTrack = clip.track;
            inspector->setClip(clip, clip.sourceDurationMs);
        } else {
            selected = -1;
            inspector->clear();
        }
        timeline->setSelectedTrack(targetTrack);
        // Clip retiming/trimming can change the bounds of a double-clicked range.
        // Keep the selected playback range in sync with the current project.
        if (playSelectedRange && rangeFollowsClips) {
            qint64 start = project.durationMs(), end = 0;
            for (int index : selectedClipIndices()) {
                const auto& clip = project.clips.at(index);
                start = qMin(start, clip.timelineStartMs);
                end = qMax(end, clip.timelineEndMs());
            }
            copilotContext.rangeStartMs = end > start ? start : -1;
            copilotContext.rangeEndMs = end > start ? end : -1;
            showCopilotRange();
        }
        seek(reset ? 0 : playhead);
        updateTitle();
    }

    void updateTitle()
    {
        const auto name = projectPath.isEmpty() ? QString("Untitled") : QFileInfo(projectPath).completeBaseName();
        setWindowTitle(name + "[*] · " CAZY_EDITION " v" CAZY_DISPLAY_VERSION);
        setWindowModified(hasUnsavedChanges());
    }

    void rippleTrimAtCursor(RippleEdge edge)
    {
        if (!finishInspectorEdit()) return;
        auto candidates = multiSelection;
        if (candidates.isEmpty() && hasSelection()) candidates.insert(selected);
        auto next = project;
        const auto result = rippleToPlayhead(next, candidates, targetTrack, playhead, edge);
        if (!result) {
            statusBar()->showMessage(result.error, 6500);
            return;
        }
        commit(edge == RippleEdge::Head ? "Ripple trim start to playhead" : "Ripple trim end to playhead",
               std::move(next), selected, multiSelection, result.cursorMs);
        const auto removed = result.frames == 1 ? tr("1 frame") : tr("%1 frames").arg(result.frames);
        const auto tracks = result.channels == 1 ? tr("1 track") : tr("%1 tracks").arg(result.channels);
        statusBar()->showMessage(tr("Ripple trim removed %1 on %2.").arg(removed, tracks), 4500);
    }

    void rippleTrimEnd()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection()) return;
        const auto index = selected;
        const auto group = linkedEvents(index);
        const auto& primary = project.clips.at(index);
        const auto boundary = primary.timelineEndMs();
        QSet<int> rippleTracks;
        QSet<int> downstream;
        qint64 minimum = -EditProject::maxTimelineMs, maximum = EditProject::maxTimelineMs - boundary;
        const auto reject = [this] {
            statusBar()->showMessage("Ripple trim needs matching linked media and a clear cut on each affected track.", 6000);
        };
        for (int item : group) {
            const auto& clip = project.clips.at(item);
            if (clip.path.isEmpty() || clip.speed != 1 || !clip.velocity.isEmpty()
                || clip.sourceDurationMs <= 0 || clip.timelineEndMs() != boundary) {
                reject();
                return;
            }
            rippleTracks.insert(clip.track);
            const EditFrameGrid grid{project.canvas.fps};
            minimum = qMax(minimum, grid.moved(clip.timelineStartMs, 1) - clip.timelineEndMs());
            maximum = qMin(maximum, clip.sourceDurationMs - clip.endMs);
        }
        for (int i = 0; i < project.clips.size(); ++i) {
            const auto& clip = project.clips.at(i);
            if (group.contains(i) || !rippleTracks.contains(clip.track)) continue;
            if (clip.timelineStartMs >= boundary) {
                downstream.insert(i);
                maximum = qMin(maximum, EditProject::maxTimelineMs - clip.timelineEndMs());
            } else if (clip.timelineEndMs() > primary.timelineStartMs) {
                reject();
                return;
            }
        }
        for (int item : downstream)
            for (int linked : linkedEvents(item))
                if (!downstream.contains(linked)) {
                    reject();
                    return;
                }
        const EditFrameGrid frameGrid{project.canvas.fps};
        const auto anchor = boundary;
        const auto firstFrame = frameGrid.firstOffset(anchor, minimum);
        const auto lastFrame = frameGrid.lastOffset(anchor, maximum);
        if (firstFrame > lastFrame || (firstFrame == 0 && lastFrame == 0)) {
            statusBar()->showMessage("There is no room to ripple trim this clip.", 5000);
            return;
        }
        const auto original = project;
        bool accepted = false;
        const auto frames = QInputDialog::getInt(this, "Ripple trim clip end",
            "Trim offset (project frames)", 0, firstFrame, lastFrame, 1, &accepted);
        if (!accepted || frames == 0 || original != project) return;
        const auto offset = frameGrid.moved(anchor, frames) - anchor;
        auto next = project;
        for (int item : group) {
            auto& clip = next.clips[item];
            trimClip(clip, clip.startMs, clip.endMs + offset, clip.timelineStartMs);
        }
        for (int item : downstream)
            next.clips[item].timelineStartMs += offset;
        commit("Ripple trim clip end", std::move(next), index, multiSelection);
    }

    void slideClip()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection()) return;
        const auto index = selected;
        const auto group = linkedEvents(index);
        QList<QPair<int, int>> neighbors;
        QSet<int> adjusted;
        qint64 minimum = -EditProject::maxTimelineMs, maximum = EditProject::maxTimelineMs;
        const auto reject = [this] {
            statusBar()->showMessage("Slide needs touching neighbors with source handles and matching linked tracks.", 6000);
        };
        for (int item : group) {
            const auto& clip = project.clips.at(item);
            int left = -1, right = -1;
            for (int i = 0; i < project.clips.size(); ++i) {
                if (i == item) continue;
                const auto& other = project.clips.at(i);
                if (other.track != clip.track) continue;
                if (other.timelineEndMs() == clip.timelineStartMs && left == -1)
                    left = i;
                else if (other.timelineStartMs == clip.timelineEndMs() && right == -1)
                    right = i;
                else if (other.timelineEndMs() >= clip.timelineStartMs && other.timelineStartMs <= clip.timelineEndMs()) {
                    reject();
                    return;
                }
            }
            if (left < 0 || right < 0) {
                reject();
                return;
            }
            const auto& a = project.clips.at(left);
            const auto& b = project.clips.at(right);
            if (a.path.isEmpty() || b.path.isEmpty() || a.speed != 1 || b.speed != 1
                || !a.velocity.isEmpty() || !b.velocity.isEmpty() || a.sourceDurationMs <= 0) {
                reject();
                return;
            }
            for (int i = 0; i < project.clips.size(); ++i) {
                if (i == item || i == left || i == right) continue;
                const auto& other = project.clips.at(i);
                if (other.track == clip.track && other.timelineEndMs() > a.timelineStartMs
                    && other.timelineStartMs < b.timelineEndMs()) {
                    reject();
                    return;
                }
            }
            const EditFrameGrid grid{project.canvas.fps};
            minimum = qMax(minimum, qMax(grid.moved(a.timelineStartMs, 1) - a.timelineEndMs(), -b.startMs));
            maximum = qMin(maximum, qMin(a.sourceDurationMs - a.endMs,
                grid.moved(b.timelineEndMs(), -1) - b.timelineStartMs));
            neighbors.append({left, right});
            adjusted.insert(left);
            adjusted.insert(right);
        }
        for (int item : adjusted)
            for (int linked : linkedEvents(item))
                if (!adjusted.contains(linked)) {
                    reject();
                    return;
                }
        const EditFrameGrid frameGrid{project.canvas.fps};
        const auto anchor = project.clips.at(index).timelineStartMs;
        const auto firstFrame = frameGrid.firstOffset(anchor, minimum);
        const auto lastFrame = frameGrid.lastOffset(anchor, maximum);
        if (firstFrame > lastFrame || (firstFrame == 0 && lastFrame == 0)) {
            statusBar()->showMessage("The adjacent source clips have no room to slide.", 5000);
            return;
        }
        const auto original = project;
        bool accepted = false;
        const auto frames = QInputDialog::getInt(this, "Slide clip", "Timeline offset (project frames)",
            0, firstFrame, lastFrame, 1, &accepted);
        if (!accepted || frames == 0 || original != project) return;
        const auto offset = frameGrid.moved(anchor, frames) - anchor;
        auto next = project;
        for (int i = 0; i < group.size(); ++i) {
            auto& left = next.clips[neighbors[i].first];
            auto& right = next.clips[neighbors[i].second];
            trimClip(left, left.startMs, left.endMs + offset, left.timelineStartMs);
            trimClip(right, right.startMs + offset, right.endMs, right.timelineStartMs + offset);
            next.clips[group[i]].timelineStartMs += offset;
        }
        commit("Slide clip", std::move(next), index, multiSelection);
    }

    void slipClipSource()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection()) {
            statusBar()->showMessage("Select a media clip to slip.", 5000);
            return;
        }
        const auto index = selected;
        const auto linked = linkedEvents(index);
        qint64 minimum = -EditProject::maxMediaMs, maximum = EditProject::maxMediaMs;
        for (const int item : linked) {
            const auto& clip = project.clips.at(item);
            if (clip.path.isEmpty() || clip.sourceDurationMs <= 0 || !clip.velocity.isEmpty()) {
                statusBar()->showMessage("Slip needs a media clip with a known source length and fixed speed.", 5000);
                return;
            }
            minimum = qMax(minimum, -clip.startMs);
            maximum = qMin(maximum, clip.sourceDurationMs - clip.endMs);
        }
        if (minimum == 0 && maximum == 0) {
            statusBar()->showMessage("There is no unused source footage to slip into.", 5000);
            return;
        }
        const auto openedProject = project;
        const EditFrameGrid frameGrid{project.canvas.fps};
        const auto anchor = project.clips.at(index).startMs;
        const auto firstFrame = frameGrid.firstOffset(anchor, minimum);
        const auto lastFrame = frameGrid.lastOffset(anchor, maximum);
        if (firstFrame == 0 && lastFrame == 0) {
            statusBar()->showMessage("There is less than one frame of unused source footage.", 5000);
            return;
        }
        bool accepted = false;
        const auto frames = QInputDialog::getInt(this, "Slip clip source",
            "Source offset (project frames)", 0, firstFrame, lastFrame, 1, &accepted);
        if (!accepted || frames == 0 || project != openedProject) return;
        const auto offset = frameGrid.moved(anchor, frames) - anchor;
        auto next = project;
        for (const int item : linked) {
            auto& clip = next.clips[item];
            clip.startMs += offset;
            clip.endMs += offset;
        }
        commit("Slip clip source", std::move(next), index, multiSelection);
    }

    void editTransformGraph()
    {
        if (!finishInspectorEdit()) return;
        if (!hasSelection() || project.clips.at(selected).track < 0) {
            statusBar()->showMessage("Select a video or title to edit its transform keys.", 5000);
            return;
        }
        const auto index = selected;
        const auto original = project.clips.at(index);
        const auto openedProject = project;
        const auto duration = original.durationMs();
        struct Property { const char* name; double ClipTransform::*value; double min; double max; };
        constexpr Property properties[] = {
            {"X", &ClipTransform::x, -2, 2}, {"Y", &ClipTransform::y, -2, 2},
            {"Scale", &ClipTransform::scale, .05, 4}, {"Rotation", &ClipTransform::rotation, -360, 360},
            {"Opacity", &ClipTransform::opacity, 0, 1}
        };
        QDialog dialog(this);
        dialog.setWindowTitle("Transform keyframe graph");
        EditorViewport::fit(&dialog, {780, 560});
        auto* layout = new QVBoxLayout(&dialog);
        auto* property = new QComboBox(&dialog);
        for (const auto& field : properties) property->addItem(field.name);
        layout->addWidget(property);
        auto* scene = new QGraphicsScene(&dialog);
        auto* graph = new TransformGraphView(scene, &dialog);
        graph->setObjectName("transformCurveEditor");
        graph->setToolTip("Drag a point to change time and value. Select a property above to edit it.");
        graph->setRenderHint(QPainter::Antialiasing);
        graph->setMinimumHeight(175);
        layout->addWidget(graph);
        layout->addWidget(new QLabel("Drag a point to adjust its time and value. Choose a property above.", &dialog));
        auto* table = new QTableWidget(0, 8, &dialog);
        table->setHorizontalHeaderLabels({"Time (ms)", "X", "Y", "Scale", "Rotation", "Opacity", "Ease 1", "Ease 2"});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        layout->addWidget(table);
        const auto addRow = [&](const TransformKeyframe& key) {
            const QSignalBlocker blocker(table);
            const auto row = table->rowCount();
            table->insertRow(row);
            table->setItem(row, 0, new QTableWidgetItem(QString::number(key.timeMs)));
            for (int i = 0; i < 5; ++i)
                table->setItem(row, i + 1, new QTableWidgetItem(QString::number(key.transform.*properties[i].value, 'g', 17)));
            table->setItem(row, 6, new QTableWidgetItem(QString::number(key.ease.first, 'g', 17)));
            table->setItem(row, 7, new QTableWidgetItem(QString::number(key.ease.second, 'g', 17)));
        };
        for (const auto& key : original.keyframes) addRow(key);
        const auto readKeys = [&]() -> std::optional<QList<TransformKeyframe>> {
            QList<TransformKeyframe> keys;
            for (int row = 0; row < table->rowCount(); ++row) {
                bool valid = false;
                const auto time = table->item(row, 0)->text().toLongLong(&valid);
                if (!valid || time < 0 || time > duration) return std::nullopt;
                ClipTransform transform;
                for (int i = 0; i < 5; ++i) {
                    const auto value = table->item(row, i + 1)->text().toDouble(&valid);
                    const auto& field = properties[i];
                    if (!valid || !std::isfinite(value) || value < field.min || value > field.max)
                        return std::nullopt;
                    transform.*field.value = value;
                }
                const double easing1 = table->item(row, 6)->text().toDouble(&valid);
                if (!valid || !std::isfinite(easing1) || easing1<0 || easing1>1) return std::nullopt;
                const double easing2 = table->item(row, 7)->text().toDouble(&valid);
                if (!valid || !std::isfinite(easing2) || easing2<0 || easing2>1) return std::nullopt;
                keys.append({time, transform, {easing1,easing2}});
            }
            std::sort(keys.begin(), keys.end(), [](const auto& a, const auto& b) { return a.timeMs < b.timeMs; });
            for (int i = 1; i < keys.size(); ++i)
                if (keys[i - 1].timeMs == keys[i].timeMs) return std::nullopt;
            return keys;
        };
        constexpr QRectF plot(0, 0, 660, 130);
        const auto draw = [&] {
            scene->clear();
            scene->setSceneRect(plot.adjusted(-8, -8, 8, 8));
            scene->addRect(plot, QPen(QColor("#617084")));
            const auto keys = readKeys();
            if (!keys) return;
            const auto& field = properties[property->currentIndex()];
            auto sample = original;
            sample.keyframes = *keys;
            const auto at = [&](qint64 ms) {
                const auto v = transformAt(sample, ms).*field.value;
                return QPointF(plot.width() * ms / qMax(1LL, duration),
                    plot.height() * (field.max - v) / (field.max - field.min));
            };
            const QPen curve(QColor("#80d7c8"), 2);
            QPainterPath path(at(0));
            for (int i=1; i<=660; ++i) path.lineTo(at(duration*i/660));
            scene->addPath(path, curve);
            for (const auto& key : *keys) {
                const auto point = at(key.timeMs);
                scene->addEllipse(QRectF(point.x()-3, point.y()-3, 6, 6), curve);
            }
            graph->fitInView(scene->sceneRect(), Qt::KeepAspectRatio);
        };
        graph->pick = [&](QPointF point) {
            if (!readKeys()) return -1;
            const auto& field = properties[property->currentIndex()];
            int closest = -1;
            double distance = 12;
            for (int row = 0; row < table->rowCount(); ++row) {
                const auto time = table->item(row, 0)->text().toLongLong();
                const auto value = table->item(row, property->currentIndex() + 1)->text().toDouble();
                const QPointF key(plot.width() * time / qMax(1LL, duration),
                    plot.height() * (field.max - value) / (field.max - field.min));
                const auto gap = QLineF(graph->mapFromScene(point), graph->mapFromScene(key)).length();
                if (gap < distance) { closest = row; distance = gap; }
            }
            if (closest >= 0) table->setCurrentCell(closest, property->currentIndex() + 1);
            return closest;
        };
        graph->drag = [&](int row, QPointF point) {
            if (row < 0 || row >= table->rowCount()) return;
            const auto& field = properties[property->currentIndex()];
            const auto oldTime = table->item(row, 0)->text().toLongLong();
            qint64 earliest = 0, latest = duration;
            for (int i = 0; i < table->rowCount(); ++i) {
                if (i == row) continue;
                const auto time = table->item(i, 0)->text().toLongLong();
                if (time < oldTime) earliest = qMax(earliest, time + 1);
                if (time > oldTime) latest = qMin(latest, time - 1);
            }
            const auto time = qBound(earliest, qRound64(point.x() * duration / plot.width()), latest);
            const auto value = qBound(field.min, field.max - point.y() * (field.max - field.min) / plot.height(), field.max);
            {
                const QSignalBlocker blocker(table);
                table->item(row, 0)->setText(QString::number(time));
                table->item(row, property->currentIndex() + 1)->setText(QString::number(value, 'g', 12));
            }
            draw();
        };
        connect(property, &QComboBox::currentIndexChanged, &dialog, draw);
        connect(table, &QTableWidget::cellChanged, &dialog, draw);
        auto* actions = new QHBoxLayout;
        auto* add = new QPushButton("Add key at playhead", &dialog);
        auto* removeKey = new QPushButton("Remove key", &dialog);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        actions->addWidget(add);
        actions->addWidget(removeKey);
        auto* ease = new QComboBox(&dialog);
        ease->addItems({"Choose ease", "Linear", "Ease in", "Ease out", "Ease in/out"});
        actions->addWidget(ease);
        connect(ease, &QComboBox::activated, &dialog, [&,ease](int index) {
            if (index==0 || table->currentRow()<0) return;
            const TransformEase curves[]={{}, {}, {0, 1./3}, {2./3, 1}, {0,1}};
            const auto row = table->currentRow();
            {
                const QSignalBlocker blocker(table);
                table->item(row,6)->setText(QString::number(curves[index].first,'g',17));
                table->item(row,7)->setText(QString::number(curves[index].second,'g',17));
            }
            ease->setCurrentIndex(0);
            draw();
        });
        actions->addStretch();
        actions->addWidget(buttons);
        layout->addLayout(actions);
        connect(add, &QPushButton::clicked, &dialog, [&] {
            const auto keys = readKeys();
            if (!keys || keys->size() >= 1024) return;
            const auto at = qBound(0LL, playhead - original.timelineStartMs, duration);
            if (std::any_of(keys->cbegin(), keys->cend(), [at](const auto& key) { return key.timeMs == at; }))
                return;
            auto sample = original;
            sample.keyframes = *keys;
            addRow({at, transformAt(sample, at)});
            draw();
        });
        connect(removeKey, &QPushButton::clicked, &dialog, [&] {
            if (table->currentRow() < 0) return;
            table->removeRow(table->currentRow());
            draw();
        });
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            const auto keys = readKeys();
            if (!keys) {
                QMessageBox::warning(&dialog, "Transform keys", "Use unique times within the clip and values within the transform range.");
                return;
            }
            if (openedProject == project) {
                auto next = project;
                next.clips[index].keyframes = *keys;
                commit("Edit transform keyframes", std::move(next), index, multiSelection);
            }
            dialog.accept();
        });
        QTimer::singleShot(0, &dialog, draw);
        dialog.exec();
    }

    void alignTitleRows(QDialog& dialog, QTableWidget& table)
    {
        const auto rows = table.selectionModel()->selectedRows();
        if (rows.isEmpty() || rows.size() > maxLyricWords) {
            QMessageBox::information(&dialog, "Align lyrics", "Select up to 300 word rows first.");
            return;
        }
        QList<QPair<int, LyricCue>> requested;
        qint64 first = EditProject::maxTimelineMs, last = 0;
        for (const auto& row : rows) {
            bool startOk = false, endOk = false;
            const auto start = table.item(row.row(), 1)->text().toLongLong(&startOk);
            const auto end = table.item(row.row(), 2)->text().toLongLong(&endOk);
            if (!startOk || !endOk || start < 0 || end <= start || end > EditProject::maxTimelineMs) {
                QMessageBox::warning(&dialog, "Align lyrics", "Enter valid times in the selected rows.");
                return;
            }
            first = qMin(first, start);
            last = qMax(last, end);
            requested.append({row.row(), {table.item(row.row(), 0)->text(), start}});
        }
        QList<EditClip> sources;
        QStringList labels;
        for (const auto& clip : project.clips) {
            if (clip.path.isEmpty() || !clip.builtInAudioEnabled() || clip.timelineStartMs >= last
                || clip.timelineEndMs() <= first || isStillImage(clip.path))
                continue;
            sources.append(clip);
            labels.append(QString("%1 %2 | %3").arg(clip.track < 0 ? "A" : "V")
                .arg(clip.track < 0 ? -clip.track : clip.track + 1)
                .arg(QFileInfo(clip.path).fileName() + "  " + timeText(clip.timelineStartMs)));
        }
        if (sources.isEmpty()) {
            QMessageBox::information(&dialog, "Align lyrics", "Add audio beneath the titles first.");
            return;
        }
        bool accepted = false;
        const auto label = QInputDialog::getItem(&dialog, "Align lyrics", "Audio to match", labels, 0, false, &accepted);
        if (!accepted) return;
        const auto audio = sources.at(labels.indexOf(label));
        const auto localIn = qMax(0LL, first - audio.timelineStartMs - 750);
        const auto localOut = qMin(audio.durationMs(), last - audio.timelineStartMs + 750);
        const auto sourceIn = qBound(audio.startMs, qRound64(audio.sourceForLocalTime(localIn)), audio.endMs);
        const auto sourceOut = qBound(sourceIn, qRound64(audio.sourceForLocalTime(localOut)), audio.endMs);

        QProgressDialog alignmentProgress("Matching word timing with local vocal analysis...", "Cancel", 0, 4, &dialog);
        alignmentProgress.setWindowModality(Qt::WindowModal);
        alignmentProgress.setMinimumDuration(0);
        alignmentProgress.setAutoClose(false);
        QFutureWatcher<LyricsAnalysisResult> watcher;
        QEventLoop wait;
        connect(&alignmentProgress, &QProgressDialog::canceled, &watcher, &QFutureWatcherBase::cancel);
        connect(&watcher, &QFutureWatcherBase::progressValueChanged, &alignmentProgress, &QProgressDialog::setValue);
        connect(&watcher, &QFutureWatcherBase::finished, &wait, &QEventLoop::quit);
        alignmentProgress.show();
        watcher.setFuture(QtConcurrent::run([audio, sourceIn, sourceOut](QPromise<LyricsAnalysisResult>& job) {
            job.addResult(analyzeLyrics(audio, sourceIn, sourceOut, true, job));
        }));
        if (!watcher.isFinished()) wait.exec();
        alignmentProgress.hide();
        if (watcher.isCanceled()) return;
        const auto analyzed = watcher.result();
        if (!analyzed.error.isEmpty()) {
            QMessageBox::warning(&dialog, "Align lyrics", analyzed.error);
            return;
        }

        std::stable_sort(requested.begin(), requested.end(), [](const auto& a, const auto& b) {
            return a.second.startMs < b.second.startMs;
        });
        QList<LyricCue> cues;
        for (const auto& entry : requested) cues.append(entry.second);
        const auto matches = matchLyricCues(cues, analyzed.words);
        int applied = 0;
        for (int i = 0; i < matches.size(); ++i) {
            if (matches.at(i) < 0) continue;
            const auto word = analyzed.words.at(matches.at(i)).toObject();
            const auto row = requested.at(i).first;
            table.item(row, 1)->setText(QString::number(word.value("startMs").toInteger()));
            table.item(row, 2)->setText(QString::number(word.value("endMs").toInteger()));
            ++applied;
        }
        QMessageBox::information(&dialog, "Align lyrics",
            tr("Matched %1 of %2 selected rows. Review the proposed timings before applying.").arg(applied).arg(rows.size()));
    }

    void editTitleTiming()
    {
        if (!finishInspectorEdit()) return;
        QList<int> titles;
        const auto selection = selectedClipIndices();
        for (int index = 0; index < project.clips.size(); ++index)
            if (project.clips.at(index).isTitle())
                titles.append(index);
        if (titles.isEmpty()) {
            statusBar()->showMessage("Add titles or generate lyrics first.", 5000);
            return;
        }
        std::stable_sort(titles.begin(), titles.end(), [this](int a, int b) {
            return project.clips.at(a).timelineStartMs < project.clips.at(b).timelineStartMs;
        });

        const auto openedProject = project;
        QDialog dialog(this);
        dialog.setWindowTitle("Lyrics and title timing");
        EditorViewport::fit(&dialog, {760, 520});
        auto* layout = new QVBoxLayout(&dialog);
        auto* table = new QTableWidget(titles.size(), 3, &dialog);
        table->setHorizontalHeaderLabels({"Text", "Start (ms)", "End (ms)"});
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        for (int row = 0; row < titles.size(); ++row) {
            const auto& title = project.clips.at(titles.at(row));
            table->setItem(row, 0, new QTableWidgetItem(title.title));
            table->setItem(row, 1, new QTableWidgetItem(QString::number(title.timelineStartMs)));
            table->setItem(row, 2, new QTableWidgetItem(QString::number(title.timelineEndMs())));
        }
        for (int row = 0; row < titles.size(); ++row)
            if (selection.contains(titles.at(row)))
                table->selectionModel()->select(table->model()->index(row, 0),
                    QItemSelectionModel::Select | QItemSelectionModel::Rows);
        layout->addWidget(table);
        auto* referenceTimeline = new TimelineView(&dialog);
        referenceTimeline->setMinimumHeight(140);
        referenceTimeline->setFrameRate(project.canvas.fps);
        referenceTimeline->setTrackCounts(1, project.audioTracks);
        QList<EditClip> referenceClips;
        for (const auto& clip : project.clips) {
            if (clip.track < 0) {
                referenceClips.append(clip);
            } else if (clip.isTitle()) {
                auto title = clip;
                title.track = 0;
                referenceClips.append(std::move(title));
            }
        }
        referenceTimeline->setClips(referenceClips);
        referenceTimeline->setPlayhead(playhead);
        connect(referenceTimeline, &TimelineView::seekRequested, &dialog, [this, referenceTimeline](qint64 position) {
            seek(position);
            referenceTimeline->setPlayhead(playhead);
        });
        layout->addWidget(referenceTimeline);

        auto* controls = new QHBoxLayout;
        auto* locate = new QPushButton("Seek to title", &dialog);
        auto* shift = new QPushButton("Shift selected...", &dialog);
        auto* align = new QPushButton("Align selected to audio...", &dialog);
        connect(align, &QPushButton::clicked, &dialog, [this, table, &dialog] { alignTitleRows(dialog, *table); });
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        controls->addWidget(locate);
        controls->addWidget(shift);
        controls->addWidget(align);
        controls->addStretch();
        controls->addWidget(buttons);
        layout->addLayout(controls);
        connect(locate, &QPushButton::clicked, &dialog, [this, table, referenceTimeline] {
            const auto row = table->currentRow();
            if (row < 0) return;
            bool valid = false;
            const auto start = table->item(row, 1)->text().toLongLong(&valid);
            if (valid && start >= 0 && start < project.durationMs()) {
                seek(start);
                referenceTimeline->setPlayhead(playhead);
            }
        });
        connect(shift, &QPushButton::clicked, &dialog, [table, &dialog] {
            const auto rows = table->selectionModel()->selectedRows();
            if (rows.isEmpty()) return;
            bool accepted = false;
            const auto offset = QInputDialog::getInt(&dialog, "Shift selected titles",
                "Offset (ms)", 0, -600000, 600000, 1, &accepted);
            if (!accepted) return;
            QList<QPair<qint64, qint64>> timing;
            for (const auto& index : rows) {
                bool startOk = false, endOk = false;
                auto start = table->item(index.row(), 1)->text().toLongLong(&startOk);
                auto end = table->item(index.row(), 2)->text().toLongLong(&endOk);
                if (!startOk || !endOk || start < 0 || end <= start || end > EditProject::maxTimelineMs
                    || start + offset < 0 || end + offset > EditProject::maxTimelineMs) {
                    QMessageBox::warning(&dialog, "Shift selected titles", "The shift would put a title outside the timeline.");
                    return;
                }
                timing.append({start + offset, end + offset});
            }
            for (int i = 0; i < rows.size(); ++i) {
                table->item(rows[i].row(), 1)->setText(QString::number(timing[i].first));
                table->item(rows[i].row(), 2)->setText(QString::number(timing[i].second));
            }
        });
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            if (project != openedProject) {
                QMessageBox::warning(&dialog, "Title timing", "The project changed. Reopen the title timing editor.");
                dialog.reject();
                return;
            }
            auto next = project;
            for (int row = 0; row < titles.size(); ++row) {
                auto& title = next.clips[titles.at(row)];
                const auto text = table->item(row, 0)->text();
                bool startOk = false, endOk = false;
                const auto start = table->item(row, 1)->text().toLongLong(&startOk);
                const auto end = table->item(row, 2)->text().toLongLong(&endOk);
                if (text.trimmed().isEmpty() || text.size() > 4096 || !startOk || !endOk
                    || start < 0 || end <= start || end > EditProject::maxTimelineMs) {
                    table->setCurrentCell(row, 0);
                    QMessageBox::warning(&dialog, "Title timing", "Enter text and a valid start and end time for the selected row.");
                    return;
                }
                title.title = text;
                if (end - start != title.durationMs()) {
                    if (title.speed != 1 || !title.velocity.isEmpty()) {
                        QMessageBox::warning(&dialog, "Title timing", "Change the duration of retimed titles on the timeline.");
                        return;
                    }
                    trimClip(title, 0, end - start, start);
                }
                title.timelineStartMs = start;
            }
            commit("Edit title timing", std::move(next), selected, multiSelection);
            dialog.accept();
        });
        dialog.exec();
    }

    QString recoveryDirectory() const
    {
        return QDir(cazyProjectsDirectory()).filePath("Recovery");
    }

    bool hasUnsavedChanges() const
    {
        return recoveredProject || !history.isClean() || directorMessages != savedDirectorMessages
            || (inspector && inspector->hasDraft());
    }

    static bool sameProjectFile(const QString& left, const QString& right)
    {
        return !left.isEmpty() && !right.isEmpty() && (left == right || QFileInfo(left) == QFileInfo(right));
    }

    bool ownsRecovery() const
    {
        if (recoveryPath.isEmpty() || recoveryBytes < 0) return false;
        const QFileInfo file(recoveryPath);
        return file.isFile() && !file.isSymLink() && file.size() == recoveryBytes
            && file.lastModified() == recoveryModified && !recoveryFile.contents.isNull()
            && recoveryFile.matches(recoveryPath);
    }

    void releaseRecovery(const QString& opening = {})
    {
        // A recovery file can become the user's chosen project, or have
        // been replaced outside this session. Never delete either one.
        if (ownsRecovery() && !sameProjectFile(recoveryPath, projectPath)
            && !sameProjectFile(recoveryPath, opening) && !QFile::remove(recoveryPath))
            statusBar()->showMessage("Could not remove the previous recovery copy.", 5000);
        recoveryPath.clear();
        recoveryFile = {};
        recoveryBytes = -1;
        recoveryIncludesDraft = false;
        lastRecovery = {};
    }

    void writeRecovery()
    {
        if (applyingInspector) return;
        if (!hasUnsavedChanges()) {
            releaseRecovery();
            return;
        }
        auto snapshot = project;
        bool includesDraft = inspector->hasDraft();
        if (includesDraft) {
            EditClip edit;
            QString reason;
            if (!inspector->readDraft(edit, false) || !buildInspectorEdit(snapshot, edit, reason)) {
                statusBar()->showMessage("Incomplete clip settings. Recovery keeps the last valid edit.", 5000);
                // Keep the last valid projection of this particular draft.
                // Older snapshots must not mask a later committed change.
                includesDraft = recoveryIncludesDraft && ownsRecovery();
                if (!includesDraft && !recoveredProject && history.isClean() && directorMessages == savedDirectorMessages)
                    return;
                snapshot = includesDraft ? lastRecovery : project;
            }
        }
        snapshot.directorHistory = directorMessages;
        if (ownsRecovery()) {
            if (snapshot == lastRecovery) {
                recoveryIncludesDraft = includesDraft;
                return;
            }
        } else if (!recoveryPath.isEmpty()) {
            // Missing, externally replaced and re-pointed files all get a
            // fresh name. A failed write must never adopt someone else's copy.
            releaseRecovery();
        }
        const auto directory = recoveryPath.isEmpty() ? recoveryDirectory() : QFileInfo(recoveryPath).absolutePath();
        if (!QDir().mkpath(directory)) {
            statusBar()->showMessage("Could not create the recovery folder. Save the project manually.", 8000);
            return;
        }
        if (recoveryPath.isEmpty()) {
            const auto name = projectPath.isEmpty() ? QString("Untitled") : QFileInfo(projectPath).completeBaseName().left(120);
            recoveryPath = QDir(directory).filePath(name + "-" + QUuid::createUuid().toString(QUuid::Id128) + ".cazyai");
        }
        QString error;
        if (snapshot.save(recoveryPath, error, &recoveryFile)) {
            const QFileInfo saved(recoveryPath);
            recoveryBytes = saved.size();
            recoveryModified = saved.lastModified();
            recoveryIncludesDraft = includesDraft;
            lastRecovery = std::move(snapshot);
        } else {
            statusBar()->showMessage("Could not save recovery copy: " + error, 5000);
        }
    }

    void openRecovery()
    {
        if (!QDir(recoveryDirectory()).exists()) {
            statusBar()->showMessage("No autosaved projects found.", 5000);
            return;
        }
        const auto path = QFileDialog::getOpenFileName(this, "Recover autosaved project",
            recoveryDirectory(), "Cazy AI project (*.cazyai)");
        openProjectFile(path, true);
    }

    RelinkReview inspectReplacement(const RelinkUse& use, const QString& original,
                                    const QString& path, bool& cancelled)
    {
        RelinkReview result;
        const auto program = VideoExport::ffprobeExecutable();
        if (program.isEmpty()) {
            result.error = "The bundled media probe is unavailable. Repair the media tools before relinking.";
            return result;
        }
        QProcess probe;
#ifdef Q_OS_WIN
        probe.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
            args->flags |= CREATE_NO_WINDOW;
        });
#endif
        QProgressDialog checking("Checking replacement media…", "Cancel", 0, 0, this);
        checking.setWindowModality(Qt::WindowModal);
        checking.setMinimumDuration(500);
        checking.setValue(0);
        QEventLoop wait;
        connect(&checking, &QProgressDialog::canceled, &wait, &QEventLoop::quit);
        connect(&probe, &QProcess::finished, &wait, &QEventLoop::quit);
        connect(&probe, &QProcess::errorOccurred, &wait, &QEventLoop::quit);
        QTimer::singleShot(8000, &wait, &QEventLoop::quit);
        probe.start(program, {"-v", "error", "-protocol_whitelist", "file", "-show_entries",
            "stream=codec_type,duration:stream_disposition=attached_pic:stream_tags=DURATION:format=format_name,duration",
            "-of", "json", path});
        if (probe.state() != QProcess::NotRunning) wait.exec();
        cancelled = checking.wasCanceled();
        if (probe.state() != QProcess::NotRunning) {
            probe.kill();
            probe.waitForFinished(1000);
            result.error = "The media check timed out. Try a local, readable copy of this file.";
        } else if (probe.error() == QProcess::FailedToStart || probe.exitStatus() != QProcess::NormalExit
                   || probe.exitCode() != 0) {
            result.error = "This file could not be opened by the media tools. Choose a readable replacement.";
        } else {
            result = reviewRelink(use, isStillImage(original), isStillImage(path),
                                  QJsonDocument::fromJson(probe.readAllStandardOutput()).object());
        }
        return result;
    }

    void relinkMissingMedia()
    {
        if (!finishInspectorEdit()) return;
        QMap<QString, RelinkUse> missing;
        for (const auto& path : project.media)
            if (!path.isEmpty()) missing.insert(path, {});
        for (const auto& clip : project.clips)
            if (!clip.path.isEmpty()) missing[clip.path].include(clip);
        const auto storage = cazyStorageConfig();
        int managedCopies = 0;
        missing.removeIf([&](auto it) {
            if (QFileInfo(it.key()).isFile()) return true;
            if (!QFileInfo(resolveCazyAsset(it.key(), storage)).isFile()) return false;
            ++managedCopies;
            return true;
        });
        if (missing.isEmpty()) {
            const QString message = managedCopies == 1 ? tr("All media available. One offline file uses a local copy.")
                : managedCopies > 1 ? tr("All media available. %1 offline files use local copies.").arg(managedCopies)
                : tr("No missing media found.");
            statusBar()->showMessage(message, 5000);
            return;
        }
        const auto snapshot = project;
        QMap<QString, QPair<QString, RelinkReview>> matches;
        const auto paths = missing.keys();
        for (qsizetype i = 0; i < paths.size(); ++i) {
            const auto& oldPath = paths.at(i);
            auto folder = QFileInfo(oldPath).absolutePath();
            const auto prompt = tr("Locate %1 (%2 of %3) — %4").arg(
                QFileInfo(oldPath).fileName(), QString::number(i + 1), QString::number(paths.size()),
                QDir::toNativeSeparators(folder));
            for (;;) {
                const auto replacement = QFileDialog::getOpenFileName(this, prompt, folder);
                if (replacement.isEmpty()) {
                    if (paths.size() == 1) return;
                    QMessageBox choice(QMessageBox::Question, "Relink missing media",
                        "Skip this file and keep other matches, or cancel the entire relink?",
                        QMessageBox::Cancel, this);
                    auto* skip = choice.addButton("Skip file", QMessageBox::ActionRole);
                    choice.setDefaultButton(QMessageBox::Cancel);
                    choice.exec();
                    if (choice.clickedButton() == skip) break;
                    return;
                }
                folder = QFileInfo(replacement).absolutePath();
                bool cancelled = false;
                const auto review = inspectReplacement(missing.value(oldPath), oldPath, replacement, cancelled);
                if (cancelled) return;
                if (!review.error.isEmpty() || !review.warning.isEmpty()) {
                    QMessageBox choice(QMessageBox::Warning, "Check replacement",
                        review.error.isEmpty() ? review.warning : review.error, QMessageBox::Cancel, this);
                    choice.setInformativeText(QFileInfo(replacement).fileName());
                    choice.setTextFormat(Qt::PlainText);
                    auto* retry = choice.addButton("Choose another…", QMessageBox::ActionRole);
                    auto* skip = choice.addButton("Skip file", QMessageBox::ActionRole);
                    auto* accept = review.error.isEmpty()
                        ? choice.addButton("Keep cuts", QMessageBox::AcceptRole) : nullptr;
                    choice.setDefaultButton(retry);
                    choice.exec();
                    if (choice.clickedButton() == retry) continue;
                    if (choice.clickedButton() == skip) break;
                    if (!accept || choice.clickedButton() != accept) return;
                }
                matches.insert(oldPath, {replacement, review});
                break;
            }
        }
        if (matches.isEmpty()) return;
        if (project != snapshot || inspector->hasDraft()) {
            statusBar()->showMessage("The project changed during relinking. No matches were applied.", 6500);
            return;
        }
        auto next = project;
        for (auto& media : next.media) {
            const auto match = matches.constFind(media);
            if (match != matches.cend()) media = match->first;
        }
        for (auto& clip : next.clips) {
            const auto match = matches.constFind(clip.path);
            if (match != matches.cend()) match->second.apply(clip, match->first);
        }
        next.media.removeDuplicates();
        commit("Relink missing media", std::move(next), selected, multiSelection);
    }

    bool confirmDiscard(const QString& opening = {})
    {
        if (!hasUnsavedChanges())
            return true;
        const auto choice = QMessageBox::question(this, "Unsaved project", "Save current changes?",
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        return choice == QMessageBox::Discard || (choice == QMessageBox::Save && saveProject(false, opening));
    }

    static QString confirmedOutput(QString path, const QString& suffix,
                                   const std::function<bool(const QString&)>& replace)
    {
        if (path.isEmpty()) return {};
        if (!path.endsWith("." + suffix, Qt::CaseInsensitive)) path += "." + suffix;
        return !QFileInfo::exists(path) || replace(path) ? path : QString{};
    }

    bool confirmReplacement(const QString& file)
    {
        return QMessageBox::question(this, "Replace file?",
            tr("%1 already exists. Replace this file?").arg(QDir::toNativeSeparators(file)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    }

    QString chooseOutput(const QString& title, const QString& initial, const QString& filter, const QString& suffix,
                         ProjectFileGuard* destination = nullptr)
    {
        QFileDialog dialog(this, title, initial, filter);
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(suffix);
        // Qt cannot confirm the final name for dotted or compound names
        // such as cut.v2.cazyai and preset.cazyfx.json. Ask exactly once,
        // after normalization, and never offer to overwrite source footage.
        dialog.setOption(QFileDialog::DontConfirmOverwrite);
        if (dialog.exec() != QDialog::Accepted) return {};
        return confirmedOutput(dialog.selectedFiles().value(0), suffix, [this, &suffix, destination](const QString& path) {
            if (suffix == "mp4" && isProjectSource(path)) {
                QMessageBox::warning(this, "Export", "Choose an output different from the original footage.");
                return false;
            }
            if (destination) {
                // Record exactly what the user is about to approve, so an
                // edit during the overwrite question cannot be lost.
                QString error;
                if (!destination->observe(path, error)) {
                    QMessageBox::warning(this, "Save project", error);
                    return false;
                }
                if (sameProjectFile(path, projectPath) && destination->contents != projectFileGuard.contents)
                    return true; // The conflict prompt below supersedes a replace question.
            }
            return confirmReplacement(path);
        });
    }

    bool saveProject(bool choosePath = false, const QString& opening = {})
    {
        auto path = projectPath;
        if (choosePath || path.isEmpty()) {
            // A cancelled Save As must leave the editable draft intact.
            if (inspector->hasDraft()) {
                auto check = project;
                EditClip edit;
                QString reason;
                if (!inspector->readDraft(edit, true)) return reportInspectorError();
                if (!buildInspectorEdit(check, edit, reason)) return reportInspectorError(reason);
            }
            ProjectFileGuard destination;
            path = chooseOutput("Save project", path.isEmpty() ? cazyProjectsDirectory() : path,
                "Cazy AI project (*.cazyai)", "cazyai", &destination);
            return saveProjectTo(path, opening, &destination);
        }
        return saveProjectTo(path, opening);
    }

    bool saveProjectTo(QString path, const QString& opening = {}, const ProjectFileGuard* confirmed = nullptr)
    {
        if (path.isEmpty()) return false;
        const bool needsSuffix = !path.endsWith(".cazyai", Qt::CaseInsensitive);
        if (needsSuffix) path += ".cazyai";
        ProjectFileGuard target;
        QString error;
        if (sameProjectFile(path, projectPath)) {
            target = projectFileGuard;
        } else if (confirmed) {
            target = *confirmed;
        } else if (QFileInfo::exists(path)) {
            if (!target.observe(path, error)) {
                QMessageBox::warning(this, "Save project", error);
                return false;
            }
            if (needsSuffix && !confirmReplacement(path)) return false;
        }
        for (;;) {
            // Nested dialogs can process a completed Director reply. Capture
            // the current history on every attempt, including Save a copy.
            if (!finishInspectorEdit()) return false;
            auto saved = project;
            saved.directorHistory = directorMessages;
            if (saved.save(path, error, &target)) break;
            if (!target.conflict) {
                QMessageBox::warning(this, "Save project", error);
                return false;
            }
            QMessageBox conflict(QMessageBox::Warning, "Project changed", error, QMessageBox::Cancel, this);
            conflict.setInformativeText("Save your edits under a different name or cancel to keep editing.");
            auto* copy = conflict.addButton("Save a copy…", QMessageBox::ActionRole);
            conflict.setDefaultButton(QMessageBox::Cancel);
            conflict.exec();
            if (conflict.clickedButton() != copy) return false;
            const QFileInfo original(path);
            target = {};
            path = chooseOutput("Save a copy", original.dir().filePath(original.completeBaseName() + " - Copy.cazyai"),
                "Cazy AI project (*.cazyai)", "cazyai", &target);
            if (path.isEmpty()) return false;
            if (sameProjectFile(path, original.filePath()) || sameProjectFile(path, projectPath)) {
                QMessageBox::warning(this, "Save a copy", "Choose a different file name. Your edits are still open.");
                return false;
            }
        }
        projectPath = path;
        projectFileGuard = target;
        releaseRecovery(opening);
        recoveredProject = false;
        savedDirectorMessages = directorMessages;
        history.setClean();
        updateTitle();
        statusBar()->showMessage("Project saved", 5000);
        return true;
    }

    void openStudioProject()
    {
        const auto path = QFileDialog::getOpenFileName(this, "Import a Cazy Studio project", {},
            "Cazy Studio project (*.cazy.json *.json)");
        if (path.isEmpty())
            return;
        EditProject imported;
        QString error;
        QStringList notes;
        if (!importStudioProject(path, imported, notes, error)) {
            QMessageBox::warning(this, "Import Cazy Studio project", error);
            return;
        }
        if (!confirmDiscard())
            return;
        open(std::move(imported), {});
        history.resetClean();
        statusBar()->showMessage("Imported as a new editable Cazy AI project.", 7000);
        if (!notes.isEmpty())
            QMessageBox::information(this, "Studio import notes", notes.join('\n'));
    }

    void openProject()
    {
        const auto path = QFileDialog::getOpenFileName(this, "Open project", cazyProjectsDirectory(), "Cazy AI project (*.cazyai)");
        openProjectFile(path, false);
    }

    void openProjectFile(const QString& path, bool recover)
    {
        if (path.isEmpty())
            return;
        EditProject opened;
        QString error;
        QByteArray fileData;
        if (EditProject::load(path, opened, error, &fileData)) {
            const bool asked = hasUnsavedChanges();
            if (!confirmDiscard(path)) return;
            if (activateProjectFile(std::move(opened), path, recover, error, asked ? QByteArray{} : fileData)) return;
        }
        QMessageBox::warning(this, recover ? "Recover autosaved project" : "Open project", error);
    }

    bool activateProjectFile(EditProject opened, const QString& path, bool recover, QString& error,
                             QByteArray fileData = {})
    {
        // During a modal question, Save As, recovery or another writer
        // can replace any target. Uninterrupted opens parse just once.
        if (fileData.isNull() && !EditProject::load(path, opened, error, &fileData))
            return false;
        open(std::move(opened), recover ? QString{} : path, path, std::move(fileData));
        if (recover) {
            recoveredProject = true;
            updateTitle();
            statusBar()->showMessage("Recovery copy opened. Save it as a project.", 6000);
        } else {
            statusBar()->showMessage("Project opened", 5000);
        }
        return true;
    }

    void open(EditProject next, const QString& path, const QString& opening = {}, QByteArray fileData = {})
    {
        // Pending probes from the previous project may still finish. Only
        // the watcher registered by the new project can publish its result.
        stopPlayback();
        paused.clear();
        if (live) live->release();
        monitor->clear();
        if (scopesDock) static_cast<VideoScopes*>(scopesDock->widget())->clearFrame();
        pendingDirectProbes.clear();
        directSizes.clear();
        if (proxyStop) *proxyStop = true;
        proxyChecked.clear();
        // Detached analysis jobs own their inputs by value. A slow
        // cancellation from the old project must not block new work
        // or clear the new Director's status on completion.
        const auto abandon = [this](auto*& slot) {
            auto* watcher = std::exchange(slot, nullptr);
            if (!watcher) return;
            watcher->disconnect(this);
            watcher->cancel();
            watcher->deleteLater();
        };
        if (musicJob || lyricsJob || referenceJob) statusBar()->clearMessage();
        abandon(musicJob);
        abandon(lyricsJob);
        abandon(referenceJob);
        delete directorPlanner;
        directorPlanner = nullptr;
        delete directorVision;
        directorVision = nullptr;
        directorLastInstruction.clear();
        directorLastAttachments.clear();
        clearDirectorProposal();
        director->setBusy(false);
        director->setCanRegenerate(false);
        director->setActivity("Ready");
        director->clearAttachments();
        directorMessages = std::move(next.directorHistory);
        next.directorHistory.clear();
        savedDirectorMessages = directorMessages;
        director->showHistory(directorMessages);
        project = std::move(next);
        if (qualityLab && qualityLab->hasTimelineProvider())
            qualityLab->changeDelivery(qualityLab->deliveryState(), qualityLab->deliveryFor(project.finishingRecipe));
        projectPath = path;
        projectFileGuard = {};
        if (!path.isEmpty()) {
            if (fileData.isNull()) {
                QString ignored;
                projectFileGuard.observe(path, ignored);
            } else {
                projectFileGuard.contents = std::move(fileData);
            }
        }
        releaseRecovery(opening);
        recoveredProject = false;
        selected = -1;
        multiSelection.clear();
        gameplayEvents = {};
        gameplayClipIndex = -1;
        partyFootage.clear();
        confirmedPartyContext = {};
        targetTrack = 0;
        history.clear();
        copilotContext = {};
        playSelectedRange = false;
        showCopilotRange();
        refresh(true);
        pendingArchiveAssets.clear();
        queueArchiveAssets(project.clips);
    }

    EditProject project;
    qint64 timelineDuration = 0; // Rebuilt once per edit, including undo, redo and opening a project.
    QString projectPath;
    ProjectFileGuard projectFileGuard;
    QString recoveryPath;
    ProjectFileGuard recoveryFile;
    qint64 recoveryBytes = -1;
    QDateTime recoveryModified;
    EditProject lastRecovery;
    QTimer recoveryTimer;
    bool recoveredProject = false;
    bool recoveryIncludesDraft = false;
    bool applyingInspector = false;
    bool mixerMeterActive = false;
    struct PreviewProxy {
        PreviewFileStamp source;
        PreviewFileStamp output;
        bool matches(const QFileInfo& file) const { return source == PreviewFileStamp::read(file) && output.intact(); }
    };
    QAction* warm = nullptr;
    QAction* gpuProxies = nullptr;
    QAction* autoProxies = nullptr;
    QTimer proxyScan;
    QSet<QString> proxyChecked;
    std::shared_ptr<std::atomic_bool> proxyStop;
    QFutureWatcher<QString> proxyTask;
    QString proxyCandidate;
    PreviewFileStamp proxyOriginal;
    QAction* usePreviewProxies = nullptr;
    QHash<QString, PreviewProxy> previewProxies;
    std::unique_ptr<QTemporaryDir> previewProxyDirectory;
    QHash<int, float> livePeaks;
    QString stillSource;
    QString previewedSource;
    QString previewedMedia;
    PreviewFileStamp previewedFile;
    std::optional<PreviewFileStamp> previewedOriginal;
    QString transferringAsset;
    QStringList pendingArchiveAssets;
    QFutureWatcher<CazyStagedAsset>* assetTransfer = nullptr;
    QAction* stageAction = nullptr;
    QAction* cancelStageAction = nullptr;
    QLabel* transferLabel = nullptr;
    QUndoStack history;
    QualityLab* qualityLab = nullptr;
    MotionStudio* motionStudio = nullptr;
    DirectorChat* director = nullptr;
    QDockWidget* directorDock = nullptr;
    QDockWidget* scopesDock = nullptr;
    bool scopesActive = false;
    bool directorVisible = false;
    LocalEditPlanner* directorPlanner = nullptr;
    VisionScan* directorVision = nullptr;
    QJsonArray gameplayEvents;
    EditClip gameplayClip;
    int gameplayClipIndex = -1;
    QString partyFootage;
    QJsonArray confirmedPartyContext;
    QList<DirectorMessage> directorMessages;
    QList<DirectorMessage> savedDirectorMessages;
    QJsonArray directorProposal;
    EditProject directorSnapshot;
    EditProject directorDraft;
    int directorDraftSelection = -1;
    int directorSelection = -1;
    QString directorLastInstruction;
    QStringList directorLastAttachments;
    QFutureWatcher<MusicAnalysisResult>* musicJob = nullptr;
    QFutureWatcher<LyricsAnalysisResult>* lyricsJob = nullptr;
    QFutureWatcher<ReferenceStyleResult>* referenceJob = nullptr;
    bool automaticDirectorRamps = false;
    QAction* automaticRampsAction = nullptr;
    QAction* updateChannelAction = nullptr;
    CopilotContext copilotContext;
    PreviewSettings previewSettings{-1, 30};
    bool quickSeek = true;
    int pausedQuality = -3;
    int pausedFps = -1;
    QComboBox* playbackQuality = nullptr;
    QTimer slowPlayback;
    QPushButton* smoothShortcut = nullptr;
    PreviewSettings effectivePreviewSettings;
    QByteArray defaultWorkspaceState;
    QByteArray previousWorkspace;
    QAction* focusViewAction = nullptr;
    bool initialDockSizing = true;
    bool matchingCanvas = false;
    bool checkingGameplayAudio = false;
    bool persistent;
    bool sourceMode = false;
    bool playback = false;
    bool loopMarkedRange = false;
    bool playSelectedRange = false;
    bool rangeFollowsClips = false;
    qint64 lastPreviewEnd = -1;
    int selected = -1;
    QSet<int> multiSelection;
    QList<EditClip> clipClipboard;
    QList<ShortcutBinding> shortcutBindings;
    int targetTrack = 0;
    int trackedTarget = -1;
    qint64 playhead = 0;
    qint64 proxyStart = 0;
    qint64 playbackOrigin = 0;
    QElapsedTimer playbackClock;
    qint64 proxyDuration = 0;
    int proxyRate = 0;
    qint64 trackedReferenceStart = 0;
    quint64 revision = 0;
    quint64 trackingRevision = 0;
    bool lastProxyMode = false;
    QTimer scrub;
    std::optional<qint64> nextDragPosition;
    bool dragInFlight = false;
    QTimer previewResize;
    ProjectMedia* library = nullptr;
    TimelineView* timeline = nullptr;
    QAction* filmstrips = nullptr;
    QMenu* markerMenu = nullptr;
    PreviewMonitor* monitor = nullptr;
    ClipInspector* inspector = nullptr;
    QLabel* previewTitle = nullptr;
    QLabel* clock = nullptr;
    QSlider* slider = nullptr;
    QPushButton* append = nullptr;
    QPushButton* play = nullptr;
    QPushButton* framingButton = nullptr;
    QDoubleSpinBox* canvasZoom = nullptr;
    bool canvasZoomEdited = false;
    QPushButton* cut = nullptr;
    QPushButton* duplicate = nullptr;
    QPushButton* remove = nullptr;
    QPushButton* ripple = nullptr;
    QPushButton* exportButton = nullptr;
    QPushButton* cancelExport = nullptr;
    QProgressBar* progress = nullptr;
    Updater updater;
    bool confirmingUpdate = false;
    VideoExport exporter;
    QElapsedTimer exportElapsed;
    QTimer exportProgressTimer;
    int exportPercent = 0;
    QString exportStage;
    QProgressDialog* exportDialog = nullptr;
    QTemporaryDir timelineQualityDirectory{QDir(cazyTempDirectory()).filePath("cazy-timeline-quality-XXXXXX")};
    QString timelineMasterPath;
    QString timelineNeuralDestination;
    QJsonObject timelineNeuralRecipe;
    bool timelineQualityMode = false;
    bool neuralExportActive = false;
    SequencePreview preview;
    ReviewTransport draftPlayer;
    QTimer draftWarm, draftMeter;
    bool draftVisible = false;
    PausedTimeline paused;
    struct ManualPreview {
        qint64 start = 0;
        qint64 end = 0;
        QString path;
        PreviewFileStamp output;
        PreviewSources sources;
        QJsonArray studioFx;
        QJsonObject studioMotion;
        ProjectCanvas canvas;
        QList<EditClip> clips;
        double volume = 1.;
        QHash<int, double> trackVolumes;
        QHash<int, TrackAudioEffect> trackAudioEffects;

        bool sameInputs(const EditProject& edit) const
        {
            return edit.studioFx == studioFx && edit.studioMotion == studioMotion && edit.canvas == canvas
                && edit.masterVolume == volume && edit.trackVolumes == trackVolumes
                && edit.trackAudioEffects == trackAudioEffects && clips == edit.clips && sources.unchanged();
        }

        bool canRemix(const EditProject& edit) const
        {
            return end <= edit.durationMs() && edit.studioFx == studioFx && edit.studioMotion == studioMotion
                && edit.canvas == canvas && output.intact() && sources.unchanged()
                && VideoExport::samePreviewPictures(clips, edit.clips);
        }
    };
    QTemporaryDir manualCacheDirectory;
    VideoExport manualRenderer;
    QWidget* manualProgressPanel = nullptr;
    QLabel* manualProgressText = nullptr;
    QProgressBar* manualProgressBar = nullptr;
    QPushButton* manualCancel = nullptr;
    QElapsedTimer manualElapsed;
    QTimer manualProgressTimer;
    int manualPercent = 0;
    QString manualStage;
    ManualPreview manualPending;
    bool manualPendingValid = false;
    QList<ManualPreview> manualPreviews;
    QList<ManualPreview> manualPictures;
    QTimer manualRemixDelay;
    bool awaitingManualPlayback = false;
    bool manualMixOnly = false;
    bool manualRetry = false;
    quint64 manualRemixes = 0;
    MotionTracking tracking;
    QHash<QString, QSize> framingSources;
    struct DirectFormat { PreviewFileStamp source; QSize size; };
    QHash<QString, DirectFormat> directSizes;
    QHash<QString, QFutureWatcher<SourceFormat>*> pendingDirectProbes;
    QString wantedDirectProbe;
    bool timelineTransport = false;
    LiveTimeline* live = nullptr;
    std::shared_ptr<QStringList> effectFavorites;
    std::function<void()> refreshEffectFavorites;
};

#include "../tests/update_safety.inc"
#include "../tests/responsive_editing.inc"
#include "../tests/timeline_integrity.inc"
#include "../tests/highlights.inc"

int Studio::verifyFightStudio(const QDir& scratch)
{
    auto* entry=findChild<QAction*>("fightStudioWorkspace");
    if (!entry) return 1;
    EditProject before;
    before.canvas={1280,720,60};
    before.markers={{0,-1,"Start",TimelineMarker::Note}};
    open(before,{});
    playhead=500;
    entry->trigger();
    if (!fightStudio || !fightStudio->verify(scratch)) return 1;
    if (!qEnvironmentVariableIsSet("CAZY_TEST_FIGHT_RENDER")) return project==before?0:1;
    if (project.markers.size()!=6 || project.media.size()!=1 || project.clips.size()!=1
        || history.count()!=1 || project.markers.at(1).at!=1367 || project.markers.at(1).kind!=TimelineMarker::Block
        || project.clips.first().timelineStartMs!=500 || project.clips.first().endMs!=3000) {
        std::fprintf(stderr,"Fight Studio handoff failed, history %d, markers %lld, clips %lld\n",history.count(),
            qlonglong(project.markers.size()),qlonglong(project.clips.size()));
        return 1;
    }
    const auto after=project;
    history.undo();
    if (project!=before) return 1;
    history.redo();
    if (project!=after) return 1;
    QString error;
    EditProject restored;
    const auto renderedProject=scratch.filePath("Fight.cazyai");
    if (!project.save(renderedProject,error) || !EditProject::load(renderedProject,restored,error) || restored!=after) return 1;
    playhead=500;
    QJsonArray overlaps{QJsonObject{{"actor",0},{"frame",26},{"move","air_kick"},{"response","block"}}};
    if (placeStudioRender(project.media.first(),3000,30,overlaps,error) || project!=after || history.count()!=1) return 1;
    if (!placeStudioRender(project.media.first(),3000,30,{},error) || project.clips.size()!=2
        || project.markers!=after.markers || history.count()!=2) return 1;
    history.undo();
    return project==after?0:1;
}
#include "../tests/ripple_shortcuts.inc"
#include "../tests/quality_test_render.inc"
#include "../tests/finishing_test.inc"
#include "../tests/playback_review.inc"
#include "../tests/stream_review.inc"

int main(int argc, char** argv)
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setWindowIcon(QIcon(":/branding/cazy-ai.ico"));
    if (app.arguments().value(1) == "--gpu-transition-worker")
        return runGlTransitionWorker(app.arguments().mid(2));
    app.setOrganizationName("CazyAI");
    const bool portableDevelopment = QFileInfo(QDir(app.applicationDirPath())
        .filePath(".cazy-development-preview")).isFile();
    const auto primaryInstall = QDir::cleanPath(app.applicationDirPath()).compare("G:/CazyAI/App", Qt::CaseInsensitive) == 0;
    app.setApplicationName((CAZY_EXPERIMENTAL || primaryInstall) ? "CazyAIExperimental"
        : (portableDevelopment ? "CazyAIDevelopment" : "CazyAI"));
    if (app.arguments().value(1) == "--configure-storage") {
        if (app.arguments().size() != 4)
            return 2;
        QString error;
        auto config = cazyStorageConfig();
        config.primary = app.arguments().at(2);
        config.secondary = app.arguments().at(3);
        return saveCazyStorageConfig(config, error) ? 0 : 3;
    }
    app.setApplicationVersion(CAZY_DISPLAY_VERSION);
    EditorStyle::apply(app);
    if (app.arguments().size() == 5 && app.arguments()[1] == "--dna-render")
        return renderMontagePreview(app.arguments());
    const bool smoke = app.arguments().contains("--smoke-test");
    if (smoke && !QSslSocket::supportsSsl())
        return 2;
    if (smoke && !QMediaFormat{}.supportedFileFormats(QMediaFormat::Decode).contains(QMediaFormat::MPEG4))
        return 3;
    if (app.arguments().value(1) == "--playback-review-test" || app.arguments().value(1) == "--stream-review-test") {
        QTemporaryDir temp;
        if (!temp.isValid()) return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temp.path());
        app.setApplicationName("CazyPlaybackReview");
        QSettings store;
        store.setValue("storage/primary", temp.path());
        store.setValue("storage/autoCache", false);
        if (!VideoExport::isAvailable()) return 77;
        Studio studio(false);
        if (app.arguments().value(1) == "--stream-review-test")
            return studio.verifyStreamReview(QDir(temp.path())) ? 0 : 1;
        return studio.verifyPlaybackReview(QDir(temp.path())) ? 0 : 1;
    }
    if (app.arguments().value(1) == "--responsive-editing-test") {
        QTemporaryDir temp;
        if (!temp.isValid()) return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temp.path());
        app.setApplicationName("CazyResponsiveTest");
        QSettings store;
        store.setValue("storage/primary", temp.path());
        store.setValue("storage/autoCache", false);
        store.setValue("preview/longEdge", 640);
        store.setValue("preview/pausedQuality", -2);
        store.setValue("preview/pausedFps", 120);
        store.setValue("preview/warm", false);
        store.setValue("preview/quickSeek", false);
        if (VideoExport::ffmpegExecutable().isEmpty()) return 77;
        Studio studio;
        return studio.verifyResponsiveEditing(temp.path()) ? 0 : 1;
    }
    if (app.arguments().value(1) == "--processor-policy-test")
        return ProcessorPolicy::test() ? 0 : 1;
    if (app.arguments().value(1) == "--processor-inheritance-test") {
        if (app.arguments().size() != 3) return 1;
        return QString::number(ProcessorPolicy::available().current,16) == app.arguments().at(2) ? 0 : 1;
    }
    if (app.arguments().value(1) == "--studio-defaults-test") {
        extern int verifyStudioDefaults();
        return verifyStudioDefaults();
    }
    if (app.arguments().value(1) == "--fight-studio-test") {
        QTemporaryDir test;
        if (!test.isValid()) return 2;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,test.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,test.path());
        app.setApplicationName("CazyFightTest");
        const auto output=qEnvironmentVariable("CAZY_TEST_FIGHT_OUTPUT");
        if (!output.isEmpty() && (!QDir::isAbsolutePath(output) || QFileInfo::exists(output) || !QDir().mkpath(output))) return 2;
        const auto root=output.isEmpty()?test.path():output;
        QSettings settings;
        settings.setValue("storage/primary",root);
        settings.setValue("storage/secondary",root);
        settings.setValue("storage/reserveBytes",0);
        settings.setValue("storage/autoCache",false);
        settings.setValue("preview/warm",false);
        settings.setValue("preview/quickSeek",false);
        if (studioPython().isEmpty() && MotionStudio::blenderPath().isEmpty()) return 77;
        Studio studio(false);
        return studio.verifyFightStudio(QDir(root));
    }
    if (app.arguments().value(1) == "--quality-test-render" || app.arguments().value(1) == "--finishing-test") {
        const bool finishing = app.arguments().value(1) == "--finishing-test";
        QTemporaryDir temp;
        if (!temp.isValid()) return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temp.path());
        app.setApplicationName(finishing ? "CazyFinishingTest" : "CazyQualityTest");
        const auto requested = qEnvironmentVariable(finishing ? "CAZY_TEST_FINISHING_OUTPUT" : "CAZY_TEST_QUALITY_OUTPUT");
        const auto root = requested.isEmpty() ? temp.path() : requested;
        if (!requested.isEmpty() && (!QDir::isAbsolutePath(root) || QFileInfo::exists(root)
            || !QDir().mkpath(root))) return 2;
        QSettings store;
        store.setValue("storage/primary", root);
        store.setValue("storage/secondary", root);
        store.setValue("storage/reserveBytes", 0);
        store.setValue("preview/warm", false);
        store.setValue("preview/quickSeek", false);
        if (!VideoExport::isAvailable() || studioPython().isEmpty()) return 77;
        Studio studio(false);
        return (finishing ? studio.verifyFinishing(QDir(root)) : studio.verifyQualityTest(QDir(root))) ? 0 : 1;
    }
    if (app.arguments().value(1) == "--quality-settings-test") {
        QTemporaryDir isolated;
        if (!isolated.isValid()) return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, isolated.path());
        app.setApplicationName("QualitySettingsTest");
        // Restore a previously selectable conflict without touching the user's preferences.
        const QJsonObject recipe{{"preset", "Ultra"}, {"quality", "Maximum"}, {"fps", 60},
            {"frame_method", "RIFE AI"}, {"upscale", "Lanczos"},
            {"motion_blur_mode", "Cazy Fluid Motion / RIFE GPU"}};
        QSettings().setValue("qualityLab/lastRecipe", QJsonDocument(recipe).toJson());
        QualityLab lab;
        const auto field = [&lab](const QString& name) {
            return lab.findChild<QComboBox*>("qualityLab_" + name);
        };
        auto* frames = field("frame_method");
        auto* effect = field("motion_blur_mode");
        auto* scale = field("upscale");
        if (!frames || !effect || !scale || !field("fps") || !field("quality")) return 2;
        if (effect->currentText() != "Temporal mix" || frames->currentText() != "RIFE AI") return 3;
        for (const auto* mode : {"Cazy Fluid Motion", "Cazy Fluid Motion / Optical Flow",
                                 "Cazy Fluid Motion / RIFE GPU"}) {
            effect->setCurrentText(mode);
            if (effect->currentText() != mode || frames->currentText() != "Native / Duplicate"
                || scale->currentText() != "Lanczos") return 4;
            scale->setCurrentText("Real-ESRGAN Anime");
            if (effect->currentText() != "Temporal mix" || scale->currentText() != "Real-ESRGAN Anime") return 5;
            effect->setCurrentText(mode);
            frames->setCurrentText("RIFE AI");
            if (effect->currentText() != "Temporal mix" || frames->currentText() != "RIFE AI"
                || scale->currentText() != "Lanczos") return 6;
        }
        return field("fps")->currentText() == "60" && field("quality")->currentText() == "Maximum" ? 0 : 7;
    }
    if (app.arguments().value(1) == "--quality-lab-clean-test") {
        if (app.arguments().size() != 4 || QFileInfo::exists(app.arguments().at(3))) return 2;
        QTemporaryDir isolated;
        if (!isolated.isValid()) return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, isolated.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, isolated.path());
        app.setApplicationName("QualityLabCleanTest");
        QSettings().setValue("storage/primary", isolated.path());
        QSettings().setValue("storage/reserveBytes", 0);
        QualityLab lab;
        return lab.verifyRender(app.arguments().at(2), app.arguments().at(3), {}, false, true) ? 0 : 6;
    }
    if (app.arguments().value(1) == "--quality-lab-test" || app.arguments().value(1) == "--quality-lab-fx-test"
        || app.arguments().value(1) == "--quality-lab-restoration-test") {
        QualityLab lab;
        const auto fx = app.arguments().value(1) == "--quality-lab-fx-test"
            ? studioFxProfiles().value("Cinematic / Soft Glow").toArray() : QJsonArray{};
        const auto restore = app.arguments().value(1) == "--quality-lab-restoration-test";
        return app.arguments().size() == 4 && lab.verifyRender(app.arguments().at(2), app.arguments().at(3), fx, restore) ? 0 : 6;
    }
    if (app.arguments().contains("--copilot-smoke-test")) {
        Studio studio(false);
        return studio.verifyCopilotEdits() && studio.verifyDirectorChat() ? 0 : 4;
    }
    if (app.arguments().contains("--framing-smoke-test")) {
        Studio studio(false);
        studio.show();
        QApplication::processEvents();
        return studio.verifyFramingEdits() ? 0 : 7;
    }
    if (app.arguments().contains("--canvas-selection-test")) {
        Studio studio(false);
        return studio.verifyCanvasSelection() ? 0 : 1;
    }
    if (app.arguments().contains("--large-imports-test")) {
        Studio studio(false);
        return studio.verifyLargeImports() ? 0 : 1;
    }
    if (app.arguments().contains("--editing-controls-test") || app.arguments().contains("--editor-workspace-test")) {
        QTemporaryDir temp;
        if (!temp.isValid()) return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
        app.setApplicationName("CazyEditingTest");
        Studio studio(false);
        if (app.arguments().contains("--editor-workspace-test"))
            return studio.verifyEditorWorkspace() ? 0 : 1;
        return studio.verifyEditingControls() ? 0 : 1;
    }
    if (app.arguments().contains("--visual-catalog-test")) {
        QTemporaryDir temp;
        if (!temp.isValid()) return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
        app.setApplicationName("CazyVisualTest");
        Studio studio(false);
        studio.setAttribute(Qt::WA_DontShowOnScreen);
        return studio.verifyVisualCatalog() ? 0 : 13;
    }
    if (app.arguments().value(1) == "--live-gameplay-test") {
        Studio studio(false);
        return studio.verifyLiveGameplay(app.arguments().value(2), app.arguments().value(3),
                                         app.arguments().value(4).toInt()) ? 0 : 17;
    }
    if (app.arguments().value(1) == "--direct-gameplay-test") {
        Studio studio(false);
        return studio.verifyDirectPlayback(app.arguments().value(2)) ? 0 : 16;
    }
    if (app.arguments().contains("--timeline-loop-test")) {
        Studio studio(false);
        return studio.verifyTimelineLoop() ? 0 : 15;
    }
    if (app.arguments().contains("--migration-preview-test")) {
        Studio studio(false);
        return studio.verifyMigrationPreview() ? 0 : 18;
    }
    if (app.arguments().value(1) == "--mmd-studio-test") {
        Studio studio(false);
        return studio.verifyMmdStudio(app.arguments().value(2), app.arguments().value(3)) ? 0 : 32;
    }
    if (app.arguments().value(1) == "--replacement-test") {
        Studio studio(false);
        return studio.verifyReplacement(app.arguments().value(2), app.arguments().value(3),
            app.arguments().value(4)) ? 0 : 31;
    }
    if (app.arguments().value(1) == "--motion-studio-test") {
        Studio studio(false);
        studio.show();
        return studio.verifyMotionStudio(app.arguments().value(2), app.arguments().value(3),
            app.arguments().value(4)) ? 0 : 30;
    }
    if (app.arguments().contains("--quality-timeline-export-test")) {
        Studio studio(false);
        return studio.verifyQualityTimelineExport() ? 0 : 29;
    }
    if (app.arguments().value(1)=="--composition-validate") {
        QFile input(app.arguments().value(2));
        if (!input.open(QIODevice::ReadOnly)) return 1;
        QString error;
        const auto object=QJsonDocument::fromJson(input.readAll()).object();
        if (!Composition::validate(object,error)) { qWarning().noquote()<<error; return 2; }
        return Composition::render(object,1000).save(app.arguments().value(3))?0:3;
    }
    if (app.arguments().contains("--composition-project-test")) { Studio studio(false);return studio.verifyCompositionProject()?0:1; }
    if (app.arguments().value(1)=="--composition-fight-export") return exportCompositionFile(Composition::fightExample(),app.arguments().value(2))?0:1;
    if (app.arguments().value(1)=="--composition-example") {
        QFile output(app.arguments().value(2));if(!output.open(QIODevice::WriteOnly))return 1;
        output.write(QJsonDocument(Composition::fightExample()).toJson());
        return Composition::render(Composition::fightExample(),1100).save(app.arguments().value(3))?0:2;
    }
    if (app.arguments().contains("--composition-export-test")) return verifyCompositionExport()?0:1;
    if (app.arguments().contains("--composition-test")) return Composition::verify()?0:1;
    if (app.arguments().contains("--easing-test")) {
        Studio studio(false);
        return studio.verifyEasingCurves() ? 0 : 1;
    }
    if (app.arguments().contains("--transform-graph-test")) {
        Studio studio(false);
        return studio.verifyTransformGraph() ? 0 : 25;
    }
    if (app.arguments().contains("--slide-test")) {
        Studio studio(false);
        return studio.verifySlide() ? 0 : 24;
    }
    if (app.arguments().contains("--slip-test")) {
        Studio studio(false);
        return studio.verifySlip() ? 0 : 23;
    }
    if (app.arguments().contains("--title-timing-test")) {
        Studio studio(false);
        return studio.verifyTitleTiming() ? 0 : 22;
    }
    if (app.arguments().contains("--update-safety-test")
        || app.arguments().contains("--project-safety-test") || app.arguments().contains("--recovery-test")
        || app.arguments().contains("--timeline-integrity-test")
        || app.arguments().contains("--highlights-test")
        || app.arguments().contains("--inspector-draft-test")
        || app.arguments().contains("--preview-proxy-test")) {
        QTemporaryDir isolated;
        if (!isolated.isValid()) return 1;
        app.setApplicationName("CazyProjectSafetyTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, isolated.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, isolated.path());
        QSettings().setValue("storage/primary", isolated.path());
        Studio studio(false);
        if (app.arguments().contains("--update-safety-test"))
            return studio.verifyUpdateSafety(QDir(isolated.path())) ? 0 : 1;
        if (app.arguments().contains("--highlights-test"))
            return studio.verifyHighlights(QDir(isolated.path())) ? 0 : 1;
        if (app.arguments().contains("--timeline-integrity-test"))
            return studio.verifyTimelineIntegrity(QDir(isolated.path())) ? 0 : 1;
        if (app.arguments().contains("--inspector-draft-test"))
            return studio.verifyInspectorDraft(QDir(isolated.path())) ? 0 : 1;
        if (app.arguments().contains("--preview-proxy-test"))
            return studio.verifyPreviewProxy() ? 0 : 26;
        if (app.arguments().contains("--recovery-test"))
            return studio.verifyRecovery() ? 0 : 21;
        return studio.verifyProjectSafety(QDir(isolated.path())) ? 0 : 1;
    }
    if (app.arguments().contains("--timeline-tools-test")) {
        Studio studio(false);
        return studio.verifyTimelineTools() ? 0 : 20;
    }
    if (app.arguments().contains("--timeline-gestures-test")) {
        Studio studio(false);
        return studio.verifyTimelineGestures() ? 0 : 14;
    }
    if (app.arguments().contains("--shortcut-smoke-test")) {
        Studio studio(false);
        return studio.verifyEditorShortcuts() ? 0 : 12;
    }
    if (app.arguments().value(1) == "--director-live-test") {
        Studio studio(false);
        return !app.arguments().value(2).isEmpty() && studio.verifyDirectorChat(app.arguments().at(2)) ? 0 : 5;
    }
    if (app.arguments().value(1) == "--director-vision-test" && (app.arguments().size() == 7 || app.arguments().size() == 8)) {
        Studio studio(false);
        return studio.verifyVision(app.arguments().at(2), app.arguments().at(3).toLongLong(),
            app.arguments().at(4).toLongLong(), app.arguments().at(5), app.arguments().at(6), app.arguments().mid(7)) ? 0 : 8;
    }
    if (app.arguments().value(1) == "--director-beat-test" && app.arguments().size() == 5) {
        Studio studio(false);
        return studio.verifyBeatWorkflow(app.arguments().at(2), app.arguments().at(3), app.arguments().at(4)) ? 0 : 9;
    }
    if (app.arguments().value(1) == "--director-ramp-test" && app.arguments().size() == 5) {
        Studio studio(false);
        return studio.verifyBeatWorkflow(app.arguments().at(2), app.arguments().at(3), app.arguments().at(4), true) ? 0 : 11;
    }
    if (app.arguments().value(1) == "--director-lyrics-test" && app.arguments().size() == 5) {
        Studio studio(false);
        return studio.verifyLyricsWorkflow(app.arguments().at(2), app.arguments().at(3), app.arguments().at(4)) ? 0 : 10;
    }
    if (app.arguments().value(1) == "--director-reference-lyrics-test" && app.arguments().size() == 5) {
        Studio studio(false);
        return studio.verifyReferenceLyricsWorkflow(app.arguments().at(2), app.arguments().at(3), app.arguments().at(4)) ? 0 : 19;
    }
    QSettings preferences;
    const QString processorWarning = ProcessorPolicy::apply(preferences);
    if (!processorWarning.isEmpty()) qWarning().noquote() << processorWarning;
    Studio studio(!smoke);
    studio.show();
    if (!processorWarning.isEmpty()) studio.statusBar()->showMessage(processorWarning, 15000);
    if (smoke)
        QTimer::singleShot(300, &app, &QCoreApplication::quit);
    else
        QTimer::singleShot(1200, &studio, [&studio] { studio.startupCheck(); });
    return app.exec();
}

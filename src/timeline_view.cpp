#include "timeline_view.h"
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include "audio_waveform.h"
#include "edit_project.h"
#include "storage_paths.h"
#include "timeline_filmstrip.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QMenu>
#include <QHelpEvent>
#include <QToolTip>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QPromise>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QResizeEvent>
#include <QScrollBar>
#include <QWheelEvent>
#include <QtConcurrentRun>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace {
constexpr int gutterWidth = 144;
constexpr int gainStart = 65;
constexpr int gainEnd = 129;
double gainAt(double x) { return qBound(0., (x - gainStart) / (gainEnd - gainStart), 1.); }
constexpr int rulerHeight = 29;
constexpr int laneHeight = 43;
constexpr int lanePadding = 5;
constexpr int edgeMargin = 25;
constexpr double defaultScale = 0.055;
constexpr double maxScale = 0.8;
constexpr int minPosterWidth = 145;
constexpr int minStripWidth = 44;
constexpr int stripLaneHeight = 94;
constexpr int minWaveWidth = 22;
constexpr int previewLimit = 160;
const QColor background(0x101216);
const QColor surface(0x16191f);
const QColor raised(0x1d2129);
const QColor divider(0x2b303a);
const QColor ink(0xf1f3f7);
const QColor muted(0xa4aab6);
const QColor mint(0x57e3bf);
const QColor coral(0xff796e);

QFont labelFont(int pixels, QFont::Weight weight = QFont::Normal)
{
    QFont font(QStringLiteral("Segoe UI"));
    font.setPixelSize(pixels);
    font.setWeight(weight);
    return font;
}

QString timestamp(qint64 ms, bool fractional)
{
    const auto hours = ms / 3600000;
    const auto minutes = (ms / 60000) % 60;
    const auto seconds = (ms / 1000) % 60;
    const auto base = hours > 0
        ? QStringLiteral("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'))
        : QStringLiteral("%1:%2").arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'));
    return fractional ? base + QStringLiteral(".%1").arg((ms / 100) % 10) : base;
}

qint64 rulerStep(double scale)
{
    constexpr std::array<qint64, 16> steps{
        100, 200, 500, 1000, 2000, 5000, 10000, 15000,
        30000, 60000, 120000, 300000, 600000, 900000, 1800000, 3600000
    };
    for (const auto step : steps) {
        if (step * scale >= 86)
            return step;
    }
    qint64 step = steps.back();
    while (step * scale < 86 && step <= std::numeric_limits<qint64>::max() / 2)
        step *= 2;
    return step;
}
}

TimelineView::TimelineView(QWidget* parent) : QAbstractScrollArea(parent)
{
    setFrameShape(QFrame::NoFrame);
    setMinimumSize(190, rulerHeight + laneHeight * 2 + 14);
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    viewport()->setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    setAccessibleName(tr("Editing timeline"));
    setAccessibleDescription(tr("Click a track label to select it or the ruler to seek. Drag clips to move "
        "them, or drag their edges to trim. Hold Alt to bypass snapping. Use Control and the scroll "
        "wheel to zoom, F to fit, and brackets to select an adjacent clip. Double-click a clip to select its "
        "time range; drag the ruler range handles to extend it or its upper band to move it. "
        "Drag empty track space to box-select clips; hold Ctrl or Shift to add to the selection. "
        "Drag the small handles along the top of a clip to set its fades."));
    horizontalScrollBar()->setSingleStep(45);
    verticalScrollBar()->setSingleStep(laneHeight);
    dragScroll.setInterval(24);
    connect(&dragScroll, &QTimer::timeout, this, &TimelineView::scrollDuringDrag);
    filmstrip = new TimelineFilmstrip(this, [this] { invalidateTracks(); });
    mediaDelay.setSingleShot(true);
    mediaDelay.setInterval(120);
    connect(&mediaDelay, &QTimer::timeout, this, &TimelineView::requestMedia);
    mediaWatcher = new QFileSystemWatcher(this);
    connect(mediaWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString& path) {
        ++mediaRevision;
        if (mediaJob) mediaJob->cancel();
        filmstrip->forget(path);
        for (auto it = previews.begin(); it != previews.end();) {
            if (it->resolvedPath == path || it->originalPath == path) {
                previewOrder.removeOne(it.key());
                it = previews.erase(it);
            } else {
                ++it;
            }
        }
        invalidateTracks();
    });
    rebuildRows();
}

void TimelineView::setClips(const QList<EditClip>& clips)
{
    clearGesture();
    ++mediaRevision;
    if (mediaJob) mediaJob->cancel();
    filmstrip->cancel(false);
    // Give missing or previously offline media a new chance after a relink.
    for (auto it = previews.begin(); it != previews.end();) {
        if (it->resolvedPath.isEmpty() || (it->originalPath.isEmpty()
            && it->resolvedPath != it.key().section(QChar(0), 0, 0))) {
            previewOrder.removeOne(it.key());
            it = previews.erase(it);
        } else {
            ++it;
        }
    }
    duration = 0;
    extendedEnd = 0;
    blocks.clear();
    snapPoints.clear();
    blocks.reserve(clips.size());
    snapPoints.reserve(clips.size() * 2);
    for (const auto& clip : clips) {
        const auto end = clip.timelineEndMs();
        Block block{clip.isTitle() ? clip.title.simplified() : QFileInfo(clip.path).fileName(),
                    clip.timelineStartMs, end, clip.startMs, clip.endMs, clip.sourceDurationMs,
                    clip.speed, clip.track, 0, clip.isTitle(), {}, {}, {}, clip.velocity};
        block.showAudio = !block.title && clip.builtInAudioEnabled() && clip.volume > 0;
        if (!block.title && (block.track >= 0 || block.showAudio) && !clip.path.isEmpty()) {
            block.source = clip.path;
            block.mediaKey = clip.path + QChar(0) + QString::number(clip.startMs) + ':' + QString::number(clip.endMs);
        }
        block.effects = clip.effect != ClipEffect::None || clip.look != ClipLook::Normal
            || clip.motionInterpolation || clip.motionBlurFrames > 1 || clip.mask != MaskShape::None
            || std::any_of(clip.creativeEffects.cbegin(), clip.creativeEffects.cend(),
                [](const CreativeEffect& effect) { return effect.enabled; });
        for (const auto& key : clip.velocity)
            if (key.sourceMs > block.in && key.sourceMs < block.out)
                block.speedTimes.append(block.start + qRound64(clip.localTimeForSource(key.sourceMs)));
        block.fadeInMs = clip.track < 0 ? clip.audioFadeInMs : clip.fadeInMs;
        block.fadeOutMs = clip.track < 0 ? clip.audioFadeOutMs : clip.fadeOutMs;
        block.transitionMs = clip.transitionMs;
        block.transitionOffsetMs = clip.transitionOffsetMs;
        block.keyframeTimes.reserve(clip.keyframes.size());
        for (const auto& keyframe : clip.keyframes)
            block.keyframeTimes.append(clip.timelineStartMs + keyframe.timeMs);
        const int index = int(blocks.size());
        snapPoints.append({block.start, index});
        snapPoints.append({block.end, index});
        blocks.append(std::move(block));
        duration = std::max(duration, end);
    }
    std::sort(snapPoints.begin(), snapPoints.end());

    if (selected >= blocks.size())
        selected = -1;
    if (blocks.isEmpty()) {
        requestedScale = defaultScale;
        playheadMs = 0;
    }
    rebuildRows();
}

void TimelineView::setBeatMarkers(QList<qint64> beats)
{
    if (!std::is_sorted(beats.cbegin(), beats.cend()))
        std::sort(beats.begin(), beats.end());
    beatMarkers = std::move(beats);
    invalidateTracks();
}

void TimelineView::setGameplayMarkers(QList<qint64> markers)
{
    std::sort(markers.begin(), markers.end());
    gameplayMarkers = std::move(markers);
    invalidateTracks();
}

void TimelineView::setTimelineMarkers(const QList<TimelineMarker>& markers)
{
    if (timelineMarkers == markers) return;
    timelineMarkers = markers;
    markerEdges.clear();
    markerEdges.reserve(markers.size() * 2);
    for (const auto& cue : markers) {
        markerEdges.append(cue.at);
        if (cue.range()) markerEdges.append(cue.end);
    }
    std::sort(markerEdges.begin(), markerEdges.end());
    invalidateTracks();
}

qsizetype TimelineView::markerAt(const QPointF& point) const
{
    if (timelineMarkers.isEmpty() || point.x() < gutterWidth
        || point.y() < rulerHeight - 11 || point.y() >= rulerHeight) return -1;
    const auto i = TimelineMarker::find(timelineMarkers, timeAt(point.x()));
    qsizetype best = -1;
    double distance = 7.;
    for (auto j : {i - 1, i}) {
        if (j < 0 || j >= timelineMarkers.size()) continue;
        if (timelineMarkers.at(j).at > duration) continue;
        const auto px = positionAt(timelineMarkers.at(j).at);
        if (px >= gutterWidth && qAbs(px - point.x()) < distance) {
            best = j;
            distance = qAbs(px - point.x());
        }
    }
    return best;
}

bool TimelineView::viewportEvent(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto* tip = static_cast<QHelpEvent*>(event);
        const auto i = markerAt(tip->pos());
        if (i >= 0) {
            const auto& cue = timelineMarkers.at(i);
            auto text = cue.title().toHtmlEscaped() + "<br>" + TimelineMarker::clock(cue.at);
            if (cue.range()) text += " – " + TimelineMarker::clock(cue.end);
            QToolTip::showText(tip->globalPos(), text, viewport(), QRect(tip->pos()-QPoint(5,5), QSize(11,11)));
            return true;
        }
    }
    return QAbstractScrollArea::viewportEvent(event);
}

void TimelineView::paintMarkers(QPainter& painter, qint64 from, qint64 until, int height) const
{
    // Flags share the lower ticks. Keep the upper ruler and the playhead
    // available for scrubbing and dragging the marked edit range.
    const auto y = rulerHeight - 10;
    const auto right = viewport()->width();
    int last = -10;
    painter.setPen(Qt::NoPen);
    for (const auto& cue : timelineMarkers) {
        if (cue.at > until) break;
        if (cue.at < from && cue.end < from) continue;
        const auto color = QColor::fromRgb(TimelineMarker::colors[cue.kind]);
        if (cue.range()) {
            const int x0 = qRound(qMax(double(gutterWidth), positionAt(cue.at)));
            const int x1 = qRound(qMin(double(right), positionAt(cue.end)));
            if (x1 > x0) painter.fillRect(x0, y + 6, x1-x0, 2, color);
            if (cue.end <= until) painter.fillRect(x1-1, y+3, 2, 7, color);
        }
        if (cue.at < from) continue;
        const int x = qRound(positionAt(cue.at));
        if (x < last + 2) continue;
        last = x;
        auto guide = color;
        guide.setAlpha(88);
        painter.fillRect(x, rulerHeight, 1, height - rulerHeight, guide);
        painter.setBrush(color);
        painter.drawPolygon(QPolygon{{x-4,y},{x+5,y},{x+5,y+4},{x,y+9},{x-4,y+4}});
    }
}

void TimelineView::setEditRange(qint64 start, qint64 end)
{
    if (rangeStart == start && rangeEnd == end)
        return;
    rangeStart = start;
    rangeEnd = end;
    invalidateTracks();
}

void TimelineView::setFrameRate(int fps)
{
    if (frameRate != fps) nudge = {};
    frameRate = qMax(1, fps);
    viewport()->update(0, 0, gutterWidth, rulerHeight);
}

void TimelineView::setPlayhead(qint64 sequenceMs)
{
    const auto oldTime = playheadMs;
    const auto oldOffset = scrollOffset();
    const auto oldX = qRound(positionAt(playheadMs));
    playheadMs = std::clamp(sequenceMs, 0LL, std::max(EditProject::maxTimelineMs, duration));
    if (playheadMs > duration)
        updateScrollRanges();
    const double x = positionAt(playheadMs);
    const double width = viewport()->width() - gutterWidth;
    if (oldTime != playheadMs && width > 0 && (x < gutterWidth || x >= viewport()->width()))
        setScrollOffset(playheadMs * scale() - width * 0.6);
    if (oldOffset != scrollOffset()) {
        invalidateTracks();
    } else if (oldTime != playheadMs) {
        // Keep disconnected strips separate even for a large seek. A bounding
        // box across both positions would repaint the entire intervening edit.
        const auto strip = [this](int cursor) { return QRect(cursor - 8, 0, 17, viewport()->height()); };
        viewport()->update(QRegion(strip(oldX)) | strip(qRound(x)) | QRect(0, 0, gutterWidth, rulerHeight));
    }
}

void TimelineView::setSelectedClip(int index)
{
    const auto next = index >= 0 && index < blocks.size() ? index : -1;
    if (selected == next)
        return;
    nudge = {};
    selected = next;
    if (selected >= 0 && gesture == Gesture::None) {
        const auto& block = blocks.at(selected);
        if (const auto* row = rowForTrack(block.track)) {
            revealLane(*row, block.lane);
            const auto rect = bounds(*row, block);
            if (rect.left() >= viewport()->width() || rect.right() <= gutterWidth) {
                const auto at = playheadMs >= block.start && playheadMs < block.end ? playheadMs : block.start;
                setScrollOffset(at * scale() - .6 * (viewport()->width() - gutterWidth));
            }
        }
    }
    invalidateTracks();
}

void TimelineView::setSelectedClips(const QSet<int>& indices)
{
    selection = indices;
    invalidateTracks();
}

void TimelineView::zoomAtPlayhead(int direction)
{
    const auto anchor = std::clamp(playheadMs * scale() - scrollOffset(), 0.0,
        double(qMax(0, viewport()->width() - gutterWidth)));
    requestedScale = std::clamp(scale() * std::pow(1.3, direction), fitScale(), maxScale);
    updateScrollRanges();
    setScrollOffset(playheadMs * scale() - anchor);
    invalidateTracks();
}

void TimelineView::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasFormat("application/x-cazy-creative-id"))
        event->acceptProposedAction();
}

void TimelineView::dragMoveEvent(QDragMoveEvent* event)
{
    const auto* row = rowAt(event->position().y(), false);
    const auto payload = event->mimeData()->data("application/x-cazy-creative-id");
    if (!row || row->track < 0 || event->position().x() < gutterWidth || payload.size() < 2 || payload.size() > 256)
        return;
    if (payload.startsWith('Y') || payload.startsWith('G')
        || ((payload.startsWith('F') || payload.startsWith('T') || payload.startsWith('I')) && clipAt(*row, event->position()) >= 0))
        event->acceptProposedAction();
}

void TimelineView::dropEvent(QDropEvent* event)
{
    const auto* row = rowAt(event->position().y(), false);
    const auto payload = event->mimeData()->data("application/x-cazy-creative-id");
    if (!row || row->track < 0 || event->position().x() < gutterWidth || payload.size() < 2 || payload.size() > 256)
        return;
    const auto id = QString::fromUtf8(payload.mid(1));
    if (payload.startsWith('Y') || payload.startsWith('G')) {
        emit generatedPresetDropped(id, payload.startsWith('Y'), timeAt(event->position().x()), row->track);
    } else {
        const auto index = clipAt(*row, event->position());
        if (index < 0)
            return;
        if (payload.startsWith('I')) emit impactDropped(index, id, timeAt(event->position().x()));
        else if (payload.startsWith('T') || payload.startsWith('F')) emit effectDropped(index, id, payload.startsWith('T'));
        else return;
    }
    event->acceptProposedAction();
}

void TimelineView::setZoomPercent(int value)
{
    const auto anchor = std::clamp(playheadMs * scale() - scrollOffset(), 0.0,
        double(qMax(0, viewport()->width() - gutterWidth)));
    requestedScale = fitScale() * std::pow(maxScale / fitScale(), qBound(0, value, 100) / 100.0);
    updateScrollRanges();
    setScrollOffset(value == 0 ? 0 : playheadMs * scale() - anchor);
    invalidateTracks();
}

void TimelineView::setTrackCounts(int videoTracks, int audioTracks)
{
    const int video = std::clamp(videoTracks, 1, EditProject::maxTracks);
    const int audio = std::clamp(audioTracks, 0, EditProject::maxTracks);
    if (video == videoTrackCount && audio == audioTrackCount)
        return;
    videoTrackCount = video;
    audioTrackCount = audio;
    rebuildRows();
}

void TimelineView::revealLane(const Row& row, int lane)
{
    const int span = laneSize(row.track);
    const int top = row.top + lane * span;
    const int space = qMax(1, viewport()->height() - rulerHeight);
    auto* bar = verticalScrollBar();
    // Move only as far as necessary. A lane taller than the viewport
    // aligns at its top, keeping the trim and fade handles in view.
    bar->setValue(std::clamp(bar->value(), top + qMin(span, space) - space, top));
}

void TimelineView::setSelectedTrack(int track)
{
    const auto* row = rowForTrack(track);
    if (!row || selectedTrack == track)
        return;
    selectedTrack = track;
    const bool focused = selected >= 0 && blocks.at(selected).track == track;
    if (gesture == Gesture::None && !(focused && selection.contains(selected)))
        revealLane(*row, focused ? blocks.at(selected).lane : 0);
    invalidateTracks();
}

void TimelineView::setSnapping(bool enabled)
{
    snapEnabled = enabled;
}

int TimelineView::laneSize(int track) const
{
    return showFilmstrips && track >= 0
        ? filmstripLaneSizes.value(track, qMax(stripLaneHeight, trackLaneSizes.value(track)))
        : trackLaneSizes.value(track, laneHeight);
}

void TimelineView::setFilmstrips(bool enabled)
{
    if (showFilmstrips == enabled) return;
    clearGesture();
    showFilmstrips = enabled;
    filmstrip->cancel(!enabled);
    rebuildRows();
    if (const auto* row = rowForTrack(selectedTrack)) {
        const bool focus = selected >= 0 && selected < blocks.size() && blocks.at(selected).track == selectedTrack;
        revealLane(*row, focus ? blocks.at(selected).lane : 0);
    }
}

void TimelineView::hideEvent(QHideEvent* event)
{
    mediaDelay.stop();
    if (mediaJob) mediaJob->cancel();
    filmstrip->cancel(false);
    tracksDirty = true;
    QAbstractScrollArea::hideEvent(event);
}

void TimelineView::rebuildRows()
{
    struct TrackCounts { int video; int audio; };
    TrackCounts count{videoTrackCount, audioTrackCount};
    for (const auto& block : blocks) {
        if (block.track >= 0 && block.track < EditProject::maxTracks)
            count.video = std::max(count.video, block.track + 1);
        if (block.track < 0 && block.track >= -EditProject::maxTracks)
            count.audio = std::max(count.audio, -block.track);
    }
    const double offset = scrollOffset();
    rows.clear();
    for (int track = count.video - 1; track >= -count.audio; --track)
        rows.append({track, 0, laneHeight, {}});

    for (int index = 0; index < blocks.size(); ++index) {
        const int row = count.video - 1 - blocks[index].track;
        if (row >= 0 && row < rows.size())
            rows[row].clips.append(index);
    }

    int top = 0;
    for (auto& row : rows) {
        row.top = top;
        std::stable_sort(row.clips.begin(), row.clips.end(), [this](int first, int second) {
            return blocks[first].start < blocks[second].start;
        });
        QList<qint64> laneEnds;
        row.latestEnds.reserve(row.clips.size());
        qint64 latest = 0;
        for (const int index : row.clips) {
            auto& block = blocks[index];
            latest = std::max(latest, block.end);
            row.latestEnds.append(latest);
            auto lane = std::find_if(laneEnds.begin(), laneEnds.end(), [&](qint64 end) { return end <= block.start; });
            block.lane = int(lane - laneEnds.begin());
            if (lane == laneEnds.end())
                laneEnds.append(block.end);
            else
                *lane = block.end;
        }
        row.height = std::max(1, int(laneEnds.size())) * laneSize(row.track);
        top += row.height;
    }
    if (!rowForTrack(selectedTrack))
        selectedTrack = 0;
    updateScrollRanges();
    setScrollOffset(offset);
    invalidateTracks();
}

double TimelineView::fitScale() const
{
    if (duration <= 0)
        return defaultScale;
    return std::min(maxScale, std::max(1, viewport()->width() - gutterWidth - 15) / double(duration));
}

double TimelineView::scale() const
{
    return std::max(fitScale(), requestedScale);
}

double TimelineView::scrollOffset() const
{
    const auto* bar = horizontalScrollBar();
    return bar->maximum() > 0 ? maxOffset * bar->value() / bar->maximum() : 0;
}

void TimelineView::setScrollOffset(double pixels)
{
    auto* bar = horizontalScrollBar();
    if (maxOffset > 0)
        bar->setValue(int(std::round(std::clamp(pixels / maxOffset, 0.0, 1.0) * bar->maximum())));
}

void TimelineView::updateScrollRanges()
{
    const int rowsHeight = rows.isEmpty() ? 0 : rows.back().top + rows.back().height;
    auto* vertical = verticalScrollBar();
    const int rowSpace = std::max(1, viewport()->height() - rulerHeight);
    vertical->setRange(0, std::max(0, rowsHeight - rowSpace));
    vertical->setPageStep(rowSpace);
    const double oldOffset = scrollOffset();
    auto* horizontal = horizontalScrollBar();
    const int visible = std::max(1, viewport()->width() - gutterWidth);
    const double padding = std::max(120.0, visible * 0.4);
    maxOffset = std::max(0.0, std::max({duration, playheadMs, extendedEnd}) * scale() + padding - visible);
    horizontal->setRange(0, int(std::ceil(std::min(maxOffset, double(std::numeric_limits<int>::max())))));
    horizontal->setPageStep(visible);
    setScrollOffset(oldOffset);
}

double TimelineView::positionAt(qint64 timeMs) const
{
    return gutterWidth + timeMs * scale() - scrollOffset();
}

qint64 TimelineView::timeAt(double x) const
{
    return std::clamp(dragTimeAt(x), 0LL, std::max(EditProject::maxTimelineMs, duration));
}

qint64 TimelineView::dragTimeAt(double x) const
{
    return qRound64((x - gutterWidth + scrollOffset()) / scale());
}

const TimelineView::Row* TimelineView::rowForTrack(int track) const
{
    const auto row = std::find_if(rows.cbegin(), rows.cend(), [&](const Row& item) { return item.track == track; });
    return row == rows.cend() ? nullptr : &*row;
}

const TimelineView::Row* TimelineView::rowAt(double y, bool clamp) const
{
    if (rows.isEmpty() || (!clamp && y < rulerHeight))
        return nullptr;
    const auto fromTop = std::max(y, double(rulerHeight)) - rulerHeight + verticalScrollBar()->value();
    for (const auto& row : rows) {
        if (fromTop < row.top + row.height)
            return &row;
    }
    return clamp ? &rows.back() : nullptr;
}

QRectF TimelineView::viewportClipRect(int index) const
{
    if (index < 0 || index >= blocks.size()) return {};
    const auto& block = blocks.at(index);
    const auto* row = rowForTrack(block.track);
    return row ? bounds(*row, block) : QRectF{};
}

int TimelineView::Row::firstCandidate(qint64 time) const
{
    return int(std::lower_bound(latestEnds.cbegin(), latestEnds.cend(), time) - latestEnds.cbegin());
}

int TimelineView::clipAt(const Row& row, const QPointF& position) const
{
    if (position.x() < gutterWidth)
        return -1;
    const auto time = timeAt(position.x());
    int endHandle = -1;
    for (auto i = row.firstCandidate(time); i < row.clips.size(); ++i) {
        const int index = row.clips.at(i);
        const auto& block = blocks[index];
        if (block.start > time)
            break;
        if (block.end >= time && bounds(row, block).adjusted(-1, -1, 1, 1).contains(position)) {
            // The next clip owns a shared cut. Retain the final right-hand
            // trim target when there is no clip starting on this boundary.
            if (time < block.end) return index;
            endHandle = index;
        }
    }
    return endHandle;
}

QRectF TimelineView::bounds(const Row& row, const Block& block) const
{
    const double left = positionAt(block.start);
    const auto lane = laneSize(row.track);
    const double top = rulerHeight + row.top + block.lane * lane - verticalScrollBar()->value();
    return {left, top + lanePadding, std::max(1.0, (block.end - block.start) * scale() - 1.0),
            lane - 2.0 * lanePadding};
}

qint64 TimelineView::snapDelta(qint64 start, std::optional<qint64> end, int skip) const
{
    const auto limit = std::clamp(qRound64(8.0 / scale()), 1LL, 400LL);
    qint64 closest = limit + 1;
    qint64 delta = 0;
    auto find = [&](qint64 edge) {
        auto use = [&](qint64 point) {
            const auto distance = std::abs(point - edge);
            if (distance < closest) {
                closest = distance;
                delta = point - edge;
            }
        };
        use(0);
        use(playheadMs);
        const auto snapMarkers = [&](const QList<qint64>& times) {
            const auto it = std::lower_bound(times.cbegin(), times.cend(), edge);
            if (it != times.cend()) use(*it);
            if (it != times.cbegin()) use(*std::prev(it));
        };
        snapMarkers(markerEdges);
        snapMarkers(gameplayMarkers);
        snapMarkers(beatMarkers);
        auto it = std::lower_bound(snapPoints.cbegin(), snapPoints.cend(), QPair<qint64, int>{edge - limit, -1});
        for (; it != snapPoints.cend() && it->first <= edge + limit; ++it) {
            if (it->second != skip)
                use(it->first);
        }
    };
    find(start);
    if (end)
        find(*end);
    return delta;
}

void TimelineView::drawFilmstrip(QPainter& painter, const Block& block, const QRectF& rect,
                                 const QRectF& visible, const MediaPreview& media, bool wave) const
{
    if (media.resolvedPath.isEmpty() || block.in >= block.out || block.start >= block.end) return;
    const auto band = rect.adjusted(3., 20., -3., wave ? -18. : -3.);
    const auto window = band.intersected(visible);
    if (window.isEmpty()) return;
    // Anchor the grid to the event, not the viewport. At maximum zoom a
    // single long take may span millions of pixels. Never visit hidden cells.
    const int count = qMax(1, qRound(band.width() / (band.height() * 16. / 9.)));
    const double pitch = band.width() / count;
    const int first = qBound(0, int((window.left() - band.left()) / pitch), count - 1);
    const int last = qBound(first, int((window.right() - band.left()) / pitch), count - 1);
    const double origin = velocityPosition(block.velocity, block.speed, block.in);
    const double span = velocityPosition(block.velocity, block.speed, block.out) - origin;
    painter.save();
    painter.setClipRect(window, Qt::IntersectClip);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.fillRect(window, QColor(0x111e2c));
    for (int i = first; i <= last; ++i) {
        const QRectF cell(band.left() + pitch * i, band.top(), pitch - 1., band.height());
        const double t = (cell.center().x() - rect.left()) / rect.width();
        const double ms = velocitySource(block.velocity, block.speed, origin + t * span);
        const auto us = qBound(block.in * 1000, qRound64(ms * 1000.), block.out * 1000 - 1);
        // Allow at most the central quarter-cell preceding the midpoint on
        // coarse grids. Integrate the rate curve before bounding the window.
        const auto earlyT = t - .24 * pitch / rect.width();
        const auto early = velocitySource(block.velocity, block.speed, origin + earlyT * span);
        const auto radius = qMin(2500000LL, us - qRound64(early * 1000.));
        const auto image = media.still ? media.poster
            : filmstrip->picture(media.resolvedPath, us, radius >= 500000 ? radius : 0);
        if (image.isNull()) continue;
        const auto size = QSizeF(image.size()).scaled(cell.size(), Qt::KeepAspectRatio);
        const auto offset = QPointF(size.width() * .5, size.height() * .5);
        painter.drawImage(QRectF(cell.center() - offset, size), image);
    }
    painter.restore();
}

void TimelineView::drawBlock(QPainter& painter, const Block& block, const QRectF& rect, bool highlighted, bool ghost) const
{
    const bool audio = block.track < 0;
    const bool silent = audio && trackGains.value(block.track, 1.) == 0;
    const QColor fill = silent ? QColor(0x243335)
        : audio ? QColor(highlighted ? 0x1b514e : 0x143e3d)
        : block.title ? QColor(highlighted ? 0x563e62 : 0x422f4e)
        : QColor(highlighted ? 0x344f6c : 0x273d57);
    const QColor border = highlighted ? mint : silent ? QColor(0x435055)
        : audio ? QColor(0x2f6562) : block.title ? QColor(0x76587f) : QColor(0x456483);
    if (rect.width() < 8.) {
        // At fit zoom several events can share a pixel. Avoid stroking a
        // rounded path for each one; keep even a one-frame selection visible.
        painter.fillRect((highlighted ? rect.adjusted(0., -2., 0., 2.) : rect).toAlignedRect(), highlighted ? mint : fill);
        return;
    }

    // Limit raster coordinates for a long event at maximum zoom. Text is
    // anchored to the visible clip, never to a moving repaint strip.
    const QRectF window(gutterWidth, rulerHeight, viewport()->width() - gutterWidth, viewport()->height() - rulerHeight);
    const auto box = rect.intersected(window.adjusted(-10, -10, 10, 10)).adjusted(.5, .5, -.5, -.5);
    if (box.isEmpty())
        return;
    painter.setPen(ghost ? QPen(border, 1.5, Qt::DashLine) : QPen(border, highlighted ? 1.7 : 1.));
    painter.setBrush(fill);
    painter.drawRoundedRect(box, 4., 4.);

    const auto media = previews.constFind(block.mediaKey);
    const bool loaded = !ghost && media != previews.cend();
    const bool showWave = loaded && block.showAudio && !media->peaks.isEmpty() && rect.width() >= minWaveWidth;
    const auto visible = rect.intersected(window);
    // Follow the visible horizontal range only. Re-centering a poster on
    // a thin vertical slice can paint over the next lane's trim handles.
    QRectF label(visible.left() + 10., rect.top(), visible.width() - 19., rect.height());
    const bool strip = showFilmstrips && !ghost && !audio && !block.title && rect.width() >= minStripWidth;
    if (strip) {
        label.setBottom(qMin(label.bottom(), rect.top() + 19.));
        if (loaded) drawFilmstrip(painter, block, rect, visible, *media,
            showWave || (block.showAudio && !media->triedAudio && !media->still));
    }
    if (showWave) {
        // Leave a dedicated text row above the envelope, even on short tracks.
        label.setBottom(qMin(label.bottom(), rect.top() + 19.));
        const auto& samples = media->peaks;
        const double amplitude = strip ? 7. : qMax(2., (rect.height() - 21.) / 2.);
        const double center = rect.bottom() - amplitude - 2.;
        const double span = rect.width() - 14.;
        const double start = rect.left() + 7.;
        const auto origin = velocityPosition(block.velocity, block.speed, block.in);
        const auto end = velocityPosition(block.velocity, block.speed, block.out);
        const auto sampleX = [&](qsizetype i) {
            const double t = i / double(samples.size());
            if (block.velocity.isEmpty() || end <= origin)
                return start + span * t;
            const auto position = velocityPosition(block.velocity, block.speed, block.in + t * (block.out - block.in));
            return start + span * (position - origin) / (end - origin);
        };
        const auto color = silent ? QColor(0x778e8d) : audio ? QColor(0x66ccb8) : QColor(0x92bcdf);
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, false);
        double left = start;
        for (qsizetype i = 0; i < samples.size() && left <= visible.right(); ++i) {
            const auto right = sampleX(i + 1);
            if (right >= visible.left()) {
                const auto level = qBound(.55, std::sqrt(samples.at(i)) * amplitude, amplitude);
                const double gap = right - left > 2. ? 1. : 0.;
                painter.fillRect(QRectF(left, center - level, qMax(1., right - left - gap), 2. * level), color);
            }
            left = right;
        }
        painter.restore();
    }

    if (!ghost && !audio && block.transitionMs > 0) {
        const double start = positionAt(block.start - block.transitionOffsetMs);
        const double end = positionAt(block.start - block.transitionOffsetMs + block.transitionMs);
        const auto span = QRectF(start, rect.top(), end - start, rect.height()).intersected(box.adjusted(1, 1, -1, -1));
        if (!span.isEmpty()) {
            painter.fillRect(span, QColor(115, 219, 227, 39));
            painter.fillRect(QRectF(span.left(), span.bottom() - 2., span.width(), 2.), QColor(0x91d9ed));
            // Show the incoming transition on the exact overlap, including
            // only its surviving portion after a front trim.
            if (span.width() >= 20.) {
                const auto x = span.left() + qMin(17., span.width() / 2.);
                const auto y = span.center().y();
                painter.setPen(QPen(QColor(0xb6eef7), 1.25));
                painter.setBrush(QColor(0x1e384b));
                painter.drawRoundedRect(QRectF(x - 8., y - 5., 16., 10.), 2., 2.);
                painter.drawLine(QPointF(x - 6., y - 4.), QPointF(x + 6., y + 4.));
                painter.drawLine(QPointF(x - 6., y + 4.), QPointF(x + 6., y - 4.));
                label.setLeft(qMax(label.left(), x + 15.));
            }
        }
    }

    if (loaded && !strip && !audio && !media->poster.isNull() && label.width() > 106. && rect.width() >= minPosterWidth) {
        const auto h = showWave ? 15. : qMin(43., rect.height() - 8.);
        const auto size = QSizeF(media->poster.size()).scaled(h * 16. / 9., h, Qt::KeepAspectRatio);
        const QRectF image(QPointF(label.left(), label.center().y() - size.height() / 2.), size);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(image, media->poster);
        label.setLeft(image.right() + 8.);
    } else if (block.title && label.width() >= 82.) {
        painter.setFont(labelFont(15, QFont::Bold));
        painter.setPen(QColor(0xe3b9ef));
        painter.drawText(QRectF(label.left(), rect.top(), 12., rect.height()), Qt::AlignCenter, QStringLiteral("T"));
        label.setLeft(label.left() + 19.);
    }

    if (!ghost && label.width() >= 66. && (!block.velocity.isEmpty() || !qFuzzyCompare(block.speed, 1.) || block.effects)) {
        painter.setFont(labelFont(11, QFont::DemiBold));
        const auto badge = [&](const QString& text, QColor color) {
            const auto w = painter.fontMetrics().horizontalAdvance(text) + 10.;
            if (label.width() < w + 40.) return;
            const QRectF tag(label.right() - w, label.center().y() - 7.5, w, 15.);
            painter.setBrush(QColor(10, 18, 29, 158));
            painter.setPen(Qt::NoPen);
            painter.drawRoundedRect(tag, 3., 3.);
            painter.setPen(color);
            painter.drawText(tag, Qt::AlignCenter, text);
            label.setRight(tag.left() - 5.);
        };
        if (!block.velocity.isEmpty()) badge(tr("Ramp"), QColor(0x9debd9));
        else if (!qFuzzyCompare(block.speed, 1.))
            badge(tr("%1×").arg(block.speed, 0, 'g', 3), QColor(0x9debd9));
        if (!audio && block.effects) badge(tr("FX"), QColor(0xc9ddf7));
    }
    if (label.width() > 13.) {
        painter.setFont(labelFont(13, highlighted ? QFont::DemiBold : QFont::Normal));
        painter.setPen(silent ? QColor(0xb7c3c6) : ink);
        painter.drawText(label, Qt::AlignVCenter | Qt::TextSingleLine,
            painter.fontMetrics().elidedText(block.label, Qt::ElideMiddle, int(label.width())));
    }

    if (!ghost && rect.width() >= 30.) {
        auto in = block.fadeInMs, out = block.fadeOutMs;
        if (fadeChange && pressedClip >= 0 && &block == &blocks[pressedClip]) {
            if (gesture == Gesture::FadeIn) in = *fadeChange;
            if (gesture == Gesture::FadeOut) out = *fadeChange;
        }
        const double inX = qBound(rect.left() + 5, positionAt(block.start + in), rect.right() - 5);
        const double outX = qBound(rect.left() + 5, positionAt(block.end - out), rect.right() - 5);
        const double y = rect.top() + 5.;
        painter.setPen(QPen(QColor(210, 242, 239, 180), 1.25));
        if (in > 0) painter.drawLine(QPointF(rect.left() + 1., rect.bottom() - 1.), QPointF(inX, y));
        if (out > 0) painter.drawLine(QPointF(outX, y), QPointF(rect.right() - 1., rect.bottom() - 1.));
        painter.setPen(Qt::NoPen);
        const auto fadeHandle = [&](double x, bool active) {
            painter.setBrush(highlighted ? mint : active ? QColor(0xd3f1eb) : QColor(220, 234, 245, 120));
            const double r = active || highlighted ? 3.1 : 2.3;
            painter.drawPolygon(QPolygonF{{x - r, y - 2.}, {x + r, y - 2.}, {x, y + r}});
        };
        fadeHandle(inX, in > 0);
        fadeHandle(outX, out > 0);
    }

    if (!ghost && rect.width() >= 22. && !block.speedTimes.isEmpty()) {
        painter.setBrush(mint);
        painter.setPen(QPen(QColor(0x174d56), 1));
        for (const auto time : block.speedTimes)
            painter.drawEllipse(QPointF(positionAt(time), rect.top() + 4.), 3., 3.);
    }

    if (highlighted && rect.width() >= 17. && !ghost) {
        painter.setPen(QPen(mint, 2., Qt::SolidLine, Qt::RoundCap));
        const auto h = qMin(9., (rect.height() - 18.) / 2.);
        for (const double x : {rect.left() + 4., rect.right() - 4.})
            painter.drawLine(QPointF(x, rect.center().y() - h), QPointF(x, rect.center().y() + h));
    }

    if (!ghost && !block.keyframeTimes.isEmpty() && rect.width() >= 12.) {
        painter.setPen(QPen(QColor(0x493619), .7));
        painter.setBrush(QColor(0xffce80));
        for (const auto time : block.keyframeTimes) {
            const double x = std::clamp(positionAt(time), rect.left() + 5, rect.right() - 5);
            const double y = rect.bottom() - 5;
            painter.drawPolygon(QPolygonF{{x - 3.4, y}, {x, y - 3.4}, {x + 3.4, y}, {x, y + 3.4}});
        }
    }
}

void TimelineView::invalidateTracks()
{
    tracksDirty = true;
    viewport()->update();
}

void TimelineView::paintEvent(QPaintEvent*)
{
    QPainter painter(viewport());
    // Keep a single opaque, device-scale layer behind the changing cursor.
    // A precise seek can then restore its old pixels without rerasterizing
    // thousands of clips or changing antialiased edges under a partial clip.
    const auto ratio = viewport()->devicePixelRatioF();
    const QSize pixels(qCeil(viewport()->width() * ratio), qCeil(viewport()->height() * ratio));
    constexpr qint64 maxPixels = 8 * 1024 * 1024;
    if (trackLayer.size() != pixels || trackLayer.devicePixelRatio() != ratio) {
        trackLayer = {};
        if (qint64(pixels.width()) * pixels.height() <= maxPixels) {
            trackLayer = QPixmap(pixels);
            trackLayer.setDevicePixelRatio(ratio);
        }
        tracksDirty = true;
    }
    if (trackLayer.isNull()) {
        drawTracks(painter);
    } else {
        if (tracksDirty) {
            QPainter layerPainter(&trackLayer);
            drawTracks(layerPainter);
            tracksDirty = false;
        }
        painter.drawPixmap(0, 0, trackLayer);
    }
    drawCursor(painter);
}

void TimelineView::setBufferedRange(QPair<qint64,qint64> range)
{
    if (range == bufferedRange) return;
    bufferedRange = range;
    // Update only the ruler. Rebuilding the entire track layer on every
    // new decoded buffer would compete directly with playback.
    viewport()->update(gutterWidth, rulerHeight - 5, viewport()->width() - gutterWidth, 2);
}

void TimelineView::drawCursor(QPainter& painter) const
{
    const int width = viewport()->width();
    const int height = viewport()->height();
    const auto frame = qRound64(playheadMs * frameRate / 1000.);
    const auto code = timestamp(frame / frameRate * 1000, false)
        + QStringLiteral(":%1").arg(frame % frameRate, 2, 10, QLatin1Char('0'));
    painter.setFont(labelFont(13, QFont::DemiBold));
    painter.setPen(mint);
    painter.drawText(QRect(10, 0, gutterWidth - 16, rulerHeight), Qt::AlignVCenter, code);
    const int start = 15 + painter.fontMetrics().horizontalAdvance(code);
    painter.setFont(labelFont(11));
    painter.setPen(muted);
    const auto fps = tr("%1 fps").arg(frameRate);
    if (start + painter.fontMetrics().horizontalAdvance(fps) <= gutterWidth - 10)
        painter.drawText(QRect(start, 0, gutterWidth - 10 - start, rulerHeight), Qt::AlignRight | Qt::AlignVCenter, fps);

    if (hasFocus())
        painter.fillRect(QRect(0, rulerHeight - 2, gutterWidth - 1, 2), mint);

    if (bufferedRange.second > bufferedRange.first) {
        const auto left = qMax(double(gutterWidth), positionAt(bufferedRange.first));
        const auto right = qMin(double(width), positionAt(bufferedRange.second));
        if (right > left)
            painter.fillRect(QRectF(left, rulerHeight - 5, right - left, 2), QColor(0x65afff));
    }
    const double marker = positionAt(playheadMs);
    if (marker >= gutterWidth && marker < width) {
        const int x = qRound(marker);
        painter.fillRect(QRect(x - 1, 0, 3, height), QColor(12, 14, 18, 95));
        painter.fillRect(QRect(x, 0, 1, height), coral);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(coral);
        painter.drawPolygon(QPolygonF{{x - 5.5, 0.}, {x + 6.5, 0.}, {x + 6.5, 6.},
                                      {x + .5, 12.}, {x - 5.5, 6.}});
    }
}

void TimelineView::drawTracks(QPainter& painter)
{
    filmstrip->begin();
    const int width = viewport()->width();
    const int height = viewport()->height();
    const int rowScroll = verticalScrollBar()->value();
    const auto body = QRect(gutterWidth, rulerHeight, width - gutterWidth, height - rulerHeight);
    const auto s = scale();
    const auto leftTime = timeAt(gutterWidth);
    const auto rightTime = timeAt(width);
    painter.fillRect(viewport()->rect(), background);
    painter.fillRect(QRect(0, 0, width, rulerHeight), surface);
    painter.fillRect(QRect(0, 0, gutterWidth, rulerHeight), raised);

    painter.save();
    painter.setClipRect(QRect(0, rulerHeight, width, height - rulerHeight));
    for (const auto& row : rows) {
        const int top = rulerHeight + row.top - rowScroll;
        if (top + row.height <= rulerHeight || top >= height)
            continue;
        const bool audio = row.track < 0;
        const bool current = row.track == selectedTrack;
        painter.fillRect(QRect(gutterWidth, top, width - gutterWidth, row.height),
            current ? QColor(0x171c22) : audio ? QColor(0x11191b) : QColor(0x12151a));
        painter.fillRect(QRect(0, top + row.height - 1, width, 1), divider);
        painter.fillRect(QRect(0, top, gutterWidth, row.height - 1), current ? raised : surface);
        if (current)
            painter.fillRect(QRect(0, top + 1, 3, row.height - 3), mint);
        // A newly revealed lane can leave just a sliver of the previous row.
        if (!audio && qMin(top + row.height, height) - qMax(top, rulerHeight) < 20)
            continue;
        // Audio widgets stay in their existing hit band as tracks resize.
        const int center = audio ? top + 19 : (qMax(top, rulerHeight) + qMin(top + row.height, height)) / 2;
        const auto name = audio ? tr("A%1").arg(-row.track) : tr("V%1").arg(row.track + 1);
        painter.setFont(labelFont(13, QFont::DemiBold));
        painter.setPen(current ? mint : ink);
        painter.drawText(QRect(4, center - 10, 30, 20), Qt::AlignCenter, name);
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        if (audio) {
            const double gain = gesture == Gesture::TrackVolume && volumeTrack == row.track
                ? gainAt(volumeX) : trackGains.value(row.track, 1.);
            const QRect mute(34, center - 11, 23, 22);
            painter.setPen(QPen(gain == 0 ? coral : QColor(0x414854)));
            painter.setBrush(gain == 0 ? QColor(0x512f32) : raised);
            painter.drawRoundedRect(mute, 4, 4);
            painter.setFont(labelFont(11, QFont::DemiBold));
            painter.setPen(gain == 0 ? QColor(0xffafa6) : ink);
            painter.drawText(mute, Qt::AlignCenter, tr("M"));
            painter.setFont(labelFont(11));
            painter.setPen(gain == 0 ? QColor(0xffafa6) : muted);
            painter.drawText(QRect(gainStart, top + 3, gainEnd - gainStart, 16), Qt::AlignCenter,
                tr("%1%").arg(qRound(gain * 100)));
            const int x = gainStart + qRound(qBound(0., gain, 1.) * (gainEnd - gainStart));
            painter.setPen(QPen(QColor(0x48515d), 2., Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(gainStart, top + 26, gainEnd, top + 26);
            painter.setPen(QPen(mint, 2., Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(gainStart, top + 26, x, top + 26);
            painter.setPen(Qt::NoPen);
            painter.setBrush(gain == 0 ? muted : mint);
            painter.drawEllipse(QPointF(x, top + 26), 3.5, 3.5);
        } else {
            painter.setPen(QPen(current ? QColor(0x9ac9f4) : muted, 1.25));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(38., center - 5.5, 16., 11.), 2., 2.);
            painter.setBrush(painter.pen().color());
            painter.setPen(Qt::NoPen);
            painter.drawPolygon(QPolygonF{{44.5, center - 3.}, {49., double(center)}, {44.5, center + 3.}});
            painter.setFont(labelFont(12));
            painter.setPen(current ? ink : muted);
            painter.drawText(QRect(65, center - 10, 74, 20), Qt::AlignVCenter, tr("Video"));
        }
        painter.restore();
    }
    painter.restore();

    painter.save();
    painter.setClipRect(QRect(gutterWidth, 0, width - gutterWidth, height));
    const auto step = rulerStep(s);
    const auto firstTick = leftTime - leftTime % step;
    const int subdivisions = step * s >= 145 ? 10 : 5;
    painter.setFont(labelFont(12));
    for (qint64 time = firstTick; time <= rightTime; time += step) {
        const int x = qRound(positionAt(time));
        painter.fillRect(QRect(x, rulerHeight, 1, height - rulerHeight), QColor(100, 117, 139, 39));
        painter.fillRect(QRect(x, rulerHeight - 8, 1, 8), QColor(0x75808e));
        for (int i = 1; i < subdivisions; ++i) {
            const auto tick = qRound(positionAt(time) + step * s * i / subdivisions);
            const int h = i * 2 == subdivisions ? 6 : 3;
            painter.fillRect(QRect(tick, rulerHeight - h, 1, h), QColor(0x49515f));
        }
        const auto label = timestamp(time, step < 1000);
        if (x + 7 >= gutterWidth && x + 7 + painter.fontMetrics().horizontalAdvance(label) <= width) {
            painter.setPen(QColor(0xb5bdc9));
            painter.drawText(x + 7, rulerHeight - 11, label);
        }
        if (time > std::numeric_limits<qint64>::max() - step)
            break;
    }

    painter.save();
    painter.setClipRect(body, Qt::IntersectClip);
    painter.setRenderHint(QPainter::Antialiasing);
    bool needsMedia = false;
    for (const auto& row : rows) {
        const int top = rulerHeight + row.top - rowScroll;
        if (top + row.height <= rulerHeight || top >= height)
            continue;
        const auto from = timeAt(gutterWidth - 2);
        const auto to = timeAt(width + 2);
        for (auto i = row.firstCandidate(from); i < row.clips.size(); ++i) {
            const int index = row.clips.at(i);
            const auto& block = blocks.at(index);
            if (block.start > to)
                break;
            if (block.end < from)
                continue;
            const auto rect = bounds(row, block);
            if (rect.bottom() < rulerHeight || rect.top() >= height)
                continue;
            if (!needsMedia && !block.mediaKey.isEmpty() && rect.width() >= minWaveWidth) {
                const auto media = previews.constFind(block.mediaKey);
                needsMedia = (block.showAudio && (media == previews.cend() || !media->triedAudio))
                    || (block.track >= 0 && (showFilmstrips
                        ? rect.width() >= minStripWidth && (media == previews.cend() || !media->located)
                        : rect.width() >= minPosterWidth && (media == previews.cend() || !media->triedPoster)));
            }
            const bool dragged = change && index == pressedClip;
            if (dragged)
                painter.setOpacity(.38);
            drawBlock(painter, block, rect, index == selected || selection.contains(index), false);
            if (dragged)
                painter.setOpacity(1.);
        }
    }

    if (gesture == Gesture::BoxSelect && dragActive) {
        painter.setPen(QPen(mint, 1, Qt::DashLine));
        painter.setBrush(QColor(87, 227, 191, 28));
        painter.drawRect(selectionBox());
    }
    if (blocks.isEmpty()) {
        if (const auto* row = rowForTrack(selectedTrack)) {
            const int top = rulerHeight + row->top - rowScroll;
            painter.setPen(muted);
            painter.setFont(labelFont(13));
            painter.drawText(QRect(gutterWidth + 16, top, width - gutterWidth - 16, laneHeight),
                Qt::AlignVCenter, tr("Add media to the timeline"));
        }
    }

    if (change) {
        auto ghost = blocks[pressedClip];
        ghost.lane = change->track == ghost.track ? ghost.lane : 0;
        ghost.track = change->track;
        ghost.start = change->start;
        ghost.end = change->end;
        if (gesture == Gesture::Speed) {
            const int percent = qRound(change->speed * 100);
            ghost.label = QString("%1% speed · %2").arg(percent).arg(percent == 100 ? QString("Normal")
                : QString("%1% %2").arg(qAbs(percent - 100)).arg(percent < 100 ? "slower" : "faster"));
        }
        if (const auto* row = rowForTrack(ghost.track)) {
            painter.setOpacity(0.84);
            drawBlock(painter, ghost, bounds(*row, ghost), true, true);
        }
    }
    painter.restore();

    if (rangeStart >= 0 && rangeEnd > rangeStart) {
        const auto left = qMax<double>(gutterWidth, positionAt(rangeStart));
        const auto right = qMin<double>(width, positionAt(rangeEnd));
        if (right > left) {
            // Avoid painting over ruler text or obscuring thumbnails in a loop.
            painter.fillRect(QRectF(left, 0, right - left, rulerHeight), QColor(87, 227, 191, 30));
            painter.fillRect(QRectF(left, 0, right - left, 2.), mint);
            painter.fillRect(QRectF(left, rulerHeight, right - left, height - rulerHeight), QColor(87, 227, 191, 11));
            for (const auto edge : {positionAt(rangeStart), positionAt(rangeEnd)}) {
                if (edge < gutterWidth || edge > width) continue;
                painter.fillRect(QRectF(edge - 1., rulerHeight - 9., 2., 9.), mint);
                painter.fillRect(QRectF(edge - 4., 0, 8., 8.), mint);
            }
        }
    }
    for (const auto& range : preRenderedRanges) {
        const double left = qMax<double>(gutterWidth, positionAt(range.first));
        const double right = qMin<double>(width, positionAt(range.second));
        if (right > left)
            painter.fillRect(QRectF(left, rulerHeight - 3, right - left, 2), QColor(0x52bb9e));
    }
    painter.setPen(QColor(0xebb872));
    auto beat = std::lower_bound(beatMarkers.cbegin(), beatMarkers.cend(), leftTime);
    for (; beat != beatMarkers.cend() && *beat <= rightTime; ++beat) {
        const auto x = qRound(positionAt(*beat));
        painter.drawLine(x, rulerHeight - 8, x, rulerHeight - 1);
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0xf2a2c9));
    auto impact = std::lower_bound(gameplayMarkers.cbegin(), gameplayMarkers.cend(), leftTime);
    for (; impact != gameplayMarkers.cend() && *impact <= rightTime; ++impact) {
        const auto x = qRound(positionAt(*impact));
        const auto y = rulerHeight - 9;
        painter.drawPolygon(QPolygon{{x - 4, y}, {x, y - 4}, {x + 4, y}, {x, y + 4}});
    }
    paintMarkers(painter, leftTime, rightTime, height);
    painter.restore();

    painter.fillRect(QRect(gutterWidth - 1, 0, 1, height), divider);
    painter.fillRect(QRect(0, rulerHeight - 1, width, 1), divider);
    filmstrip->end();
    if (needsMedia && !mediaJob && !mediaDelay.isActive())
        mediaDelay.start();
}

void TimelineView::requestMedia()
{
    if (mediaJob || !isVisible()) {
        if (!isVisible()) tracksDirty = true;
        return;
    }
    const auto visible = viewport()->rect().adjusted(gutterWidth, rulerHeight, 0, 0);
    const auto left = timeAt(gutterWidth - 1);
    const auto right = timeAt(viewport()->width() + 1);
    // Resolve the visible cuts together. An audio pass over the head of
    // a recording must not block all the picture cells further right.
    struct Query {
        QString key, path;
        qint64 in, out;
        MediaPreview tile;
        bool image, audio;
    };
    QList<Query> batch;
    std::optional<Query> firstDecode;
    QSet<QString> seen;
    for (const auto& row : rows) {
        if (seen.size() >= 128) break;
        const auto top = rulerHeight + row.top - verticalScrollBar()->value();
        if (top + row.height <= rulerHeight || top >= viewport()->height())
            continue;
        for (auto i = row.firstCandidate(left); i < row.clips.size(); ++i) {
            const auto& block = blocks.at(row.clips.at(i));
            if (block.start > right)
                break;
            if (block.mediaKey.isEmpty())
                continue;
            const auto rect = bounds(row, block);
            if (rect.width() < minWaveWidth || !rect.intersects(visible))
                continue;
            const bool strip = showFilmstrips && block.track >= 0 && rect.width() >= minStripWidth;
            const bool poster = !strip && block.track >= 0 && rect.width() >= minPosterWidth;
            if (!block.showAudio && !poster && !strip)
                continue;
            if (seen.size() >= 128) break;
            const bool duplicate = seen.contains(block.mediaKey);
            seen.insert(block.mediaKey);
            const auto tile = previews.value(block.mediaKey);
            const bool image = poster && !tile.triedPoster;
            const bool audio = block.showAudio && !tile.triedAudio;
            if (strip && !tile.located && !duplicate) {
                batch.append(Query{block.mediaKey, block.source, block.in, block.out, tile, false, false});
            } else if ((image || audio) && !firstDecode) {
                firstDecode = Query{block.mediaKey, block.source, block.in, block.out, tile, image, audio};
            }
        }
    }
    if (batch.isEmpty()) {
        if (!firstDecode) return;
        batch.append(*firstDecode);
    }
    mediaJob = new QFutureWatcher<MediaBatch>(this);
    connect(this, &QObject::destroyed, mediaJob, &QFutureWatcherBase::cancel);
    const auto scrollY = verticalScrollBar()->value();
    connect(mediaJob, &QFutureWatcher<MediaBatch>::finished, this, [this, revision = mediaRevision, left, right, scrollY] {
        const bool fresh = revision == mediaRevision && !mediaJob->isCanceled();
        const auto result = fresh ? mediaJob->result() : MediaBatch{};
        mediaJob->deleteLater();
        mediaJob = nullptr;
        if (fresh) {
            QSet<QString> added;
            for (const auto& [key, tile] : result) {
                previewOrder.removeOne(key);
                if (previewOrder.size() >= previewLimit)
                    previews.remove(previewOrder.takeFirst());
                previewOrder.append(key);
                previews.insert(key, tile);
                if (!tile.resolvedPath.isEmpty()) added.insert(tile.resolvedPath);
                if (!tile.originalPath.isEmpty()) added.insert(tile.originalPath);
            }
            // Keep watches bounded. Eviction must not leave unwatched
            // thumbnails that could reappear after a same-name replacement.
            const auto watched = mediaWatcher->files();
            if (watched.size() + added.size() > previewLimit) {
                QSet<QString> needed;
                for (const auto& preview : std::as_const(previews)) {
                    needed.insert(preview.resolvedPath);
                    needed.insert(preview.originalPath);
                }
                for (const auto& file : watched) {
                    if (!needed.contains(file)) {
                        mediaWatcher->removePath(file);
                        filmstrip->forget(file);
                    }
                }
            }
            for (const auto& path : std::as_const(added))
                if (!watched.contains(path)) mediaWatcher->addPath(path);
        }
        invalidateTracks();
        // Debounce a changing view once, not every visible clip. One worker
        // at a time rechecks the actual viewport and unfinished tiles.
        if (fresh && left == timeAt(gutterWidth - 1) && right == timeAt(viewport()->width() + 1)
            && scrollY == verticalScrollBar()->value())
            requestMedia();
    });
    const auto config = cazyStorageConfig();
    mediaJob->setFuture(QtConcurrent::run([batch, config](QPromise<MediaBatch>& job) {
        MediaBatch result;
        QHash<QString, MediaPreview> located;
        for (const auto& q : batch) {
            if (job.isCanceled()) return;
            auto tile = q.tile;
            // Repeated cuts share the path lookup and still image, but
            // audio envelopes and video in-points belong to a specific trim.
            if (!tile.located) {
                if (const auto it = located.constFind(q.path); it != located.cend()) {
                    tile = *it;
                } else {
                    const auto path = resolveCazyAsset(q.path, config);
                    tile.located = true;
                    if (QFileInfo(path).isFile()) {
                        static const QStringList stills{"jpg", "jpeg", "png", "bmp", "webp"};
                        tile.still = stills.contains(QFileInfo(q.path).suffix().toLower());
                        tile.resolvedPath = path;
                        if (path != q.path && QFileInfo(q.path).isFile()) tile.originalPath = q.path;
                        if (tile.still) {
                            tile.poster = timelinePoster(path, 0, true);
                            tile.triedPoster = true;
                            tile.triedAudio = true;
                        }
                    }
                    located.insert(q.path, tile);
                }
            }
            if (q.image && !tile.triedPoster && !tile.resolvedPath.isEmpty())
                tile.poster = timelinePoster(tile.resolvedPath, q.in, false);
            if (q.audio && !tile.still && !tile.resolvedPath.isEmpty())
                tile.peaks = readAudioWaveform(tile.resolvedPath, q.in, q.out, 180, [&] { return job.isCanceled(); });
            tile.triedPoster |= q.image;
            tile.triedAudio |= q.audio;
            result.append({q.key, std::move(tile)});
        }
        if (!job.isCanceled()) job.addResult(std::move(result));
    }));
}

void TimelineView::resizeEvent(QResizeEvent* event)
{
    const auto before = viewportClipRect(selected);
    const auto old = event->oldSize();
    QAbstractScrollArea::resizeEvent(event);
    updateScrollRanges();
    // Retain a visible focus when the dock shrinks. Respect a user who
    // already scrolled the selection out of view.
    if (gesture == Gesture::None && !before.isEmpty() && blocks.at(selected).track == selectedTrack
        && (!old.isValid() || (event->size().height() < old.height()
            && before.top() >= rulerHeight && before.bottom() <= old.height()))) {
        if (const auto* row = rowForTrack(selectedTrack))
            revealLane(*row, blocks.at(selected).lane);
    }
    invalidateTracks();
}

void TimelineView::scrollContentsBy(int, int)
{
    invalidateTracks();
}

void TimelineView::seek(qint64 timeMs)
{
    setPlayhead(timeMs);
    emit seekRequested(playheadMs);
}

void TimelineView::selectTrack(int track)
{
    if (track != selectedTrack) {
        setSelectedTrack(track);
        emit trackSelected(track);
    }
}

void TimelineView::contextMenuEvent(QContextMenuEvent* event)
{
    if (event->pos().y() < rulerHeight && event->pos().x() >= gutterWidth) {
        const auto hit = markerAt(event->pos());
        const auto t = hit >= 0 ? timelineMarkers.at(hit).at : qMin(duration, timeAt(event->pos().x()));
        QMenu menu(this);
        auto* add = menu.addAction(tr("Add marker here"));
        add->setEnabled(hit < 0 && duration > 0);
        auto* manage = menu.addAction(tr("Markers and highlights…"));
        const auto* picked = menu.exec(event->globalPos());
        if (picked == add) emit placeMarkerRequested(t);
        else if (picked == manage) emit manageMarkersRequested(t);
        event->accept();
        return;
    }
    const auto* row = rowAt(event->pos().y(), false);
    if (row && event->pos().x() >= gutterWidth) {
        const int index = clipAt(*row, event->pos());
        if (index >= 0 && blocks.at(index).title) {
            QMenu menu(this);
            auto* edit = menu.addAction(tr("Edit title generator…"));
            if (menu.exec(event->globalPos()) == edit)
                emit editTitleRequested(index);
            event->accept();
            return;
        }
        if (index >= 0) {
            QMenu menu(this);
            auto* speed = menu.addAction(tr("Speed / Smooth slow motion…"));
            auto* curve = menu.addAction(tr("Speed ramp / Velocity curve…"));
            auto* stack = blocks.at(index).track >= 0 ? menu.addAction(tr("Edit effect stack…")) : nullptr;
            auto* paste = blocks.at(index).track >= 0 ? menu.addAction(tr("Paste attributes…")) : nullptr;
            auto* transition = blocks.at(index).track >= 0 ? menu.addAction(tr("Transition editor…")) : nullptr;
            const auto* choice = menu.exec(event->globalPos());
            if (choice == speed || choice == curve) emit editSpeedRequested(index, choice == curve);
            else if (stack && choice == stack) emit editEffectsRequested(index);
            else if (paste && choice == paste) emit pasteAttributesRequested(index);
            else if (transition && choice == transition) emit editTransitionRequested(index);
            event->accept();
            return;
        }
    }
    if (!row || event->pos().x() >= gutterWidth) {
        QAbstractScrollArea::contextMenuEvent(event);
        return;
    }
    const int track = row->track;
    QMenu menu(this);
    auto* remove = menu.addAction(tr("Delete track…"));
    remove->setEnabled((track < 0 ? audioTrackCount : videoTrackCount) > 1);
    if (menu.exec(event->globalPos()) == remove)
        emit trackDeletionRequested(track);
    event->accept();
}

void TimelineView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        QAbstractScrollArea::mousePressEvent(event);
        return;
    }
    setFocus(Qt::MouseFocusReason);
    const auto position = event->position();
    const auto* row = rowAt(position.y(), false);
    if (position.y() < rulerHeight && position.x() >= gutterWidth) {
        if (const auto hit = markerAt(position); hit >= 0 && event->modifiers() == Qt::NoModifier) {
            clearGesture();
            seek(timelineMarkers.at(hit).at);
            event->accept();
            return;
        }
        pressedPosition = position.toPoint();
        dragPosition = pressedPosition;
        dragModifiers = event->modifiers();
        pressedTime = qMin(duration, timeAt(position.x()));
        const bool valid = rangeStart >= 0 && rangeEnd > rangeStart;
        const bool nearStart = valid && qAbs(position.x() - positionAt(rangeStart)) <= 8;
        const bool nearEnd = valid && qAbs(position.x() - positionAt(rangeEnd)) <= 8;
        if (nearStart || nearEnd) {
            gesture = Gesture::Range;
            pressedTime = nearStart && (!nearEnd || qAbs(position.x() - positionAt(rangeStart))
                < qAbs(position.x() - positionAt(rangeEnd))) ? rangeEnd : rangeStart;
            viewport()->setCursor(Qt::SizeHorCursor);
        } else if (valid && position.y() < 14 && position.x() > positionAt(rangeStart)
                   && position.x() < positionAt(rangeEnd) && event->modifiers() == Qt::NoModifier) {
            gesture = Gesture::RangeMove;
            pressedRangeStart = rangeStart;
            pressedRangeEnd = rangeEnd;
            viewport()->setCursor(Qt::SizeAllCursor);
        } else if (position.y() <= 12 && qAbs(position.x() - positionAt(playheadMs)) <= 7
                   && event->modifiers() == Qt::NoModifier) {
            // Drag the red handle to scrub. Leave range handles and the
            // existing upper range band in charge when they overlap it.
            gesture = Gesture::Seek;
            viewport()->setCursor(Qt::SizeHorCursor);
        } else {
            gesture = Gesture::Range;
            if (!event->modifiers().testFlag(Qt::ShiftModifier)) seek(pressedTime);
        }
        event->accept();
        return;
    }
    if (row && position.x() < gutterWidth) {
        const auto boundary = rulerHeight + row->top + row->height - verticalScrollBar()->value();
        if (boundary - position.y() <= 5) {
            gesture = Gesture::ResizeTrack;
            resizeTrack = row->track;
            resizeOrigin = qRound(position.y());
            resizeHeight = laneSize(resizeTrack);
            viewport()->setCursor(Qt::SizeVerCursor);
            event->accept();
            return;
        }
    }
    if (row && row->track < 0 && position.x() >= 34 && position.x() < gutterWidth) {
        const int localY = qRound(position.y()) - rulerHeight - row->top + verticalScrollBar()->value();
        if (localY >= 4 && localY < 34) {
            selectTrack(row->track);
            if (position.x() < 58)
                emit trackMuteRequested(row->track);
            else {
                volumeTrack = row->track;
                volumeX = qRound(position.x());
                gesture = Gesture::TrackVolume;
                invalidateTracks();
            }
            event->accept();
            return;
        }
    }
    pressedClip = row ? clipAt(*row, position) : -1;
    const int track = row ? row->track : selectedTrack;
    if (pressedClip >= 0) {
        const auto modifiers = event->modifiers();
        if (modifiers.testFlag(Qt::ControlModifier) && !modifiers.testFlag(Qt::ShiftModifier)
            && !blocks[pressedClip].title && blocks[pressedClip].velocity.isEmpty()) {
            // A Ctrl click still toggles selection; only a horizontal drag retimes.
            pressedPosition = position.toPoint();
            pressedTime = dragTimeAt(position.x());
            gesture = Gesture::Speed;
            event->accept();
            return;
        }
        if (modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::ShiftModifier)) {
            emit clipSelectionModified(pressedClip, modifiers);
            clearGesture();
            event->accept();
            return;
        }
        pressedPosition = position.toPoint();
        pressedTime = dragTimeAt(position.x());
        const auto rect = bounds(*row, blocks[pressedClip]);
        const double handle = rect.width() >= 18.0 ? std::min(7.0, rect.width() / 4.0) : 0;
        gesture = Gesture::Move;
        const auto fade = fadeHandleAt(blocks[pressedClip], rect, position);
        if (fade) {
            gesture = *fade ? Gesture::FadeIn : Gesture::FadeOut;
            fadeChange = *fade ? blocks[pressedClip].fadeInMs : blocks[pressedClip].fadeOutMs;
        } else if (handle > 0 && position.x() - rect.left() <= handle)
            gesture = Gesture::TrimIn;
        else if (handle > 0 && rect.right() - position.x() <= handle)
            gesture = Gesture::TrimOut;
        const int clicked = pressedClip;
        seek(timeAt(position.x()));
        setSelectedClip(clicked);
        selectTrack(track);
        if (selection.size() > 1 && selection.contains(clicked))
            emit clipSelectionModified(clicked, Qt::NoModifier);
        else
            emit clipSelected(clicked);
    } else if (position.x() >= gutterWidth) {
        gesture = Gesture::BoxSelect;
        pressedPosition = dragPosition = position.toPoint();
        pressedTime = dragTimeAt(position.x());
        boxOriginScroll = verticalScrollBar()->value();
        boxOriginalSelection = selection;
        if (selected >= 0) boxOriginalSelection.insert(selected);
        boxOriginalFocus = selected;
        boxAdditive = event->modifiers().testFlag(Qt::ControlModifier)
            || event->modifiers().testFlag(Qt::ShiftModifier);
        if (row)
            selectTrack(track);
        seek(timeAt(position.x()));
    } else if (row) {
        selectTrack(track);
    }
    event->accept();
}

void TimelineView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (const auto hit = markerAt(event->position()); event->button() == Qt::LeftButton && hit >= 0) {
        clearGesture();
        emit manageMarkersRequested(timelineMarkers.at(hit).at);
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && event->modifiers() == Qt::NoModifier) {
        const auto* row = rowAt(event->position().y(), false);
        const int index = row ? clipAt(*row, event->position()) : -1;
        if (index >= 0) {
            clearGesture();
            emit clipDoubleClicked(index);
            event->accept();
            return;
        }
    }
    QAbstractScrollArea::mouseDoubleClickEvent(event);
}

void TimelineView::mouseMoveEvent(QMouseEvent* event)
{
    const auto position = event->position().toPoint();
    if (gesture == Gesture::TrackVolume) {
        volumeX = position.x();
        invalidateTracks();
        event->accept();
        return;
    }
    if (gesture == Gesture::ResizeTrack) {
        const bool expanded = showFilmstrips && resizeTrack >= 0;
        auto& heights = expanded ? filmstripLaneSizes : trackLaneSizes;
        heights.insert(resizeTrack, qBound(expanded ? 72 : 36, resizeHeight + position.y() - resizeOrigin, 154));
        rebuildRows();
        event->accept();
        return;
    }
    if (gesture == Gesture::BoxSelect) {
        if (dragActive || (position - pressedPosition).manhattanLength() >= QApplication::startDragDistance()) {
            dragActive = true;
            updateBoxSelection(position);
            if (!dragScroll.isActive()) dragScroll.start();
        }
        event->accept();
        return;
    }
    if (gesture == Gesture::Seek) {
        seek(timeAt(position.x()));
        event->accept();
        return;
    }
    if (gesture == Gesture::Range || gesture == Gesture::RangeMove) {
        dragPosition = position;
        dragModifiers = event->modifiers();
        updateRange(position, event->modifiers());
        if (!dragScroll.isActive()) dragScroll.start();
        event->accept();
        return;
    }
    if (gesture == Gesture::None && position.y() < rulerHeight && position.x() >= gutterWidth) {
        if (markerAt(position) >= 0 && event->modifiers() == Qt::NoModifier) {
            viewport()->setCursor(Qt::PointingHandCursor);
            event->accept();
            return;
        }
        const bool valid = rangeStart >= 0 && rangeEnd > rangeStart;
        if (valid && (qAbs(position.x() - positionAt(rangeStart)) <= 8 || qAbs(position.x() - positionAt(rangeEnd)) <= 8))
            viewport()->setCursor(Qt::SizeHorCursor);
        else if (valid && position.y() < 14 && position.x() > positionAt(rangeStart) && position.x() < positionAt(rangeEnd))
            viewport()->setCursor(Qt::SizeAllCursor);
        else if (position.y() <= 12 && qAbs(position.x() - positionAt(playheadMs)) <= 7
                 && event->modifiers() == Qt::NoModifier)
            viewport()->setCursor(Qt::SizeHorCursor);
        else viewport()->unsetCursor();
        event->accept();
        return;
    }
    if (pressedClip >= 0) {
        const int distance = gesture == Gesture::Speed ? qAbs(position.x() - pressedPosition.x())
            : (position - pressedPosition).manhattanLength();
        if (dragActive || distance >= QApplication::startDragDistance()) {
            dragActive = true;
            if (gesture == Gesture::FadeIn || gesture == Gesture::FadeOut) {
                dragPosition = position;
                dragModifiers = event->modifiers();
                fadeChange = fadeDurationAt(position);
                invalidateTracks();
            } else updateDrag(position, event->modifiers());
            if (gesture != Gesture::Speed && !dragScroll.isActive())
                dragScroll.start();
        }
        return;
    }

    const auto* row = rowAt(position.y(), false);
    const int clip = row ? clipAt(*row, position) : -1;
    if (clip < 0) {
        viewport()->unsetCursor();
        return;
    }
    const auto rect = bounds(*row, blocks[clip]);
    const bool nearEdge = rect.width() >= 18
        && (position.x() - rect.left() <= 7 || rect.right() - position.x() <= 7);
    const auto fade = fadeHandleAt(blocks[clip], rect, position);
    viewport()->setCursor(fade ? Qt::CrossCursor : nearEdge ? Qt::SizeHorCursor : Qt::OpenHandCursor);
    viewport()->setToolTip(fade ? (*fade ? tr("Drag to set fade in") : tr("Drag to set fade out")) : QString{});
}

void TimelineView::updateDrag(const QPoint& position, Qt::KeyboardModifiers modifiers)
{
    dragPosition = position;
    dragModifiers = modifiers;
    const auto& block = blocks[pressedClip];
    Change proposed{block.track, block.start, block.end, block.in, block.out, block.speed};
    const auto shift = dragTimeAt(position.x()) - pressedTime;
    const bool snap = snapEnabled && !modifiers.testFlag(Qt::AltModifier);
    const qint64 maxTime = std::max(EditProject::maxTimelineMs, duration);

    if (gesture == Gesture::Speed) {
        // Right stretches/slows; left compresses/speeds up. 20 pixels = 10 percentage points.
        const auto sourceLength = block.out - block.in;
        const auto remaining = qMax<qint64>(1, EditProject::maxTimelineMs - block.start);
        const double minimum = qMax(.10, sourceLength / double(remaining));
        proposed.speed = qBound(qMin(4., minimum),
            qRound((block.speed - (position.x() - pressedPosition.x()) / 200.0) * 100) / 100.0, 4.);
        proposed.end = block.start + qRound64(sourceLength / proposed.speed);
        viewport()->setCursor(Qt::SizeHorCursor);
    } else if (gesture == Gesture::Move) {
        const auto* row = rowAt(position.y(), true);
        proposed.track = row ? row->track : block.track;
        if (block.title && proposed.track < 0) {
            change.reset();
            viewport()->setCursor(Qt::ForbiddenCursor);
            invalidateTracks();
            return;
        }
        const qint64 length = block.end - block.start;
        proposed.start = std::clamp(block.start + shift, 0LL, std::max(0LL, maxTime - length));
        if (snap)
            proposed.start = std::clamp(proposed.start + snapDelta(proposed.start, proposed.start + length, pressedClip),
                0LL, std::max(0LL, maxTime - length));
        proposed.end = proposed.start + length;
        viewport()->setCursor(Qt::ClosedHandCursor);
    } else if (gesture == Gesture::TrimIn) {
        qint64 start = std::max(0LL, block.start + shift);
        if (snap)
            start = std::max(0LL, start + snapDelta(start, std::nullopt, pressedClip));
        const auto origin = velocityPosition(block.velocity, block.speed, block.in);
        // Resolve a project frame through the source-time speed curve.
        const auto right = velocityPosition(block.velocity, block.speed, block.out);
        const auto minLength = block.end - EditFrameGrid{frameRate}.moved(block.end, -1);
        const auto shortest = qBound(1LL, block.out - qRound64(velocitySource(block.velocity,
            block.speed, right - minLength)), qMax(1LL, block.out - block.in));
        const auto earliestIn = qMax(0LL, qRound64(velocitySource(block.velocity, block.speed, origin - block.start)));
        proposed.in = std::clamp(qRound64(velocitySource(block.velocity, block.speed, origin + start - block.start)),
            earliestIn, block.out - shortest);
        proposed.start = qMax(0LL, block.end - qRound64(velocityPosition(block.velocity, block.speed, block.out)
            - velocityPosition(block.velocity, block.speed, proposed.in)));
        viewport()->setCursor(Qt::SizeHorCursor);
    } else if (gesture == Gesture::TrimOut) {
        qint64 end = std::clamp(block.end + shift, block.start, maxTime);
        if (snap)
            end = std::clamp(end + snapDelta(end, std::nullopt, pressedClip), block.start, maxTime);
        const auto latest = block.title ? std::min(EditProject::maxMediaMs,
            block.in + qRound64((maxTime - block.start) * block.speed))
            : std::max(block.out, block.sourceDuration);
        const auto origin = velocityPosition(block.velocity, block.speed, block.in);
        const auto minLength = EditFrameGrid{frameRate}.moved(block.start, 1) - block.start;
        const auto shortest = qBound(1LL, qRound64(velocitySource(block.velocity, block.speed,
            origin + minLength)) - block.in, qMax(1LL, block.out - block.in));
        proposed.out = std::clamp(qRound64(velocitySource(block.velocity, block.speed, origin + end - block.start)),
                                  block.in + shortest, qMax(latest, block.in + shortest));
        proposed.end = block.start + qRound64(velocityPosition(block.velocity, block.speed, proposed.out) - origin);
        viewport()->setCursor(Qt::SizeHorCursor);
    }
    change = proposed;
    invalidateTracks();
}

void TimelineView::updateRange(const QPoint& position, Qt::KeyboardModifiers modifiers)
{
    const bool snap = snapEnabled && !modifiers.testFlag(Qt::AltModifier);
    const auto frameTime = [this](qint64 ms) {
        return qRound64(qRound64(ms * frameRate / 1000.) * 1000. / frameRate);
    };
    qint64 start, end;
    if (gesture == Gesture::RangeMove) {
        const auto length = pressedRangeEnd - pressedRangeStart;
        start = std::clamp(frameTime(pressedRangeStart + timeAt(position.x()) - pressedTime), 0LL, qMax(0LL, duration - length));
        if (snap) start = std::clamp(start + snapDelta(start, start + length, -1), 0LL, qMax(0LL, duration - length));
        end = start + length;
    } else {
        auto edge = qBound(0LL, frameTime(timeAt(position.x())), duration);
        if (snap) edge = qBound(0LL, edge + snapDelta(edge, std::nullopt, -1), duration);
        start = qMin(edge, pressedTime);
        end = qMax(edge, pressedTime);
    }
    if (end <= start) return;
    setEditRange(start, end);
    emit editRangeRequested(start, end);
}

void TimelineView::scrollDuringDrag()
{
    const int x = dragPosition.x();
    const int y = dragPosition.y();
    const auto beforeX = scrollOffset();
    const int beforeY = verticalScrollBar()->value();
    if (x >= viewport()->width() - edgeMargin) {
        if (beforeX + edgeMargin >= maxOffset && dragTimeAt(viewport()->width()) < EditProject::maxTimelineMs) {
            extendedEnd = std::max(extendedEnd,
                std::min(EditProject::maxTimelineMs, dragTimeAt(viewport()->width() + 135)));
            updateScrollRanges();
        }
        setScrollOffset(beforeX + 11);
    } else if (x <= gutterWidth + edgeMargin) {
        setScrollOffset(beforeX - 11);
    }
    if (gesture == Gesture::Move || gesture == Gesture::BoxSelect) {
        if (y <= rulerHeight + edgeMargin)
            verticalScrollBar()->setValue(beforeY - 7);
        else if (y >= viewport()->height() - edgeMargin)
            verticalScrollBar()->setValue(beforeY + 7);
    }
    if (scrollOffset() != beforeX || verticalScrollBar()->value() != beforeY) {
        if (gesture == Gesture::Range || gesture == Gesture::RangeMove) updateRange(dragPosition, dragModifiers);
        else if (gesture == Gesture::BoxSelect) updateBoxSelection(dragPosition);
        else if (gesture == Gesture::FadeIn || gesture == Gesture::FadeOut) {
            fadeChange = fadeDurationAt(dragPosition);
            invalidateTracks();
        } else updateDrag(dragPosition, dragModifiers);
    }
}


QRectF TimelineView::selectionBox() const
{
    const QPointF origin(positionAt(pressedTime), pressedPosition.y() + boxOriginScroll - verticalScrollBar()->value());
    return QRectF(origin, dragPosition).normalized();
}

void TimelineView::updateBoxSelection(const QPoint& position)
{
    dragPosition = position;
    const auto box = selectionBox();
    auto picked = boxAdditive ? boxOriginalSelection : QSet<int>{};
    const auto from = dragTimeAt(box.left() - 2.);
    const auto to = dragTimeAt(box.right() + 2.);
    for (const auto& row : rows) {
        const int top = rulerHeight + row.top - verticalScrollBar()->value();
        if (top > box.bottom() || top + row.height < box.top()) continue;
        for (auto i = row.firstCandidate(from); i < row.clips.size(); ++i) {
            const auto index = row.clips.at(i);
            if (blocks.at(index).start > to) break;
            if (bounds(row, blocks.at(index)).intersects(box)) picked.insert(index);
        }
    }
    selection = picked;
    selected = picked.isEmpty() ? -1 : *std::min_element(picked.cbegin(), picked.cend());
    viewport()->setCursor(Qt::CrossCursor);
    invalidateTracks();
}

std::optional<bool> TimelineView::fadeHandleAt(const Block& block, const QRectF& rect, const QPointF& position) const
{
    if (rect.width() < 30 || position.y() > rect.top() + 12) return std::nullopt;
    const auto inX = qBound(rect.left() + 5, positionAt(block.start + block.fadeInMs), rect.right() - 5);
    const auto outX = qBound(rect.left() + 5, positionAt(block.end - block.fadeOutMs), rect.right() - 5);
    const auto inDistance = qAbs(position.x() - inX), outDistance = qAbs(position.x() - outX);
    if (qMin(inDistance, outDistance) > 7) return std::nullopt;
    return inDistance <= outDistance;
}

qint64 TimelineView::fadeDurationAt(const QPoint& position) const
{
    if (pressedClip < 0 || pressedClip >= blocks.size()) return 0;
    const auto& block = blocks[pressedClip];
    const auto at = dragTimeAt(position.x());
    const auto span = gesture == Gesture::FadeIn ? at - block.start : block.end - at;
    return qBound(0LL, qRound64(qRound64(span * frameRate / 1000.) * 1000. / frameRate), block.end - block.start);
}

void TimelineView::clearGesture()
{
    dragScroll.stop();
    gesture = Gesture::None;
    pressedClip = -1;
    dragActive = false;
    change.reset();
    fadeChange.reset();
    viewport()->unsetCursor();
}

void TimelineView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        QAbstractScrollArea::mouseReleaseEvent(event);
        return;
    }

    if (gesture == Gesture::Seek) {
        clearGesture();
        // A release is a precise seek even if Windows combined mouse moves.
        seek(timeAt(event->position().x()));
        event->accept();
        return;
    }
    if (gesture == Gesture::BoxSelect) {
        const bool moved = dragActive || (event->position().toPoint() - pressedPosition).manhattanLength() >= QApplication::startDragDistance();
        if (moved) updateBoxSelection(event->position().toPoint());
        const auto picked = selection;
        clearGesture();
        if (moved) emit clipBoxSelectionRequested(picked);
        invalidateTracks();
        event->accept();
        return;
    }
    if (gesture == Gesture::FadeIn || gesture == Gesture::FadeOut) {
        const auto index = pressedClip;
        const bool in = gesture == Gesture::FadeIn;
        const auto span = fadeDurationAt(event->position().toPoint());
        const bool moved = dragActive;
        clearGesture();
        if (moved) emit clipFadeRequested(index, in, span);
        invalidateTracks();
        event->accept();
        return;
    }
    if (gesture == Gesture::TrackVolume) {
        const int track = volumeTrack;
        clearGesture();
        emit trackGainRequested(track, gainAt(event->position().x()));
        invalidateTracks();
        event->accept();
        return;
    }
    if (gesture == Gesture::Range || gesture == Gesture::RangeMove) {
        if ((event->position().toPoint() - pressedPosition).manhattanLength() >= QApplication::startDragDistance())
            updateRange(event->position().toPoint(), event->modifiers());
        clearGesture();
        event->accept();
        return;
    }
    if (gesture == Gesture::Speed && !dragActive) {
        const int clip = pressedClip;
        clearGesture();
        if (clip >= 0)
            emit clipSelectionModified(clip, Qt::ControlModifier);
        invalidateTracks();
        event->accept();
        return;
    }
    if (gesture == Gesture::ResizeTrack || !dragActive || !viewport()->rect().contains(event->position().toPoint())) {
        clearGesture();
        invalidateTracks();
        event->accept();
        return;
    }
    updateDrag(event->position().toPoint(), event->modifiers());
    const int clip = pressedClip;
    const auto finalChange = change;
    const auto action = gesture;
    clearGesture();
    invalidateTracks();

    if (finalChange) {
        const auto& block = blocks[clip];
        const auto& result = *finalChange;
        if (action == Gesture::Speed) {
            if (qAbs(result.speed - block.speed) > .0001)
                emit clipSpeedRequested(clip, result.speed);
        } else if (action == Gesture::Move) {
            if (result.track != block.track || result.start != block.start)
                emit clipPlacementRequested(clip, result.track, result.start);
        } else if (result.in != block.in || result.out != block.out) {
            emit clipTrimRequested(clip, result.in, result.out, result.start);
        }
    }
    event->accept();
}

void TimelineView::wheelEvent(QWheelEvent* event)
{
    const auto angles = event->angleDelta();
    const auto pixels = event->pixelDelta();
    const auto modifiers = event->modifiers();
    if (modifiers.testFlag(Qt::ControlModifier)) {
        const auto anchor = std::max(0.0, event->position().x() - gutterWidth);
        const auto time = (anchor + scrollOffset()) / scale();
        const double steps = (angles.y() != 0 ? angles.y() : pixels.y() * 3.0) / 120.0;
        requestedScale = std::clamp(scale() * std::pow(1.3, steps), fitScale(), maxScale);
        updateScrollRanges();
        setScrollOffset(time * scale() - anchor);
        invalidateTracks();
    } else if (!modifiers.testFlag(Qt::ShiftModifier) && angles.x() == 0 && pixels.x() == 0
        && verticalScrollBar()->maximum() > 0) {
        const auto delta = pixels.isNull() ? angles.y() / 2 : pixels.y();
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta);
    } else {
        const auto delta = pixels.isNull() ? (angles.x() != 0 ? angles.x() : angles.y()) / 2
                                          : (pixels.x() != 0 ? pixels.x() : pixels.y());
        setScrollOffset(scrollOffset() - delta);
    }
    event->accept();
}

void TimelineView::selectAdjacentClip(int direction)
{
    const auto* row = rowForTrack(selectedTrack);
    if (!row || row->clips.isEmpty())
        return;
    const auto current = row->clips.indexOf(selected);
    if (current == -1) {
        setSelectedClip(direction > 0 ? row->clips.front() : row->clips.back());
        emit clipSelected(selected);
    } else if (current + direction >= 0 && current + direction < row->clips.size()) {
        setSelectedClip(row->clips[current + direction]);
        emit clipSelected(selected);
    }
}

void TimelineView::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape && gesture != Gesture::None) {
        if (gesture == Gesture::BoxSelect) {
            selection = boxOriginalSelection;
            selected = boxOriginalFocus;
        }
        clearGesture();
        invalidateTracks();
        event->accept();
        return;
    }
    QAbstractScrollArea::keyPressEvent(event);
}

void TimelineView::keyboardNavigation(int key, Qt::KeyboardModifiers modifiers)
{
    const bool alt = modifiers.testFlag(Qt::AltModifier);
    const bool second = modifiers.testFlag(Qt::ShiftModifier);
    const EditFrameGrid grid{frameRate};
    if (key == Qt::Key_F && modifiers == Qt::NoModifier) {
        requestedScale = fitScale();
        updateScrollRanges();
        setScrollOffset(0);
        invalidateTracks();
    } else if (key == Qt::Key_BracketLeft || key == Qt::Key_BracketRight) {
        selectAdjacentClip(key == Qt::Key_BracketRight ? 1 : -1);
    } else if (key == Qt::Key_Left || key == Qt::Key_Right) {
        const int direction = key == Qt::Key_Left ? -1 : 1;
        if (alt && selected >= 0) {
            const auto& block = blocks[selected];
            const auto maxStart = std::max(0LL, std::max(EditProject::maxTimelineMs, duration) - (block.end - block.start));
            if (nudge.clip != selected || nudge.last != block.start || second)
                nudge = {selected, block.start, block.start, 0};
            nudge.steps += direction;
            const auto proposed = second ? block.start + direction * 1000LL : grid.moved(nudge.origin, nudge.steps);
            const auto start = std::clamp(proposed, 0LL, maxStart);
            nudge.last = start;
            if (proposed != start || second) nudge = {};
            if (start != block.start)
                emit clipPlacementRequested(selected, block.track, start);
        } else if (!alt) {
            const auto position = second ? playheadMs + direction * 1000LL
                : grid.time(grid.index(playheadMs) + direction);
            seek(std::clamp(position, 0LL, duration));
        }
    } else if (key == Qt::Key_Up || key == Qt::Key_Down) {
        const int direction = key == Qt::Key_Up ? 1 : -1;
        if (alt && selected >= 0) {
            const auto& block = blocks[selected];
            const int track = block.track + direction;
            if (rowForTrack(track) && !(block.title && track < 0))
                emit clipPlacementRequested(selected, track, block.start);
        } else if (!alt && rowForTrack(selectedTrack + direction)) {
            selectTrack(selectedTrack + direction);
        }
    }
}

#include "timeline_view.h"
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include "audio_waveform.h"
#include "edit_project.h"
#include "storage_paths.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QMenu>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QScrollBar>
#include <QWheelEvent>
#include <QtConcurrentRun>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {
constexpr int gutterWidth = 144;
constexpr int gainStart = 65;
constexpr int gainEnd = 129;
double gainAt(double x) { return qBound(0., (x - gainStart) / (gainEnd - gainStart), 1.); }
constexpr int rulerHeight = 29;
constexpr int laneHeight = 43;
constexpr int lanePadding = 5;
constexpr int edgeMargin = 25;
constexpr qint64 minimumSourceLength = 40;
constexpr double defaultScale = 0.055;
constexpr double maxScale = 0.8;

QString timestamp(qint64 ms, bool fractional)
{
    const auto hours = ms / 3600000;
    const auto minutes = (ms / 60000) % 60;
    const auto seconds = (ms / 1000) % 60;
    const auto base = hours > 0
        ? QStringLiteral("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'))
        : QStringLiteral("%1:%2").arg(minutes).arg(seconds, 2, 10, QLatin1Char('0'));
    return fractional ? base + QStringLiteral(".%1").arg((ms / 100) % 10) : base;
}

qint64 rulerStep(double scale)
{
    constexpr std::array<qint64, 16> steps{
        100, 200, 500, 1000, 2000, 5000, 10000, 15000,
        30000, 60000, 120000, 300000, 600000, 900000, 1800000, 3600000
    };
    for (const auto step : steps) {
        if (step * scale >= 71)
            return step;
    }
    qint64 step = steps.back();
    while (step * scale < 71 && step <= std::numeric_limits<qint64>::max() / 2)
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
    waveDelay.setSingleShot(true);
    waveDelay.setInterval(120);
    connect(&waveDelay, &QTimer::timeout, this, &TimelineView::requestWaveforms);
    rebuildRows();
}

void TimelineView::setClips(const QList<EditClip>& clips)
{
    clearGesture();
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
        if (!clip.velocity.isEmpty())
            block.label.prepend(tr("Ramp  ·  "));
        else if (!qFuzzyCompare(clip.speed, 1.0))
            block.label.prepend(tr("%1%  ·  ").arg(qRound(clip.speed * 100)));
        if (!clip.isTitle() && clip.builtInAudioEnabled() && clip.volume > 0) {
            block.waveformSource = clip.path;
            block.waveformKey = clip.path + QChar(0) + QString::number(clip.startMs) + ':' + QString::number(clip.endMs);
        }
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
    beatMarkers = std::move(beats);
    viewport()->update();
}

void TimelineView::setGameplayMarkers(QList<qint64> markers)
{
    std::sort(markers.begin(), markers.end());
    gameplayMarkers = std::move(markers);
    viewport()->update();
}

void TimelineView::setEditRange(qint64 start, qint64 end)
{
    rangeStart = start;
    rangeEnd = end;
    viewport()->update();
}

void TimelineView::setPlayhead(qint64 sequenceMs)
{
    playheadMs = std::clamp(sequenceMs, 0LL, std::max(EditProject::maxTimelineMs, duration));
    if (playheadMs > duration)
        updateScrollRanges();
    const double x = positionAt(playheadMs);
    const double width = viewport()->width() - gutterWidth;
    if (width > 0 && (x < gutterWidth || x >= viewport()->width()))
        setScrollOffset(playheadMs * scale() - width * 0.6);
    viewport()->update();
}

void TimelineView::setSelectedClip(int index)
{
    selected = (index >= 0 && index < blocks.size()) ? index : -1;
    viewport()->update();
}

void TimelineView::setSelectedClips(const QSet<int>& indices)
{
    selection = indices;
    viewport()->update();
}

void TimelineView::zoomAtPlayhead(int direction)
{
    const auto anchor = std::clamp(playheadMs * scale() - scrollOffset(), 0.0,
        double(qMax(0, viewport()->width() - gutterWidth)));
    requestedScale = std::clamp(scale() * std::pow(1.3, direction), fitScale(), maxScale);
    updateScrollRanges();
    setScrollOffset(playheadMs * scale() - anchor);
    viewport()->update();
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
    viewport()->update();
}

void TimelineView::setTrackCounts(int videoTracks, int audioTracks)
{
    videoTrackCount = std::clamp(videoTracks, 1, EditProject::maxTracks);
    audioTrackCount = std::clamp(audioTracks, 0, EditProject::maxTracks);
    rebuildRows();
}

void TimelineView::setSelectedTrack(int track)
{
    const auto* row = rowForTrack(track);
    if (!row)
        return;
    selectedTrack = track;
    auto* bar = verticalScrollBar();
    const int visibleHeight = viewport()->height() - rulerHeight;
    if (row->top < bar->value())
        bar->setValue(row->top);
    else if (row->top + std::min(row->height, laneHeight) > bar->value() + visibleHeight)
        bar->setValue(row->top + std::min(row->height, laneHeight) - visibleHeight);
    viewport()->update();
}

void TimelineView::setSnapping(bool enabled)
{
    snapEnabled = enabled;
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
        for (const int index : row.clips) {
            auto& block = blocks[index];
            auto lane = std::find_if(laneEnds.begin(), laneEnds.end(), [&](qint64 end) { return end <= block.start; });
            block.lane = int(lane - laneEnds.begin());
            if (lane == laneEnds.end())
                laneEnds.append(block.end);
            else
                *lane = block.end;
        }
        row.height = std::max(1, int(laneEnds.size())) * trackLaneSizes.value(row.track, laneHeight);
        top += row.height;
    }
    if (!rowForTrack(selectedTrack))
        selectedTrack = 0;
    updateScrollRanges();
    setScrollOffset(offset);
    viewport()->update();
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

int TimelineView::clipAt(const Row& row, const QPointF& position) const
{
    if (position.x() < gutterWidth)
        return -1;
    const auto time = timeAt(position.x());
    int endHandle = -1;
    for (const int index : row.clips) {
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
    const auto lane = trackLaneSizes.value(row.track, laneHeight);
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
        auto beat = std::lower_bound(beatMarkers.cbegin(), beatMarkers.cend(), edge - limit);
        for (; beat != beatMarkers.cend() && *beat <= edge + limit; ++beat)
            use(*beat);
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

void TimelineView::drawBlock(QPainter& painter, const Block& block, const QRectF& rect, bool highlighted, bool ghost) const
{
    const bool audio = block.track < 0;
    const QColor border(highlighted ? "#c8b6ff" : audio ? "#588f80" : "#53698d");
    const QColor color(highlighted ? "#6049a2" : audio ? "#284e47" : block.title ? "#374d78" : "#344566");
    painter.setPen(ghost ? QPen(border, 1, Qt::DashLine) : QPen(border));
    painter.setBrush(color);
    painter.drawRoundedRect(rect, 4, 4);
    if (!ghost && !audio && block.transitionMs > 0) {
        const double x = positionAt(block.start - block.transitionOffsetMs);
        const double end = positionAt(block.start - block.transitionOffsetMs + block.transitionMs);
        painter.save();
        painter.setClipRect(rect.adjusted(1, 1, -1, -1), Qt::IntersectClip);
        painter.fillRect(QRectF(x, rect.top(), end - x, rect.height()), QColor(98, 221, 217, 50));
        painter.setPen(QPen(QColor(105, 237, 211, 205), 2));
        painter.drawLine(QPointF(x, rect.bottom() - 2), QPointF(end, rect.bottom() - 2));
        painter.restore();
    }
    const auto wave = waveforms.constFind(block.waveformKey);
    const bool showWave = !ghost && wave != waveforms.cend() && !wave->isEmpty() && rect.width() >= 18;
    auto label = rect.intersected(painter.clipBoundingRect()).adjusted(9, 0, -9, 0);
    if (showWave) {
        label.setBottom(qMin(label.bottom(), rect.top() + 20));
        const auto space = (rect.width() - 10) / wave->size();
        const auto middle = rect.bottom() - 8;
        painter.setPen(QColor(audio ? "#9ddcbe" : "#97b8e2"));
        for (qsizetype i = 0; i < wave->size(); ++i) {
            const auto x = rect.left() + 5 + (i + .5) * space;
            const auto height = qBound(0.65, wave->at(i) * 18.0, 6.0);
            painter.drawLine(QPointF(x, middle - height), QPointF(x, middle + height));
        }
    }
    if (label.width() > 13) {
        painter.setPen(QColor("#f0effa"));
        painter.drawText(label, Qt::AlignVCenter,
            painter.fontMetrics().elidedText(block.label, Qt::ElideMiddle, int(label.width())));
    }

    if (!ghost && rect.width() >= 30) {
        auto in = block.fadeInMs, out = block.fadeOutMs;
        if (fadeChange && pressedClip >= 0 && &block == &blocks[pressedClip]) {
            if (gesture == Gesture::FadeIn) in = *fadeChange;
            if (gesture == Gesture::FadeOut) out = *fadeChange;
        }
        const double inX = qBound(rect.left() + 5, positionAt(block.start + in), rect.right() - 5);
        const double outX = qBound(rect.left() + 5, positionAt(block.end - out), rect.right() - 5);
        painter.save();
        painter.setClipRect(rect, Qt::IntersectClip);
        painter.setPen(QPen(QColor("#a2ded6"), 1.3));
        if (in > 0) painter.drawLine(QPointF(rect.left(), rect.bottom()), QPointF(inX, rect.top() + 5));
        if (out > 0) painter.drawLine(QPointF(outX, rect.top() + 5), QPointF(rect.right(), rect.bottom()));
        painter.setBrush(QColor("#a2ded6"));
        painter.drawPolygon(QPolygonF{{inX - 4, rect.top() + 2}, {inX + 4, rect.top() + 2}, {inX, rect.top() + 9}});
        painter.drawPolygon(QPolygonF{{outX - 4, rect.top() + 2}, {outX + 4, rect.top() + 2}, {outX, rect.top() + 9}});
        painter.restore();
    }

    if (!ghost && !block.velocity.isEmpty() && rect.width() >= 22) {
        // A speed point lives in source time. Mark it where the retimed
        // source frame actually plays, independently of transform diamonds.
        painter.save();
        painter.setClipRect(rect, Qt::IntersectClip);
        const auto origin = velocityPosition(block.velocity, block.speed, block.in);
        painter.setBrush(QColor("#6ce9d6"));
        painter.setPen(QPen(QColor("#174d56"), 1));
        for (const auto& key : block.velocity) {
            if (key.sourceMs <= block.in || key.sourceMs >= block.out) continue;
            const auto ms = qRound64(velocityPosition(block.velocity, block.speed, key.sourceMs) - origin);
            painter.drawEllipse(QPointF(positionAt(block.start + ms), rect.top() + 4.), 3., 3.);
        }
        painter.restore();
    }

    if (highlighted && rect.width() >= 17 && !ghost) {
        painter.setPen(QPen(border, 2));
        painter.drawLine(QPointF(rect.left() + 4, rect.top() + 9), QPointF(rect.left() + 4, rect.bottom() - 9));
        painter.drawLine(QPointF(rect.right() - 4, rect.top() + 9), QPointF(rect.right() - 4, rect.bottom() - 9));
    }

    if (!ghost && !block.keyframeTimes.isEmpty() && rect.width() >= 12) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#ecc47e"));
        for (const auto time : block.keyframeTimes) {
            const double x = std::clamp(positionAt(time), rect.left() + 5, rect.right() - 5);
            const double y = rect.bottom() - 5;
            painter.drawPolygon(QPolygonF{{x - 3, y}, {x, y - 3}, {x + 3, y}, {x, y + 3}});
        }
    }
}


void TimelineView::paintEvent(QPaintEvent*)
{
    QPainter painter(viewport());
    const int width = viewport()->width();
    const int height = viewport()->height();
    const int rowScroll = verticalScrollBar()->value();
    painter.fillRect(viewport()->rect(), QColor("#111722"));
    painter.fillRect(QRect(0, 0, width, rulerHeight), QColor("#1b2535"));
    painter.fillRect(QRect(0, 0, gutterWidth, rulerHeight), QColor("#1c2738"));

    painter.save();
    painter.setClipRect(QRect(0, rulerHeight, width, height - rulerHeight));
    for (const auto& row : rows) {
        const int top = rulerHeight + row.top - rowScroll;
        if (top + row.height < rulerHeight || top >= height)
            continue;
        const bool audio = row.track < 0;
        painter.fillRect(QRect(gutterWidth, top, width - gutterWidth, row.height),
            QColor(audio ? "#152521" : "#162031"));
        painter.fillRect(QRect(0, top, gutterWidth, row.height),
            QColor(row.track == selectedTrack ? "#362b57" : "#1b2636"));
        painter.setPen(QColor("#36445a"));
        painter.drawLine(0, top + row.height - 1, width, top + row.height - 1);
        painter.setPen(QColor(row.track == selectedTrack ? "#eadfff" : "#b8c6dc"));
        const int textTop = std::clamp(top, rulerHeight, std::max(rulerHeight, top + row.height - laneHeight));
        const auto name = audio ? tr("A%1").arg(-row.track) : tr("V%1").arg(row.track + 1);
        painter.drawText(QRect(8, textTop, audio ? 30 : gutterWidth - 12, laneHeight), Qt::AlignVCenter, name);
        if (audio) {
            const double gain = gesture == Gesture::TrackVolume && volumeTrack == row.track
                ? gainAt(volumeX) : trackGains.value(row.track, 1.);
            const QRect mute(34, textTop + 8, 23, 24);
            painter.fillRect(mute, QColor(gain == 0 ? "#8154c8" : "#344257"));
            painter.setPen(QColor("#f1ebff"));
            painter.drawText(mute, Qt::AlignCenter, tr("M"));
            painter.drawText(QRect(gainStart, textTop + 2, gainEnd - gainStart, 17), Qt::AlignCenter,
                tr("%1%").arg(qRound(gain * 100)));
            painter.setPen(QPen(QColor("#65718a"), 2));
            painter.drawLine(gainStart, textTop + 27, gainEnd, textTop + 27);
            painter.setBrush(QColor("#c4a5ff"));
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(QPoint(gainStart + qRound(qMin(1., gain) * (gainEnd - gainStart)), textTop + 27), 4, 4);
        }
    }
    painter.restore();

    painter.save();
    painter.setClipRect(QRect(gutterWidth, 0, width - gutterWidth, height));
    const auto step = rulerStep(scale());
    const auto leftTime = timeAt(gutterWidth);
    const auto rightTime = timeAt(width);
    bool needsWaveform = false;
    const auto firstTick = leftTime - leftTime % step;
    for (qint64 time = firstTick; time <= rightTime; time += step) {
        const int x = qRound(positionAt(time));
        painter.setPen(QColor("#29384e"));
        painter.drawLine(x, rulerHeight, x, height);
        painter.setPen(QColor("#687a95"));
        painter.drawLine(x, rulerHeight - 6, x, rulerHeight);
        const auto label = timestamp(time, step < 1000);
        if (x + 5 >= gutterWidth && x + 5 + painter.fontMetrics().horizontalAdvance(label) <= width) {
            painter.setPen(QColor("#aebbd0"));
            painter.drawText(x + 5, rulerHeight - 10, label);
        }
        if (time > std::numeric_limits<qint64>::max() - step)
            break;
    }

    painter.save();
    painter.setClipRect(QRect(gutterWidth, rulerHeight, width - gutterWidth, height - rulerHeight), Qt::IntersectClip);
    painter.setRenderHint(QPainter::Antialiasing);
    for (const auto& row : rows) {
        const int top = rulerHeight + row.top - rowScroll;
        if (top + row.height < rulerHeight || top >= height)
            continue;
        for (const int index : row.clips) {
            const auto& block = blocks[index];
            if (block.start > rightTime)
                break;
            if (block.end < leftTime)
                continue;
            const auto rect = bounds(row, block);
            if (rect.bottom() < rulerHeight || rect.top() >= height)
                continue;
            needsWaveform |= rect.width() >= 18 && !block.waveformKey.isEmpty() && !waveforms.contains(block.waveformKey);
            if (change && index == pressedClip)
                painter.setOpacity(0.38);
            drawBlock(painter, block, rect, index == selected || selection.contains(index), false);
            painter.setOpacity(1);
        }
    }

    if (gesture == Gesture::BoxSelect && dragActive) {
        painter.setPen(QPen(QColor("#a2ded6"), 1, Qt::DashLine));
        painter.setBrush(QColor(110, 210, 200, 32));
        painter.drawRect(selectionBox());
    }

    if (blocks.isEmpty()) {
        if (const auto* row = rowForTrack(selectedTrack)) {
            const int top = rulerHeight + row->top - rowScroll;
            painter.setPen(QColor("#899bb5"));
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
            painter.fillRect(QRectF(left, 0, right - left, rulerHeight), QColor("#53478a"));
            painter.fillRect(QRectF(left, rulerHeight, right - left, height - rulerHeight), QColor(144, 120, 230, 38));
            painter.setPen(QPen(QColor("#c9b5ff"), 2));
            for (const auto edge : {positionAt(rangeStart), positionAt(rangeEnd)}) {
                if (edge < gutterWidth || edge > width) continue;
                painter.drawLine(QPointF(edge, 0), QPointF(edge, rulerHeight));
                painter.fillRect(QRectF(edge - 4, 1, 8, 11), QColor("#c9b5ff"));
            }
        }
    }
    for (const auto& range : preRenderedRanges) {
        const double left = qMax<double>(gutterWidth, positionAt(range.first));
        const double right = qMin<double>(width, positionAt(range.second));
        if (right > left)
            painter.fillRect(QRectF(left, rulerHeight - 4, right - left, 4), QColor("#55c29e"));
    }
    painter.setPen(QColor("#e4b46f"));
    auto beat = std::lower_bound(beatMarkers.cbegin(), beatMarkers.cend(), leftTime);
    for (; beat != beatMarkers.cend() && *beat <= rightTime; ++beat) {
        const auto x = qRound(positionAt(*beat));
        painter.drawLine(x, rulerHeight - 10, x, rulerHeight);
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#f2a2c9"));
    auto impact = std::lower_bound(gameplayMarkers.cbegin(), gameplayMarkers.cend(), leftTime);
    for (; impact != gameplayMarkers.cend() && *impact <= rightTime; ++impact) {
        const auto x = qRound(positionAt(*impact));
        const auto y = rulerHeight - 12;
        painter.drawPolygon(QPolygon{{x - 4, y}, {x, y - 4}, {x + 4, y}, {x, y + 4}});
    }
    const double marker = positionAt(playheadMs);
    if (marker >= gutterWidth && marker < width) {
        const int x = qRound(marker);
        const QColor cursor("#7cdbdb");
        painter.setPen(cursor);
        painter.drawLine(x, 0, x, height);
        painter.setBrush(cursor);
        painter.drawPolygon(QPolygon{{x - 5, 0}, {x + 5, 0}, {x + 5, 7}, {x, 12}, {x - 5, 7}});
    }
    painter.restore();

    painter.setPen(QColor("#35445c"));
    painter.drawLine(gutterWidth - 1, 0, gutterWidth - 1, height);
    painter.drawLine(0, rulerHeight - 1, width, rulerHeight - 1);
    if (hasFocus()) {
        painter.setPen(QColor("#9784d0"));
        painter.drawRect(viewport()->rect().adjusted(0, 0, -1, -1));
    }
    if (needsWaveform && !waveformJob && !waveDelay.isActive())
        waveDelay.start();
}

void TimelineView::requestWaveforms()
{
    if (waveformJob || !isVisible())
        return;
    const auto visible = viewport()->rect().adjusted(gutterWidth, rulerHeight, 0, 0);
    constexpr qsizetype maxVisibleWaveforms = 128;
    qsizetype visibleCount = 0;
    for (const auto& row : rows) {
        for (const int index : row.clips) {
            const auto& block = blocks[index];
            const auto clipRect = bounds(row, block);
            if (block.waveformKey.isEmpty() || clipRect.width() < 18 || !clipRect.intersects(visible))
                continue;
            if (++visibleCount > maxVisibleWaveforms)
                return;
            if (waveforms.contains(block.waveformKey))
                continue;
            const auto source = resolveCazyAsset(block.waveformSource, cazyStorageConfig());
            waveformJob = new QFutureWatcher<QList<float>>(this);
            connect(waveformJob, &QFutureWatcher<QList<float>>::finished, this, [this, key = block.waveformKey] {
                if (waveOrder.size() >= 256)
                    waveforms.remove(waveOrder.takeFirst());
                waveOrder.append(key);
                waveforms.insert(key, waveformJob->result());
                waveformJob->deleteLater();
                waveformJob = nullptr;
                viewport()->update();
            });
            waveformJob->setFuture(QtConcurrent::run(readAudioWaveform, source, block.in, block.out));
            return;
        }
    }
}

void TimelineView::resizeEvent(QResizeEvent* event)
{
    QAbstractScrollArea::resizeEvent(event);
    updateScrollRanges();
}

void TimelineView::scrollContentsBy(int, int)
{
    viewport()->update();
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
            resizeHeight = trackLaneSizes.value(resizeTrack, laneHeight);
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
                viewport()->update();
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
        viewport()->update();
        event->accept();
        return;
    }
    if (gesture == Gesture::ResizeTrack) {
        trackLaneSizes.insert(resizeTrack, qBound(36, resizeHeight + position.y() - resizeOrigin, 154));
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
        const bool valid = rangeStart >= 0 && rangeEnd > rangeStart;
        if (valid && (qAbs(position.x() - positionAt(rangeStart)) <= 8 || qAbs(position.x() - positionAt(rangeEnd)) <= 8))
            viewport()->setCursor(Qt::SizeHorCursor);
        else if (valid && position.y() < 14 && position.x() > positionAt(rangeStart) && position.x() < positionAt(rangeEnd))
            viewport()->setCursor(Qt::SizeAllCursor);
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
                viewport()->update();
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
            viewport()->update();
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
        const auto shortest = qMin(minimumSourceLength, block.out - block.in);
        const auto origin = velocityPosition(block.velocity, block.speed, block.in);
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
        const auto shortest = qMin(minimumSourceLength, block.out - block.in);
        const auto latest = block.title ? std::min(EditProject::maxMediaMs,
            block.in + qRound64((maxTime - block.start) * block.speed))
            : std::max(block.out, block.sourceDuration);
        const auto origin = velocityPosition(block.velocity, block.speed, block.in);
        proposed.out = std::clamp(qRound64(velocitySource(block.velocity, block.speed, origin + end - block.start)), block.in + shortest, latest);
        proposed.end = block.start + qRound64(velocityPosition(block.velocity, block.speed, proposed.out) - origin);
        viewport()->setCursor(Qt::SizeHorCursor);
    }
    change = proposed;
    viewport()->update();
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
            viewport()->update();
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
    for (const auto& row : rows)
        for (const int index : row.clips)
            if (bounds(row, blocks[index]).intersects(box)) picked.insert(index);
    selection = picked;
    selected = picked.isEmpty() ? -1 : *std::min_element(picked.cbegin(), picked.cend());
    viewport()->setCursor(Qt::CrossCursor);
    viewport()->update();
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

    if (gesture == Gesture::BoxSelect) {
        const bool moved = dragActive || (event->position().toPoint() - pressedPosition).manhattanLength() >= QApplication::startDragDistance();
        if (moved) updateBoxSelection(event->position().toPoint());
        const auto picked = selection;
        clearGesture();
        if (moved) emit clipBoxSelectionRequested(picked);
        viewport()->update();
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
        viewport()->update();
        event->accept();
        return;
    }
    if (gesture == Gesture::TrackVolume) {
        const int track = volumeTrack;
        clearGesture();
        emit trackGainRequested(track, gainAt(event->position().x()));
        viewport()->update();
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
        viewport()->update();
        event->accept();
        return;
    }
    if (gesture == Gesture::ResizeTrack || !dragActive || !viewport()->rect().contains(event->position().toPoint())) {
        clearGesture();
        viewport()->update();
        event->accept();
        return;
    }
    updateDrag(event->position().toPoint(), event->modifiers());
    const int clip = pressedClip;
    const auto finalChange = change;
    const auto action = gesture;
    clearGesture();
    viewport()->update();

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
        viewport()->update();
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
        viewport()->update();
        event->accept();
        return;
    }
    QAbstractScrollArea::keyPressEvent(event);
}

void TimelineView::keyboardNavigation(int key, Qt::KeyboardModifiers modifiers)
{
    const bool alt = modifiers.testFlag(Qt::AltModifier);
    const auto step = modifiers.testFlag(Qt::ShiftModifier) ? 1000LL : qRound64(1000.0 / frameRate);
    if (key == Qt::Key_F && modifiers == Qt::NoModifier) {
        requestedScale = fitScale();
        updateScrollRanges();
        setScrollOffset(0);
        viewport()->update();
    } else if (key == Qt::Key_BracketLeft || key == Qt::Key_BracketRight) {
        selectAdjacentClip(key == Qt::Key_BracketRight ? 1 : -1);
    } else if (key == Qt::Key_Left || key == Qt::Key_Right) {
        const int direction = key == Qt::Key_Left ? -1 : 1;
        if (alt && selected >= 0) {
            const auto& block = blocks[selected];
            const auto maxStart = std::max(0LL, std::max(EditProject::maxTimelineMs, duration) - (block.end - block.start));
            const auto start = std::clamp(block.start + direction * step, 0LL, maxStart);
            if (start != block.start)
                emit clipPlacementRequested(selected, block.track, start);
        } else if (!alt) {
            const auto position = modifiers.testFlag(Qt::ShiftModifier) ? playheadMs + direction * step
                : qRound64((qRound64(playheadMs * frameRate / 1000.0) + direction) * 1000.0 / frameRate);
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

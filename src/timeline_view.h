#pragma once

#include "edit_clip.h"
#include "timeline_marker.h"

#include <QAbstractScrollArea>
#include <QImage>
#include <QList>
#include <QPixmap>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <optional>

class QPainter;
class TimelineFilmstrip;
class QFileSystemWatcher;
template <typename T> class QFutureWatcher;

class TimelineView final : public QAbstractScrollArea {
    Q_OBJECT

public:
    explicit TimelineView(QWidget* parent = nullptr);
    void setClips(const QList<EditClip>& clips);
    QRectF viewportClipRect(int index) const;
    void setPlayhead(qint64 sequenceMs);
    bool draggingPlayhead() const { return gesture == Gesture::Seek; }
    void setSelectedClip(int index);
    void setSelectedClips(const QSet<int>& indices);
    void setFrameRate(int fps);
    void keyboardNavigation(int key, Qt::KeyboardModifiers modifiers);
    void zoomAtPlayhead(int direction);
    void setZoomPercent(int value);
    void setTrackVolumes(const QHash<int, double>& gains) { trackGains = gains; invalidateTracks(); }
    void setTrackCounts(int videoTracks, int audioTracks);
    void setSelectedTrack(int track);
    void setSnapping(bool enabled);
    void setFilmstrips(bool enabled);
    bool filmstripsVisible() const { return showFilmstrips; }
    void setEditRange(qint64 start, qint64 end);
    void setPreRenderedRanges(const QList<QPair<qint64, qint64>>& ranges) {
        preRenderedRanges = ranges;
        invalidateTracks();
    }
    void setBufferedRange(QPair<qint64,qint64> range);
    void setBeatMarkers(QList<qint64> beats);
    void setGameplayMarkers(QList<qint64> markers);
    void setTimelineMarkers(const QList<TimelineMarker>& markers);

signals:
    void clipSelected(int index);
    void clipDoubleClicked(int index);
    void editTitleRequested(int index);
    void editSpeedRequested(int index, bool ramp);
    void editEffectsRequested(int index);
    void pasteAttributesRequested(int index);
    void editTransitionRequested(int index);
    void clipSelectionModified(int index, Qt::KeyboardModifiers modifiers);
    void clipBoxSelectionRequested(QSet<int> indices);
    void clipFadeRequested(int index, bool fadeIn, qint64 durationMs);
    void effectDropped(int index, QString id, bool transition);
    void impactDropped(int index, QString id, qint64 position);
    void generatedPresetDropped(QString id, bool title, qint64 position, int track);
    void seekRequested(qint64 sequenceMs);
    void editRangeRequested(qint64 start, qint64 end);
    void placeMarkerRequested(qint64 time);
    void manageMarkersRequested(qint64 time);
    void trackSelected(int track);
    void trackDeletionRequested(int track);
    void trackGainRequested(int track, double gain);
    void trackMuteRequested(int track);
    void clipPlacementRequested(int clipIndex, int track, qint64 timelineStartMs);
    void clipTrimRequested(int clipIndex, qint64 sourceInMs, qint64 sourceOutMs, qint64 timelineStartMs);
    void clipSpeedRequested(int clipIndex, double speed);

protected:
    bool viewportEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void scrollContentsBy(int dx, int dy) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    struct Block {
        QString label;
        qint64 start = 0;
        qint64 end = 0;
        qint64 in = 0;
        qint64 out = 0;
        qint64 sourceDuration = 0;
        double speed = 1.0;
        int track = 0;
        int lane = 0;
        bool title = false;
        QList<qint64> keyframeTimes;
        QString source;
        QString mediaKey;
        QList<VelocityKey> velocity;
        QList<qint64> speedTimes;
        bool showAudio = false;
        bool effects = false;
        qint64 fadeInMs = 0;
        qint64 fadeOutMs = 0;
        qint64 transitionMs = 0;
        qint64 transitionOffsetMs = 0;
    };

    struct Row {
        int track;
        int top = 0;
        int height = 0;
        QList<int> clips;
        // Clips are sorted by start, but overlaps mean their end times are not.
        QList<qint64> latestEnds;
        int firstCandidate(qint64 time) const;
    };

    struct MediaPreview {
        QImage poster;
        QList<float> peaks;
        QString resolvedPath;
        QString originalPath;
        bool located = false;
        bool still = false;
        bool triedPoster = false;
        bool triedAudio = false;
    };

    struct Change {
        int track;
        qint64 start;
        qint64 end;
        qint64 in;
        qint64 out;
        double speed = 1.0;
    };

    enum class Gesture { None, Seek, Range, RangeMove, Move, TrimIn, TrimOut, Speed, ResizeTrack, TrackVolume, BoxSelect, FadeIn, FadeOut };

    int laneSize(int track) const;
    void rebuildRows();
    void drawFilmstrip(QPainter& painter, const Block& block, const QRectF& rect,
                       const QRectF& visible, const MediaPreview& media, bool wave) const;
    void updateScrollRanges();
    double fitScale() const;
    double scale() const;
    double scrollOffset() const;
    void setScrollOffset(double pixels);
    double positionAt(qint64 timeMs) const;
    qint64 timeAt(double x) const;
    qint64 dragTimeAt(double x) const;
    const Row* rowForTrack(int track) const;
    const Row* rowAt(double y, bool clamp) const;
    int clipAt(const Row& row, const QPointF& position) const;
    QRectF bounds(const Row& row, const Block& block) const;
    qint64 snapDelta(qint64 start, std::optional<qint64> end, int skip) const;
    void drawBlock(QPainter& painter, const Block& block, const QRectF& rect, bool highlighted, bool ghost) const;
    void revealLane(const Row& row, int lane);
    void selectTrack(int track);
    void selectAdjacentClip(int direction);
    void seek(qint64 timeMs);
    void updateRange(const QPoint& position, Qt::KeyboardModifiers modifiers);
    void updateDrag(const QPoint& position, Qt::KeyboardModifiers modifiers);
    void scrollDuringDrag();
    void clearGesture();
    QRectF selectionBox() const;
    void updateBoxSelection(const QPoint& position);
    qint64 fadeDurationAt(const QPoint& position) const;
    std::optional<bool> fadeHandleAt(const Block& block, const QRectF& rect, const QPointF& position) const;
    void requestMedia();
    void invalidateTracks();
    void drawTracks(QPainter& painter);
    void drawCursor(QPainter& painter) const;

    QList<Block> blocks;
    QList<Row> rows;
    QList<QPair<qint64, int>> snapPoints;
    qint64 duration = 0;
    qint64 extendedEnd = 0;
    qint64 playheadMs = 0;
    QList<qint64> beatMarkers;
    QList<qint64> gameplayMarkers;
    QList<TimelineMarker> timelineMarkers;
    QList<qint64> markerEdges;
    qsizetype markerAt(const QPointF& point) const;
    void paintMarkers(QPainter& painter, qint64 from, qint64 until, int height) const;
    qint64 rangeStart = -1;
    qint64 rangeEnd = -1;
    QList<QPair<qint64, qint64>> preRenderedRanges;
    QPair<qint64,qint64> bufferedRange;
    double requestedScale = 0.055;
    double maxOffset = 0;
    int selected = -1;
    QSet<int> selection;
    int frameRate = 30;
    struct Nudge {
        int clip = -1;
        qint64 origin = 0, last = 0, steps = 0;
    } nudge;
    QHash<int, int> trackLaneSizes;
    QHash<int, int> filmstripLaneSizes;
    TimelineFilmstrip* filmstrip = nullptr;
    bool showFilmstrips = false;
    QHash<int, double> trackGains;
    int volumeTrack = -1;
    int volumeX = 0;
    int resizeTrack = 0;
    int resizeOrigin = 0;
    int resizeHeight = 43;
    int selectedTrack = 0;
    int videoTrackCount = 2;
    int audioTrackCount = 2;
    bool snapEnabled = true;
    Gesture gesture = Gesture::None;
    int pressedClip = -1;
    QPoint pressedPosition;
    qint64 pressedTime = 0;
    qint64 pressedRangeStart = 0;
    qint64 pressedRangeEnd = 0;
    bool dragActive = false;
    QSet<int> boxOriginalSelection;
    int boxOriginalFocus = -1;
    int boxOriginScroll = 0;
    bool boxAdditive = false;
    std::optional<qint64> fadeChange;
    std::optional<Change> change;
    QPoint dragPosition;
    Qt::KeyboardModifiers dragModifiers = Qt::NoModifier;
    QTimer dragScroll;
    QPixmap trackLayer;
    bool tracksDirty = true;
    QTimer mediaDelay;
    using MediaBatch = QList<QPair<QString, MediaPreview>>;
    QFutureWatcher<MediaBatch>* mediaJob = nullptr;
    QHash<QString, MediaPreview> previews;
    QStringList previewOrder;
    QFileSystemWatcher* mediaWatcher = nullptr;
    quint64 mediaRevision = 0;
};

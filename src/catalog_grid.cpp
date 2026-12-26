#include "catalog_grid.h"

#include "creative_tools.h"
#include "impact_fx.h"
#include "storage_paths.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <utility>
#include <QDrag>
#include <QJsonDocument>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QScrollBar>
#include <QStyledItemDelegate>

namespace {
constexpr int sampleWidth = 320;
constexpr int sampleHeight = 180;
constexpr int sampleFps = 24;
constexpr int columns = 4;
constexpr int frames = sampleFps / 2;
constexpr QSize tileSize(sampleWidth / 2, sampleHeight / 2);
constexpr QSize stripSize(columns * tileSize.width(), frames / columns * tileSize.height());

bool animatedTile(const CatalogTile& tile)
{
    return tile.kind == CatalogKind::Transition || tile.kind == CatalogKind::Impact
        || (tile.kind == CatalogKind::Effect
            && (tile.id == "style.focus_lines" || tile.id == "distort.shockwave" || tile.id == "distort.prism"));
}

QIcon frameIcon(const QImage& strip, int index)
{
    const QPoint topLeft(index % columns * tileSize.width(), index / columns * tileSize.height());
    return QPixmap::fromImage(strip.copy(QRect(topLeft, tileSize)));
}

QImage sample(bool second, bool nightSkyline = false)
{
    QImage image(sampleWidth, sampleHeight, QImage::Format_RGB32);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0, 0, sampleWidth, sampleHeight);
    sky.setColorAt(0, second ? QColor("#702452") : QColor("#074474"));
    sky.setColorAt(1, second ? QColor("#ff7757") : QColor("#27b8be"));
    painter.fillRect(image.rect(), sky);
    painter.setPen(Qt::NoPen);
    painter.setBrush(second ? QColor("#f8ca87") : QColor("#f9ecae"));
    painter.drawEllipse(QPoint(second ? 235 : 76, 55), 29, 29);
    painter.setBrush(second ? QColor("#54265c") : QColor("#16425d"));
    painter.drawPolygon(QPolygon{{0, 150}, {90, second ? 90 : 123}, {151, 143}, {260, second ? 109 : 87}, {320, 124}, {320, 180}, {0, 180}});
    painter.setBrush(second ? QColor("#321a39") : QColor("#102643"));
    painter.drawPolygon(QPolygon{{0, 172}, {60, 145}, {160, 172}, {247, 140}, {320, 161}, {320, 180}, {0, 180}});
    if (nightSkyline) {
        // Dispersion needs high-contrast details near the edges. Give the
        // renderer actual window lights, leaving all fringing to the effect.
        const int tops[]{99, 117, 130, 152, 130, 88, 113, 71, 42, 78};
        for (int i = 0; i < 10; ++i) {
            const int x = i < 4 ? i * 17 : 218 + (i - 4) * 17;
            painter.fillRect(x, tops[i], 17, sampleHeight - tops[i], i % 2 ? QColor("#101633") : QColor("#142448"));
            for (int y = tops[i] + 4; y < sampleHeight; y += 8)
                for (int j = 0; j < 2; ++j)
                    if ((i * 7 + y / 8 + 3 * j) % 5 > 1)
                        painter.fillRect(x + 3 + j * 7, y, 4, 4, QColor("#FFF6D0"));
        }
    }
    painter.setPen(QPen(QColor("#eeeaf5"), 2));
    painter.drawLine(12, 14, 45, 14);
    painter.drawLine(12, 14, 12, 33);
    painter.setFont(QFont("Segoe UI", 13, QFont::DemiBold));
    painter.drawText(QRect(19, 17, 40, 24), second ? "B" : "A");
    return image;
}
}

void applyCatalogTypography(EditClip& clip, const QString& id)
{
    clip.titleColor = "#ffffff";
    clip.titleSize = 112;
    clip.titleStyle = {};
    clip.restartReveal();
    if (id == "editorial") {
        clip.titleStyle.family = "Georgia";
        clip.titleStyle.letterSpacing = 6;
        clip.titleColor = "#ffe3bb";
    } else if (id == "neon") {
        clip.titleColor = "#a7faff";
        clip.titleStyle.gradientEnd = "#ae82ff";
        clip.titleStyle.glowRadius = 28;
        clip.titleStyle.outlineWidth = 2;
    } else if (id == "outline") {
        clip.titleColor = "#ffe46b";
        clip.titleStyle.outlineWidth = 10;
        clip.titleStyle.letterSpacing = 8;
    }
}

QImage catalogGenerator(const QString& id, const QSize& size)
{
    QImage image(size, QImage::Format_RGB32);
    if (id == "black" || id == "white") {
        image.fill(id == "black" ? Qt::black : Qt::white);
    } else {
        QPainter painter(&image);
        QLinearGradient gradient(0, 0, size.width(), size.height());
        gradient.setColorAt(0, QColor("#15183d"));
        gradient.setColorAt(1, QColor("#8c55da"));
        painter.fillRect(image.rect(), gradient);
    }
    return image;
}

// Only the painted icon changes during playback. Keep the model, selection,
// accessible text, drag image and layout stable while scrubbing.
class CatalogGrid::TileDelegate final : public QStyledItemDelegate {
public:
    explicit TileDelegate(CatalogGrid* grid) : QStyledItemDelegate(grid), owner(grid) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
    {
        return owner->gridSize();
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const auto box = option.rect.adjusted(3,3,-3,-3);
        if (box.width() < 40 || box.height() < 60) return;
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hover = option.state.testFlag(QStyle::State_MouseOver);
        const bool playing = index.model() == owner->model() && index.row() == owner->hoverRow && !owner->hoverIcon.isNull();
        const auto poster = playing ? owner->hoverIcon : index.data(Qt::DecorationRole).value<QIcon>();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(QColor(selected ? "#57E3BF" : hover ? "#586171" : "#2A3039"),1));
        painter->setBrush(QColor(selected ? "#17312D" : hover ? "#282D36" : "#1C2028"));
        painter->drawRoundedRect(QRectF(box).adjusted(.5,.5,-.5,-.5),6,6);
        const auto picture = box.adjusted(4,4,-4,-42);
        painter->save();
        QPainterPath mask;
        mask.addRoundedRect(QRectF(picture),4,4);
        painter->setClipPath(mask,Qt::IntersectClip);
        if (!index.data(Qt::UserRole+1).toBool() || index.data(Qt::UserRole+2).toBool()) {
            painter->fillRect(picture,QColor("#12151B"));
            painter->setPen(QColor("#A4AAB6"));
            auto font = option.font;
            font.setPixelSize(11);
            painter->setFont(font);
            painter->drawText(picture,Qt::AlignCenter | Qt::TextWordWrap,
                index.data(Qt::UserRole+2).toBool() ? "Preview unavailable" : "Preparing preview…");
        } else {
            const auto image = poster.pixmap(QSize(sampleWidth,sampleHeight),1.0);
            painter->setRenderHint(QPainter::SmoothPixmapTransform);
            painter->drawPixmap(picture,image);
        }
        painter->restore();

        const auto label = index.data().toString();
        const auto lines = box.adjusted(8,box.height()-39,-8,-5);
        painter->setFont(option.font);
        painter->setPen(QColor("#F1F3F7"));
        painter->drawText(lines,Qt::AlignTop|Qt::AlignLeft,
            painter->fontMetrics().elidedText(label.section('\n',0,0),Qt::ElideRight,lines.width()));
        auto detail = option.font;
        detail.setPixelSize(11);
        painter->setFont(detail);
        painter->setPen(QColor(selected ? "#92ECD5" : "#A4AAB6"));
        painter->drawText(lines,Qt::AlignBottom|Qt::AlignLeft,
            painter->fontMetrics().elidedText(label.section('\n',1,1),Qt::ElideRight,lines.width()));
        painter->restore();
    }
private:
    CatalogGrid* owner;
};

CatalogGrid::CatalogGrid(QWidget* parent)
    : QListWidget(parent), cacheRoot(QDir(cazyCacheDirectory()).filePath("CatalogThumbnails")),
      work(QDir(cazyCacheDirectory()).filePath("cazy-catalog-XXXXXX"))
{
    setViewMode(QListView::IconMode);
    setMovement(QListView::Static);
    setResizeMode(QListView::Adjust);
    setUniformItemSizes(true);
    setWrapping(true);
    setWordWrap(true);
    setSpacing(0);
    setTextElideMode(Qt::ElideRight);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setIconSize(QSize(138, 78));
    setGridSize(QSize(154, 128));
    setMinimumWidth(164);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setDragEnabled(true);
    setMouseTracking(true);
    setItemDelegate(new TileDelegate(this));
    playback.setSingleShot(true);
    playback.setTimerType(Qt::PreciseTimer);
    connect(&playback, &QTimer::timeout, this, [this] {
        if (hoverRow < 0 || !isVisible() || !item(hoverRow) || itemAt(pointer) != item(hoverRow)) {
            stopHover();
            return;
        }
        showFrame((hoverFrame + 1) % frames);
        playback.start(qRound(1000.0 / sampleFps));
    });
    idle.setSingleShot(true);
    idle.setInterval(90);
    connect(&idle, &QTimer::timeout, this, &CatalogGrid::pump);
    for (auto* bar : {horizontalScrollBar(), verticalScrollBar()})
        connect(bar, &QScrollBar::valueChanged, this, [this] { stopHover(); refresh(); });
    connect(&renderer, &VideoExport::finished, this, [this](bool ok, const QString& path) {
        if (!ok || cancelled) {
            // Do not propagate process arguments or raw driver output to the tile.
            QString hint;
            if (path.contains("CAZY_OPENCL_DEVICE"))
                hint = tr("Check CAZY_OPENCL_DEVICE. Use a valid OpenCL GPU index such as 0.0, then restart CAI.");
            else if (path.contains("OpenCL", Qt::CaseInsensitive))
                hint = tr("Check your OpenCL GPU driver and CAI’s bundled FFmpeg.");
            finish({}, hint);
            return;
        }
        QStringList args{"-v", "error", "-nostdin", "-i", path, "-an"};
        if (renderingTransition) {
            // The preview export contains a one-second lead-in and the full
            // half-second overlap. Decode exactly those 12 frames in one pass.
            args << "-vf" << QString("trim=start_frame=%1:end_frame=%2,scale=%3:%4:flags=lanczos,tile=%5x%6")
                .arg(sampleFps).arg(sampleFps + frames).arg(tileSize.width()).arg(tileSize.height())
                .arg(columns).arg(frames / columns);
        }
        args << "-frames:v" << "1" << "-f" << "image2pipe" << "-vcodec" << "png" << "pipe:1";
        extractor.start(VideoExport::ffmpegExecutable(), args);
    });
    connect(&extractor, &QProcess::finished, this, [this](int exit, QProcess::ExitStatus status) {
        finish(exit == 0 && status == QProcess::NormalExit ? QImage::fromData(extractor.readAllStandardOutput()) : QImage{});
    });
    connect(&extractor, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish({});
    });

}

CatalogGrid::~CatalogGrid()
{
    renderer.disconnect(this);
    extractor.disconnect(this);
    if (extractor.state() != QProcess::NotRunning) {
        extractor.kill();
        extractor.waitForFinished();
    }
}

bool CatalogGrid::viewportEvent(QEvent* event)
{
    switch (event->type()) {
    case QEvent::MouseMove: {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->buttons() == Qt::NoButton && isVisible())
            hoverAt(mouse->position().toPoint());
        else
            stopHover();
        break;
    }
    case QEvent::MouseButtonPress:
    case QEvent::Leave:
    case QEvent::Wheel:
    case QEvent::DragEnter:
        stopHover();
        break;
    default:
        break;
    }
    return QListWidget::viewportEvent(event);
}

void CatalogGrid::hoverAt(QPoint position)
{
    auto* target = itemAt(position);
    if (!target || !animatedTile(tile(target))) {
        stopHover();
        return;
    }
    const int index = row(target);
    const bool entering = hoverRow != index;
    if (entering) {
        stopHover();
        pointer = position;
        if (!target->data(Qt::UserRole + 1).toBool())
            return; // present() starts playback if this tile is still under the pointer.
        const auto identity = key(tile(target));
        if (failures.contains(identity))
            return;
        hoverStrip = cachedImage(identity, true);
        if (hoverStrip.isNull()) {
            // The disk cache may have been cleared since we loaded the poster.
            target->setData(Qt::UserRole + 1, false);
            refresh();
            return;
        }
        hoverRow = index;
    }
    const bool scrub = !entering && pointer.x() != position.x();
    pointer = position;
    if (entering || scrub) {
        const auto rect = visualItemRect(target);
        const int frame = (position.x() - rect.left()) * frames / qMax(1, rect.width());
        showFrame(qBound(0, frame, frames - 1));
        // Pause briefly on a requested frame, then resume at the source rate.
        playback.start(scrub ? 350 : qRound(1000.0 / sampleFps));
    }
}

void CatalogGrid::showFrame(int frame)
{
    if (hoverFrame == frame)
        return;
    hoverFrame = frame;
    hoverIcon = frameIcon(hoverStrip, frame);
    viewport()->update(visualItemRect(item(hoverRow)));
}

void CatalogGrid::stopHover()
{
    playback.stop();
    pointer = {-1, -1};
    if (hoverRow < 0)
        return;
    auto* previous = item(hoverRow);
    hoverRow = hoverFrame = -1;
    hoverIcon = {};
    hoverStrip = {};
    if (previous)
        viewport()->update(visualItemRect(previous));
}

const CatalogTile& CatalogGrid::tile(const QListWidgetItem* item) const
{
    return tiles.at(item->data(Qt::UserRole).toInt());
}

void CatalogGrid::setTiles(const QList<CatalogTile>& next)
{
    cancel();
    failures.clear();
    clear();
    tiles = next;
    for (int i = 0; i < tiles.size(); ++i) {
        const auto& entry = tiles.at(i);
        auto* row = new QListWidgetItem(entry.name + "\n" + entry.category, this);
        row->setData(Qt::UserRole, i);
        auto hint = entry.name + " · " + entry.category;
        if (entry.kind == CatalogKind::Impact)
            hint += "\nDrag to place the peak. Double-click to add at the playhead.";
        if (entry.kind == CatalogKind::Effect && entry.id == "distort.shockwave")
            hint += "\nAnimate Progress from 0 to 100 for an expanding wave. Both endpoints are clear.";
        if (entry.kind == CatalogKind::Effect && animatedTile(entry))
            hint += "\nOpenCL GPU. The preview shows keyframes. Add the effect to edit its center and timing.";
        if (animatedTile(entry))
            hint += "\nHover to play. Move left or right to scrub.";
        row->setToolTip(hint);
    }
    if (count())
        setCurrentRow(0);
    refresh();
}

QMimeData* CatalogGrid::dragPayload(const QListWidgetItem* item) const
{
    if (!item)
        return nullptr;
    const auto& entry = tile(item);
    char type = 0;
    switch (entry.kind) {
    case CatalogKind::Effect: type = 'F'; break;
    case CatalogKind::Impact: type = 'I'; break;
    case CatalogKind::Transition: type = 'T'; break;
    case CatalogKind::Text: type = 'Y'; break;
    case CatalogKind::Generator: type = 'G'; break;
    default: return nullptr;
    }
    auto* mime = new QMimeData;
    mime->setData("application/x-cazy-creative-id", QByteArray(1, type) + entry.id.toUtf8());
    return mime;
}

void CatalogGrid::startDrag(Qt::DropActions)
{
    stopHover();
    auto* mime = dragPayload(currentItem());
    if (!mime)
        return;
    QDrag drag(this);
    drag.setMimeData(mime);
    drag.setPixmap(currentItem()->icon().pixmap(iconSize()));
    drag.exec(Qt::CopyAction);
}

void CatalogGrid::showEvent(QShowEvent* event)
{
    QListWidget::showEvent(event);
    refresh();
}

void CatalogGrid::hideEvent(QHideEvent* event)
{
    QListWidget::hideEvent(event);
    idle.stop();
    cancel();
}

void CatalogGrid::resizeEvent(QResizeEvent* event)
{
    stopHover();
    QListWidget::resizeEvent(event);
    // Reserve the gutter even when the last row fits. Otherwise the
    // scrollbar's own appearance can change the number and size of tiles.
    const int available = qMax(1, maximumViewportSize().width() - verticalScrollBar()->sizeHint().width());
    // QListView wraps an icon whose trailing edge coincides with the
    // viewport edge. Leave one logical pixel for that inclusive boundary.
    const int tileWidth = qMax(1, (available - 1) / qMax(1, available / 145));
    const QSize cell(tileWidth,52 + qMax(1,qRound((tileWidth - 14)*9.0/16)));
    if (gridSize() != cell)
        setGridSize(cell);
    refresh();
}

QString CatalogGrid::key(const CatalogTile& entry) const
{
    const int version = animatedTile(entry) ? 3 : 2;
    const auto identity = QJsonDocument(QJsonArray{version, int(entry.kind), entry.id, entry.data}).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
}

QString CatalogGrid::cachePath(const QString& identity) const
{
    return QDir(cacheRoot).filePath(identity + ".png");
}

QImage CatalogGrid::cachedImage(const QString& identity, bool transition)
{
    if (transition) {
        if (const auto* strip = strips.object(identity))
            return *strip;
    }
    const auto path = cachePath(identity);
    const QFileInfo info(path);
    if (info.size() <= 0 || info.size() > 2 * 1024 * 1024)
        return {};
    QImageReader reader(path, "png");
    if (reader.size() != (transition ? stripSize : QSize(sampleWidth, sampleHeight)))
        return {};
    auto image = reader.read();
    if (transition && !image.isNull())
        strips.insert(identity, new QImage(image));
    return image;
}

void CatalogGrid::present(QListWidgetItem* row, const QImage& image)
{
    const bool transition = animatedTile(tile(row));
    if (image.isNull())
        row->setToolTip(tile(row).name + "\nPreview unavailable. Export may still work.");
    else if (transition)
        row->setIcon(frameIcon(image, frames / 2));
    else
        row->setIcon(QPixmap::fromImage(image));
    row->setData(Qt::UserRole + 2, image.isNull());
    row->setData(Qt::UserRole + 1, true);
    if (transition && !image.isNull() && viewport()->rect().contains(pointer) && itemAt(pointer) == row)
        hoverAt(pointer);
}

void CatalogGrid::refresh()
{
    if (!isVisible())
        return;
    if (!active.isEmpty()) {
        bool visible = false;
        for (int i = 0; i < count() && !visible; ++i)
            visible = viewport()->rect().intersects(visualItemRect(item(i))) && key(tile(item(i))) == active;
        if (!visible)
            cancel();
    }
    idle.start();
}

void CatalogGrid::pump()
{
    if (!isVisible() || !active.isEmpty())
        return;
    for (int i = 0; i < count(); ++i) {
        auto* row = item(i);
        if (row->data(Qt::UserRole + 1).toBool() || !viewport()->rect().intersects(visualItemRect(row)))
            continue;
        const auto& entry = tile(row);
        const auto identity = key(entry);
        const QImage cached = cachedImage(identity, animatedTile(entry));
        if (!cached.isNull()) {
            present(row, cached);
            continue;
        }
        if (failures.contains(identity))
            continue;
        active = identity;
        renderingTransition = animatedTile(entry);
        cancelled = false;
        if (entry.kind == CatalogKind::Generator) {
            finish(catalogGenerator(entry.id, QSize(sampleWidth, sampleHeight)));
            return;
        }
        if (!work.isValid() || !VideoExport::isAvailable()) {
            finish({});
            return;
        }

        EditClip first;
        const bool nightSkyline = entry.kind == CatalogKind::Effect && entry.id == "distort.prism";
        first.path = work.filePath(nightSkyline ? "sample-prism.png" : "sample-a.png");
        const auto secondPath = work.filePath("sample-b.png");
        if ((!QFile::exists(first.path) && !sample(false, nightSkyline).save(first.path))
            || (entry.kind == CatalogKind::Transition && !QFile::exists(secondPath) && !sample(true).save(secondPath))) {
            finish({});
            return;
        }
        first.endMs = first.sourceDurationMs = 1000;
        QList<EditClip> clips{first};
        ExportSettings settings;
        settings.canvas = {sampleWidth, sampleHeight, sampleFps};
        settings.width = sampleWidth;
        settings.height = sampleHeight;
        settings.fps = sampleFps;
        settings.rangeDurationMs = 250;
        settings.preview = true;
        settings.preferHardware = false;
        if (entry.kind == CatalogKind::Impact) {
            clips.first().endMs = clips.first().sourceDurationMs = 1500;
            QString error;
            if (!applyImpact(clips.first(), entry.id, 1250, 440, 100, true, error)) {
                finish({});
                return;
            }
            settings.rangeDurationMs = 1500;
        } else if (entry.kind == CatalogKind::Transition) {
            auto second = first;
            second.path = secondPath;
            clips.first().endMs = clips.first().sourceDurationMs = 1500;
            second.timelineStartMs = 1000;
            second.transitionStyle = entry.id;
            second.transitionMs = 500;
            clips.append(second);
            settings.rangeDurationMs = 1500;
        } else if (entry.kind == CatalogKind::Text) {
            EditClip caption;
            caption.title = "Sample Title";
            caption.endMs = 1000;
            caption.track = 1;
            applyCatalogTypography(caption, entry.id);
            clips.append(caption);
        } else if (entry.kind == CatalogKind::Profile || entry.kind == CatalogKind::Studio) {
            settings.studioFx = entry.data.value("effects").toArray();
        } else {
            QString error;
            const bool valid = entry.kind == CatalogKind::Preset
                ? applyCreativePreset(clips.first(), entry.data, error)
                : executeCreativeAction(clips.first(), QJsonObject{{"tool", entry.id}}, error);
            if (!valid) {
                finish({});
                return;
            }
            if (renderingTransition && !clips.first().creativeEffects.isEmpty()) {
                // Illustrate the range in a preview-only curve. Frame six,
                // the static poster, always shows the actual stock value.
                auto& fx = clips.first().creativeEffects.first();
                fx.keys = {{1000, 0}, {1250, fx.value}, {1458, 0}};
                if (fx.id == "distort.shockwave") {
                    fx.keys.last().value = 100;
                } else {
                    fx.keys[1].easing = fx.keys[2].easing = "smoothstep";
                    if (fx.id == "distort.prism")
                        fx.keys.insert(2, {1333, 95, "smoothstep"});
                }
                clips.first().endMs = clips.first().sourceDurationMs = settings.rangeDurationMs = 1500;
            }
        }
        renderer.start(clips, work.filePath(identity + ".mp4"), settings);
        return;
    }
}

void CatalogGrid::finish(QImage image, const QString& hint)
{
    if (active.isEmpty())
        return;
    const auto completed = std::exchange(active, QString{});
    QFile::remove(work.filePath(completed + ".mp4"));
    if (!cancelled) {
        if (image.size() != (renderingTransition ? stripSize : QSize(sampleWidth, sampleHeight)))
            image = {};
        if (image.isNull())
            failures.insert(completed);
        else {
            if (renderingTransition)
                strips.insert(completed, new QImage(image));
            QDir().mkpath(cacheRoot);
            QSaveFile file(cachePath(completed));
            if (file.open(QIODevice::WriteOnly) && image.save(&file, "PNG"))
                file.commit();
        }
        for (int i = 0; i < count(); ++i) {
            auto* row = item(i);
            if (key(tile(row)) != completed)
                continue;
            present(row, image);
            if (image.isNull() && !hint.isEmpty()) row->setToolTip(row->toolTip() + "\n" + hint);
        }
    }
    refresh();
}

void CatalogGrid::cancel()
{
    stopHover();
    if (active.isEmpty() || cancelled)
        return;
    cancelled = true;
    if (extractor.state() != QProcess::NotRunning)
        extractor.kill();
    else
        renderer.cancel();
}

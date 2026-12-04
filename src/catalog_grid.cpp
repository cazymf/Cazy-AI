#include "catalog_grid.h"

#include "creative_tools.h"
#include "storage_paths.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <utility>
#include <QDrag>
#include <QJsonDocument>
#include <QMimeData>
#include <QPainter>
#include <QSaveFile>
#include <QScrollBar>

namespace {
constexpr int sampleWidth = 320;
constexpr int sampleHeight = 180;

QImage sample(bool second)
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
    setSpacing(5);
    setTextElideMode(Qt::ElideRight);
    setIconSize(QSize(138, 78));
    setGridSize(QSize(154, 128));
    setMinimumWidth(164);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setDragEnabled(true);
    idle.setSingleShot(true);
    idle.setInterval(90);
    connect(&idle, &QTimer::timeout, this, &CatalogGrid::pump);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &CatalogGrid::refresh);
    connect(&renderer, &VideoExport::finished, this, [this](bool ok, const QString& path) {
        if (!ok || cancelled) {
            finish({});
            return;
        }
        extractor.start(VideoExport::ffmpegExecutable(), {"-v", "error", "-ss", QString::number(sampleMs / 1000., 'f', 3),
            "-i", path, "-frames:v", "1", "-f", "image2pipe", "-vcodec", "png", "pipe:1"});
    });
    connect(&extractor, &QProcess::finished, this, [this](int exit, QProcess::ExitStatus status) {
        finish(exit == 0 && status == QProcess::NormalExit ? QImage::fromData(extractor.readAllStandardOutput()) : QImage{});
    });
    connect(&extractor, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish({});
    });

}

const CatalogTile& CatalogGrid::tile(const QListWidgetItem* item) const
{
    return tiles.at(item->data(Qt::UserRole).toInt());
}

void CatalogGrid::setTiles(const QList<CatalogTile>& next)
{
    cancel();
    clear();
    tiles = next;
    QPixmap placeholder(138, 78);
    placeholder.fill(QColor("#263246"));
    for (int i = 0; i < tiles.size(); ++i) {
        const auto& entry = tiles.at(i);
        auto* row = new QListWidgetItem(QIcon(placeholder), entry.name + "\n" + entry.category, this);
        row->setData(Qt::UserRole, i);
        row->setToolTip(entry.name + " · " + entry.category);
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
    QListWidget::resizeEvent(event);
    refresh();
}

QString CatalogGrid::key(const CatalogTile& entry) const
{
    const auto identity = QJsonDocument(QJsonArray{2, int(entry.kind), entry.id, entry.data}).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
}

QString CatalogGrid::cachePath(const QString& identity) const
{
    return QDir(cacheRoot).filePath(identity + ".png");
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
        const QImage cached(cachePath(identity));
        if (!cached.isNull()) {
            row->setIcon(QPixmap::fromImage(cached));
            row->setData(Qt::UserRole + 1, true);
            continue;
        }
        if (failures.contains(identity))
            continue;
        active = identity;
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
        first.path = work.filePath("sample-a.png");
        const auto secondPath = work.filePath("sample-b.png");
        if ((!QFile::exists(first.path) && !sample(false).save(first.path))
            || (entry.kind == CatalogKind::Transition && !QFile::exists(secondPath) && !sample(true).save(secondPath))) {
            finish({});
            return;
        }
        first.endMs = first.sourceDurationMs = 1000;
        QList<EditClip> clips{first};
        ExportSettings settings;
        settings.canvas = {sampleWidth, sampleHeight, 24};
        settings.width = sampleWidth;
        settings.height = sampleHeight;
        settings.fps = 24;
        settings.rangeDurationMs = 250;
        settings.preview = true;
        settings.preferHardware = false;
        sampleMs = 0;
        if (entry.kind == CatalogKind::Transition) {
            auto second = first;
            second.path = secondPath;
            clips.first().endMs = clips.first().sourceDurationMs = 1500;
            second.timelineStartMs = 1000;
            second.transitionStyle = entry.id;
            second.transitionMs = 500;
            clips.append(second);
            settings.rangeDurationMs = 1500;
            sampleMs = 1250;
        } else if (entry.kind == CatalogKind::Text) {
            EditClip caption;
            caption.title = "Sample Title";
            caption.endMs = 1000;
            caption.track = 1;
            applyCatalogTypography(caption, entry.id);
            clips.append(caption);
        } else if (entry.kind == CatalogKind::Profile) {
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
        }
        renderer.start(clips, work.filePath(identity + ".mp4"), settings);
        return;
    }
}

void CatalogGrid::finish(QImage image)
{
    if (active.isEmpty())
        return;
    const auto completed = std::exchange(active, QString{});
    QFile::remove(work.filePath(completed + ".mp4"));
    if (!cancelled) {
        if (image.isNull())
            failures.insert(completed);
        else {
            QDir().mkpath(cacheRoot);
            QSaveFile file(cachePath(completed));
            if (file.open(QIODevice::WriteOnly) && image.save(&file, "PNG"))
                file.commit();
        }
        for (int i = 0; i < count(); ++i) {
            auto* row = item(i);
            if (key(tile(row)) != completed)
                continue;
            if (image.isNull())
                row->setToolTip(row->toolTip() + "\nPreview unavailable. The preset can still be applied.");
            else
                row->setIcon(QPixmap::fromImage(image));
            row->setData(Qt::UserRole + 1, true);
        }
    }
    refresh();
}

void CatalogGrid::cancel()
{
    if (active.isEmpty() || cancelled)
        return;
    cancelled = true;
    if (extractor.state() != QProcess::NotRunning)
        extractor.kill();
    else
        renderer.cancel();
}

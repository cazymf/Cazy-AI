#pragma once

#include "video_export.h"

#include <QCache>
#include <QImage>
#include <QListWidget>
#include <QSet>
#include <QTimer>

enum class CatalogKind { Effect, Transition, Text, Generator, Preset, Profile, Studio, Impact };

struct CatalogTile {
    CatalogKind kind;
    QString id;
    QString name;
    QString category;
    QJsonObject data{};
};

void applyCatalogTypography(EditClip& clip, const QString& id);
QImage catalogGenerator(const QString& id, const QSize& size);

class CatalogGrid final : public QListWidget {
    Q_OBJECT
public:
    explicit CatalogGrid(QWidget* parent = nullptr);
    ~CatalogGrid() override;
    void setTiles(const QList<CatalogTile>& tiles);
    const CatalogTile& tile(const QListWidgetItem* item) const;
    QMimeData* dragPayload(const QListWidgetItem* item) const;

protected:
    bool viewportEvent(QEvent* event) override;
    void startDrag(Qt::DropActions) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    class TileDelegate;
    void hoverAt(QPoint position);
    void showFrame(int frame);
    void stopHover();
    QImage cachedImage(const QString& identity, bool transition);
    void present(QListWidgetItem* row, const QImage& image);
    void refresh();
    void pump();
    void finish(QImage image, const QString& hint = {});
    void cancel();
    QString key(const CatalogTile& tile) const;
    QString cachePath(const QString& key) const;

    QList<CatalogTile> tiles;
    QSet<QString> failures;
    QString cacheRoot;
    QTemporaryDir work;
    VideoExport renderer;
    QProcess extractor;
    QTimer idle;
    QString active;
    bool renderingTransition = false;
    bool cancelled = false;
    QCache<QString, QImage> strips{4};
    QTimer playback;
    QPoint pointer{-1, -1};
    int hoverRow = -1;
    int hoverFrame = -1;
    QImage hoverStrip;
    QIcon hoverIcon;
};

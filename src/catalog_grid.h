#pragma once

#include "video_export.h"

#include <QImage>
#include <QListWidget>
#include <QSet>
#include <QTimer>

enum class CatalogKind { Effect, Transition, Text, Generator, Preset, Profile };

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
    void setTiles(const QList<CatalogTile>& tiles);
    const CatalogTile& tile(const QListWidgetItem* item) const;
    QMimeData* dragPayload(const QListWidgetItem* item) const;

protected:
    void startDrag(Qt::DropActions) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void refresh();
    void pump();
    void finish(QImage image);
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
    qint64 sampleMs = 0;
    bool cancelled = false;
};

#include "catalog_grid.h"
#include "catalog_search.h"
#include "storage_paths.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTemporaryDir>
#include <memory>

namespace {
template<class Predicate>
bool waitUntil(Predicate ready, int timeoutMs)
{
    QElapsedTimer clock;
    clock.start();
    while (!ready() && clock.elapsed() < timeoutMs) {
        QEventLoop events;
        QTimer::singleShot(10, &events, &QEventLoop::quit);
        events.exec();
    }
    return ready();
}

// Paint through the real delegate, keeping hover colours and keyboard focus
// constant. A changed model icon alone would not verify the displayed frame.
QImage painted(CatalogGrid& grid, int row, const QImage& expected = {})
{
    QImage result(grid.gridSize(), QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    QStyleOptionViewItem option;
    option.rect = result.rect();
    option.state = QStyle::State_Enabled;
    option.widget = grid.viewport();
    option.decorationSize = grid.iconSize();
    option.decorationPosition = QStyleOptionViewItem::Top;
    QPainter painter(&result);
    if (expected.isNull()) {
        grid.itemDelegate()->paint(&painter, option, grid.model()->index(row, 0));
    } else {
        QStandardItemModel reference(1, 1);
        auto* tile = new QStandardItem(QIcon(QPixmap::fromImage(expected)), grid.item(row)->text());
        tile->setData(true,Qt::UserRole + 1);
        reference.setItem(0, tile);
        grid.itemDelegate()->paint(&painter, option, reference.index(0, 0));
    }
    painter.end();
    return result;
}

void movePointer(CatalogGrid& grid, QPoint position, Qt::MouseButtons buttons = Qt::NoButton)
{
    auto* viewport = grid.viewport();
    QMouseEvent event(QEvent::MouseMove, position, viewport->mapToGlobal(position), Qt::NoButton, buttons, Qt::NoModifier);
    QApplication::sendEvent(viewport, &event);
}

bool ready(CatalogGrid& grid)
{
    return waitUntil([&] {
        for (int i = 0; i < grid.count(); ++i) {
            if (!grid.item(i)->data(Qt::UserRole + 1).toBool())
                return false;
        }
        return true;
    }, 12000);
}

int fail(const char* detail)
{
    qCritical("Catalog hover regression: %s", detail);
    return 1;
}
}

int verifyCatalogHover()
{
    const CatalogTile focus{CatalogKind::Effect, "style.focus_lines", "Anime focus lines", "GPU motion"};
    const CatalogTile wave{CatalogKind::Effect, "distort.shockwave", "Shockwave", "GPU motion"};
    const CatalogTile prism{CatalogKind::Effect, "distort.prism", "Prism dispersion", "GPU light"};
    if (!matchesCatalogQuery(catalogKeywords(focus), "manga speed lines")
        || !matchesCatalogQuery(catalogKeywords(wave), "shock wave ripple")
        || !matchesCatalogQuery(catalogKeywords(prism), "lens chromatic aberration")
        || isSpeedQuery("Anime speed lines") || !isSpeedQuery("Speed ramp"))
        return fail("action effect search");
    if (!VideoExport::isAvailable())
        return 77;
    // The regression runs in its own process. Never read, corrupt or
    // regenerate a thumbnail in the user's actual cache.
    QTemporaryDir scratch;
    if (!scratch.isValid())
        return fail("temporary directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch.path());
    QCoreApplication::setOrganizationName("CazyTests");
    QCoreApplication::setApplicationName("CatalogHover");
    QSettings().setValue("storage/primary", scratch.path());
    QSettings().setValue("storage/reserveBytes", 0);
    const QDir cache(QDir(scratch.path()).filePath("Cache/CatalogThumbnails"));
    if (QDir(cazyCacheDirectory()) != QDir(scratch.filePath("Cache")))
        return fail("cache isolation");

    const CatalogTile wipe{CatalogKind::Transition, "wipeleft", "Wipe Left", "Wipe"};
    const CatalogTile still{CatalogKind::Generator, "white", "White", "Background"};
    QString path;
    {
        CatalogGrid grid;
        grid.setAttribute(Qt::WA_DontShowOnScreen);
        grid.resize(420, 200);
        grid.setTiles({wipe});
        grid.show();
        QApplication::processEvents();
        const QRect rect = grid.visualItemRect(grid.item(0));
        const QPoint left(rect.left() + 2, rect.center().y());
        const QPoint right(rect.right() - 2, rect.center().y());
        movePointer(grid, left); // Enter before a cold render has finished.
        if (!ready(grid))
            return fail("cold preview timeout");
        const auto files = cache.entryList({"*.png"}, QDir::Files);
        if (files.size() != 1)
            return fail("expected one cached PNG per transition");
        path = cache.filePath(files.first());
        const QImage strip(path);
        if (strip.size() != QSize(640, 270))
            return fail("wrong strip dimensions");
        QList<QImage> frames;
        for (int i = 0; i < 12; ++i) {
            auto frame = strip.copy(i % 4 * 160, i / 4 * 90, 160, 90);
            if (frames.contains(frame) || frame.pixelColor(125, 20) == QColor(Qt::black))
                return fail("duplicated or missing frame");
            frames.append(frame);
        }
        const auto poster = painted(grid, 0, frames.at(6));
        const auto first = painted(grid, 0, frames.first());
        const auto last = painted(grid, 0, frames.last());
        const auto center = QPoint(poster.width()/2,(poster.height()-52)/2+7);
        if (poster == first || first == last || poster == last || poster.pixelColor(center).alpha() < 255)
            return fail("tile delegate did not draw distinct thumbnail frames");
        if (!waitUntil([&] { return painted(grid, 0) != poster; }, 1000))
            return fail("hover did not start after cold render");
        if (!waitUntil([&] { return painted(grid, 0) == poster; }, 1200))
            return fail("stationary hover did not play through midpoint");
        movePointer(grid, right);
        if (painted(grid, 0) != last)
            return fail("scrub end");
        movePointer(grid, left);
        if (painted(grid, 0) != first)
            return fail("scrub start");
        if (!waitUntil([&] { return painted(grid, 0) != first; }, 1200))
            return fail("playback did not resume after scrub");
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(grid.viewport(), &leave);
        if (painted(grid, 0) != poster)
            return fail("leave did not restore the midpoint");
        movePointer(grid, right);
        movePointer(grid, right, Qt::LeftButton);
        std::unique_ptr<QMimeData> drag(grid.dragPayload(grid.currentItem()));
        if (painted(grid, 0) != poster || !drag || drag->data("application/x-cazy-creative-id") != "Twipeleft")
            return fail("drag preview or drop payload");
        movePointer(grid, left);
        grid.hide();
        if (painted(grid, 0) != poster)
            return fail("hidden tab did not restore the midpoint");
        grid.show();
        movePointer(grid, right);
        grid.setTiles({still});
        if (!ready(grid) || painted(grid, 0) != painted(grid, 0, catalogGenerator("white", {320, 180})))
            return fail("filter change lost static thumbnail");
        if (painted(grid, 0).pixelColor(grid.gridSize().width()/2,36) != QColor(Qt::white))
            return fail("static tile lost source pixels");
    }
    // A syntactically valid PNG with an invalid size must be a cache miss.
    if (!catalogGenerator("black", {7, 7}).save(path))
        return fail("corruption fixture");
    CatalogGrid fresh;
    fresh.setAttribute(Qt::WA_DontShowOnScreen);
    fresh.resize(420, 200);
    fresh.setTiles({{CatalogKind::Transition, "fade", "Fade", "Dissolve"}});
    fresh.show();
    // Replace a pending preview, then let the new list finish. The cancelled
    // process must not publish a stale frame or leave the queue blocked.
    bool switched = false;
    QTimer::singleShot(115, &fresh, [&] {
        fresh.hide();
        fresh.setTiles({wipe, still});
        fresh.show();
        switched = true;
    });
    if (!waitUntil([&] { return switched; }, 1500) || !ready(fresh) || QImage(path).size() != QSize(640, 270))
        return fail("cache regeneration");
    fresh.setCurrentRow(1);
    const auto staticIcon = painted(fresh, 1);
    const auto poster = painted(fresh, 0);
    const auto rect = fresh.visualItemRect(fresh.item(0));
    movePointer(fresh, {rect.left() + 2, rect.center().y()});
    if (painted(fresh, 0) == poster || fresh.currentRow() != 1)
        return fail("hover changed keyboard selection or did not play");
    movePointer(fresh, fresh.visualItemRect(fresh.item(1)).center());
    if (painted(fresh, 0) != poster || painted(fresh, 1) != staticIcon)
        return fail("moving to a static tile did not restore the transition");
    const auto saved = QFileInfo(path).lastModified();
    fresh.setTiles({wipe});
    if (!ready(fresh) || QFileInfo(path).lastModified() != saved)
        return fail("warm cache changed the existing preview");
    if (painted(fresh,0) != poster) {
        qWarning() << "Cached size" << poster.size() << "now" << fresh.gridSize()
                   << "viewport" << fresh.viewport()->size() << "tile" << fresh.visualItemRect(fresh.item(0));
        return fail("warm cache did not reuse the original preview");
    }

    // An unavailable OpenCL device must not expose FFmpeg commands or
    // disable drag-and-drop. Keep this check deterministic on CPU-only CI.
    const auto adapter = qgetenv("CAZY_OPENCL_DEVICE");
    qputenv("CAZY_OPENCL_DEVICE", "invalid-test-adapter");
    fresh.setTiles({wave});
    const bool done = ready(fresh);
    if (adapter.isNull()) qunsetenv("CAZY_OPENCL_DEVICE");
    else qputenv("CAZY_OPENCL_DEVICE", adapter);
    const auto hint = fresh.item(0)->toolTip();
    std::unique_ptr<QMimeData> effectPayload(fresh.dragPayload(fresh.item(0)));
    if (!done || !fresh.item(0)->data(Qt::UserRole + 2).toBool() || !hint.contains("CAZY_OPENCL_DEVICE")
        || hint.contains("invalid-test-adapter") || hint.contains("-filter_complex") || !effectPayload
        || effectPayload->data("application/x-cazy-creative-id") != "Fdistort.shockwave")
        return fail("OpenCL preview failure did not preserve a usable effect");
    // An exact fit used to wrap column two every other pixel of a resize.
    fresh.setTiles({still, still, still});
    for (int width = 327; width <= 332; ++width) {
        fresh.resize(width, 188);
        QApplication::processEvents();
        if (!waitUntil([&] {
            const auto first = fresh.visualItemRect(fresh.item(0));
            const auto other = fresh.visualItemRect(fresh.item(1));
            return !other.isEmpty() && other.top() == first.top() && other.left() > first.right();
        }, 500)) return fail("exact-fit column wrapped on resize");
    }
    return 0;
}

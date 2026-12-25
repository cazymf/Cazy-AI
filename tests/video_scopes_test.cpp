#include "video_scopes.h"

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <array>
#include <utility>

namespace {
QImage solid(QColor color, QImage::Format format = QImage::Format_RGB32)
{
    QImage image(49, 35, format); // Odd width exercises padding in RGB888.
    image.fill(color);
    return image;
}

template<class Matches>
bool nearPoint(const QImage& image, QPointF point, Matches matches)
{
    const int x = qRound(point.x() * image.devicePixelRatio());
    const int y = qRound(point.y() * image.devicePixelRatio());
    const int distance = qCeil(3 * image.devicePixelRatio());
    for (int iy = y - distance; iy <= y + distance; ++iy) {
        for (int ix = x - distance; ix <= x + distance; ++ix) {
            if (image.valid(ix, iy) && matches(image.pixelColor(ix, iy))) return true;
        }
    }
    return false;
}
}

int verifyVideoScopes()
{
#define CHECK_SCOPE(test) do { if (!(test)) { qCritical("Video scopes check failed at line %d: %s", __LINE__, #test); return 1; } } while (false)
    VideoScopes panel;
    panel.setAttribute(Qt::WA_DontShowOnScreen);
    panel.resize(456, 398);
    panel.show();
    QApplication::processEvents();
    auto* mode = panel.findChild<QComboBox*>("scopeMode");
    auto* plot = panel.findChild<QWidget*>("scopePlot");
    auto* levels = panel.findChild<QLabel*>("scopeRange");
    auto* counts = panel.findChild<QLabel*>("scopeCounts");
    auto* freeze = panel.findChild<QPushButton*>("scopeFreeze");
    auto* refresh = panel.findChild<QPushButton*>("scopeRefresh");
    CHECK_SCOPE(mode && plot && levels && counts && freeze && refresh);
    CHECK_SCOPE(!freeze->isEnabled() && refresh->isEnabled() && mode->count() == 4);
    int requests = 0;
    QObject::connect(&panel, &VideoScopes::refreshRequested, &panel, [&] { ++requests; });
    refresh->click();
    CHECK_SCOPE(requests == 1);

    const int line = plot->fontMetrics().height() + 4;
    const int left = plot->fontMetrics().horizontalAdvance("100%") + 12;
    const QRectF graph(left, line + 13, plot->width() - left - 15, plot->height() - 2 * line - 22);
    const auto cyan = [](QColor c) { return c.green() > 185 && c.blue() > 195 && c.red() < 170; };
    const auto red = [](QColor c) { return c.red() > 200 && c.green() < 165 && c.blue() < 165; };
    const auto green = [](QColor c) { return c.green() > 180 && c.red() < 150 && c.blue() < 205; };
    const auto blue = [](QColor c) { return c.blue() > 200 && c.red() < 150 && c.green() < 200; };
    // Independent 8-bit BT.709 luma values and rendered waveform heights.
    const std::array<std::pair<Qt::GlobalColor, int>, 5> colors{{
        {Qt::red, 54}, {Qt::green, 182}, {Qt::blue, 18}, {Qt::black, 0}, {Qt::white, 255}}};
    for (const auto& [color, luma] : colors) {
        panel.setFrame(solid(color, QImage::Format_RGB888));
        CHECK_SCOPE(levels->text() == QString("Luma %1  ·  1,715 samples").arg(luma));
        const QPointF position(graph.center().x(), graph.bottom() - graph.height() * luma / 255.);
        CHECK_SCOPE(nearPoint(plot->grab().toImage(), position, cyan));
    }

    panel.setFrame(solid(Qt::red));
    mode->setCurrentIndex(1);
    const auto parade = plot->grab().toImage();
    CHECK_SCOPE(nearPoint(parade, {graph.left() + graph.width() / 6, graph.top()}, red));
    CHECK_SCOPE(nearPoint(parade, {graph.center().x(), graph.bottom()}, green));
    CHECK_SCOPE(nearPoint(parade, {graph.right() - graph.width() / 6, graph.bottom()}, blue));
    mode->setCurrentIndex(2);
    const int side = qMin(plot->width() - 54, plot->height() - line - 32);
    const QPointF center(plot->width() / 2., (plot->height() + line) / 2.);
    CHECK_SCOPE(nearPoint(plot->grab().toImage(), center + QPointF(-.114572, -.5) * (side / 1.2), red));
    panel.setFrame(solid(QColor(128, 128, 128)));
    CHECK_SCOPE(nearPoint(plot->grab().toImage(), center, [](QColor c) {
        return c.red() > 145 && c.green() == c.red() && c.blue() == c.red();
    }));
    mode->setCurrentIndex(3);
    panel.setFrame(solid(QColor(220, 120, 20)));
    const auto histogram = plot->grab().toImage();
    const auto at = [&](int level) { return QPointF(graph.left() + graph.width() * level / 255., graph.center().y()); };
    CHECK_SCOPE(nearPoint(histogram, at(220), red));
    CHECK_SCOPE(nearPoint(histogram, at(120), green));
    CHECK_SCOPE(nearPoint(histogram, at(20), blue));

    QImage mixed(5, 1, QImage::Format_ARGB32_Premultiplied);
    mixed.fill(Qt::transparent);
    mixed.setPixelColor(0, 0, Qt::black);
    mixed.setPixelColor(1, 0, Qt::white);
    mixed.setPixelColor(2, 0, QColor(255, 0, 0, 128));
    mixed.setPixelColor(3, 0, QColor(60, 120, 30));
    panel.setFrame(mixed);
    CHECK_SCOPE(levels->text() == "Luma 0–255  ·  4 samples");
    CHECK_SCOPE(counts->text().simplified() == "RGB at 0 2 · At 255 2");

    freeze->click();
    CHECK_SCOPE(freeze->isChecked() && !refresh->isEnabled());
    const auto frozen = plot->grab().toImage();
    panel.setFrame({});
    CHECK_SCOPE(freeze->isChecked() && plot->grab().toImage() == frozen);
    QImage large(1600, 900, QImage::Format_RGB32);
    large.fill(QColor(128, 128, 128));
    panel.setFrame(large);
    CHECK_SCOPE(levels->text().endsWith("4 samples") && plot->grab().toImage() == frozen);
    freeze->click();
    CHECK_SCOPE(refresh->isEnabled() && levels->text() == "Luma 128  ·  82,944 samples");
    CHECK_SCOPE(counts->text().simplified() == "RGB at 0 0 · At 255 0");
    for (const auto size : {QSize(285, 260), QSize(830, 510)}) {
        panel.resize(size);
        QApplication::processEvents();
        for (int i = 0; i < mode->count(); ++i) {
            mode->setCurrentIndex(i);
            CHECK_SCOPE(!plot->grab().isNull() && panel.rect().contains(plot->geometry()));
            CHECK_SCOPE(!mode->geometry().intersects(freeze->geometry()));
            CHECK_SCOPE(!freeze->geometry().intersects(refresh->geometry()));
            CHECK_SCOPE(panel.rect().contains(counts->geometry()));
        }
    }
    freeze->click();
    panel.clearFrame();
    CHECK_SCOPE(!freeze->isChecked() && !freeze->isEnabled() && refresh->isEnabled());
    panel.setFrame(solid(Qt::transparent, QImage::Format_ARGB32));
    CHECK_SCOPE(!freeze->isEnabled());
    panel.setFrame(solid(Qt::white));
    panel.setFrame({});
    CHECK_SCOPE(!freeze->isEnabled() && requests == 1);
    return 0;
#undef CHECK_SCOPE
}

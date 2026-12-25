#include "video_scopes.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>

namespace {
enum Mode { Waveform, Parade, Vectorscope, Histogram };
constexpr int maxColumns = 384, maxRows = 216;
const QColor cyan("#7fe5f1"), text("#b9cbe1"), grid("#314154");
const std::array<QColor, 3> rgb{QColor("#ff727f"), QColor("#69e7a2"), QColor("#79acff")};

// ITU-R BT.709-6, sections 3.2 and 3.3. Display R'G'B' is already
// nonlinear. The panel measures full-range preview values, never HDR nits.
double luma(QRgb c)
{
    return .2126 * qRed(c) + .7152 * qGreen(c) + .0722 * qBlue(c);
}

QPointF chroma(QRgb c)
{
    const double y = luma(c);
    return {(qBlue(c) - y) / (255 * 1.8556), (y - qRed(c)) / (255 * 1.5748)};
}

int position(int i, int count, int length)
{
    // One deterministic point in each cell. Vary the offset to reduce
    // aliasing on repeating patterns without flicker on a stationary frame.
    if (i == 0 || count == length) return i;
    if (i == count - 1) return length - 1;
    return int((qint64(i) * 1024 + (i * 633 % 1024)) * length / (count * 1024));
}

struct Samples {
    int columns = 0, rows = 0, visible = 0;
    int minimum = 255, maximum = 0, zero = 0, full = 0;
    QVector<QRgb> pixels;
    std::array<std::array<int, 256>, 3> histogram{};

    void read(const QImage& frame)
    {
        columns = qMin(frame.width(), maxColumns);
        rows = qMin(frame.height(), maxRows);
        pixels.resize(columns * rows);
        visible = maximum = zero = full = 0;
        minimum = 255;
        histogram = {};
        std::array<int, maxColumns> x{};
        for (int i = 0; i < columns; ++i)
            x[i] = position(i, columns, frame.width());
        auto* dest = pixels.data();
        const bool premultiplied = frame.format() == QImage::Format_ARGB32_Premultiplied;
        const bool direct = premultiplied || frame.format() == QImage::Format_RGB32 || frame.format() == QImage::Format_ARGB32;
        for (int row = 0; row < rows; ++row) {
            const int y = position(row, rows, frame.height());
            const auto* line = direct ? reinterpret_cast<const QRgb*>(frame.constScanLine(y)) : nullptr;
            for (int i = 0; i < columns; ++i) {
                auto c = direct ? line[x[i]] : frame.pixelColor(x[i], y).rgba();
                if (premultiplied) c = qUnpremultiply(c);
                *dest++ = c;
                if (!qAlpha(c)) continue;
                ++visible;
                const int value = qRound(luma(c));
                minimum = qMin(minimum, value);
                maximum = qMax(maximum, value);
                zero += qRed(c) == 0 || qGreen(c) == 0 || qBlue(c) == 0;
                full += qRed(c) == 255 || qGreen(c) == 255 || qBlue(c) == 255;
                ++histogram[0][qRed(c)];
                ++histogram[1][qGreen(c)];
                ++histogram[2][qBlue(c)];
            }
        }
    }
};

int intensity(int count)
{
    return qMin(255, 58 + qRound(57 * std::log2(1.0 + count)));
}

QImage waveform(const Samples& samples, QSize size, bool parade)
{
    const int channels = parade ? 3 : 1;
    const int lane = qBound(1, size.width() / channels, samples.columns);
    const int width = lane * channels, height = qBound(2, size.height(), 256);
    QVector<int> bins(width * height);
    const auto* pixel = samples.pixels.constData();
    for (int y = 0; y < samples.rows; ++y) {
        for (int x = 0; x < samples.columns; ++x) {
            const auto c = *pixel++;
            if (!qAlpha(c)) continue;
            const int col = x * lane / samples.columns;
            const auto add = [&](int channel, int value) {
                const int row = (255 - value) * (height - 1) / 255;
                ++bins[row * width + channel * lane + col];
            };
            if (parade) {
                add(0, qRed(c));
                add(1, qGreen(c));
                add(2, qBlue(c));
            } else add(0, qRound(luma(c)));
        }
    }
    QImage trace(width, height, QImage::Format_ARGB32);
    for (int y = 0; y < height; ++y) {
        auto* line = reinterpret_cast<QRgb*>(trace.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const int count = bins.at(y * width + x);
            const auto color = parade ? rgb[x / lane] : cyan;
            line[x] = count ? qRgba(color.red(), color.green(), color.blue(), intensity(count)) : 0;
        }
    }
    return trace;
}

constexpr double radius = .6; // Includes the saturated green and magenta corners.
QImage vectors(const Samples& samples, int size)
{
    const int side = qBound(17, size | 1, 321);
    const int mid = side / 2;
    QVector<int> bins(side * side);
    for (const auto c : samples.pixels) {
        if (!qAlpha(c)) continue;
        const auto uv = chroma(c) * (mid / radius);
        ++bins[(mid + qRound(uv.y())) * side + mid + qRound(uv.x())];
    }
    QImage image(side, side, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            const auto count = bins.at(y * side + x);
            if (!count) continue;
            const double r = .68 + 1.5748 * (mid - y) * radius / mid;
            const double b = .68 + 1.8556 * (x - mid) * radius / mid;
            const double g = (.68 - .2126 * r - .0722 * b) / .7152;
            const auto channel = [](double level) { return qBound(42, qRound(level * 255), 255); };
            const auto color = qRgba(channel(r), channel(g), channel(b), intensity(count));
            // Keep flat colour patches visible, including a neutral centre.
            if (count >= 12 && x && y && x < side - 1 && y < side - 1) {
                image.setPixel(x - 1, y, color);
                image.setPixel(x + 1, y, color);
                image.setPixel(x, y - 1, color);
                image.setPixel(x, y + 1, color);
            }
            image.setPixel(x, y, color);
        }
    }
    return image;
}

void drawHistogram(QPainter& p, const Samples& source, const QRectF& area)
{
    int peak = 1;
    for (const auto& bins : source.histogram)
        peak = qMax(peak, *std::max_element(bins.cbegin(), bins.cend()));
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setCompositionMode(QPainter::CompositionMode_Plus);
    for (int channel = 0; channel < 3; ++channel) {
        QPainterPath line;
        line.moveTo(area.bottomLeft());
        for (int i = 0; i < 256; ++i)
            line.lineTo(area.left() + area.width() * i / 255,
                area.bottom() - area.height() * source.histogram[channel][i] / peak);
        line.lineTo(area.bottomRight());
        auto color = rgb[channel];
        color.setAlpha(43);
        p.fillPath(line, color);
        color.setAlpha(185);
        p.setPen(QPen(color, 1.4));
        p.drawPath(line);
    }
    p.restore();
}

void drawTargets(QPainter& p, const QRectF& area)
{
    const auto center = area.center();
    const auto r = area.width() / 2;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(grid, 1));
    p.drawLine(QPointF(center.x(), area.top()), QPointF(center.x(), area.bottom()));
    p.drawLine(QPointF(area.left(), center.y()), QPointF(area.right(), center.y()));
    for (double part : {.25, .5, .75, 1.})
        p.drawEllipse(center, part * r, part * r);
    // Target boxes are the chroma of 75% colour bars in display RGB.
    struct Target { QRgb value; const char* label; const char* tint; };
    const Target targets[]{
        {qRgb(255, 0, 0), "R", "#ff727f"}, {qRgb(255, 255, 0), "Yl", "#ffda84"},
        {qRgb(0, 255, 0), "G", "#69e7a2"}, {qRgb(0, 255, 255), "Cy", "#7fe5f1"},
        {qRgb(0, 0, 255), "B", "#79acff"}, {qRgb(255, 0, 255), "Mg", "#e397fc"}};
    for (const auto& target : targets) {
        const auto delta = chroma(target.value) * (r / radius);
        const auto pos = center + delta * .75;
        p.setPen(QColor(target.tint));
        p.drawRect(QRectF(pos.x() - 3, pos.y() - 3, 6, 6));
        const auto label = center + delta * 1.12;
        p.drawText(QRectF(label.x() - 13, label.y() - 10, 26, 20), Qt::AlignCenter, target.label);
    }
    p.restore();
}
}

class VideoScopes::Plot final : public QWidget {
public:
    Plot()
    {
        setObjectName("scopePlot");
        setMinimumSize(195, 152);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setAccessibleName("Video scopes graph");
    }

    Samples latest, frozen;
    Mode mode = Waveform;

    const Samples& displayed() const { return frozen.visible ? frozen : latest; }

    void redraw()
    {
        trace = {};
        update();
    }

private:
    QImage trace;
    QSize traceSize;

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#0b111b"));
        const auto& source = displayed();
        const int line = fontMetrics().height() + 4;
        const auto header = mode == Waveform ? "Luma" : mode == Parade ? "RGB levels"
            : mode == Histogram ? "RGB frequency" : "Cb / Cr  ·  75%";
        painter.setPen(text);
        painter.drawText(QRect(10, 3, width() - 20, line), Qt::AlignVCenter, header);
        painter.setPen(frozen.visible ? QColor("#ffda84") : cyan);
        painter.drawText(QRect(10, 3, width() - 20, line), Qt::AlignRight | Qt::AlignVCenter,
            frozen.visible ? "Frozen  ·  SDR" : "SDR  ·  BT.709");

        if (!source.visible) {
            painter.setPen(text);
            painter.drawText(rect().adjusted(10, line, -10, -line), Qt::AlignCenter | Qt::TextWordWrap,
                "Refresh a preview frame to see its color levels.");
            return;
        }
        if (mode == Vectorscope) {
            const int side = qMax(10, qMin(width() - 54, height() - line - 32));
            const auto area = QRectF((width() - side) / 2., (height() + line - side) / 2., side, side);
            drawTargets(painter, area);
            if (trace.isNull() || traceSize != size()) {
                trace = vectors(source, side);
                traceSize = size();
            }
            painter.drawImage(area, trace);
            return;
        }

        const qreal left = fontMetrics().horizontalAdvance("100%") + 12;
        const QRectF area(left, line + 13, width() - left - 15, height() - 2 * line - 22);
        const int steps = area.height() >= line * 4 ? 4 : 2;
        for (int i = 0; i <= steps; ++i) {
            const auto y = area.top() + area.height() * i / steps;
            painter.setPen(grid);
            painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
            painter.setPen(text);
            painter.drawText(QRectF(0, y - line / 2., left - 5, line), Qt::AlignRight | Qt::AlignVCenter,
                QString::number(100 - i * 100 / steps) + "%");
        }
        const int divisions = mode == Parade ? 3 : 4;
        for (int i = 0; i <= divisions; ++i) {
            const auto x = area.left() + area.width() * i / divisions;
            painter.setPen(grid);
            painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
        }
        const auto bottom = area.bottom() + 6;
        painter.setPen(text);
        if (mode == Histogram) {
            drawHistogram(painter, source, area);
            for (int i : {0, 64, 128, 192, 255}) {
                const auto x = area.left() + area.width() * i / 255;
                painter.drawText(QRectF(x - 16, bottom, 32, line), Qt::AlignCenter, QString::number(i));
            }
            return;
        }
        if (trace.isNull() || traceSize != size()) {
            trace = waveform(source, area.size().toSize(), mode == Parade);
            traceSize = size();
        }
        painter.drawImage(area, trace);
        if (mode == Waveform) {
            const QRectF axis(area.left(), bottom, area.width(), line);
            painter.drawText(axis, Qt::AlignLeft | Qt::AlignVCenter, "Left");
            painter.drawText(axis, Qt::AlignCenter, "Center");
            painter.drawText(axis, Qt::AlignRight | Qt::AlignVCenter, "Right");
        } else {
            const char* names[]{"Red", "Green", "Blue"};
            for (int i = 0; i < 3; ++i) {
                painter.setPen(rgb[i]);
                painter.drawText(QRectF(area.left() + i * area.width() / 3, bottom, area.width() / 3, line),
                    Qt::AlignCenter, names[i]);
            }
        }
    }
};

VideoScopes::VideoScopes(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(5);
    auto* bar = new QHBoxLayout;
    mode = new QComboBox;
    mode->setObjectName("scopeMode");
    mode->setAccessibleName("Video scope");
    mode->addItems({"Waveform", "RGB parade", "Vectorscope", "Histogram"});
    mode->setMinimumWidth(mode->sizeHint().width());
    freeze = new QPushButton("Resume");
    freeze->setMinimumWidth(freeze->sizeHint().width());
    freeze->setText("Freeze");
    freeze->setObjectName("scopeFreeze");
    freeze->setToolTip("Keep this frame on the scopes while editing. Resume shows the newest frame.");
    freeze->setCheckable(true);
    refresh = new QPushButton("Refresh");
    refresh->setObjectName("scopeRefresh");
    refresh->setToolTip("Request a current preview frame.");
    bar->addWidget(mode, 1);
    bar->addWidget(freeze);
    bar->addWidget(refresh);
    layout->addLayout(bar);
    plot = new Plot;
    layout->addWidget(plot, 1);
    range = new QLabel;
    range->setObjectName("scopeRange");
    range->setToolTip("BT.709 luma from a sampled 8-bit SDR preview. HDR and source signal levels require separate metering.");
    counts = new QLabel;
    counts->setObjectName("scopeCounts");
    counts->setToolTip("Samples with any RGB channel at 0 or 255. Black bars and saturated colors can reach these endpoints.");
    for (auto* label : {range, counts}) {
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        layout->addWidget(label);
    }
    const auto setMode = [this](int index) {
        if (index < Waveform || index > Histogram) return;
        plot->mode = Mode(index);
        const char* tips[]{
            "BT.709 luma from left to right across the preview. Height shows brightness from 0 to 100%.",
            "Red, green and blue levels from left to right in the preview. Compare their heights to check color balance.",
            "Hue follows the angle and saturation increases away from the center. Boxes mark 75% BT.709 color bars.",
            "Channel values from 0 to 255. The tallest bin across all channels sets the 100% line."};
        plot->setToolTip(tips[index]);
        plot->setAccessibleName(mode->currentText());
        plot->redraw();
    };
    connect(mode, &QComboBox::currentIndexChanged, this, setMode);
    connect(freeze, &QPushButton::toggled, this, [this](bool active) {
        plot->frozen = active ? plot->latest : Samples{};
        freeze->setText(active ? "Resume" : "Freeze");
        refresh->setEnabled(!active);
        updateReadings();
    });
    connect(refresh, &QPushButton::clicked, this, &VideoScopes::refreshRequested);
    setMode(mode->currentIndex());
    updateReadings();
}

void VideoScopes::setFrame(const QImage& displayRgb)
{
    // A seek or a framing gesture temporarily has no monitor picture.
    // Preserve an explicit freeze until Resume or a project-level clear.
    if (displayRgb.isNull())
        plot->latest = {};
    else
        plot->latest.read(displayRgb);
    if (!freeze->isChecked())
        updateReadings();
}

void VideoScopes::clearFrame()
{
    const QSignalBlocker blocker(freeze);
    freeze->setChecked(false);
    freeze->setText("Freeze");
    refresh->setEnabled(true);
    plot->latest = {};
    plot->frozen = {};
    updateReadings();
}

void VideoScopes::updateReadings()
{
    const auto& source = plot->displayed();
    freeze->setEnabled(source.visible > 0);
    if (!source.visible) {
        range->setText("Waiting for a visible frame");
        counts->setText("SDR preview  ·  8-bit display RGB");
    } else {
        const QLocale numbers(QLocale::English, QLocale::UnitedStates);
        auto levels = QString::number(source.minimum);
        if (source.minimum != source.maximum)
            levels += "–" + QString::number(source.maximum);
        range->setText(QString("Luma %1  ·  %2 %3").arg(levels, numbers.toString(source.visible),
            source.visible == 1 ? "sample" : "samples"));
        counts->setText(QString("RGB at 0   %1     ·     At 255   %2").arg(numbers.toString(source.zero), numbers.toString(source.full)));
    }
    plot->setAccessibleDescription(range->text() + ". " + counts->text());
    plot->redraw();
}

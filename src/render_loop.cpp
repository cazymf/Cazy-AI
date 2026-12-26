#include "render_loop.h"
#include "storage_paths.h"

#include <QDir>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>
#include <cmath>
#include <limits>

namespace {
QString previewDirectory()
{
    const auto base = cazyTempDirectory();
    return QDir(base.isEmpty() ? QDir::tempPath() : base).filePath("CazyLoop-XXXXXX");
}
}

RenderLoop::RenderLoop(const QString& prefix, QWidget* parent)
    : QWidget(parent), scratch(previewDirectory())
{
    auto* body = new QVBoxLayout(this);
    body->setContentsMargins(0, 0, 0, 0);
    picture = new QLabel(this);
    picture->setObjectName(prefix + "Monitor");
    picture->setStyleSheet("background:#0B0D10;color:#BDC3CF;border:1px solid #2B303A;border-radius:5px");
    picture->setMinimumSize(246, 160);
    picture->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    picture->setAlignment(Qt::AlignCenter);
    picture->setWordWrap(true);
    picture->setTextFormat(Qt::PlainText);
    body->addWidget(picture, 1);

    auto* transport = new QHBoxLayout;
    play = new QPushButton("Pause", this);
    play->setObjectName(prefix + "Play");
    play->setAutoDefault(false);
    position = new QSlider(Qt::Horizontal, this);
    position->setObjectName(prefix + "Position");
    position->setAccessibleName("Preview frame");
    positionText = new QLabel(this);
    positionText->setProperty("role","muted");
    positionText->setMinimumWidth(positionText->fontMetrics().horizontalAdvance("360 / 360  ·  30 fps") + 6);
    positionText->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    transport->addWidget(play);
    transport->addWidget(position, 1);
    transport->addWidget(positionText);
    body->addLayout(transport);
    debounce.setSingleShot(true);
    loop.setTimerType(Qt::PreciseTimer);
    connect(&debounce, &QTimer::timeout, this, &RenderLoop::prepare);
    connect(&loop, &QTimer::timeout, this, [this] {
        if (frames > 1) position->setValue((position->value() + 1) % frames);
    });
    connect(play, &QPushButton::clicked, this, [this] { startLoop(!autoPlay); });
    connect(position, &QSlider::sliderPressed, this, [this] { startLoop(false); });
    connect(position, &QSlider::valueChanged, this, &RenderLoop::showFrame);

    connect(&renderer, &VideoExport::progressChanged, this, [this](int percent) {
        if (active == version) picture->setText(QString("Rendering preview · %1%").arg(percent));
    });
    connect(&renderer, &VideoExport::finished, this, [this](bool ok, const QString& output) {
        if (active != version) return;
        if (!ok) { fail(output); return; }
        decoder.start(VideoExport::ffmpegExecutable(), {"-hide_banner", "-v", "error", "-nostdin",
            "-i", output, "-an", "-frames:v", QString::number(frameLimit), "-pix_fmt", "rgb24",
            "-f", "rawvideo", "pipe:1"});
    });
    connect(&decoder, &QProcess::errorOccurred, this, [this](QProcess::ProcessError code) {
        if (active == version && code == QProcess::FailedToStart) fail("FFmpeg could not decode this preview.");
    });
    connect(&decoder, &QProcess::finished, this, [this](int code, QProcess::ExitStatus result) {
        auto decoded = decoder.readAllStandardOutput();
        if (active != version) return;
        const auto size = settings.width * settings.height * 3;
        if (code || result != QProcess::NormalExit || decoded.isEmpty() || decoded.size() % size) {
            fail("Could not read the preview frames.");
            return;
        }
        pixels = std::move(decoded);
        frames = int(pixels.size() / size);
        position->setRange(0, frames - 1);
        position->setValue(qMin(resumeFrame, frames - 1));
        showFrame(position->value());
        position->setEnabled(frames > 1);
        play->setEnabled(frames > 1);
        startLoop(autoPlay);
    });
    reset("Select a clip.");
}

RenderLoop::~RenderLoop()
{
    renderer.disconnect(this);
    decoder.disconnect(this);
    if (decoder.state() != QProcess::NotRunning) {
        decoder.kill();
        decoder.waitForFinished(2000);
    }
}

void RenderLoop::startLoop(bool requested)
{
    autoPlay = requested;
    if (autoPlay && frames > 1) loop.start(qRound(1000. / settings.fps));
    else loop.stop();
    play->setText(frames == 1 ? "Still" : autoPlay ? "Pause" : "Play");
}

void RenderLoop::fail(const QString& detail)
{
    picture->setText("Preview unavailable\n" + detail.left(330));
    picture->setToolTip(detail.left(1000));
}

void RenderLoop::reset(const QString& explanation)
{
    ++version;
    loop.stop();
    debounce.stop();
    if (renderer.isRunning()) renderer.cancel();
    if (decoder.state() != QProcess::NotRunning) decoder.kill();
    if (frames) resumeFrame = autoPlay ? 0 : position->value();
    frames = 0;
    input.clear();
    pixels.clear();
    play->setEnabled(false);
    position->setEnabled(false);
    positionText->clear();
    picture->setToolTip({});
    picture->setText(explanation);
}

void RenderLoop::request(QList<EditClip> clips, const ProjectCanvas& canvas, qint64 start, qint64 length,
                         Timing timing)
{
    reset("Preparing preview…");
    if (clips.isEmpty() || start < 0 || length <= 0 || length > 11000
        || start > std::numeric_limits<qint64>::max() - length) {
        fail("Choose a valid preview range up to 11 seconds.");
        return;
    }
    for (auto& clip : clips) clip.volume = 0;
    input = std::move(clips);
    const int fps = qBound(1, canvas.fps, 30);
    frameLimit = int(std::ceil(length * fps / 1000.)) + 1;
    // Limit the decoded loop to 64 MiB even on a long, square transition.
    const int longest = qMax(1, qMax(canvas.width, canvas.height));
    const double factor = qMin(480. / longest, std::sqrt((64. * 1024 * 1024) /
        (frameLimit * 3. * qMax(16, canvas.width) * qMax(16, canvas.height))));
    const auto size = [factor](int px) { return qBound(16, qRound(factor * px / 2) * 2, 480); };
    settings = {size(canvas.width), size(canvas.height), fps, 16, false};
    settings.canvas = canvas;
    settings.preview = true;
    if (timing == Timing::TimelineRange)
        settings.setTimelineRange(start, start + length);
    else {
        settings.rangeStartMs = start;
        settings.rangeDurationMs = length;
    }
    debounce.start(220);
}

void RenderLoop::focusWhilePaused(qint64 timelineMs)
{
    if (autoPlay || input.isEmpty()) return;
    // Match VideoExport's absolute rounding at the loop's actual FPS.
    // If a replacement loop is pending, decode will apply this position.
    const EditFrameGrid grid{settings.fps};
    const auto offset = grid.index(timelineMs) - grid.index(settings.rangeStartMs);
    resumeFrame = int(qBound(qint64(0), offset, qint64(frameLimit - 1)));
    if (frames > 0) position->setValue(qMin(resumeFrame, frames - 1));
}

void RenderLoop::prepare()
{
    if (renderer.isRunning() || decoder.state() != QProcess::NotRunning) { debounce.start(80); return; }
    if (!scratch.isValid()) { fail("Cannot create the temporary preview folder."); return; }
    active = version;
    renderer.start(input, scratch.filePath("preview.mp4"), settings);
}

void RenderLoop::showFrame(int index)
{
    if (index < 0 || index >= frames) return;
    const auto stride = settings.width * 3;
    const auto* bytes = reinterpret_cast<const uchar*>(pixels.constData()) + index * stride * settings.height;
    const QImage frame(bytes, settings.width, settings.height, stride, QImage::Format_RGB888);
    const auto bounds = picture->contentsRect().size() - QSize(6, 6);
    if (!bounds.isEmpty())
        picture->setPixmap(QPixmap::fromImage(frame.scaled(bounds, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    positionText->setText(QString("%1 / %2  ·  %3 fps").arg(index + 1).arg(frames).arg(settings.fps));
}

void RenderLoop::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    showFrame(position->value());
}

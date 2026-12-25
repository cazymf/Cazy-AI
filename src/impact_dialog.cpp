#include "impact_dialog.h"
#include "impact_fx.h"
#include "storage_paths.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {
QString previewDirectory()
{
    const auto base = cazyTempDirectory();
    return QDir(base.isEmpty() ? QDir::tempPath() : base).filePath("CazyImpact-XXXXXX");
}
}

ImpactDialog::ImpactDialog(const EditClip& clip, const ProjectCanvas& format, qint64 localMs, QWidget* parent)
    : QDialog(parent), original(clip), edited(clip), canvas(format), scratch(previewDirectory()),
      at(localMs >= 0 && localMs < clip.durationMs() ? localMs : clip.durationMs() / 2)
{
    setWindowTitle("Impact designer");
    resize(620, 640);
    auto* body = new QVBoxLayout(this);
    auto* header = new QHBoxLayout;
    styles = new QComboBox(this);
    styles->setObjectName("impactStyle");
    for (const auto& style : impactStyles()) styles->addItem(style.name, style.id);
    header->addWidget(styles, 1);
    before = new QPushButton("Show original", this);
    before->setCheckable(true);
    before->setAutoDefault(false);
    before->setObjectName("impactCompare");
    header->addWidget(before);
    body->addLayout(header);
    description = new QLabel(this);
    description->setWordWrap(true);
    body->addWidget(description);
    image = new QLabel(this);
    image->setObjectName("impactMonitor");
    image->setStyleSheet("background:#090e16;color:#bac6db;border:1px solid #263649;border-radius:6px");
    image->setMinimumSize(280, 174);
    image->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    image->setAlignment(Qt::AlignCenter);
    image->setWordWrap(true);
    image->setTextFormat(Qt::PlainText);
    body->addWidget(image, 1);
    auto* transport = new QHBoxLayout;
    playing = new QPushButton("Pause", this);
    playing->setObjectName("impactPlay");
    playing->setAutoDefault(false);
    position = new QSlider(Qt::Horizontal, this);
    position->setObjectName("impactPosition");
    position->setAccessibleName("Preview frame");
    caption = new QLabel(this);
    caption->setMinimumWidth(caption->fontMetrics().horizontalAdvance("140 / 140  ·  30 fps") + 6);
    transport->addWidget(playing);
    transport->addWidget(position, 1);
    transport->addWidget(caption);
    body->addLayout(transport);
    auto* fields = new QFormLayout;
    auto* amount = new QHBoxLayout;
    auto* slider = new QSlider(Qt::Horizontal, this);
    slider->setRange(1, 200);
    slider->setValue(100);
    slider->setAccessibleName("Impact strength");
    strength = new QSpinBox(this);
    strength->setObjectName("impactStrength");
    strength->setRange(1, 200);
    strength->setValue(100);
    strength->setSuffix("%");
    amount->addWidget(slider, 1);
    amount->addWidget(strength);
    fields->addRow("Strength", amount);
    length = new QSpinBox(this);
    length->setObjectName("impactDuration");
    length->setRange(120, 3000);
    length->setSingleStep(30);
    length->setSuffix(" ms");
    length->setKeyboardTracking(false);
    auto* options = new QHBoxLayout;
    options->addWidget(length);
    flash = new QCheckBox("Light hit", this);
    flash->setChecked(true);
    flash->setObjectName("impactFlash");
    options->addWidget(flash);
    options->addStretch();
    fields->addRow("Duration", options);
    body->addLayout(fields);
    message = new QLabel(this);
    message->setObjectName("impactStatus");
    message->setWordWrap(true);
    message->setTextFormat(Qt::PlainText);
    body->addWidget(message);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, this);
    apply = buttons->button(QDialogButtonBox::Apply);
    apply->setText("Add impact");
    apply->setObjectName("applyImpact");
    body->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(apply, &QPushButton::clicked, this, &QDialog::accept);
    debounce.setSingleShot(true);
    debounce.setInterval(230);
    connect(&debounce, &QTimer::timeout, this, &ImpactDialog::prepare);
    connect(&loop, &QTimer::timeout, this, [this] {
        if (frameCount > 1) position->setValue((position->value() + 1) % frameCount);
    });
    connect(playing, &QPushButton::clicked, this, [this] {
        if (loop.isActive()) loop.stop();
        else loop.start(qRound(1000. / fps));
        playing->setText(loop.isActive() ? "Pause" : "Play");
    });
    connect(position, &QSlider::sliderPressed, this, [this] {
        loop.stop();
        playing->setText("Play");
    });
    connect(position, &QSlider::valueChanged, this, &ImpactDialog::showFrame);
    connect(&reader, &QProcess::finished, this, [this](int code, QProcess::ExitStatus result) {
        if (active != revision) { reader.readAllStandardOutput(); return; }
        if (code || result != QProcess::NormalExit) {
            fail("Could not read the impact preview.");
            return;
        }
        pixels = reader.readAllStandardOutput();
        updateReady();
    });
    connect(&reader, &QProcess::errorOccurred, this, [this](QProcess::ProcessError code) {
        if (active == revision && code == QProcess::FailedToStart) fail("FFmpeg was not available to decode the preview.");
    });
    connect(&renderer, &VideoExport::finished, this, [this](bool ok, const QString& output) {
        if (active != revision) return;
        if (ok) decode(output);
        else fail(output);
    });
    connect(&renderer, &VideoExport::progressChanged, this, [this](int pct) {
        if (active == revision) image->setText(QString("Rendering clip preview · %1%").arg(pct));
    });
    connect(slider, &QSlider::valueChanged, strength, &QSpinBox::setValue);
    connect(strength, &QSpinBox::valueChanged, slider, &QSlider::setValue);
    connect(strength, &QSpinBox::valueChanged, this, &ImpactDialog::updateControls);
    connect(length, &QSpinBox::valueChanged, this, &ImpactDialog::updateControls);
    connect(flash, &QCheckBox::toggled, this, &ImpactDialog::updateControls);
    connect(before, &QPushButton::toggled, this, &ImpactDialog::updateControls);
    auto selectStyle = [this] {
        const auto& style = impactStyles().at(styles->currentIndex());
        const QSignalBlocker block(length);
        length->setValue(style.durationMs);
        description->setText(style.description);
        flash->setVisible(style.id != "impact.recoil" && style.id != "impact.dream");
        updateControls();
    };
    connect(styles, &QComboBox::currentIndexChanged, this, selectStyle);
    selectStyle();
}

ImpactDialog::~ImpactDialog()
{
    renderer.disconnect(this);
    reader.disconnect(this);
    if (reader.state() != QProcess::NotRunning) {
        reader.kill();
        reader.waitForFinished(2000);
    }
}

qint64 ImpactDialog::localPeak() const { return at; }

void ImpactDialog::updateControls()
{
    ++revision;
    debounce.stop();
    loop.stop();
    playing->setEnabled(false);
    position->setEnabled(false);
    if (renderer.isRunning()) renderer.cancel();
    if (reader.state() != QProcess::NotRunning) reader.kill();
    edited = original;
    QString error;
    const auto id = styles->currentData().toString();
    const bool valid = applyImpact(edited, id, at, length->value(), strength->value(), flash->isChecked(), error);
    apply->setEnabled(valid && !before->isChecked());
    before->setText(before->isChecked() ? "Show effect" : "Show original");
    caption->clear();
    image->setText("Preparing clip preview…");
    if (!valid) { fail(error); return; }
    message->setText(QString("Peak at %1 s on the timeline. Silent clip preview. %2 editable layers will be added.")
        .arg((at + original.timelineStartMs) / 1000., 0, 'f', 3)
        .arg(edited.creativeEffects.size() - original.creativeEffects.size()));
    debounce.start();
}

void ImpactDialog::prepare()
{
    if (renderer.isRunning() || reader.state() != QProcess::NotRunning) { debounce.start(120); return; }
    if (!scratch.isValid()) { fail("No preview scratch folder is available."); return; }
    active = revision;
    auto clip = before->isChecked() ? original : edited;
    clip.volume = 0;
    clip.track = 0;
    clip.timelineStartMs = 0;
    clip.transitionStyle.clear();
    clip.transitionMs = clip.transitionOffsetMs = 0;
    const int longest = qMax(1, qMax(canvas.width, canvas.height));
    const auto dimension = [longest](int px) { return qBound(16, qRound(240. * px / longest) * 2, 480); };
    resolution = QSize(dimension(canvas.width), dimension(canvas.height));
    fps = qBound(1, canvas.fps, 30);
    ExportSettings settings{resolution.width(), resolution.height(), fps, 16, false};
    settings.canvas = canvas;
    settings.preview = true;
    const auto lead = qMax(330, qRound(.42 * length->value()));
    settings.rangeStartMs = qMax<qint64>(0, at - lead);
    settings.rangeDurationMs = qMin<qint64>(clip.durationMs() - settings.rangeStartMs,
        at - settings.rangeStartMs + length->value() + 200);
    renderer.start({clip}, scratch.filePath("impact.mp4"), settings);
}

void ImpactDialog::decode(const QString& file)
{
    if (reader.isOpen()) reader.readAllStandardOutput();
    reader.start(VideoExport::ffmpegExecutable(), {"-hide_banner", "-v", "error", "-nostdin",
        "-i", file, "-an", "-frames:v", "140", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"});
}

void ImpactDialog::updateReady()
{
    const auto frameSize = resolution.width() * resolution.height() * 3;
    frameCount = int(pixels.size() / frameSize);
    if (frameCount < 1 || pixels.size() % frameSize) { fail("The preview has no complete frames."); return; }
    position->setRange(0, frameCount - 1);
    position->setValue(0);
    showFrame(0);
    position->setEnabled(frameCount > 1);
    playing->setEnabled(frameCount > 1);
    playing->setText(frameCount > 1 ? "Pause" : "Still");
    if (frameCount > 1) loop.start(qRound(1000. / fps));
}

void ImpactDialog::showFrame(int index)
{
    if (index < 0 || index >= frameCount) return;
    const auto stride = resolution.width() * 3;
    const auto* bytes = reinterpret_cast<const uchar*>(pixels.constData()) + index * stride * resolution.height();
    const QImage frame(bytes, resolution.width(), resolution.height(), stride, QImage::Format_RGB888);
    image->setPixmap(QPixmap::fromImage(frame.scaled(image->size() - QSize(6, 6), Qt::KeepAspectRatio,
        Qt::SmoothTransformation)));
    caption->setText(QString("%1 / %2  ·  %3 fps").arg(index + 1).arg(frameCount).arg(fps));
}

void ImpactDialog::fail(const QString& text)
{
    image->setText("Preview unavailable");
    message->setText(text.left(600));
}

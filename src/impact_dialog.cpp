#include "impact_dialog.h"
#include "impact_fx.h"
#include "render_loop.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

ImpactDialog::ImpactDialog(const EditClip& clip, const ProjectCanvas& format, qint64 localMs, QWidget* parent)
    : QDialog(parent), original(clip), edited(clip), canvas(format),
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
    preview = new RenderLoop("impact", this);
    body->addWidget(preview, 1);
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

qint64 ImpactDialog::localPeak() const { return at; }

void ImpactDialog::updateControls()
{
    edited = original;
    QString error;
    const auto id = styles->currentData().toString();
    const bool valid = applyImpact(edited, id, at, length->value(), strength->value(), flash->isChecked(), error);
    apply->setEnabled(valid && !before->isChecked());
    before->setText(before->isChecked() ? "Show effect" : "Show original");
    if (!valid) { preview->reset("Preview unavailable"); message->setText(error); return; }
    message->setText(QString("Peak at %1 s on the timeline. Silent clip preview. %2 editable layers will be added.")
        .arg((at + original.timelineStartMs) / 1000., 0, 'f', 3)
        .arg(edited.creativeEffects.size() - original.creativeEffects.size()));
    auto clip = before->isChecked() ? original : edited;
    clip.volume = 0;
    clip.track = 0;
    clip.timelineStartMs = 0;
    clip.transitionStyle.clear();
    clip.transitionMs = clip.transitionOffsetMs = 0;
    const auto lead = qMax(330, qRound(.42 * length->value()));
    const auto start = qMax<qint64>(0, at - lead);
    preview->request({clip}, canvas, start,
        qMin<qint64>(clip.durationMs() - start, at - start + length->value() + 200));
}

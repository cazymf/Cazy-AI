#include "title_editor.h"

#include "creative_tools.h"
#include "edit_commands.h"
#include "editor_number_field.h"
#include "editor_viewport.h"
#include "render_loop.h"
#include "video_export.h"

#include <QCheckBox>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>

namespace {
bool validTitleColor(const QString& color)
{
    static const QRegularExpression hex("^#[0-9a-fA-F]{6}$");
    return hex.match(color).hasMatch();
}

double fadeOpacity(const EditClip& clip, double ms)
{
    const auto in = clip.videoInFade.withDefault(clip.fadeInMs);
    const auto out = clip.videoOutFade.withDefault(clip.fadeOutMs);
    const auto alpha = [](const ClipFade& fade, double remaining) {
        return fade.active() ? qBound(0., (remaining + fade.offsetMs) / double(fade.spanMs), 1.) : 1.;
    };
    return alpha(in, ms) * alpha(out, clip.durationMs() - ms);
}

// Use the same normalized matte coordinates as the clip compositor. Apply
// coverage after cropping. The temporary image never exceeds the raster.
void applyMask(QImage& image, const EditClip& clip)
{
    if (clip.mask == MaskShape::None || image.isNull()) return;
    const auto dx = 2. / qMax(1, image.width() - 1);
    const auto dy = 2. / qMax(1, image.height() - 1);
    for (int y = 0; y < image.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
        const double v = qAbs(dy * y - 1) / clip.maskHeight;
        for (int x = 0; x < image.width(); ++x) {
            const double u = qAbs(dx * x - 1) / clip.maskWidth;
            const auto distance = clip.mask == MaskShape::Rectangle ? qMax(u, v) : std::hypot(u, v);
            if (distance > 1) row[x] = 0;
            else if (clip.maskFeather > 0 && distance > 1 - clip.maskFeather) {
                const double weight = (1 - distance) / clip.maskFeather;
                const auto pixel = row[x];
                row[x] = qRgba(qRound(qRed(pixel) * weight), qRound(qGreen(pixel) * weight),
                    qRound(qBlue(pixel) * weight), qRound(qAlpha(pixel) * weight));
            }
        }
    }
}
}

class TitleStage final : public QWidget {
public:
    explicit TitleStage(ProjectCanvas canvas) : frame(canvas.width, canvas.height), fps(qMax(1, canvas.fps))
    {
        setObjectName("titleStage");
        setAccessibleName("Title placement and animation preview");
        setToolTip("Drag to move the title. Use Placement for precise coordinates.");
        setCursor(Qt::SizeAllCursor);
        setMinimumSize(215, 130);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        QPixmap tile(24, 24);
        tile.fill(QColor("#252B33"));
        QPainter p(&tile);
        p.fillRect(0, 0, 12, 12, QColor("#303740"));
        p.fillRect(12, 12, 12, 12, QColor("#303740"));
        p.end();
        checker = QBrush(tile);
        settle.setSingleShot(true);
        settle.setInterval(45);
        connect(&settle, &QTimer::timeout, this, [this] { refine(); });
        connect(&detail, &QFutureWatcher<QImage>::finished, this, [this] {
            drawing = false;
            if (requested == revision) {
                const auto image = detail.result();
                draft = false;
                if (!image.isNull()) {
                    raw = image;
                    scaled = {};
                    update();
                }
            } else if (!settle.isActive()) {
                refine();
            }
        });
    }
    std::function<void(QPointF)> moved;
    std::function<void()> pressed;
    bool showGrid = true, showGuides = true;

    void setPlaying(bool on)
    {
        playing = on;
        if (!playing && draft) settle.start();
    }

    void showClip(const EditClip& next, qint64 localMs)
    {
        // Resolve the same timeline sample as an exported excerpt. Rounding
        // only the local time is one frame off for some trimmed titles.
        const auto index = [this](qint64 ms) { return qRound64(ms * (fps / 1000.)); };
        const auto first = index(next.timelineStartMs);
        const auto lastFrame = qMax(first, index(next.timelineEndMs()) - 1);
        const auto current = qBound(first, index(next.timelineStartMs + localMs), lastFrame);
        const auto time = (current - first) * 1000. / fps;
        // Moving and scaling a title does not require laying its glyphs out
        // again. Outside the active reveal, cache one static native raster.
        const double sample = next.revealTimeMs(time, fps) < next.revealDurationMs() ? time : next.titleStyle.revealMs;
        if (next.title != clip.title || next.titleSize != clip.titleSize || next.titleColor != clip.titleColor
            || next.titleStyle != clip.titleStyle || next.revealBaseMs != clip.revealBaseMs
            || next.revealAdvanceMs != clip.revealAdvanceMs || next.timelineStartMs != clip.timelineStartMs
            || sample != rasterMs) {
            raw = {};
            scaled = {};
            ++revision;
            draft = false;
            settle.stop();
            rasterMs = sample;
        }
        clip = next;
        pose = transformAt(clip, qRound64(time));
        pose.opacity *= fadeOpacity(clip, time);
        update();
    }

    QRectF canvasRect() const
    {
        const auto size = QSizeF(frame).scaled(QSizeF(width() - 12, height() - 12), Qt::KeepAspectRatio);
        return {(width() - size.width()) / 2, (height() - size.height()) / 2, size.width(), size.height()};
    }

private:
    QSize frame;
    int fps;
    QImage raw, scaled;
    QBrush checker;
    EditClip clip;
    ClipTransform pose;
    QPointF last;
    bool dragging = false;
    double rasterMs = -1;

    QTimer settle;
    QFutureWatcher<QImage> detail;
    quint64 revision = 0, requested = 0;
    bool draft = false, drawing = false, playing = false;

    static QImage draw(const EditClip& item, QSize frame, double sample, int fps)
    {
        // Keep project-resolution wrapping and tracking up through 1440p.
        const double down = qMin(1., std::sqrt(4194304. / (double(frame.width()) * frame.height())));
        const QSize size(qMax(2, qRound(frame.width() * down)), qMax(2, qRound(frame.height() * down)));
        auto image = titleRasterPreview(item, size.width(), size.height(), sample, fps);
        if (image.isNull()) return {};
        const auto left = qRound(size.width() * item.cropLeft), top = qRound(size.height() * item.cropTop);
        const auto w = qMax(2, qRound(size.width() * (1 - item.cropLeft - item.cropRight)));
        const auto h = qMax(2, qRound(size.height() * (1 - item.cropTop - item.cropBottom)));
        if (w != size.width() || h != size.height())
            return image.copy(QRect(left, top, w, h).intersected(image.rect()));
        return image;
    }

    void rasterize()
    {
        // Draw the current sample immediately at the same glyph positions.
        // Only the expensive soft edges wait until the playhead settles.
        auto item = clip;
        auto& s = item.titleStyle;
        if (s.glowRadius > 0 || (s.shadowAlpha > 0 && s.shadowFeather > 0)) {
            s.glowRadius = s.shadowFeather = 0;
            // Keep the styled glyph layout when only the glow was enabled.
            if (s.gradientEnd.isEmpty()) s.gradientEnd = item.titleColor;
            draft = true;
            settle.start();
        }
        raw = draw(item, frame, rasterMs, fps);
    }

    void refine()
    {
        if (!draft || drawing) return;
        // Avoid alternating soft/sharp edges inside one held low-FPS sample.
        // Static titles can still resolve once and retain the full raster.
        if (playing && clip.revealTimeMs(rasterMs, fps) < clip.revealDurationMs()) return;
        requested = revision;
        drawing = true;
        detail.setFuture(QtConcurrent::run(&TitleStage::draw, clip, frame, rasterMs, fps));
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().base());
        const auto area = canvasRect();
        p.setClipRect(area);
        p.fillRect(area, showGrid ? checker : QBrush(Qt::black));
        if (raw.isNull()) rasterize();
        if (!raw.isNull() && pose.opacity > 0) {
            const auto size = QSizeF(raw.size()).scaled(area.size(), Qt::KeepAspectRatio) * pose.scale;
            auto physical = (size * devicePixelRatioF()).toSize().expandedTo({1, 1});
            physical = physical.boundedTo(raw.size());
            if (scaled.size() != physical) {
                scaled = raw.scaled(physical, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                applyMask(scaled, clip);
            }
            p.save();
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.translate(area.center() + QPointF(area.width() * pose.x, area.height() * pose.y));
            p.rotate(pose.rotation);
            p.setOpacity(pose.opacity);
            p.drawImage(QRectF(-size.width() / 2, -size.height() / 2, size.width(), size.height()), scaled);
            p.restore();
        }
        if (showGuides) {
            p.setPen(QPen(QColor(245, 248, 252, 105), 1, Qt::DashLine));
            p.drawRect(area.adjusted(area.width() * .05, area.height() * .05, -area.width() * .05, -area.height() * .05));
        }
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton || !canvasRect().contains(e->position())) return;
        pressed();
        dragging = true;
        last = e->position();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!dragging || !e->buttons().testFlag(Qt::LeftButton)) return;
        const auto delta = e->position() - last;
        const auto area = canvasRect();
        last = e->position();
        moved({delta.x() / area.width(), delta.y() / area.height()});
    }
    void mouseReleaseEvent(QMouseEvent*) override { dragging = false; }
};

TitleEditorDialog::TitleEditorDialog(const EditProject& project, int index, qint64 playheadMs, QWidget* parent)
    : QDialog(parent), resultProject(project), draft(project.clips.at(index)), target(index),
      cursorMs(qBound<qint64>(0, playheadMs - draft.timelineStartMs, qMax<qint64>(0, draft.durationMs() - 1)))
{
    setObjectName("titleEditor");
    setWindowTitle("Title generator");
    if (parent && parent->testAttribute(Qt::WA_DontShowOnScreen)) setAttribute(Qt::WA_DontShowOnScreen);
    setSizeGripEnabled(true);
    EditorViewport::fit(this, {1010, 618});
    auto* body = new QVBoxLayout(this);
    auto* columns = new QHBoxLayout;
    body->addLayout(columns, 1);
    auto* left = new QVBoxLayout;
    auto* right = new QVBoxLayout;
    columns->addLayout(left, 6);
    columns->addLayout(right, 4);
    columns->setSpacing(16);

    const auto button = [](const QString& text, const char* id) {
        auto* b = new QPushButton(text);
        b->setObjectName(id);
        b->setAutoDefault(false);
        return b;
    };
    auto* header = new QHBoxLayout;
    auto* previewName = new QLabel(QString("Title  ·  %1 s").arg(draft.durationMs() / 1000., 0, 'f', 3));
    previewName->setToolTip(QString("Project timeline at %1 fps").arg(project.canvas.fps));
    previewName->setProperty("role", "section");
    header->addWidget(previewName, 1);
    auto* grid = new QCheckBox("Grid");
    grid->setObjectName("titleGrid");
    grid->setToolTip("Show transparent areas over a grid instead of black. Preview only.");
    grid->setChecked(draft.titleStyle.backgroundAlpha < 255);
    header->addWidget(grid);
    auto* guides = new QCheckBox("Guides");
    guides->setObjectName("titleGuides");
    guides->setToolTip("Show a 5% margin in the preview.");
    guides->setChecked(true);
    header->addWidget(guides);
    checkRender = button("Check render", "titleCheckRender");
    checkRender->setCheckable(true);
    checkRender->setToolTip("Render a silent loop around this time with the clip effects, mask and motion blur.");
    header->addWidget(checkRender);
    left->addLayout(header);
    views = new QStackedWidget;
    stage = new TitleStage(project.canvas);
    stage->showGrid = grid->isChecked();
    connect(grid, &QCheckBox::toggled, this, [this](bool checked) {
        stage->showGrid = checked;
        stage->update();
    });
    connect(guides, &QCheckBox::toggled, this, [this](bool checked) {
        stage->showGuides = checked;
        stage->update();
    });
    views->addWidget(stage);
    rendered = new RenderLoop("title");
    views->addWidget(rendered);
    left->addWidget(views, 1);

    auto* controls = new QWidget;
    auto* transport = new QHBoxLayout(controls);
    transport->setContentsMargins(0, 0, 0, 0);
    play = button("Play", "titleStagePlay");
    play->setCheckable(true);
    transport->addWidget(play);
    ruler = new QSlider(Qt::Horizontal);
    ruler->setObjectName("titleTimeline");
    ruler->setAccessibleName("Time in the title");
    ruler->setRange(0, int(draft.durationMs() - 1));
    ruler->setSingleStep(qMax(1, qRound(1000. / project.canvas.fps)));
    ruler->setPageStep(qMax(1, ruler->maximum() / 10));
    transport->addWidget(ruler, 1);
    seconds = new EditorNumberField<QDoubleSpinBox>;
    seconds->setObjectName("titleSeconds");
    seconds->setAccessibleName("Time in seconds");
    seconds->setDecimals(3);
    seconds->setRange(0, ruler->maximum() / 1000.);
    seconds->setSingleStep(ruler->singleStep() / 1000.);
    seconds->setSuffix(" s");
    seconds->setKeyboardTracking(false);
    transport->addWidget(seconds);
    left->addWidget(controls);
    auto* hint = new QLabel;
    hint->setProperty("role", "muted");
    hint->setWordWrap(true);
    const auto setHint = [hint](bool checking) {
        hint->setText(checking ? "Silent title layer on black. Return to placement to move the title."
            : "Drag to position the title. Use Check render for clip filters and motion blur.");
    };
    setHint(false);
    left->addWidget(hint);

    auto* tabs = new QTabWidget;
    tabs->setObjectName("titlePages");
    tabs->setMinimumWidth(350);
    right->addWidget(tabs, 1);
    const auto page = [tabs, compact = height() < 550](const QString& name) {
        auto* scroll = new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        auto* widget = new QWidget;
        auto* form = new QFormLayout(widget);
        if (compact) {
            form->setContentsMargins(8, 6, 8, 6);
            form->setVerticalSpacing(4);
        }
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        scroll->setWidget(widget);
        tabs->addTab(scroll, name);
        return form;
    };
    auto* edit = page("Edit");
    auto* placementForm = page("Placement");
    auto* props = page("Style");
    auto* effects = page("Effects");
    // Bind the fields in both directions. Reset reloads the controls from an
    // exact default draft without rendering intermediate, partially reset styles.
    QList<std::function<void()>> reload;
    const auto number = [&reload](auto* field, auto& state) {
        reload.append([field, value = &state] {
            const QSignalBlocker block(field);
            field->setValue(*value);
        });
    };
    const auto integer = [this, &number](QFormLayout* form, const QString& name, int& state, int lo, int hi) {
        auto* field = new EditorNumberField<QSpinBox>;
        field->setKeyboardTracking(false);
        field->setRange(lo, hi);
        field->setValue(state);
        form->addRow(name, field);
        connect(field, &QSpinBox::valueChanged, this, [this, out = &state](int value) { *out = value; refresh(); });
        number(field, state);
        return field;
    };
    const auto decimal = [this, &number](QFormLayout* form, const QString& name, double& state, double lo, double hi) {
        auto* field = new EditorNumberField<QDoubleSpinBox>;
        field->setKeyboardTracking(false);
        field->setDecimals(3);
        field->setRange(lo, hi);
        field->setSingleStep(.05);
        field->setValue(state);
        form->addRow(name, field);
        connect(field, &QDoubleSpinBox::valueChanged, this, [this, out = &state](double value) { *out = value; refresh(); });
        number(field, state);
    };
    const auto color = [this, button, &reload](QFormLayout* form, const QString& name, QString& state, bool optional = false) {
        auto* row = new QHBoxLayout;
        auto* field = new QLineEdit(state);
        field->setAccessibleName(name);
        field->setMaxLength(7);
        field->setPlaceholderText(optional ? "Optional #RRGGBB" : "#RRGGBB");
        field->setMinimumWidth(74);
        row->addWidget(field, 1);
        reload.append([field, value = &state] {
            const QSignalBlocker block(field);
            field->setText(*value);
        });
        auto* pick = button("Pick…", "pickTitleColor");
        pick->setAccessibleName("Pick " + name);
        row->addWidget(pick);
        connect(field, &QLineEdit::textChanged, this, [this, out = &state](const QString& text) {
            *out = text.trimmed();
            refresh();
        });
        connect(pick, &QPushButton::clicked, this, [this, field] {
            auto picked = QColorDialog::getColor(validTitleColor(field->text()) ? QColor(field->text()) : Qt::white, this);
            if (picked.isValid()) field->setText(picked.name());
        });
        form->addRow(name, row);
    };

    auto& style = draft.titleStyle;
    auto* text = new QPlainTextEdit(draft.title);
    text->setObjectName("generatorText");
    text->setAccessibleName("Title text");
    text->setTabChangesFocus(true);
    text->setMinimumHeight(76);
    edit->addRow(text);
    auto* font = new QFontComboBox;
    font->setObjectName("titleFont");
    font->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    font->setMinimumContentsLength(9);
    if (!style.family.isEmpty()) font->setCurrentFont(QFont(style.family));
    edit->addRow("Font", font);
    auto* unavailable = new QLabel;
    unavailable->setTextFormat(Qt::PlainText);
    unavailable->setProperty("role", "muted");
    unavailable->setWordWrap(true);
    const bool missing = !style.family.isEmpty() && !QFontDatabase::families().contains(style.family, Qt::CaseInsensitive);
    unavailable->setText(QString("Missing font “%1”. The stored name stays unchanged until you choose another.").arg(style.family));
    edit->addRow(unavailable);
    unavailable->setVisible(missing);
    integer(edit, "Size (1080p px)", draft.titleSize, 8, 300)->setObjectName("titleSize");
    auto* face = new QHBoxLayout;
    auto* bold = new QCheckBox("Semibold");
    bold->setChecked(style.bold);
    face->addWidget(bold);
    auto* italic = new QCheckBox("Italic");
    italic->setChecked(style.italic);
    face->addWidget(italic);
    edit->addRow("Face", face);
    auto* alignment = new QComboBox;
    alignment->addItems({"Left", "Center", "Right"});
    alignment->setCurrentIndex(style.alignment);
    edit->addRow("Alignment", alignment);
    auto* reveal = integer(edit, "Reveal (ms)", style.revealMs, 0, 1200);
    reveal->setObjectName("titleRevealMs");
    reveal->setToolTip("Change the duration to start a fresh reveal at this clip’s first frame.");
    if (draft.revealBaseMs) {
        auto* restart = new QPushButton("Restart reveal on this clip");
        restart->setObjectName("titleRestartReveal");
        edit->addRow("", restart);
        connect(restart, &QPushButton::clicked, this, [this, restart] {
            draft.restartReveal();
            restart->setEnabled(false);
            refresh();
        });
        connect(reveal, &QSpinBox::valueChanged, this, [this, restart] {
            draft.restartReveal();
            restart->setEnabled(false);
            refresh();
        });
    }
    animation = new QComboBox;
    animation->setObjectName("titleAnimation");
    animation->addItem("Keep current");
    animation->addItem("Clear animation", "none");
    animation->addItem("Fade", "fade");
    animation->addItem("Pop", "pop");
    animation->addItem("Rise", "rise");
    edit->addRow("Transition", animation);

    positionLabel = new QLabel;
    positionLabel->setProperty("role", "muted");
    positionLabel->setWordWrap(true);
    placementForm->addRow(positionLabel);
    const auto axis = [this, placementForm](const QString& name, const char* id, double ClipTransform::* member,
                                            double lo, double hi, double step) {
        auto* field = new EditorNumberField<QDoubleSpinBox>;
        field->setObjectName(id);
        field->setKeyboardTracking(false);
        field->setDecimals(4);
        field->setRange(lo, hi);
        field->setSingleStep(step);
        placementForm->addRow(name, field);
        connect(field, &QDoubleSpinBox::valueChanged, this, [this, member](double v) {
            auto p = placement();
            p.*member = v;
            setPlacement(p);
        });
        return field;
    };
    x = axis("X (widths)", "titleX", &ClipTransform::x, -2, 2, .01);
    y = axis("Y (heights)", "titleY", &ClipTransform::y, -2, 2, .01);
    scale = axis("Scale", "titleScale", &ClipTransform::scale, .05, 4, .05);
    rotation = axis("Rotation (°)", "titleRotation", &ClipTransform::rotation, -360, 360, 1);
    opacity = axis("Opacity", "titleOpacity", &ClipTransform::opacity, 0, 1, .01);
    anchor = new QComboBox;
    anchor->setObjectName("titleAnchor");
    anchor->addItems({"Custom", "Center", "Top center", "Bottom center", "Left center", "Right center"});
    placementForm->addRow("Quick position", anchor);
    connect(anchor, &QComboBox::activated, this, [this](int choice) {
        if (choice == 0) return;
        auto p = placement();
        p.x = choice == 4 ? -.30 : choice == 5 ? .30 : 0;
        p.y = choice == 2 ? -.30 : choice == 3 ? .30 : 0;
        setPlacement(p);
    });

    color(props, "Text color", draft.titleColor);
    integer(props, "Text alpha", style.textAlpha, 0, 255);
    color(props, "Background", style.background);
    integer(props, "Background alpha", style.backgroundAlpha, 0, 255);
    integer(props, "Tracking (px)", style.letterSpacing, -8, 48);
    decimal(props, "Leading", style.leading, .5, 3);
    color(props, "Gradient end", style.gradientEnd, true);
    color(effects, "Outline", style.outlineColor);
    integer(effects, "Outline width", style.outlineWidth, 0, 24);
    color(effects, "Glow", style.glowColor);
    integer(effects, "Glow radius", style.glowRadius, 0, 48);
    color(effects, "Shadow", style.shadowColor);
    integer(effects, "Shadow alpha", style.shadowAlpha, 0, 255);
    integer(effects, "Shadow X (px)", style.shadowX, -100, 100);
    integer(effects, "Shadow Y (px)", style.shadowY, -100, 100);
    integer(effects, "Shadow feather", style.shadowFeather, 0, 48);
    decimal(effects, "Horizontal shear", style.shearX, -1, 1);

    const auto otherTitles = std::count_if(project.clips.cbegin(), project.clips.cend(),
        [this](const EditClip& clip) { return clip.track == draft.track && clip.isTitle(); }) - 1;
    wholeTrack = new QCheckBox(QString("Copy style to %1 other %2 on this track").arg(otherTitles)
                                  .arg(otherTitles == 1 ? "title" : "titles"));
    wholeTrack->setObjectName("titleApplyAppearance");
    wholeTrack->setToolTip("Copy typography, colors and styling. Each title keeps its text, reveal timing and motion.");
    if (otherTitles <= 0) wholeTrack->hide();
    right->addWidget(wholeTrack);
    replace = new QCheckBox;
    replace->setObjectName("titleReplaceMotion");
    right->addWidget(replace);
    auto* footer = new QHBoxLayout;
    message = new QLabel;
    message->setObjectName("titleStatus");
    message->setWordWrap(true);
    message->setTextFormat(Qt::PlainText);
    footer->addWidget(message, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* defaults = buttons->addButton(tr("Reset to defaults"), QDialogButtonBox::ResetRole);
    defaults->setObjectName("titleResetDefaults");
    defaults->setAutoDefault(false);
    defaults->setToolTip(tr("Reset this title's appearance and unanimated placement. "
                            "Keep its text, keyframes, duration and other titles."));
    apply = buttons->button(QDialogButtonBox::Ok);
    apply->setText("Apply title");
    apply->setProperty("primary", true);
    footer->addWidget(buttons);
    body->addLayout(footer);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(defaults, &QPushButton::clicked, this,
        [this, reload, font, unavailable, bold, italic, alignment, grid, guides] {
            play->setChecked(false);
            checkRender->setChecked(false);
            const QSignalBlocker lockAnimation(animation), lockReplace(replace);
            const QSignalBlocker lockBold(bold), lockItalic(italic), lockAlignment(alignment);
            const EditClip clean;
            draft.titleSize = clean.titleSize;
            draft.titleColor = clean.titleColor;
            draft.titleStyle = clean.titleStyle;
            draft.restartReveal();
            if (auto* restart = findChild<QPushButton*>("titleRestartReveal")) restart->setEnabled(false);
            if (draft.keyframes.isEmpty()) draft.transform = clean.transform;
            for (const auto& sync : reload) sync();
            font->setCurrentFont(QFont());
            unavailable->hide();
            bold->setChecked(draft.titleStyle.bold);
            italic->setChecked(draft.titleStyle.italic);
            alignment->setCurrentIndex(draft.titleStyle.alignment);
            grid->setChecked(draft.titleStyle.backgroundAlpha < 255);
            guides->setChecked(true);
            wholeTrack->setChecked(false);
            replace->setChecked(false);
            animation->setCurrentIndex(0);
            const auto position = usingPreset ? anchorMs : cursorMs;
            usingPreset = false;
            seek(position);
            if (!draft.keyframes.isEmpty() && message->text().isEmpty())
                message->setText(tr("Existing motion kept. Use Clear animation to remove it."));
        });
    connect(text, &QPlainTextEdit::textChanged, this, [this, text] {
        draft.title = text->toPlainText();
        refresh();
    });
    // A missing font displays a platform fallback. Only a user selection may
    // replace the persistent family name in the project.
    connect(font, &QComboBox::activated, this, [this, font, unavailable] {
        draft.titleStyle.family = font->currentFont().family();
        unavailable->hide();
        refresh();
    });
    connect(bold, &QCheckBox::toggled, this, [this](bool checked) { draft.titleStyle.bold = checked; refresh(); });
    connect(italic, &QCheckBox::toggled, this, [this](bool checked) { draft.titleStyle.italic = checked; refresh(); });
    connect(alignment, &QComboBox::currentIndexChanged, this, [this](int index) { draft.titleStyle.alignment = index; refresh(); });
    connect(replace, &QCheckBox::toggled, this, &TitleEditorDialog::refresh);

    connect(animation, &QComboBox::currentIndexChanged, this, [this](int choice) {
        play->setChecked(false);
        checkRender->setChecked(false);
        const QSignalBlocker block(replace);
        replace->setChecked(false);
        if (choice) {
            if (!usingPreset) {
                anchorMs = cursorMs;
                replacement = hasCustomTitleMotion(draft) ? transformAt(draft, cursorMs) : draft.transform;
            }
            usingPreset = true;
            seek(animation->currentData() == "none" ? anchorMs : 0);
        } else {
            usingPreset = false;
            seek(anchorMs);
        }
    });
    connect(checkRender, &QPushButton::toggled, this, [this, controls, grid, guides, setHint](bool on) {
        play->setChecked(false);
        grid->setVisible(!on);
        guides->setVisible(!on);
        checkRender->setText(on ? "Back to placement" : "Check render");
        controls->setVisible(!on);
        setHint(on);
        views->setCurrentWidget(on ? static_cast<QWidget*>(rendered) : stage);
        if (!on) rendered->reset({});
        refresh();
    });
    connect(ruler, &QSlider::sliderPressed, this, [this] { play->setChecked(false); });
    connect(ruler, &QSlider::valueChanged, this, [this](int ms) { play->setChecked(false); seek(ms); });
    connect(seconds, &QDoubleSpinBox::valueChanged, this, [this](double s) {
        play->setChecked(false);
        seek(qRound64(s * 1000));
    });
    stage->pressed = [this] { play->setChecked(false); };
    stage->moved = [this](QPointF delta) {
        auto p = placement();
        p.x = qBound(-2., p.x + delta.x(), 2.);
        p.y = qBound(-2., p.y + delta.y(), 2.);
        setPlacement(p);
    };
    clock.setTimerType(Qt::PreciseTimer);
    clock.setInterval(qRound(1000. / qBound(1, project.canvas.fps, 30)));
    connect(play, &QPushButton::toggled, this, [this](bool on) {
        stage->setPlaying(on);
        play->setText(on ? "Pause" : "Play");
        if (!on) { clock.stop(); return; }
        playbackStart = cursorMs >= ruler->maximum() ? 0 : cursorMs;
        elapsed.start();
        clock.start();
    });
    connect(&clock, &QTimer::timeout, this, [this] {
        seek((playbackStart + elapsed.elapsed()) % draft.durationMs());
    });
    connect(qApp, &QApplication::focusChanged, this, [this, tabs](QWidget*, QWidget* widget) {
        if (widget && (tabs->isAncestorOf(widget) || widget == seconds || seconds->isAncestorOf(widget)))
            play->setChecked(false);
    });
    seek(cursorMs);
}

EditClip TitleEditorDialog::candidate() const
{
    auto clip = draft;
    if (usingPreset) {
        clip.transform = replacement;
        clip.keyframes = titleAnimationKeys(clip, animation->currentData().toString());
    }
    return clip;
}

ClipTransform TitleEditorDialog::placement() const
{
    return usingPreset ? replacement : transformAt(draft, cursorMs);
}

void TitleEditorDialog::setPlacement(ClipTransform p)
{
    const auto previous = placement();
    if (p == previous) return;
    play->setChecked(false);
    const auto time = usingPreset ? anchorMs : cursorMs;
    if (usingPreset) {
        replacement = p;
        // Switching back to Keep current must preserve explicit positioning
        // edits without replacing the other channels of the original motion.
        auto original = transformAt(draft, time);
        for (auto member : {&ClipTransform::x, &ClipTransform::y, &ClipTransform::scale,
                            &ClipTransform::rotation, &ClipTransform::opacity})
            if (p.*member != previous.*member) original.*member = p.*member;
        p = original;
    }
    if (draft.keyframes.isEmpty()) {
        draft.transform = p;
    } else {
        auto& keys = draft.keyframes;
        const auto key = std::lower_bound(keys.begin(), keys.end(), time,
            [](const TransformKeyframe& item, qint64 t) { return item.timeMs < t; });
        if (key != keys.end() && key->timeMs == time) key->transform = p;
        else insertTransformKey(keys, key - keys.begin(), {time, p});
    }
    syncPlacement();
    refresh();
}

void TitleEditorDialog::syncPlacement()
{
    // The displayed values are rounded. Never round-trip them into unchanged
    // fields or create a new key just because the title was opened.
    const auto p = placement();
    const auto show = [](QDoubleSpinBox* field, double value) {
        const QSignalBlocker block(field);
        field->setValue(value);
    };
    show(x, p.x);
    show(y, p.y);
    show(scale, p.scale);
    show(rotation, p.rotation);
    show(opacity, p.opacity);
    int preset = 0;
    if (p.x == 0) preset = p.y == 0 ? 1 : p.y == -.3 ? 2 : p.y == .3 ? 3 : 0;
    else if (p.y == 0) preset = p.x == -.3 ? 4 : p.x == .3 ? 5 : 0;
    anchor->setCurrentIndex(preset);
    positionLabel->setText(usingPreset ? "Set the resting pose for this transition."
        : draft.keyframes.isEmpty() ? "These values apply to the entire title."
        : "Changing placement adds or updates a key at the preview time.");
}

void TitleEditorDialog::seek(qint64 ms)
{
    cursorMs = qBound<qint64>(0, ms, qint64(ruler->maximum()));
    const QSignalBlocker blockRuler(ruler), blockTime(seconds);
    ruler->setValue(int(cursorMs));
    seconds->setValue(cursorMs / 1000.);
    syncPlacement();
    refresh();
}

void TitleEditorDialog::refresh()
{
    const auto& style = draft.titleStyle;
    const bool requiresReplacement = usingPreset && !draft.keyframes.isEmpty();
    replace->setVisible(requiresReplacement);
    if (requiresReplacement)
        replace->setText(QString("Replace %1 transform %2 on this title").arg(draft.keyframes.size())
            .arg(draft.keyframes.size() == 1 ? "key" : "keys"));
    const bool approved = !requiresReplacement || replace->isChecked();
    QString error;
    if (draft.title.size() > 4096 || draft.title.trimmed().isEmpty())
        error = "Enter 1 to 4096 characters.";
    else if (!validTitleColor(draft.titleColor) || !validTitleColor(style.background)
        || !validTitleColor(style.glowColor) || !validTitleColor(style.shadowColor)
        || !validTitleColor(style.outlineColor) || (!style.gradientEnd.isEmpty() && !validTitleColor(style.gradientEnd)))
        error = "Enter colors as #RRGGBB. The gradient end is optional.";
    else if (usingPreset && animation->currentData() != "none" && draft.durationMs() < 12)
        error = "This title is too short for a transition.";
    message->setText(!error.isEmpty() ? error
        : approved ? QString{} : QString("Preview only. Confirm replacement or keep the current animation."));
    apply->setEnabled(error.isEmpty() && approved);
    if (!error.isEmpty()) {
        play->setChecked(false);
        if (checkRender->isChecked()) rendered->reset(error);
        return;
    }
    auto clip = candidate();
    if (!checkRender->isChecked()) {
        stage->showClip(clip, cursorMs);
        return;
    }
    clip.track = 0;
    clip.transitionStyle.clear();
    clip.transitionMs = clip.transitionOffsetMs = 0;
    const auto length = qMin<qint64>(clip.durationMs(), 1600);
    const auto start = qBound<qint64>(0, cursorMs - length / 2, clip.durationMs() - length);
    rendered->request({clip}, resultProject.canvas, clip.timelineStartMs + start, length);
}

void TitleEditorDialog::done(int result)
{
    if (result == Accepted && !apply->isEnabled()) return;
    clock.stop();
    rendered->reset({});
    if (result == Accepted) {
        const auto clip = candidate();
        resultProject.clips[target] = clip;
        if (wholeTrack->isChecked()) {
            for (qsizetype i = 0; i < resultProject.clips.size(); ++i) {
                auto& other = resultProject.clips[i];
                if (i == target || !other.isTitle() || other.track != clip.track) continue;
                const auto reveal = other.titleStyle.revealMs;
                other.titleColor = clip.titleColor;
                other.titleSize = clip.titleSize;
                other.titleStyle = clip.titleStyle;
                other.titleStyle.revealMs = reveal;
            }
        }
    }
    QDialog::done(result);
}

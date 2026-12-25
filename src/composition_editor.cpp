#include "composition_editor.h"
#include "editor_number_field.h"
#include "composition_engine.h"
#include "ollama_request.h"
#include "video_export.h"
#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QLineF>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QSaveFile>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <QtMath>
#include <functional>

namespace
{
class PathPreview : public QLabel
{
  public:
    using QLabel::QLabel;
    QSize canvas{1280, 720};
    QPolygonF vertices;
    std::function<void(int, QPointF)> changed;
    void setVertices(QPolygonF points)
    {
        vertices = std::move(points);
        update();
    }

  protected:
    QRectF stage() const
    {
        const auto size = pixmap().size();
        return QRectF((width() - size.width()) / 2., (height() - size.height()) / 2., size.width(),
                      size.height());
    }
    QPointF screen(QPointF point) const
    {
        const auto rect = stage();
        return rect.topLeft() + QPointF(point.x() * rect.width() / canvas.width(),
                                        point.y() * rect.height() / canvas.height());
    }
    QPointF world(QPointF point) const
    {
        const auto rect = stage();
        return QPointF((point.x() - rect.left()) * canvas.width() / qMax(1., rect.width()),
                       (point.y() - rect.top()) * canvas.height() / qMax(1., rect.height()));
    }
    void paintEvent(QPaintEvent *event) override
    {
        QLabel::paintEvent(event);
        if (vertices.isEmpty())
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPolygonF outline;
        for (auto point : vertices)
            outline.append(screen(point));
        p.setPen(QPen(QColor("#fbd267"), 2));
        p.drawPolygon(outline);
        p.setBrush(QColor("#fbd267"));
        for (auto point : outline)
            p.drawEllipse(point, 5, 5);
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            double best = 13;
            for (int i = 0; i < vertices.size(); ++i)
            {
                const auto distance = QLineF(screen(vertices[i]), event->position()).length();
                if (distance < best)
                {
                    best = distance;
                    dragIndex = i;
                }
            }
            if (dragIndex >= 0)
            {
                setCursor(Qt::ClosedHandCursor);
                event->accept();
                return;
            }
        }
        QLabel::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (dragIndex >= 0 && event->buttons().testFlag(Qt::LeftButton))
        {
            vertices[dragIndex] = world(event->position());
            update();
            event->accept();
            return;
        }
        QLabel::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (dragIndex >= 0 && event->button() == Qt::LeftButton)
        {
            const auto index = dragIndex;
            dragIndex = -1;
            unsetCursor();
            if (changed)
                changed(index, world(event->position()));
            event->accept();
            return;
        }
        QLabel::mouseReleaseEvent(event);
    }

  private:
    int dragIndex = -1;
};

QString exportScene(QWidget *parent, const QJsonObject &scene, QString destination = {})
{
    for (auto item : scene.value("layers").toArray())
    {
        const auto layer = item.toObject();
        if (layer.value("type") == "image" && !QFileInfo(layer.value("source").toString()).isFile())
        {
            QMessageBox::warning(parent, "Composition", "Missing image: " + layer.value("source").toString());
            return {};
        }
    }
    if (!VideoExport::isAvailable())
    {
        QMessageBox::warning(parent, "Composition", "FFmpeg is unavailable.");
        return {};
    }
    if (destination.isEmpty())
        destination =
            QFileDialog::getSaveFileName(parent, "Export transparent composition", {}, "QuickTime (*.mov)");
    if (destination.isEmpty())
        return {};
    QTemporaryDir temporary(QFileInfo(destination).absolutePath() + "/.cazy-comp-XXXXXX");
    if (!temporary.isValid())
        return {};
    const auto staged = temporary.filePath("render.mov");
    const auto width = scene.value("width").toInt(1280), height = scene.value("height").toInt(720);
    const int fps = 30, frames = qCeil(scene.value("duration").toDouble(6000) * fps / 1000);
    QProcess process;
    process.setProgram(VideoExport::ffmpegExecutable());
    process.setArguments({"-hide_banner", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "bgra",
                          "-s", QString("%1x%2").arg(width).arg(height), "-r", QString::number(fps), "-i",
                          "pipe:0", "-an", "-c:v", "qtrle", staged});
    process.start();
    if (!process.waitForStarted(5000))
        return {};
    QProgressDialog progress("Rendering composition…", "Cancel", 0, frames, parent);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    bool ok = true;
    for (int i = 0; i < frames; ++i)
    {
        progress.setValue(i);
        QApplication::processEvents();
        if (progress.wasCanceled() || process.state() != QProcess::Running)
        {
            ok = false;
            break;
        }
        auto image =
            Composition::render(scene, qRound64(i * 1000. / fps)).convertToFormat(QImage::Format_ARGB32);
        if (process.write(reinterpret_cast<const char *>(image.constBits()), image.sizeInBytes()) !=
            image.sizeInBytes())
        {
            ok = false;
            break;
        }
        while (process.bytesToWrite() > 0 && process.waitForBytesWritten(5000))
        {
        }
        if (process.bytesToWrite() > 0)
        {
            ok = false;
            break;
        }
    }
    process.closeWriteChannel();
    if (!ok)
    {
        process.kill();
        process.waitForFinished();
        return {};
    }
    if (!process.waitForFinished(30000) || process.exitCode() != 0)
    {
        process.kill();
        process.waitForFinished();
        QMessageBox::warning(parent, "Composition", QString::fromUtf8(process.readAllStandardError()));
        return {};
    }
    // Keep the old output until the completed staged render is ready.
    QFile source(staged);
    QSaveFile output(destination);
    if (!source.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly))
        return {};
    while (!source.atEnd())
    {
        const auto chunk = source.read(1024 * 1024);
        if (chunk.isEmpty() || output.write(chunk) != chunk.size())
            return {};
    }
    return output.commit() ? destination : QString{};
}
} // namespace

bool editComposition(QWidget *parent, QJsonObject &scene, QString &rendered)
{
    auto draft = scene.isEmpty() ? Composition::example() : scene;
    QDialog dialog(parent);
    dialog.setWindowTitle("CAI Composition Studio");
    dialog.resize(1350, 820);
    auto *outer = new QVBoxLayout(&dialog);
    auto *row = new QHBoxLayout;
    outer->addLayout(row, 1);
    auto *left = new QVBoxLayout;
    row->addLayout(left, 1);
    auto *stack = new QListWidget;
    stack->setObjectName("compositionLayers");
    left->addWidget(new QLabel("Layers"));
    left->addWidget(stack, 1);
    auto *addRow = new QHBoxLayout;
    left->addLayout(addRow);
    auto *types = new QComboBox;
    types->addItems({"group", "rectangle", "ellipse", "polygon", "text", "particles", "image"});
    addRow->addWidget(types, 1);
    auto *add = new QPushButton("Add layer");
    addRow->addWidget(add);
    auto *remove = new QPushButton("Remove layer and children");
    left->addWidget(remove);
    auto *middle = new QVBoxLayout;
    row->addLayout(middle, 3);
    auto *preview = new PathPreview;
    preview->setObjectName("compositionCanvas");
    preview->setMinimumSize(600, 340);
    preview->setAlignment(Qt::AlignCenter);
    preview->setStyleSheet("background:#182230;");
    middle->addWidget(preview, 1);
    auto *scrub = new QSlider(Qt::Horizontal);
    middle->addWidget(scrub);
    auto *pathMode = new QComboBox;
    pathMode->addItems({"Normal preview", "Edit polygon vertices", "Edit polygon mask"});
    middle->addWidget(pathMode);
    auto *createMask = new QPushButton("Create polygon mask");
    createMask->setObjectName("createCompositionMask");
    middle->addWidget(createMask);
    auto *clock = new QLabel;
    middle->addWidget(clock);
    auto *transport = new QPushButton("Play");
    middle->addWidget(transport);
    auto *duration = new EditorNumberField<QSpinBox>;
    duration->setRange(1, 180);
    duration->setSuffix(" s");
    auto *form = new QFormLayout;
    middle->addLayout(form);
    form->addRow("Composition duration", duration);
    auto *blurSamples = new EditorNumberField<QSpinBox>;
    blurSamples->setObjectName("compositionBlurSamples");
    blurSamples->setRange(1, 8);
    auto *blurRow = new QHBoxLayout;
    auto *resetBlur = new QPushButton("Reset blur");
    resetBlur->setObjectName("compositionResetBlur");
    resetBlur->setAutoDefault(false);
    resetBlur->setToolTip("Use one sample per frame. Keep the composition duration and layers.");
    blurRow->addWidget(blurSamples, 1);
    blurRow->addWidget(resetBlur);
    form->addRow("Motion blur samples", blurRow);
    auto *right = new QVBoxLayout;
    row->addLayout(right, 2);
    right->addWidget(new QLabel("Layer properties"));
    auto *layerForm = new QFormLayout;
    right->addLayout(layerForm);
    auto *parentLayer = new QComboBox;
    layerForm->addRow("Parent / composition", parentLayer);
    struct Property
    {
        const char *key;
        const char *name;
        double min, max, fallback;
    };
    const Property fields[] = {{"x", "X", -10000, 10000, 0},
                               {"y", "Y", -10000, 10000, 0},
                               {"scale", "Scale", .01, 20, 1},
                               {"rotation", "Rotation", -36000, 36000, 0},
                               {"opacity", "Opacity", 0, 1, 1}};
    QList<QDoubleSpinBox *> values;
    for (const auto &field : fields)
    {
        auto *control = new EditorNumberField<QDoubleSpinBox>;
        control->setRange(field.min, field.max);
        control->setDecimals(3);
        control->setSingleStep(field.key == QString("scale") || field.key == QString("opacity") ? .1 : 5);
        layerForm->addRow(QString::fromLatin1(field.name), control);
        values.append(control);
    }
    auto *color = new QPushButton("Choose color");
    auto *resetTransform = new QPushButton("Reset transform");
    resetTransform->setObjectName("compositionResetTransform");
    resetTransform->setAutoDefault(false);
    resetTransform->setToolTip("Reset unanimated position, scale, rotation and opacity on this layer. "
                               "Keep its parent, artwork, masks and animation.");
    auto *appearance = new QHBoxLayout;
    appearance->addWidget(color);
    appearance->addWidget(resetTransform);
    right->addLayout(appearance);
    auto *setKey = new QPushButton("Set animation key at playhead");
    right->addWidget(setKey);
    right->addWidget(new QLabel("Advanced layer JSON (keys, shape, mask, particles)"));
    auto *properties = new QPlainTextEdit;
    properties->setLineWrapMode(QPlainTextEdit::NoWrap);
    right->addWidget(properties, 1);
    auto *apply = new QPushButton("Apply layer");
    right->addWidget(apply);
    auto *status = new QLabel;
    status->setWordWrap(true);
    right->addWidget(status);
    auto *controls = new QHBoxLayout;
    outer->addLayout(controls);
    auto *ai = new QPushButton("Generate with local AI");
    auto *fight = new QPushButton("Load fighter rig example");
    auto *example = new QPushButton("Load motion example"),
         *render = new QPushButton("Render transparent MOV"), *save = new QPushButton("Save to project"),
         *cancel = new QPushButton("Cancel");
    save->setObjectName("saveComposition");
    controls->addWidget(example);
    controls->addWidget(fight);
    controls->addWidget(ai);
    controls->addStretch();
    controls->addWidget(render);
    controls->addWidget(save);
    controls->addWidget(cancel);
    QTimer timer;
    timer.setInterval(33);
    auto redraw = [&]
    {
        preview->canvas = QSize(draft.value("width").toInt(1280), draft.value("height").toInt(720));
        const auto resolution = preview->canvas.scaled(QSize(640, 360), Qt::KeepAspectRatio);
        const auto image = Composition::render(draft, scrub->value(), resolution);
        preview->setPixmap(
            QPixmap::fromImage(image).scaled(preview->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        QPolygonF handles;
        const auto layers = draft.value("layers").toArray();
        const auto index = stack->currentRow();
        if (pathMode->currentIndex() > 0 && index >= 0 && index < layers.size())
        {
            const auto layer = layers[index].toObject();
            const auto sample = Composition::samplePath(draft, layer.value("id").toString(), scrub->value(),
                                                        pathMode->currentIndex() == 2);
            if (sample)
                handles = sample->world.map(sample->points);
        }
        preview->setVertices(handles);
        clock->setText(QString("%1 / %2 s")
                           .arg(scrub->value() / 1000., 0, 'f', 2)
                           .arg(scrub->maximum() / 1000., 0, 'f', 2));
    };
    auto showLayer = [&](int index)
    {
        const auto layers = draft.value("layers").toArray();
        const auto layer = index >= 0 && index < layers.size() ? layers[index].toObject() : QJsonObject{};
        resetTransform->setEnabled(!layer.isEmpty());
        properties->setPlainText(
            layer.isEmpty() ? QString{}
                            : QString::fromUtf8(QJsonDocument(layer).toJson(QJsonDocument::Indented)));
        const auto pose = layer.value("transform").toObject();
        for (int i = 0; i < values.size(); ++i)
        {
            QSignalBlocker blocker(values[i]);
            values[i]->setValue(pose.value(fields[i].key).toDouble(fields[i].fallback));
        }
        QSignalBlocker blocker(parentLayer);
        parentLayer->clear();
        parentLayer->addItem("None", QString{});
        for (auto item : layers)
        {
            auto candidate = item.toObject();
            if (candidate.value("id") != layer.value("id"))
                parentLayer->addItem(candidate.value("name").toString(candidate.value("id").toString()),
                                     candidate.value("id").toString());
        }
        parentLayer->setCurrentIndex(qMax(0, parentLayer->findData(layer.value("parent").toString())));
    };
    auto refresh = [&](int index)
    {
        QSignalBlocker blocker(stack);
        stack->clear();
        const auto layers = draft.value("layers").toArray();
        for (auto item : layers)
        {
            const auto layer = item.toObject();
            stack->addItem(layer.value("name").toString(layer.value("id").toString()) + "  [" +
                           layer.value("type").toString() + "]");
        }
        stack->setCurrentRow(qBound(-1, index, stack->count() - 1));
        showLayer(stack->currentRow());
        {
            QSignalBlocker durationBlock(duration);
            duration->setValue(draft.value("duration").toInt(6000) / 1000);
        }
        {
            QSignalBlocker block(blurSamples);
            blurSamples->setValue(draft.value("motionBlurSamples").toInt(1));
            resetBlur->setEnabled(blurSamples->value() > 1);
        }
        scrub->setRange(0, draft.value("duration").toInt(6000) - 1);
        redraw();
    };
    auto applyLayer = [&]
    {
        const int index = stack->currentRow();
        if (index < 0)
            return true;
        QJsonParseError parse;
        auto doc = QJsonDocument::fromJson(properties->toPlainText().toUtf8(), &parse);
        if (parse.error != QJsonParseError::NoError || !doc.isObject())
        {
            status->setText("Invalid JSON: " + parse.errorString());
            return false;
        }
        auto layers = draft.value("layers").toArray();
        if (doc.object().value("id") != layers[index].toObject().value("id"))
        {
            status->setText("Layer IDs must stay stable.");
            return false;
        }
        layers[index] = doc.object();
        auto next = draft;
        next["layers"] = layers;
        QString error;
        if (!Composition::validate(next, error))
        {
            status->setText(error);
            return false;
        }
        draft = next;
        status->setText("Layer applied.");
        refresh(index);
        return true;
    };
    auto updateDraftProperties = [&](const std::function<void(QJsonObject &)> &edit)
    {
        auto document = QJsonDocument::fromJson(properties->toPlainText().toUtf8());
        if (!document.isObject())
            return false;
        auto layer = document.object();
        edit(layer);
        properties->setPlainText(QString::fromUtf8(QJsonDocument(layer).toJson(QJsonDocument::Indented)));
        return applyLayer();
    };
    for (int i = 0; i < values.size(); ++i)
        QObject::connect(values[i], &QDoubleSpinBox::editingFinished, &dialog,
                         [&, i]
                         {
                             const auto value = values[i]->value();
                             updateDraftProperties(
                                 [&](QJsonObject &layer)
                                 {
                                     auto pose = layer.value("transform").toObject();
                                     pose[fields[i].key] = value;
                                     layer["transform"] = pose;
                                 });
                         });
    QObject::connect(parentLayer, &QComboBox::activated, &dialog,
                     [&](int index)
                     {
                         updateDraftProperties(
                             [&](QJsonObject &layer)
                             { layer["parent"] = parentLayer->itemData(index).toString(); });
                     });
    QObject::connect(color, &QPushButton::clicked, &dialog,
                     [&]
                     {
                         const auto layer =
                             QJsonDocument::fromJson(properties->toPlainText().toUtf8()).object();
                         const auto chosen = QColorDialog::getColor(
                             QColor(layer.value("color").toString("#ffffff")), &dialog);
                         if (chosen.isValid())
                             updateDraftProperties([&](QJsonObject &value)
                                                   { value["color"] = chosen.name(QColor::HexArgb); });
                     });
    QObject::connect(resetTransform, &QPushButton::clicked, &dialog, [&] {
        // Validate a pending Advanced edit before touching it. Sparse keys
        // inherit the base pose, so protect the entire animated channel.
        if (!applyLayer())
            return;
        if (updateDraftProperties([&](QJsonObject &layer) {
                QSet<QString> animated;
                for (const auto key : layer.value("keys").toArray())
                    for (const auto &name : key.toObject().keys())
                        animated.insert(name);
                const auto oscillator = layer.value("oscillation").toObject();
                if (!oscillator.isEmpty())
                    animated.insert(oscillator.value("property").toString("rotation"));
                const auto root = layer.value("parent").toString().isEmpty();
                auto pose = layer.value("transform").toObject();
                for (const auto &field : fields)
                {
                    const auto name = QString::fromLatin1(field.key);
                    if (animated.contains(name))
                        continue;
                    auto value = field.fallback;
                    if (root && name == "x") value = draft.value("width").toInt(1280) / 2.;
                    if (root && name == "y") value = draft.value("height").toInt(720) / 2.;
                    pose[name] = value;
                }
                layer["transform"] = pose;
            }))
            status->setText("Unanimated transform values reset. Animation and layer links kept.");
    });
    QObject::connect(setKey, &QPushButton::clicked, &dialog,
                     [&]
                     {
                         updateDraftProperties(
                             [&](QJsonObject &layer)
                             {
                                 const auto mapped = Composition::localTime(
                                     draft, layer.value("id").toString(), scrub->value());
                                 if (!mapped || *mapped < 0 || *mapped > 180000)
                                     return;
                                 const auto local = qRound64(*mapped);
                                 auto key = layer.value("transform").toObject();
                                 key["time"] = local;
                                 key["ease1"] = 0;
                                 key["ease2"] = 1;
                                 const auto existing = layer.value("keys").toArray();
                                 QJsonArray keys;
                                 bool inserted = false;
                                 for (auto item : existing)
                                 {
                                     auto current = item.toObject();
                                     const auto time = current.value("time").toInteger();
                                     if (!inserted && time >= local)
                                     {
                                         keys.append(key);
                                         inserted = true;
                                     }
                                     if (time != local)
                                         keys.append(current);
                                 }
                                 if (!inserted)
                                     keys.append(key);
                                 layer["keys"] = keys;
                             });
                     });
    QObject::connect(stack, &QListWidget::currentRowChanged, &dialog,
                     [&](int index)
                     {
                         showLayer(index);
                         redraw();
                     });
    QObject::connect(pathMode, &QComboBox::currentIndexChanged, &dialog,
                     [&]
                     {
                         if (pathMode->currentIndex() > 0)
                         {
                             timer.stop();
                             transport->setText("Play");
                         }
                         redraw();
                     });
    QObject::connect(createMask, &QPushButton::clicked, &dialog,
                     [&]
                     {
                         if (!applyLayer())
                             return;
                         const auto layers = draft.value("layers").toArray();
                         const auto index = stack->currentRow();
                         if (index < 0 || index >= layers.size())
                             return;
                         const auto layer = layers[index].toObject();
                         if (layer.value("mask") == "polygon")
                         {
                             pathMode->setCurrentIndex(2);
                             return;
                         }
                         if (updateDraftProperties(
                                 [&](QJsonObject &value)
                                 {
                                     const auto w = value.value("width").toDouble(100) / 2,
                                                h = value.value("height").toDouble(100) / 2;
                                     value["mask"] = "polygon";
                                     value["maskPoints"] = QJsonArray{QJsonArray{-w, -h}, QJsonArray{w, -h},
                                                                      QJsonArray{w, h}, QJsonArray{-w, h}};
                                     value.remove("maskKeys");
                                 }))
                             pathMode->setCurrentIndex(2);
                     });
    preview->changed = [&](int point, QPointF position)
    {
        if (pathMode->currentIndex() == 0)
            return;
        const auto layers = draft.value("layers").toArray();
        const auto row = stack->currentRow();
        if (row < 0 || row >= layers.size())
            return;
        const auto id = layers[row].toObject().value("id").toString();
        if (Composition::editPathPoint(draft, id, scrub->value(), pathMode->currentIndex() == 2, point,
                                       position))
        {
            showLayer(row);
            status->setText(pathMode->currentIndex() == 2 ? "Mask key saved at playhead."
                                                          : "Polygon vertex updated.");
        }
        else
            status->setText("Could not edit point at this time.");
        redraw();
    };
    QObject::connect(scrub, &QSlider::valueChanged, &dialog, [&] { redraw(); });
    QObject::connect(resetBlur, &QPushButton::clicked, &dialog, [blurSamples] { blurSamples->setValue(1); });
    QObject::connect(blurSamples, &QSpinBox::valueChanged, &dialog,
                     [&](int count)
                     {
                         draft["motionBlurSamples"] = count;
                         resetBlur->setEnabled(count > 1);
                         redraw();
                     });
    QObject::connect(duration, &QSpinBox::valueChanged, &dialog,
                     [&](int value)
                     {
                         draft["duration"] = value * 1000;
                         scrub->setRange(0, value * 1000 - 1);
                         redraw();
                     });
    QObject::connect(transport, &QPushButton::clicked, &dialog,
                     [&]
                     {
                         if (timer.isActive())
                         {
                             timer.stop();
                             transport->setText("Play");
                         }
                         else
                         {
                             pathMode->setCurrentIndex(0);
                             timer.start();
                             transport->setText("Pause");
                         }
                     });
    QObject::connect(&timer, &QTimer::timeout, &dialog,
                     [&] { scrub->setValue((scrub->value() + 33) % (scrub->maximum() + 1)); });
    QObject::connect(apply, &QPushButton::clicked, &dialog, [&] { applyLayer(); });
    QObject::connect(
        add, &QPushButton::clicked, &dialog,
        [&]
        {
            if (!applyLayer())
                return;
            auto layers = draft.value("layers").toArray();
            QJsonObject layer{{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                              {"name", types->currentText()},
                              {"type", types->currentText()},
                              {"color", "#eaaaff"},
                              {"transform", QJsonObject{{"x", draft.value("width").toInt() / 2},
                                                        {"y", draft.value("height").toInt() / 2}}}};
            if (types->currentText() == "image")
            {
                const auto source = QFileDialog::getOpenFileName(&dialog, "Import image layer", {},
                                                                 "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
                if (source.isEmpty())
                    return;
                layer["source"] = source;
                QImageReader reader(source);
                auto size = reader.size().scaled(640, 360, Qt::KeepAspectRatio);
                if (!size.isValid())
                {
                    status->setText("Unsupported image.");
                    return;
                }
                layer["width"] = size.width();
                layer["height"] = size.height();
            }
            if (types->currentText() == "polygon")
                layer["points"] = QJsonArray{QJsonArray{0, -60}, QJsonArray{60, 60}, QJsonArray{-60, 60}};
            if (types->currentText() == "text")
                layer["text"] = "New title";
            layers.append(layer);
            auto next = draft;
            next["layers"] = layers;
            QString error;
            if (!Composition::validate(next, error))
            {
                status->setText(error);
                return;
            }
            draft = next;
            refresh(layers.size() - 1);
        });
    QObject::connect(remove, &QPushButton::clicked, &dialog,
                     [&]
                     {
                         if (stack->currentRow() < 0)
                             return;
                         auto layers = draft.value("layers").toArray();
                         QSet<QString> deleted{layers[stack->currentRow()].toObject().value("id").toString()};
                         bool changed = true;
                         while (changed)
                         {
                             changed = false;
                             for (auto item : layers)
                             {
                                 auto layer = item.toObject();
                                 auto id = layer.value("id").toString();
                                 if (deleted.contains(layer.value("parent").toString()) &&
                                     !deleted.contains(id))
                                 {
                                     deleted.insert(id);
                                     changed = true;
                                 }
                             }
                         }
                         QJsonArray rest;
                         for (auto item : layers)
                             if (!deleted.contains(item.toObject().value("id").toString()))
                                 rest.append(item);
                         draft["layers"] = rest;
                         refresh(0);
                     });
    QNetworkAccessManager network;
    QObject::connect(
        ai, &QPushButton::clicked, &dialog,
        [&]
        {
            bool accepted = false;
            const auto prompt =
                QInputDialog::getMultiLineText(&dialog, "Generate editable composition",
                                               "Describe the motion graphics scene.", {}, &accepted);
            if (!accepted || prompt.trimmed().isEmpty())
                return;
            const auto model = QInputDialog::getText(&dialog, "Local model", "Installed Ollama model",
                                                     QLineEdit::Normal, "qwen3.5:9b", &accepted);
            if (!accepted || model.trimmed().isEmpty())
                return;
            const QString instructions =
                QStringLiteral(
                    "Create an original editable 2D motion graphics composition. Return exactly one JSON "
                    "object, schema 1, width 1280 height 720 duration in milliseconds (40..180000), layers "
                    "array max 128. "
                    "Each layer has unique string id, optional parent ID, name, type "
                    "group/rectangle/ellipse/polygon/text/particles, transform {x,y,rotation,scale,opacity} "
                    "in pixels and degrees, optional start,end,rate,offset, "
                    "width,height,color,stroke,strokeWidth; polygon points is an array of local [x,y] pairs; "
                    "text has text; particle emitter count/seed/speed/life; mask rectangle/ellipse; keys "
                    "sorted by time in ms with x,y,rotation,scale,opacity,ease1,ease2 (0..1), outgoing "
                    "segment. "
                    "Parent transforms are inherited. Origin is top left for root layers, centered for "
                    "shapes. Do not reference external paths. Example of valid document: ") +
                QString::fromUtf8(QJsonDocument(Composition::example()).toJson(QJsonDocument::Compact)) +
                "\nCreate the following: " + prompt;
            const QJsonObject request{
                {"model", model},  {"prompt", instructions},
                {"stream", false}, {"format", "json"},
                {"think", false},  {"options", QJsonObject{{"temperature", .5}, {"num_predict", 6000}}}};
            ai->setEnabled(false);
            status->setText("Generating editable layers locally…");
            auto *reply = network.post(cazyOllamaRequest(11434, "generate", 180000),
                                       QJsonDocument(request).toJson(QJsonDocument::Compact));
            QObject::connect(
                reply, &QNetworkReply::finished, &dialog,
                [&, reply]
                {
                    ai->setEnabled(true);
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        status->setText("Local AI: " + reply->errorString());
                        reply->deleteLater();
                        return;
                    }
                    const auto outer = QJsonDocument::fromJson(reply->readAll()).object();
                    reply->deleteLater();
                    const auto generated =
                        QJsonDocument::fromJson(outer.value("response").toString().toUtf8()).object();
                    QString error;
                    if (!Composition::validate(generated, error))
                    {
                        status->setText("AI response rejected: " + error);
                        return;
                    }
                    for (auto item : generated.value("layers").toArray())
                        if (item.toObject().value("type") == "image")
                        {
                            status->setText("AI response rejected: import image assets explicitly.");
                            return;
                        }
                    if (QMessageBox::question(
                            &dialog, "Use generated layers",
                            "Replace this composition draft with the generated editable layers?") ==
                        QMessageBox::Yes)
                    {
                        draft = generated;
                        refresh(0);
                        status->setText("Generated layers loaded.");
                    }
                });
        });
    QObject::connect(fight, &QPushButton::clicked, &dialog,
                     [&]
                     {
                         if (QMessageBox::question(&dialog, "Replace composition",
                                                   "Load an original editable fighter rig example?") ==
                             QMessageBox::Yes)
                         {
                             draft = Composition::fightExample();
                             refresh(0);
                         }
                     });
    QObject::connect(example, &QPushButton::clicked, &dialog,
                     [&]
                     {
                         if (QMessageBox::question(&dialog, "Replace composition",
                                                   "Replace the current draft with the example?") ==
                             QMessageBox::Yes)
                         {
                             draft = Composition::example();
                             refresh(0);
                         }
                     });
    QObject::connect(render, &QPushButton::clicked, &dialog,
                     [&]
                     {
                         if (!applyLayer())
                             return;
                         timer.stop();
                         transport->setText("Play");
                         rendered = exportScene(&dialog, draft);
                         if (!rendered.isEmpty())
                         {
                             scene = draft;
                             dialog.accept();
                         }
                     });
    QObject::connect(save, &QPushButton::clicked, &dialog,
                     [&]
                     {
                         if (applyLayer())
                         {
                             scene = draft;
                             dialog.accept();
                         }
                     });
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    refresh(0);
    return dialog.exec() == QDialog::Accepted;
}

bool verifyCompositionExport()
{
    QTemporaryDir temp;
    if (!temp.isValid())
        return false;
    auto scene = Composition::example();
    scene["width"] = 320;
    scene["height"] = 180;
    scene["duration"] = 200;
    const auto path = exportScene(nullptr, scene, temp.filePath("composition.mov"));
    if (path.isEmpty())
        return false;
    QProcess probe;
    probe.start(VideoExport::ffprobeExecutable(),
                {"-v", "error", "-select_streams", "v:0", "-count_frames", "-show_entries",
                 "stream=width,height,pix_fmt,nb_read_frames", "-of", "json", path});
    if (!probe.waitForFinished(15000) || probe.exitCode() != 0)
        return false;
    const auto stream = QJsonDocument::fromJson(probe.readAllStandardOutput())
                            .object()
                            .value("streams")
                            .toArray()
                            .at(0)
                            .toObject();
    return stream.value("width").toInt() == 320 && stream.value("height").toInt() == 180 &&
           stream.value("pix_fmt").toString() == "argb" && stream.value("nb_read_frames").toString() == "6";
}

bool exportCompositionFile(const QJsonObject &scene, const QString &path)
{
    return !exportScene(nullptr, scene, path).isEmpty();
}

#include "director_chat.h"
#include "creative_tools.h"
#include "reference_style.h"
#include "ollama_request.h"

#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>

QString describeDirectorActions(const QJsonArray& actions)
{
    static const auto labels = [] {
        QHash<QString, QString> next;
        for (const auto& value : creativeManifest().value("tools").toArray()) {
            const auto tool = value.toObject();
            next.insert(tool.value("id").toString(), tool.value("description").toString());
        }
        return next;
    }();
    QStringList review;
    for (const auto& value : actions) {
        const auto action = value.toObject();
        const auto id = action.value("tool").toString();
        const auto options = action.value("parameters").toObject();
        auto line = labels.value(id, "Edit selected clip");
        if (id == "clip.keepRanges")
            line = QString("Keep %1 reviewed footage ranges and close the gaps").arg(options.value("ranges").toArray().size());
        if (id == "clip.beatRamp")
            line = options.value("bassHit").toBool() ? "Ramp speed onto the nearest detected bass hit"
                : "Ramp speed onto the nearest detected beat";
        if (id == "transition.library")
            line = "Apply " + options.value("style").toString() + " transition";
        if (id == "text.add")
            line = "Add editable text: " + options.value("text").toString().left(120);
        if (id == "text.placeLyrics")
            line = QString("Add %1 editable lyric titles").arg(options.value("words").toArray().size());
        if (id == "text.placeLyrics" && options.value("referenceStyle").isObject())
            line += " | " + describeLyricReferenceStyle(options.value("referenceStyle").toObject());
        if (id == "text.style") {
            line = options.value("wholeTrack").toBool() ? "Style titles on the selected track" : "Style the selected title";
            if (!options.value("font").toString().isEmpty())
                line += " · " + options.value("font").toString();
            if (options.contains("animation"))
                line += " · " + options.value("animation").toString();
        }
        if (id == "clip.velocity") {
            const auto points = options.value("points").toArray().size();
            line = points ? QString("Apply a continuous velocity curve with %1 points").arg(points)
                : QString("Reset to constant playback speed");
        }
        if (id == "clip.velocityMotion") {
            QStringList changes;
            if (options.contains("interpolate"))
                changes.append(options.value("interpolate").toBool() ? "Enable motion interpolation" : "Disable motion interpolation");
            if (options.contains("shutter"))
                changes.append(options.value("shutter").toInt() ? "Set vector motion blur" : "Disable vector motion blur");
            line = changes.join(" · ");
        }
        if (action.contains("clipIndex"))
            line += QString(" · Clip %1").arg(action.value("clipIndex").toInt() + 1);
        if (action.contains("targetTimelineMs"))
            line += QString(" · At %1 s").arg(action.value("targetTimelineMs").toDouble() / 1000.0, 0, 'f', 2);
        QStringList settings;
        for (auto option = options.constBegin(); option != options.constEnd(); ++option) {
            if (!option.value().isDouble())
                continue;
            auto name = option.key();
            const bool isTime = name.endsWith("Ms");
            if (isTime)
                name.chop(2);
            auto number = option.value().toDouble();
            if (isTime)
                number /= 1000;
            settings.append(name + " " + QString::number(number, 'g', 6) + (isTime ? " s" : ""));
        }
        const auto keyframes = action.value("keyframes").toArray().size();
        if (keyframes)
            settings.append(QString("%1 keyframes").arg(keyframes));
        if (!settings.isEmpty())
            line += " (" + settings.join(", ") + ")";
        review.append(line);
    }
    return review.join('\n');
}

DirectorChat::DirectorChat(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    auto* header = new QHBoxLayout;
    models = new QComboBox(this);
    models->addItem("Automatic local model");
    models->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    models->setMinimumContentsLength(18);
    auto* refreshModels = new QPushButton("Refresh models", this);
    header->addWidget(models, 1);
    header->addWidget(refreshModels);
    layout->addLayout(header);
    auto* visionOptions = new QHBoxLayout;
    visionOptions->addWidget(new QLabel("Vision quality", this));
    visionProfile = new QComboBox(this);
    visionProfile->setAccessibleName("Vision analysis quality");
    visionProfile->addItems({"Fast", "Balanced", "Detailed", "Maximum Accuracy"});
    visionProfile->setCurrentIndex(qBound(0, QSettings().value("director/visionQuality", 1).toInt(), 3));
    connect(visionProfile, &QComboBox::currentIndexChanged, this, [](int index) {
        QSettings().setValue("director/visionQuality", index);
    });
    visionOptions->addWidget(visionProfile, 1);
    layout->addLayout(visionOptions);

    contextLabel = new QLabel(this);
    activityLabel = new QLabel(this);
    attachmentsLabel = new QLabel(this);
    for (auto* label : {contextLabel, activityLabel, attachmentsLabel}) {
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
    }
    layout->addWidget(contextLabel);
    layout->addWidget(activityLabel);
    transcript = new QTextBrowser(this);
    transcript->setOpenLinks(false);
    transcript->setMinimumHeight(90);
    layout->addWidget(transcript, 1);
    proposal = new QPlainTextEdit(this);
    proposal->setReadOnly(true);
    proposal->setMaximumHeight(108);
    proposal->hide();
    layout->addWidget(proposal);

    auto* decisions = new QHBoxLayout;
    apply = new QPushButton("Apply", this);
    reject = new QPushButton("Reject", this);
    retry = new QPushButton("Regenerate", this);
    auto* undo = new QPushButton("Undo", this);
    auto* redo = new QPushButton("Redo", this);
    for (auto* button : {apply, reject, retry, undo, redo})
        decisions->addWidget(button);
    layout->addLayout(decisions);

    layout->addWidget(attachmentsLabel);
    composer = new QPlainTextEdit(this);
    composer->setPlaceholderText("Describe an edit… Enter to send, Shift+Enter for a new line");
    composer->setAccessibleName("AI Director instruction");
    composer->setMaximumHeight(82);
    composer->installEventFilter(this);
    layout->addWidget(composer);
    auto* compose = new QHBoxLayout;
    auto* attach = new QPushButton("Attach files…", this);
    clearFiles = new QPushButton("Clear", this);
    analyze = new QPushButton("Analyze music", this);
    cancel = new QPushButton("Stop", this);
    sendButton = new QPushButton("Send", this);
    sendButton->setProperty("primary", true);
    for (auto* button : {attach, clearFiles, analyze, cancel, sendButton})
        compose->addWidget(button);
    layout->addLayout(compose);

    connect(refreshModels, &QPushButton::clicked, this, &DirectorChat::discoverModels);
    connect(models, &QComboBox::activated, this, [this] {
        QSettings settings;
        settings.setValue("director/model", selectedModel());
        settings.setValue("director/port", selectedPort());
    });
    connect(sendButton, &QPushButton::clicked, this, &DirectorChat::send);
    connect(attach, &QPushButton::clicked, this, &DirectorChat::chooseAttachments);
    connect(clearFiles, &QPushButton::clicked, this, &DirectorChat::clearAttachments);
    connect(analyze, &QPushButton::clicked, this, &DirectorChat::analyzeRequested);
    connect(apply, &QPushButton::clicked, this, &DirectorChat::applyRequested);
    connect(reject, &QPushButton::clicked, this, &DirectorChat::rejectRequested);
    connect(retry, &QPushButton::clicked, this, &DirectorChat::regenerateRequested);
    connect(undo, &QPushButton::clicked, this, &DirectorChat::undoRequested);
    connect(redo, &QPushButton::clicked, this, &DirectorChat::redoRequested);
    connect(cancel, &QPushButton::clicked, this, &DirectorChat::cancelRequested);
    connect(composer, &QPlainTextEdit::textChanged, this, &DirectorChat::updateControls);
    network.setProxy(QNetworkProxy::NoProxy);
    setActivity("Ready");
    updateControls();
    QTimer::singleShot(0, this, &DirectorChat::discoverModels);
}

int DirectorChat::visionQuality() const
{
    return visionProfile->currentIndex();
}

bool DirectorChat::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == composer && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
            && !key->modifiers().testFlag(Qt::ShiftModifier)) {
            send();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void DirectorChat::showHistory(const QList<DirectorMessage>& messages)
{
    QString html;
    for (const auto& message : messages) {
        const auto author = message.role == "user" ? "You" : "AI Director";
        const auto accent = message.role == "user" ? "#b69bf4" : "#80d6cf";
        auto body = message.text.toHtmlEscaped().replace('\n', "<br>");
        if (!message.attachments.isEmpty()) {
            QStringList names;
            for (const auto& path : message.attachments)
                names.append(QFileInfo(path).fileName().toHtmlEscaped());
            body += "<br><span style='color:#a9afc4'>" + names.join(" · ") + "</span>";
        }
        html += QString("<p style='margin-bottom:10px'><b style='color:%1'>%2</b><br>%3</p>")
            .arg(accent, author, body);
    }
    transcript->setHtml(html);
    transcript->verticalScrollBar()->setValue(transcript->verticalScrollBar()->maximum());
}

void DirectorChat::setContext(const QString& context)
{
    contextLabel->setText(context);
}

void DirectorChat::setActivity(const QString& activity)
{
    activityLabel->setText(activity);
}

void DirectorChat::setProposal(const QJsonArray& actions, const QString& summary)
{
    hasProposal = !actions.isEmpty();
    proposal->setPlainText(hasProposal ? summary + "\n" + describeDirectorActions(actions) : QString{});
    proposal->setVisible(hasProposal);
    updateControls();
}

void DirectorChat::setBusy(bool active)
{
    busy = active;
    updateControls();
}

void DirectorChat::setCanRegenerate(bool enabled)
{
    canRegenerate = enabled;
    updateControls();
}

void DirectorChat::focusInstruction()
{
    composer->setFocus();
}

void DirectorChat::clearAttachments()
{
    attachments.clear();
    attachmentsLabel->clear();
    updateControls();
}

QString DirectorChat::selectedModel() const
{
    return models->currentData().toString();
}

int DirectorChat::selectedPort() const
{
    return models->currentData(Qt::UserRole + 1).toInt();
}

void DirectorChat::send()
{
    const auto instruction = composer->toPlainText().trimmed();
    if (busy || instruction.isEmpty())
        return;
    if (instruction.size() > 4000) {
        setActivity("Use 4,000 characters or fewer in one instruction.");
        return;
    }
    const auto files = attachments;
    composer->clear();
    clearAttachments();
    emit instructionSent(instruction, files);
}

void DirectorChat::chooseAttachments()
{
    const auto paths = QFileDialog::getOpenFileNames(this, "Attach local reference files", {},
        "Media and text (*.mp4 *.mov *.mkv *.webm *.wav *.mp3 *.flac *.jpg *.png *.webp *.txt *.srt *.lrc);;All files (*)");
    for (const auto& path : paths)
        if (attachments.size() < DirectorMessage::maxAttachments && !attachments.contains(path))
            attachments.append(path);
    QStringList names;
    for (const auto& path : attachments)
        names.append(QFileInfo(path).fileName());
    attachmentsLabel->setText(names.join(" · "));
    updateControls();
}

void DirectorChat::discoverModels()
{
    const QSettings settings;
    const auto wanted = selectedModel().isEmpty() ? settings.value("director/model").toString() : selectedModel();
    const int wantedPort = selectedPort() ? selectedPort() : settings.value("director/port").toInt();
    models->clear();
    models->addItem("Automatic local model");
    const int revision = ++discoveryRevision;
    for (const int port : cazyOllamaPorts()) {
        auto* reply = network.get(cazyOllamaRequest(port, "tags", 2500));
        connect(reply, &QNetworkReply::finished, this, [this, reply, revision, port, wanted, wantedPort] {
            const auto entries = QJsonDocument::fromJson(reply->readAll()).object().value("models").toArray();
            const bool okay = reply->error() == QNetworkReply::NoError && revision == discoveryRevision;
            reply->deleteLater();
            if (!okay)
                return;
            for (const auto& entry : entries) {
                const auto model = entry.toObject();
                const auto name = model.value("name").toString();
                const auto bytes = model.value("size").toInteger();
                if (name.isEmpty() || name.contains("cloud", Qt::CaseInsensitive)
                    || !model.value("remote_host").toString().isEmpty() || bytes <= 0 || bytes > 12LL * 1024 * 1024 * 1024)
                    continue;
                models->addItem(QString("%1 · %2").arg(name).arg(port), name);
                const int index = models->count() - 1;
                models->setItemData(index, port, Qt::UserRole + 1);
                if (name == wanted && port == wantedPort)
                    models->setCurrentIndex(index);
            }
        });
    }
}

void DirectorChat::updateControls()
{
    sendButton->setEnabled(!busy && !composer->toPlainText().trimmed().isEmpty());
    apply->setEnabled(!busy && hasProposal);
    reject->setEnabled(!busy && hasProposal);
    retry->setEnabled(!busy && canRegenerate);
    analyze->setEnabled(!busy);
    cancel->setVisible(busy);
    clearFiles->setEnabled(!attachments.isEmpty());
    attachmentsLabel->setVisible(!attachments.isEmpty());
}

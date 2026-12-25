#include "director_chat.h"
#include "creative_tools.h"
#include "editor_style.h"
#include "impact_fx.h"
#include "reference_style.h"
#include "ollama_request.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QFileDialog>
#include "media_picker.h"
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
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QTextBlockFormat>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace {
constexpr int instructionLimit = 4000;
constexpr int defaultVisionQuality = 1; // Balanced
constexpr qsizetype historyPage = 32;

// Preserve the full model and port in the popup and tooltip. The collapsed
// label must fit even in a narrow tabified dock.
class ModelCombo final : public QComboBox {
public:
    using QComboBox::QComboBox;
protected:
    void paintEvent(QPaintEvent*) override
    {
        QStylePainter painter(this);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        painter.drawComplexControl(QStyle::CC_ComboBox, option);
        const auto area = rect().adjusted(9, 0, -26, 0);
        painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText));
        auto text = option.currentText;
        if (fontMetrics().horizontalAdvance(text) > area.width())
            text = currentIndex() > 0 ? currentData().toString() : tr("Auto");
        painter.drawText(area, Qt::AlignVCenter | Qt::TextSingleLine,
            fontMetrics().elidedText(text, Qt::ElideRight, area.width()));
    }
};

QString tooltip(const QString& text)
{
    return QStringLiteral("<qt>") + text.toHtmlEscaped().replace('\n', "<br>") + QStringLiteral("</qt>");
}

void compactLine(QLabel* label, const QString& text, const QString& details = {})
{
    const auto line = label->fontMetrics().elidedText(text.simplified(), Qt::ElideRight, label->width());
    if (label->text() != line) label->setText(line);
    const auto full = details.isEmpty() ? text : details;
    label->setToolTip(tooltip(full));
    label->setAccessibleDescription(full);
}
} // namespace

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
        if (id == "clip.remove")
            line = options.value("ripple").toBool() ? "Remove clip and linked media, then close the gap"
                                                    : "Remove clip and linked media, leaving a gap";
        const bool sync = id.endsWith(".sync");
        if (const auto* impact = findImpactStyle(sync ? id.chopped(5) : id)) {
            line = impact->name;
            if (sync) {
                const auto rhythm = options.value("rhythm").toInt(1);
                const int interval = options.value("every").toInt(1);
                const auto source = rhythm == 2 ? "bass hits" : rhythm == 3 ? "transients" : "beats";
                line += QString(" on %1").arg(source);
                if (interval > 1) line += QString(" (1 in %1)").arg(interval);
            }
            if (impact->hasCenter) line += " · OpenCL GPU";
            if (options.contains("flash") && impact->id != "impact.dream" && impact->id != "impact.recoil")
                line += options.value("flash").toBool() ? " with flash" : " without flash";
        }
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
            if (options.value("rife").toBool())
                changes.append("Use RIFE GPU interpolation");
            else if (options.contains("interpolate"))
                changes.append(options.value("interpolate").toBool() ? "Use optical flow interpolation" : "Disable motion interpolation");
            else if (options.contains("rife"))
                changes.append("Disable RIFE GPU interpolation");
            if (options.contains("shutter"))
                changes.append(options.value("shutter").toInt() ? "Set vector motion blur" : "Disable vector motion blur");
            if (!changes.isEmpty()) line = changes.join(" · ");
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
    using EditorStyle::Symbol;
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 7);
    layout->setSpacing(3);
    auto row = [layout] {
        auto* line = new QHBoxLayout;
        line->setSpacing(4);
        layout->addLayout(line);
        return line;
    };
    auto smallLabel = [this](const QString& name) {
        auto* label = new QLabel(this);
        label->setTextFormat(Qt::PlainText);
        label->setAccessibleName(name);
        label->setProperty("role", "muted");
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        label->setFixedHeight(18);
        label->installEventFilter(this);
        return label;
    };

    auto* header = row();
    models = new ModelCombo(this);
    models->setObjectName("directorModel");
    models->setAccessibleName(tr("Local editing model"));
    models->addItem(tr("Auto · local"));
    models->setToolTip(tr("Choose a local editing model. Auto selects one for this request."));
    connect(models, &QComboBox::currentTextChanged, this, [this](const QString& name) {
        models->setToolTip(models->currentIndex() <= 0 ? tr("Choose a local editing model. Auto selects one for this request.")
                                                       : tooltip(name));
    });
    visionProfile = new QComboBox(this);
    visionProfile->setObjectName("directorVision");
    visionProfile->setAccessibleName(tr("Vision analysis quality"));
    visionProfile->setToolTip(tr("Vision quality for reference frame analysis"));
    for (const auto& name : {tr("Fast"), tr("Balanced"), tr("Detailed"), tr("Maximum")})
        visionProfile->addItem(EditorStyle::icon(Symbol::Image), name);
    visionProfile->setCurrentIndex(qBound(0, QSettings().value("director/visionQuality", defaultVisionQuality).toInt(), 3));
    connect(visionProfile, &QComboBox::currentIndexChanged, this, [](int index) {
        QSettings().setValue("director/visionQuality", index);
    });
    for (auto* combo : {models, visionProfile}) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(4);
        combo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        combo->setFixedHeight(30);
        combo->view()->setTextElideMode(Qt::ElideMiddle);
        combo->setIconSize({15, 15});
    }
    visionProfile->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    visionProfile->setFixedWidth(118);
    visionProfile->setStyleSheet("QComboBox{padding-left:6px; padding-right:4px;}");
    refreshModels = new QPushButton(this);
    refreshModels->setAccessibleName(tr("Refresh local models"));
    refreshModels->setToolTip(refreshModels->accessibleName());
    refreshModels->setProperty("iconOnly", true);
    refreshModels->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
    refreshModels->setFixedSize(26, 28);
    header->addWidget(models, 1);
    header->addWidget(visionProfile);
    header->addWidget(refreshModels);
    resetOptions = new QPushButton(tr("Reset"), this);
    resetOptions->setObjectName("directorResetDefaults");
    resetOptions->setAutoDefault(false);
    resetOptions->setFixedHeight(28);
    resetOptions->setAccessibleName(tr("Reset Director model and vision defaults"));
    resetOptions->setToolTip(tr("Restore Auto and Balanced vision. Keep the conversation, files and proposed edits."));
    header->addWidget(resetOptions);
    connect(resetOptions, &QPushButton::clicked, this, &DirectorChat::resetToDefaults);

    contextLabel = smallLabel(tr("Timeline context"));
    layout->addWidget(contextLabel);
    contextDelay.setSingleShot(true);
    contextDelay.setInterval(40);
    connect(&contextDelay, &QTimer::timeout, this, &DirectorChat::updateContext);

    transcript = new QTextBrowser(this);
    transcript->setAccessibleName(tr("Director conversation"));
    transcript->setOpenLinks(false);
    transcript->setOpenExternalLinks(false);
    transcript->setUndoRedoEnabled(false);
    transcript->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    transcript->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    transcript->setMinimumSize(80, 28);
    transcript->document()->setDocumentMargin(8);
    layout->addWidget(transcript, 4);
    auto* scroll = transcript->verticalScrollBar();
    connect(scroll, &QScrollBar::valueChanged, this, [this, scroll](int value) {
        followHistory = value >= scroll->maximum() - 2;
    });
    connect(scroll, &QScrollBar::rangeChanged, this, [this, scroll](int, int maximum) {
        if (followHistory) scroll->setValue(maximum);
    });
    connect(transcript, &QTextBrowser::anchorClicked, this, [this, scroll](const QUrl& link) {
        if (link != QUrl("director:earlier") || historyStart == 0) return;
        const auto oldEnd = scroll->maximum();
        const auto oldPosition = scroll->value();
        historyStart = qMax<qsizetype>(0, historyStart - historyPage);
        renderHistory();
        // Keep the previously visible message in place when prepending a page.
        scroll->setValue(oldPosition + scroll->maximum() - oldEnd);
    });

    proposal = new QPlainTextEdit(this);
    proposal->setReadOnly(true);
    proposal->setAccessibleName(tr("Proposed edits and affected timeline ranges"));
    proposal->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    proposal->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    proposal->setStyleSheet("QPlainTextEdit{background:#142524; border:1px solid #2D554D; color:#DDF9F0; padding:2px 4px;}"
                            "QPlainTextEdit:focus{border-color:#57E3BF;}");
    proposal->setMinimumSize(80, 31);
    proposal->setMaximumHeight(145);
    layout->addWidget(proposal, 3);

    auto* decisions = row();
    proposalCount = smallLabel(tr("Pending review"));
    proposalCount->setProperty("role", "accent");
    reject = new QPushButton(tr("Reject"), this);
    reject->setToolTip(tr("Discard this proposal without applying it"));
    apply = new QPushButton(tr("Apply"), this);
    apply->setToolTip(tr("Apply the reviewed edits to the timeline"));
    apply->setProperty("primary", true);
    apply->setFixedHeight(28);
    reject->setFixedHeight(28);
    decisions->addWidget(proposalCount, 1);
    decisions->addWidget(reject);
    decisions->addWidget(apply);

    auto* status = row();
    activityLabel = smallLabel(tr("Director status"));
    status->addWidget(activityLabel, 1);
    retry = new QPushButton(tr("Retry"), this);
    retry->setToolTip(tr("Regenerate the last request with its original files"));
    retry->setAccessibleName(tr("Regenerate the last request"));
    retry->setFixedHeight(26);
    undo = new QPushButton(this);
    redo = new QPushButton(this);
    EditorStyle::decorate(undo, Symbol::Undo, tr("Undo the last edit"), true);
    EditorStyle::decorate(redo, Symbol::Redo, tr("Redo the last edit"), true);
    for (auto* button : {undo, redo}) button->setFixedSize(25, 25);
    for (auto* button : {retry, undo, redo}) status->addWidget(button);

    auto* files = row();
    attachmentsLabel = smallLabel(tr("Reference attachments"));
    clearFiles = new QPushButton(this);
    EditorStyle::decorate(clearFiles, Symbol::Close, tr("Clear all attached files"), true);
    clearFiles->setFixedSize(23, 21);
    files->addWidget(attachmentsLabel, 1);
    files->addWidget(clearFiles);

    composer = new QPlainTextEdit(this);
    composer->setPlaceholderText(tr("Describe an edit…"));
    composer->setAccessibleName("AI Director instruction");
    composer->setToolTip(tr("Enter sends. Shift+Enter starts a new line. Limit 4,000 characters."));
    composer->setTabChangesFocus(true);
    composer->document()->setDocumentMargin(1.);
    composer->setMinimumSize(80, 42);
    composer->setMaximumHeight(79);
    composer->setStyleSheet("QPlainTextEdit{padding:2px 4px;}");
    composer->installEventFilter(this);
    layout->addWidget(composer, 2);
    auto* compose = row();
    attach = new QPushButton(tr("Attach"), this);
    EditorStyle::decorate(attach, Symbol::Add, tr("Attach local reference files"));
    analyze = new QPushButton(tr("Analyze music"), this);
    analyze->setToolTip(tr("Find beats and transients in the selected audio"));
    cancel = new QPushButton(tr("Stop"), this);
    cancel->setToolTip(tr("Stop the current Director request"));
    cancel->setStyleSheet("QPushButton{background:#43292C; border-color:#754346; color:#FFBCB7; font-weight:600;}"
                          "QPushButton:hover{background:#66383A;}");
    sendButton = new QPushButton(tr("Send"), this);
    sendButton->setProperty("primary", true);
    sendButton->setToolTip(tr("Send instruction (Enter)"));
    compose->addWidget(attach);
    compose->addWidget(analyze);
    compose->addStretch();
    compose->addWidget(cancel);
    compose->addWidget(sendButton);
    for (auto* button : {attach, analyze, cancel, sendButton}) button->setFixedHeight(30);

    connect(refreshModels, &QPushButton::clicked, this, &DirectorChat::discoverModels);
    connect(models, &QComboBox::activated, this, [this] {
        ++modelChoiceRevision;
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
    activity = tr("Ready");
    renderHistory();
    setProposal({});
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
            if (!key->isAutoRepeat()) send();
            return true;
        }
    }
    if (event->type() == QEvent::Resize || event->type() == QEvent::Show) {
        if (watched == contextLabel) updateContext();
        if (watched == attachmentsLabel || watched == activityLabel) updateLabels();
    }
    return QWidget::eventFilter(watched, event);
}

void DirectorChat::showHistory(const QList<DirectorMessage>& messages)
{
    if (history == messages) return;
    auto* scroll = transcript->verticalScrollBar();
    const int position = scroll->value();
    const bool append = !history.isEmpty() && messages.size() > history.size()
        && std::equal(history.cbegin(), history.cend(), messages.cbegin());
    // The project discards the oldest item when it reaches its history cap.
    const bool rotated = history.size() == DirectorMessage::maxHistory && messages.size() == history.size()
        && std::equal(history.cbegin() + 1, history.cend(), messages.cbegin());
    const bool follow = (!append && !rotated) || followHistory
        || (!messages.isEmpty() && messages.last().role == "user");
    auto appendFrom = append ? history.size() : qsizetype(-1);
    if (rotated && historyStart > 1) {
        --historyStart;
        appendFrom = messages.size() - 1;
    }
    history = messages;
    if (appendFrom < 0 || (follow && history.size() - historyStart > 2 * historyPage)) {
        historyStart = qMax<qsizetype>(0, history.size() - historyPage);
        appendFrom = -1;
    }
    renderHistory(appendFrom);
    followHistory = follow;
    scroll->setValue(follow ? scroll->maximum() : position);
}

void DirectorChat::renderHistory(qsizetype appendFrom)
{
    // Only the newest page needs layout when opening a large project. Earlier
    // messages remain available in this view and all are retained in the project.
    if (appendFrom < 0) {
        transcript->clear();
        appendFrom = historyStart;
    }
    QTextCursor cursor(transcript->document());
    cursor.movePosition(QTextCursor::End);
    cursor.beginEditBlock();
    const auto paragraph = [&](const QString& text, const QColor& color, bool bold, int gap,
                               const QString& details = {}, bool earlier = false) {
        QTextBlockFormat block;
        if (!cursor.atStart()) {
            block.setTopMargin(gap);
            cursor.insertBlock(block);
        }
        QTextCharFormat style;
        style.setForeground(color);
        style.setFontWeight(bold ? QFont::DemiBold : QFont::Normal);
        if (!details.isEmpty()) style.setToolTip(tooltip(details));
        if (earlier) {
            style.setAnchor(true);
            style.setAnchorHref("director:earlier");
            style.setFontUnderline(true);
        }
        // User content is always literal text. No embedded resources or links.
        cursor.insertText(text, style);
    };
    const QColor ink(0xf1f3f7), muted(0xa4aab6), mint(0x57e3bf);
    if (history.isEmpty()) {
        paragraph(tr("Start with a selected clip"), ink, true, 0);
        paragraph(tr("Try “Add an impact here” or “Camera shake on every other beat”."), ink, false, 6);
        paragraph(tr("Direct commands can edit immediately. Use Apply for proposed changes."), muted, false, 10);
    }
    if (cursor.atStart() && historyStart > 0)
        paragraph(tr("Show earlier messages"), mint, false, 0, {}, true);
    for (qsizetype i = appendFrom; i < history.size(); ++i) {
        const auto& message = history.at(i);
        const bool user = message.role == "user";
        paragraph(user ? tr("You") : tr("AI Director"), user ? QColor(0xabcdf4) : mint, true, 12);
        paragraph(message.text, ink, false, 2);
        if (!message.attachments.isEmpty()) {
            QStringList names;
            for (const auto& path : message.attachments)
                names.append(QFileInfo(path).fileName());
            paragraph(names.join(" · "), muted, false, 4, message.attachments.join('\n'));
        }
    }
    cursor.endEditBlock();
}

void DirectorChat::setContext(const QString& value)
{
    if (context == value) return;
    context = value;
    // Playback may update much more often than a status line needs layout.
    // Show the first position immediately, then coalesce to the latest one.
    if (isVisible() && !contextDelay.isActive()) {
        updateContext();
        contextDelay.start();
    }
}

void DirectorChat::updateContext()
{
    if (!contextLabel->isVisible()) return;
    auto text = context;
    if (text.startsWith("Playhead ") && contextLabel->fontMetrics().horizontalAdvance(text) > contextLabel->width())
        text.remove(0, 9);
    compactLine(contextLabel, text, context);
}

void DirectorChat::setActivity(const QString& value)
{
    if (activity == value) return;
    activity = value;
    updateLabels();
}

void DirectorChat::setProposal(const QJsonArray& actions, const QString& summary)
{
    hasProposal = !actions.isEmpty();
    auto text = describeDirectorActions(actions);
    if (hasProposal && !summary.isEmpty()) text += "\n\n" + summary;
    proposal->setPlainText(text);
    proposal->verticalScrollBar()->setValue(0);
    proposalCount->setText(tr("%1 to review").arg(actions.size()));
    proposal->setVisible(hasProposal);
    proposalCount->setVisible(hasProposal);
    apply->setVisible(hasProposal);
    reject->setVisible(hasProposal);
    updateControls();
}

void DirectorChat::setBusy(bool active)
{
    processing = active;
    updateControls();
}

bool DirectorChat::resetToDefaults()
{
    if (busy() || !isEnabled()) return false;
    QSettings store;
    for (const auto* key : {"director/model", "director/port", "director/visionQuality"})
        store.remove(key);
    store.sync();
    if (store.status() != QSettings::NoError) {
        setActivity(tr("Could not save the default model and vision settings."));
        return false;
    }
    // Let outstanding discovery replies populate the list, but never
    // reselect the old model after the user's explicit reset.
    ++modelChoiceRevision;
    models->setCurrentIndex(0);
    const QSignalBlocker quiet(visionProfile);
    visionProfile->setCurrentIndex(defaultVisionQuality);
    return true;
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
    attachmentsLabel->setToolTip({});
    attachmentsLabel->setAccessibleDescription({});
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
    if (busy() || instruction.isEmpty() || instruction.size() > instructionLimit)
        return;
    const auto files = attachments;
    composer->clear();
    clearAttachments();
    emit instructionSent(instruction, files);
}

void DirectorChat::chooseAttachments()
{
    const auto paths = pickMediaFiles(this, "Attach local reference files", {},
        "Media and text (*.mp4 *.mov *.mkv *.webm *.wav *.mp3 *.flac *.jpg *.png *.webp *.txt *.srt *.lrc);;All files (*)", true);
    bool overflow = false;
    for (const auto& path : paths) {
        if (path.isEmpty() || attachments.contains(path)) continue;
        if (attachments.size() >= DirectorMessage::maxAttachments || path.size() > DirectorMessage::maxAttachmentLength)
            overflow = true;
        else
            attachments.append(path);
    }
    if (overflow) setActivity(tr("Some files were skipped. Use up to %1 files with paths of at most %2 characters.")
        .arg(DirectorMessage::maxAttachments).arg(DirectorMessage::maxAttachmentLength));
    updateControls();
}

void DirectorChat::discoverModels()
{
    const QSettings settings;
    const auto wanted = selectedModel().isEmpty() ? settings.value("director/model").toString() : selectedModel();
    const int wantedPort = selectedPort() ? selectedPort() : settings.value("director/port").toInt();
    models->clear();
    models->addItem(tr("Auto · local"));
    const int choice = modelChoiceRevision;
    const int revision = ++discoveryRevision;
    for (const int port : cazyOllamaPorts()) {
        auto* reply = network.get(cazyOllamaRequest(port, "tags", 2500));
        connect(reply, &QNetworkReply::finished, this, [this, reply, revision, port, wanted, wantedPort, choice] {
            if (revision != discoveryRevision || reply->error() != QNetworkReply::NoError || !reply->isReadable()) {
                reply->deleteLater();
                return;
            }
            const auto entries = QJsonDocument::fromJson(reply->readAll()).object().value("models").toArray();
            reply->deleteLater();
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
                models->setItemData(index, tooltip(models->itemText(index)), Qt::ToolTipRole);
                if (choice == modelChoiceRevision && name == wanted && port == wantedPort)
                    models->setCurrentIndex(index);
            }
        });
    }
}

void DirectorChat::updateLabels()
{
    if (!composer) return;
    const bool limit = !busy() && overLimitBy > 0;
    const auto message = limit ? tr("Over the 4,000 character limit by %1.").arg(overLimitBy) : activity.simplified();
    const auto metrics = activityLabel->fontMetrics();
    const int width = activityLabel->width();
    const auto first = metrics.elidedText(message, Qt::ElideRight, width);
    const bool multiline = first.size() >= 3 && first != message;
    activityLabel->setFixedHeight(multiline ? 34 : 18);
    if (multiline) {
        int split = int(first.size()) - 1;
        const int space = int(message.lastIndexOf(' ', split));
        if (space > split / 2) split = space;
        activityLabel->setText(message.left(split) + '\n'
            + metrics.elidedText(message.mid(split).trimmed(), Qt::ElideRight, width));
        activityLabel->setToolTip(tooltip(message));
        activityLabel->setAccessibleDescription(message);
    } else {
        compactLine(activityLabel, message);
    }
    const auto color = limit ? "#FFAD9E" : busy() ? "#B4D7FF"
        : message == "Ready" || message == "Edits applied." ? "#75E7CD" : "#D9DFE9";
    const auto style = QStringLiteral("color:%1;").arg(color);
    if (activityLabel->styleSheet() != style) activityLabel->setStyleSheet(style);
    if (!attachments.isEmpty()) {
        const auto firstName = QFileInfo(attachments.first()).fileName();
        const auto count = attachments.size() == 1 ? QString{} : tr("%1 files · ").arg(attachments.size());
        const auto names = attachmentsLabel->fontMetrics().elidedText(count + firstName, Qt::ElideMiddle, attachmentsLabel->width());
        compactLine(attachmentsLabel, names, attachments.join('\n'));
    }
}

void DirectorChat::updateControls()
{
    const auto prompt = composer->toPlainText().trimmed();
    overLimitBy = qMax<qsizetype>(0, prompt.size() - instructionLimit);
    const bool idle = !busy();
    sendButton->setEnabled(idle && !prompt.isEmpty() && !overLimitBy);
    sendButton->setVisible(idle);
    apply->setEnabled(idle && hasProposal);
    reject->setEnabled(idle && hasProposal);
    retry->setEnabled(idle && canRegenerate);
    retry->setVisible(idle && canRegenerate);
    for (auto* button : {undo, redo}) {
        button->setEnabled(idle);
        button->setVisible(idle);
    }
    refreshModels->setEnabled(idle);
    resetOptions->setEnabled(idle);
    models->setEnabled(idle);
    visionProfile->setEnabled(idle);
    analyze->setEnabled(idle);
    cancel->setVisible(!idle);
    cancel->setEnabled(!idle);
    clearFiles->setVisible(!attachments.isEmpty());
    attachmentsLabel->setVisible(!attachments.isEmpty());
    attach->setEnabled(attachments.size() < DirectorMessage::maxAttachments);
    updateLabels();
}

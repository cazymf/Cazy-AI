#include "local_edit_planner.h"
#include "creative_tools.h"
#include "edit_project.h"
#include "ollama_request.h"

#include <QJsonDocument>
#include <QFileInfo>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>
#include <algorithm>

LocalEditPlanner::LocalEditPlanner(QObject* parent) : QObject(parent)
{
    network.setProxy(QNetworkProxy::NoProxy);
}

QJsonArray directCopilotCommand(const QString& instruction, const CopilotContext& context)
{
    static const QRegularExpression punctuation("[.!?]+$");
    auto command = instruction.simplified().toLower().remove(punctuation);
    if (command == "undo" || command == "undo that" || command == "undo that last change" || command == "undo last change")
        return {QJsonObject{{"tool", "history.undo"}}};
    if (command == "redo" || command == "redo that" || command == "redo that last change")
        return {QJsonObject{{"tool", "history.redo"}}};
    if (command == "cut here" || command == "split here" || command == "split at the playhead")
        return {QJsonObject{{"tool", "clip.split"}, {"parameters", QJsonObject{{"timelineMs", context.playheadMs}}}}};
    if (command == "duplicate this clip" || command == "duplicate the selected clip" || command == "duplicate clip")
        return {QJsonObject{{"tool", "clip.duplicate"}}};
    if (command == "remove transition" || command == "remove the transition" || command == "remove this transition"
        || command == "turn this transition into a cut")
        return {QJsonObject{{"tool", "transition.remove"}}};
    if (command == "slow this down on the beat"
        || command == "add a speed ramp on the beat" || command == "ramp speed on the beat")
        return {QJsonObject{{"tool", "clip.beatRamp"}, {"parameters", QJsonObject{{"impactMs", context.playheadMs}}}}};
    if (command == "slow this plunge down on the bass drop" || command == "slow this down on the bass hit")
        return {QJsonObject{{"tool", "clip.beatRamp"}, {"parameters", QJsonObject{{"impactMs", context.playheadMs}, {"bassHit", true}}}}};
    if (command == "remove the speed ramp" || command == "reset velocity")
        return {QJsonObject{{"tool", "clip.velocity"}, {"parameters", QJsonObject{{"points", QJsonArray{}}}}}};
    if (command == "enable rife" || command == "use rife interpolation" || command == "use rife")
        return {QJsonObject{{"tool", "clip.velocityMotion"}, {"parameters", QJsonObject{{"rife", true}}}}};
    if (command == "disable interpolation" || command == "disable optical flow" || command == "disable rife")
        return {QJsonObject{{"tool", "clip.velocityMotion"}, {"parameters", QJsonObject{{"interpolate", false}}}}};
    static const QRegularExpression hit(
        R"(^(?:add |apply |give me |put |sync )?(?:an? )?(impact punch|impacts?|prismatic burst|burst|camera shake|camera recoil|shake|rush focus|dream bloom|manga rush|anime impact|shock ?waves?|shock rings?)(?: here| at the playhead| (?:on|to) (?:the |each |every )?(?:(other|second|third|fourth|\d{1,2})(?:nd|rd|th|st)? )?(beat|bass hit|transient)s?)?( (?:with|without) flash)?$)");
    if (const auto match = hit.match(command); match.hasMatch()) {
        const auto name = match.captured(1);
        const auto style = name.contains("burst") ? "impact.burst"
            : name.startsWith("shock") ? "impact.wave"
            : name == "manga rush" || name == "anime impact" ? "impact.manga"
            : name.contains("shake") || name.contains("recoil") ? "impact.recoil"
            : name == "dream bloom" ? "impact.dream" : name == "rush focus" ? "impact.rush" : "impact.strike";
        if (!match.captured(3).isEmpty()) {
            const auto ordinal = match.captured(2);
            const int every = ordinal.isEmpty() ? 1 : ordinal == "other" || ordinal == "second" ? 2
                : ordinal == "third" ? 3 : ordinal == "fourth" ? 4 : ordinal.toInt();
            const int rhythm = match.captured(3) == "beat" ? 1 : match.captured(3) == "bass hit" ? 2 : 3;
            return {QJsonObject{{"tool", QString::fromLatin1(style) + ".sync"}, {"parameters", QJsonObject{
                {"rhythm", rhythm}, {"every", every}, {"flash", match.captured(4) == " with flash"}}}}};
        }
        return {QJsonObject{{"tool", style}, {"parameters", QJsonObject{
            {"impactMs", context.playheadMs}, {"flash", match.captured(4) != " without flash"}}}}};
    }
    if (command == "enable optical flow" || command == "use optical flow interpolation")
        return {QJsonObject{{"tool", "clip.velocityMotion"}, {"parameters", QJsonObject{{"interpolate", true}}}}};
    if (command == "add cinematic motion blur" || command == "add smooth motion blur")
        return {QJsonObject{{"tool", "clip.velocityMotion"}, {"parameters", QJsonObject{{"shutter", 180}}}}};
    if (command == "make the text more cinematic" || command == "give the lyrics a cinematic style")
        return {QJsonObject{{"tool", "text.style"}, {"parameters", QJsonObject{
            {"color", "#fff4de"}, {"gradientEnd", "#e4a46a"}, {"outlineWidth", 3},
            {"glowRadius", 8}, {"glowColor", "#de7328"}, {"animation", "rise"},
            {"wholeTrack", command == "give the lyrics a cinematic style"}}}}};
    if (command == "animate each word")
        return {QJsonObject{{"tool", "text.style"}, {"parameters", QJsonObject{{"animation", "pop"}, {"wholeTrack", true}}}}};
    if (command == "animate each character" || command == "add a typewriter reveal")
        return {QJsonObject{{"tool", "text.style"}, {"parameters", QJsonObject{{"revealMs", 600}}}}};
    // Keep quoted text verbatim; normalizing the entire command would alter case and spacing.
    static const QRegularExpression overlay(
        R"rx(^(?:add|create|insert|put)\s+(?:a\s+)?(?:text(?:\s+overlay)?|title|caption)\s*(?:(?:on\s+top\s+of|above|on|over|to)\s+(?:the\s+|this\s+|selected\s+|the\s+selected\s+)?clip\s*)?(?:(?:that\s+)?(?:says?|saying|reading|with\s+text)\s*)?["“]([^"”]{1,4096})["”]\s*[.!?]?$)rx",
        QRegularExpression::CaseInsensitiveOption);
    const auto titleRequest = overlay.match(instruction.trimmed());
    if (titleRequest.hasMatch())
        return {QJsonObject{{"tool", "text.add"}, {"parameters", QJsonObject{
            {"text", titleRequest.captured(1)}, {"position", command.contains("on top of") || command.contains("above") ? "top" : "center"}}}}};
    static const QRegularExpression fontChange(
        R"(^(?:change|set) (?:the )?font to ([^\r\n]{1,128}?)(?: and animate each word)?[.!?]?$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto font = fontChange.match(instruction.simplified());
    if (font.hasMatch()) {
        QJsonObject style{{"font", font.captured(1).trimmed()}};
        if (command.endsWith("and animate each word")) {
            style.insert("animation", "pop");
            style.insert("wholeTrack", true);
        }
        return {QJsonObject{{"tool", "text.style"}, {"parameters", style}}};
    }
    static const QRegularExpression beatCut(
        R"(^cut (?:(?:this|the) (?:section|clip|footage) |selected footage )?(?:on|to) (?:the )?(?:beats?|music)$)");
    if (beatCut.match(command).hasMatch() && context.rangeStartMs >= 0 && context.rangeEndMs > context.rangeStartMs)
        return {QJsonObject{{"tool", "clip.cutAtBeats"}, {"parameters", QJsonObject{
            {"startMs", context.rangeStartMs}, {"endMs", context.rangeEndMs}}}}};
    if (context.rangeStartMs >= 0 && context.rangeEndMs > context.rangeStartMs) {
        const bool cut = command == "cut this section" || command == "delete selected region";
        if (cut || command == "keep only this section" || command == "trim to selected region")
            return {QJsonObject{{"tool", cut ? "clip.cutRange" : "clip.trimRange"}, {"parameters",
                QJsonObject{{"startMs", context.rangeStartMs}, {"endMs", context.rangeEndMs}}}}};
    }
    static const QRegularExpression basicEffect(
        R"(^(?:add|apply) (?:an? |the )?(.+?)(?: (?:to|on) (?:the )?selected clip)?(?:[.] use (?:the )?default (?:strength|intensity))?$)");
    const auto effectRequest = basicEffect.match(command);
    if (effectRequest.hasMatch()) {
        auto name = effectRequest.captured(1);
        if (name == "cinematic vignette")
            name = "vignette";
        for (const auto& effect : creativeTools())
            if (name == QString::fromUtf8(effect.description).toLower())
                return {QJsonObject{{"tool", effect.id}}};
    }
    return {};
}

void LocalEditPlanner::request(const EditProject& project, int selection, const QString& instruction,
    const CopilotContext& editor)
{
    snapshot = project;
    snapshotSelection = selection;
    auto direct = directCopilotCommand(instruction, editor);
    if (!direct.isEmpty()) {
        QString error;
        if (validateCopilotPlan(snapshot, snapshotSelection, direct, error))
            emit planned(direct, "Cazy AI");
        else
            emit failed(error);
        return;
    }
    if (instruction.trimmed().isEmpty() || instruction.size() > 4000 || project.clips.isEmpty()) {
        emit failed("Enter an instruction of up to 4,000 characters for a project with clips.");
        return;
    }
    const auto serialized = localPlanningContext(project, selection, editor, instruction);
    if (serialized.isEmpty()) {
        emit failed("The tool catalog exceeds the local planning budget. Use a direct editing command.");
        return;
    }
    auto ports = cazyOllamaPorts();
    if (editor.port != 0 && ports.contains(editor.port))
        ports = {editor.port};
    emit activity("Checking the local model...");
    discover(ports, serialized, instruction, editor.model);
}

// The planner only needs a readable inventory. Keep the authoritative
// manifest and the structured reply schema unchanged for validation.
static void compactPlannerParameters(QJsonObject& tool)
{
    const auto primary = tool.take("parameter").toObject();
    auto fields = tool.take("parameters").toArray();
    if (!primary.isEmpty())
        fields.prepend(primary);
    QJsonObject parameters;
    for (const auto& field : std::as_const(fields)) {
        const auto spec = field.toObject();
        const auto name = spec.value("name").toString();
        auto type = spec.value("type").toString();
        if (spec.contains("minimum") && spec.contains("maximum"))
            type += QString(" [%1,%2]").arg(spec.value("minimum").toVariant().toString(),
                                             spec.value("maximum").toVariant().toString());
        if (spec.contains("choices")) {
            QStringList choices;
            for (const auto& option : spec.value("choices").toArray())
                choices.append(option.toString());
            type += (spec.value("partialList").toBool() ? " examples " : " choices ") + choices.join('|');
        }
        if (spec.value("required").toBool())
            type += " required";
        if (spec.contains("default"))
            type += " default " + spec.value("default").toVariant().toString();
        parameters.insert(name, type);
    }
    if (!parameters.isEmpty())
        tool.insert("parameters", parameters);
    if (tool.take("keyframes").toBool())
        tool.insert("keyframeParameter", primary.value("name"));
}

QByteArray localPlanningContext(const EditProject& project, int selection, const CopilotContext& editor,
                               const QString& instruction)
{
    QJsonArray timeline;
    for (int index = 0; index < project.clips.size(); ++index) {
        const auto& clip = project.clips[index];
        QJsonArray effects;
        for (const auto& effect : clip.creativeEffects)
            effects.append(effect.id);
        QJsonArray velocity;
        for (const auto& point : clip.velocity)
            velocity.append(QJsonObject{{"sourceMs", point.sourceMs}, {"rate", point.rate}});
        timeline.append(QJsonObject{{"clipIndex", index}, {"track", clip.track},
            {"asset", clip.isTitle() ? clip.title.left(120) : QFileInfo(clip.path).fileName().left(120)},
            {"effects", effects}, {"transition", clip.transitionStyle},
            {"timelineMs", clip.timelineStartMs}, {"durationMs", clip.durationMs()},
            {"inMs", clip.startMs}, {"outMs", clip.endMs}, {"isTitle", clip.isTitle()},
            {"constantSpeed", clip.speed}, {"velocity", velocity}, {"motionInterpolation", clip.motionInterpolation},
            {"rifeInterpolation", clip.rifeInterpolation},
            {"velocityShutter", clip.velocityShutter}});
        if (clip.isTitle() && index == selection) {
            auto current = timeline.last().toObject();
            const auto& style = clip.titleStyle;
            current.insert("titleStyle", QJsonObject{{"font", style.family}, {"color", clip.titleColor},
                {"gradientEnd", style.gradientEnd}, {"glowRadius", style.glowRadius},
                {"outlineWidth", style.outlineWidth}, {"revealMs", style.revealMs}});
            timeline.replace(timeline.size() - 1, current);
        }
    }
    QJsonObject context{{"selected", selection}, {"timeline", timeline}, {"playheadMs", editor.playheadMs},
        {"videoTracks", project.videoTracks}, {"audioTracks", project.audioTracks},
        {"registry", creativeManifest()}};
    if (editor.rangeStartMs >= 0 && editor.rangeEndMs > editor.rangeStartMs)
        context.insert("selectedRange", QJsonObject{{"startMs", editor.rangeStartMs}, {"endMs", editor.rangeEndMs}});
    const auto beats = timelineBeats(project);
    const auto first = std::lower_bound(beats.cbegin(), beats.cend(),
        editor.rangeStartMs >= 0 ? editor.rangeStartMs : qMax<qint64>(0, editor.playheadMs - 15000));
    QJsonArray nearbyBeats;
    for (auto beat = first; beat != beats.cend() && nearbyBeats.size() < 128; ++beat)
        nearbyBeats.append(*beat);
    if (!nearbyBeats.isEmpty())
        context.insert("detectedBeatTimesMs", nearbyBeats);
    QJsonArray assets;
    for (const auto& path : project.media.mid(0, 48))
        assets.append(QFileInfo(path).fileName().left(120));
    if (!assets.isEmpty())
        context.insert("projectAssets", assets);
    QJsonArray references;
    for (const auto& path : editor.attachments)
        references.append(QFileInfo(path).fileName().left(120));
    if (!references.isEmpty())
        context.insert("referenceFiles", references);
    if (!editor.conversation.isEmpty())
        context.insert("recentConversation", editor.conversation);
    constexpr qsizetype budget = 24'000;
    const auto encode = [&] { return QJsonDocument(context).toJson(QJsonDocument::Compact); };
    auto serialized = encode();
    if (serialized.size() <= budget)
        return serialized;

    // Keep the full validation schema. In the model's short description,
    // collapse repeated metadata and rank transition IDs by the prompt.
    auto registry = context.take("registry").toObject();
    auto tools = registry.value("tools").toArray();
    QJsonArray easings;
    for (qsizetype i = 0; i < tools.size(); ++i) {
        auto tool = tools.at(i).toObject();
        for (const auto* key : {"input", "output", "renderer", "undo", "category"})
            tool.remove(key);
        const auto modes = tool.take("easing").toArray();
        if (!modes.isEmpty()) easings = modes;
        if (tool.value("id") == QStringLiteral("transition.library")) {
            auto parameters = tool.value("parameters").toArray();
            auto style = parameters.first().toObject();
            const auto known = style.value("choices").toArray();
            auto words = instruction.toCaseFolded();
            words.remove(QRegularExpression("[^a-z0-9]"));
            QList<QPair<int, QString>> candidates;
            for (const auto& entry : known) {
                const auto id = entry.toString();
                auto match = id.section('.', -1).toCaseFolded();
                match.remove(QRegularExpression("[^a-z0-9]"));
                if (match.size() >= 3 && words.contains(match))
                    candidates.append({int(match.size()), id});
            }
            std::stable_sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            QStringList examples;
            if (selection >= 0 && selection < project.clips.size() && !project.clips.at(selection).transitionStyle.isEmpty())
                examples.append(project.clips.at(selection).transitionStyle);
            for (const auto& item : std::as_const(candidates)) {
                if (examples.size() >= 24) break;
                if (!examples.contains(item.second)) examples.append(item.second);
            }
            for (const QString& id : {QString("fade"), QString("slideleft"), QString("wipeleft"), QString("gpu.CrossWarp"),
                    QString("gpu.CrossZoom"), QString("circleopen"), QString("dissolve"), QString("smoothright")})
                if (known.contains(id) && !examples.contains(id)) examples.append(id);
            style.insert("choices", QJsonArray::fromStringList(examples));
            style.insert("partialList", true);
            parameters.replace(0, style);
            tool.insert("parameters", parameters);
        }
        compactPlannerParameters(tool);
        tools.replace(i, tool);
    }
    registry.insert("easing", easings);
    registry.insert("tools", tools);
    context.insert("registry", registry);
    serialized = encode();
    if (serialized.size() <= budget)
        return serialized;

    // Preserve original global clip indexes, prioritizing selection, marked range
    // and playhead proximity. Explicitly tell the model that unseen clips exist.
    QList<int> order;
    for (int i = 0; i < project.clips.size(); ++i)
        order.append(i);
    const auto distance = [&](int i) -> qint64 {
        if (i == selection) return -2;
        const auto& clip = project.clips.at(i);
        if (editor.rangeStartMs >= 0 && editor.rangeEndMs > editor.rangeStartMs
            && clip.timelineStartMs < editor.rangeEndMs && clip.timelineEndMs() > editor.rangeStartMs)
            return -1;
        return qMax<qint64>(0, qMax(clip.timelineStartMs - editor.playheadMs, editor.playheadMs - clip.timelineEndMs()));
    };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return distance(a) < distance(b); });
    context.insert("totalClipCount", timeline.size());
    context.insert("timelineIsPartial", true);
    context.insert("timeline", QJsonArray{});
    const auto selectedBytes = selection >= 0 && selection < timeline.size()
        ? QJsonDocument(timeline.at(selection).toObject()).toJson(QJsonDocument::Compact).size() : 0;
    if (encode().size() + selectedBytes > budget) {
        context.remove("recentConversation");
        context.remove("projectAssets");
    }
    if (encode().size() + selectedBytes > budget) context.remove("referenceFiles");
    const auto fixedBytes = encode().size();
    if (fixedBytes + selectedBytes > budget) return {};
    auto remaining = budget - fixedBytes;
    QJsonArray visible;
    for (const auto index : order) {
        const auto cost = QJsonDocument(timeline.at(index).toObject()).toJson(QJsonDocument::Compact).size()
            + (visible.isEmpty() ? 0 : 1);
        if (cost > remaining) {
            // Never silently omit the selected clip.
            if (index == selection) return {};
            continue;
        }
        visible.append(timeline.at(index));
        remaining -= cost;
        if (remaining < 100) break;
    }
    context.insert("timeline", visible);
    return encode();
}

void LocalEditPlanner::discover(const QList<int>& ports, const QByteArray& context, const QString& instruction, const QString& requestedModel)
{
    if (ports.isEmpty()) {
        emit failed(requestedModel.isEmpty() ? "No compatible local Ollama model was found."
            : "The selected local model is unavailable.");
        return;
    }
    const int port = ports.first();
    auto* reply = network.get(cazyOllamaRequest(port, "tags", 2500));
    connect(reply, &QNetworkReply::finished, this, [this, reply, ports, port, context, instruction, requestedModel] {
        const auto available = QJsonDocument::fromJson(reply->readAll()).object().value("models").toArray();
        const auto ok = reply->error() == QNetworkReply::NoError;
        reply->deleteLater();
        const QString preferred = requestedModel.isEmpty() ? "qwen2.5-coder:7b" : requestedModel;
        QString model;
        constexpr qint64 limit = 12LL * 1024 * 1024 * 1024;
        qint64 smallest = limit;
        if (ok) {
            for (const auto& item : available) {
                const auto data = item.toObject();
                const auto name = data.value("name").toString();
                const auto size = data.value("size").toInteger();
                if (name.isEmpty() || name.contains("cloud", Qt::CaseInsensitive)
                    || !data.value("remote_host").toString().isEmpty() || size <= 0 || size > limit)
                    continue;
                if (name == preferred) {
                    model = name;
                    break;
                }
                if (requestedModel.isEmpty() && size <= smallest) {
                    model = name;
                    smallest = size;
                }
            }
        }
        if (model.isEmpty()) {
            discover(ports.mid(1), context, instruction, requestedModel);
            return;
        }
        emit activity("Analyzing timeline context with " + model + "Ã¢â‚¬Â¦");
        generate(port, model, context, instruction);
    });
}

void LocalEditPlanner::generate(int port, const QString& model, const QByteArray& context, const QString& instruction,
    int retry, const QString& feedback)
{
    static const auto format = creativeActionSchema();
    const auto system = QStringLiteral("Plan edits using only the supplied registry. Return an actions array. "
        "Use the supplied original clip indexes, never array positions. If timelineIsPartial is true, only plan edits for visible clips; do not claim whole-project coverage. Only perform requested edits. An empty array means no supported edit. "
        "Use the selected clip by default. Use clipIndex for an explicit clip or targetTimelineMs with optional targetTrack. "
        "Resolve here to playheadMs and this section to selectedRange. Never invent a range, beat, frame, or offset. "
        "Use history.undo or history.redo alone, without a clip target. Use parameter names and units from the registry. "
        "You can see metadata and detected beat timestamps only. Reference files are supplied as local names, not decoded media. Never claim to have inspected their frames or audio.\n") + QString::fromUtf8(context);
    const auto requestText = feedback.isEmpty() ? instruction
        : instruction + "\nThe previous proposal was rejected: " + feedback.left(2000)
            + "\nReturn a corrected proposal. Use the registered default when no strength was requested.";
    const QJsonObject body{{"model", model}, {"stream", false}, {"format", format},
        {"options", QJsonObject{{"temperature", 0}, {"num_predict", 1500}, {"num_ctx", 8192}}},
        {"messages", QJsonArray{QJsonObject{{"role", "system"}, {"content", system}},
            QJsonObject{{"role", "user"}, {"content", requestText}}}}};
    auto* reply = network.post(cazyOllamaRequest(port, "chat", 90000), QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, model, port, context, instruction, retry] {
        const auto response = QJsonDocument::fromJson(reply->readAll()).object();
        const auto ok = reply->error() == QNetworkReply::NoError;
        const auto error = response.value("error").toString(reply->errorString());
        reply->deleteLater();
        if (!ok) {
            emit failed(error);
            return;
        }
        const auto content = response.value("message").toObject().value("content").toString();
        auto actions = QJsonDocument::fromJson(content.toUtf8()).object().value("actions").toArray();
        QString validationError;
        if (validateCopilotPlan(snapshot, snapshotSelection, actions, validationError)) {
            emit planned(actions, model);
        } else if (retry < 2) {
            emit activity(QString("Correcting the proposed edits (%1 of 2)â€¦").arg(retry + 1));
            generate(port, model, context, instruction, retry + 1,
                validationError + "\nPrevious response: " + content.left(1000));
        } else {
            emit failed("The Director could not validate the edit after correction. " + validationError);
        }
    });
}

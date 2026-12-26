#include "fight_direction.h"

#include "media_picker.h"
#include "ollama_request.h"
#include "storage_paths.h"
#include "video_export.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <cstdio>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
QLabel* copyLabel(const QString& text={})
{
    auto* label=new QLabel(text);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    label->setProperty("role","muted");
    return label;
}

QString localChoice(const QJsonArray& candidates, const QString& requested)
{
    if (!requested.isEmpty()) return cazyWriterChoice(candidates,requested);
    // Rank by measured action order, turn-taking and reaction assignment.
    for (auto name:{"gemma4:12b","ministral-3:14b","qwen3.5:9b","qwen2.5-coder:7b"}) {
        const auto hit=cazyWriterChoice(candidates,name);
        if (!hit.isEmpty()) return hit;
    }
    return cazyWriterChoice(candidates);
}

QString pretty(QString text)
{
    text.replace('_',' ');
    if (!text.isEmpty()) text[0]=text.at(0).toUpper();
    return text;
}

double durationHint(const QString& prompt)
{
    static const QRegularExpression duration(
        R"(\b(\d{1,3}(?:\.\d+)?)\s*[- ]?\s*(?:s|sec|secs|second|seconds)\b)",QRegularExpression::CaseInsensitiveOption);
    const auto match=duration.match(prompt);
    return match.hasMatch()?qBound(1.,match.captured(1).toDouble(),30.):6.;
}
}

bool FightDirection::matches(const QString& instruction)
{
    // Avoid intercepting ordinary requests to cut a recorded fight.
    const auto words=instruction.simplified().toLower();
    if (words=="fight studio" || words.startsWith("fight studio:") || words.startsWith("fight studio ")) return true;
    static const QRegularExpression query(
        R"(^(?:please )?(?:animate|choreograph|stage|generate|plan|create|make) .{0,110}\b(?:fight|duel|sparring|fight scene|combat sequence)\b)");
    if (!query.match(words).hasMatch()) return false;
    // Exclude title, edit and mix commands even if they start with "animate".
    // Allow explicit combat settings without turning "make my fight sound
    // louder" or "create fight effects for this clip" into a new scene.
    static const QRegularExpression editing(R"(\b(?:trim|edits?|titles?|lyrics|montage|thumbnail|subtitles?|transitions?|footage|captions?|clips?|music|louder|quieter|brighter|darker|grade|sharper|faster|slower|filters?|slow motion|my (?:recording|video)|recorded)\b)");
    if (editing.match(words).hasMatch()) return false;
    static const QRegularExpression fx(R"(\b(?:cuts?|effects?|zoom|sounds?|audio)\b)");
    static const QRegularExpression production(R"(\b(?:create|make|generate|animate|stage|choreograph|plan)\s+(?:me\s+)?(?:an?|new|a new|two|one|\d+([- ]?s(ec(ond)?s?)?)?)\b.*\b(?:duel|fight|sparring|combat sequence)\b(?:.+)?\b(?:with|without|use|add|using|no|include|give)\b)");
    return !fx.match(words).hasMatch() || production.match(words).hasMatch();
}

namespace {
// Only explicit, bounded production cues may change render settings. The
// local language model provides choreography, never renderer commands.
QJsonObject productionCues(const QString& prompt)
{
    const auto words=prompt.simplified().toLower();
    const auto has=[&](const char* pattern){ return QRegularExpression(QString::fromLatin1(pattern)).match(words).hasMatch(); };
    QJsonObject values;
    if (has(R"(\b(?:silent|mute(?:d)?|(?:no|without|disable|turn off) (?:any )?(?:impact |fight |hit |combat )?(?:sounds?|sound effects?|audio|foley))\b)"))
        values["foley"]=0.;
    else if (has(R"(\b(?:(?:enable|add|include|use|with|plus|and) (?:the )?(?:impact |fight |hit |combat )?(?:sound|sounds|sound effects|audio|foley)|foley on)\b)"))
        values["foley"]=1.;
    if (has(R"(\b(?:fixed|stationary|locked) (?:side |diagnostic )?camera\b|\bclean diagnostic\b)"))
        values["view"]="locked";
    else if (has(R"(\b(?:directed|cinematic|dynamic) camera\b)"))
        values["view"]="director";
    const auto off=has(R"(\b(?:no|without|disable|turn off) (?:any )?(?:visual effects|visual accents|impact effects|vfx|accents)\b)");
    if (off) values["accents"]=0.;
    else if (has(R"(\btrails only\b)")) values["impactStyle"]="off";
    else {
        static const QRegularExpression look(R"(\b(ink|classic|surge)(?:[- ]style)? (?:hits?|impacts?|bursts?|vfx|accents|sparks|effects)\b)");
        const auto match=look.match(words);
        if (match.hasMatch() && !has(R"(\b(?:no|without|disable) (?:ink|classic|surge)\b)"))
            values["impactStyle"]=match.captured(1);
    }
    if (has(R"(\b(?:no|without|disable|turn off) hit[- ]?stop\b|\bhit[- ]?stop off\b)")) values["hitStop"]=0;
    else {
        static const QRegularExpression hold(R"((?:\bhit[- ]?stop(?: of| for| at)?\s+([0-4])(?:\s*frames?)?\b(?!\.\d)|(?<![\d.-])\b([0-4])[- ]frames? (?:of )?hit[- ]?stop\b))");
        const auto match=hold.match(words);
        if (match.hasMatch()) values["hitStop"]=match.captured(match.captured(1).isEmpty()?2:1).toInt();
    }
    return values;
}
}

FightDirection::FightDirection(const QString& worker,const QString& python,int fps,const QString& instruction,
                               const QString& video,const QString& model,int selectedPort,QWidget* parent)
    : QDialog(parent),script(worker),interpreter(python),requestedModel(model),rate(fps),preferredPort(selectedPort)
{
    setWindowTitle(tr("Direct an exchange"));
    setObjectName("fightDirection");
    resize(862,588);
    auto* box=new QVBoxLayout(this);
    box->setContentsMargins(16,15,16,15);
    box->setSpacing(10);
    auto* title=new QLabel(tr("Plan the exchange"));
    QFont font=title->font();
    font.setPixelSize(19);font.setWeight(QFont::DemiBold);
    title->setFont(font);
    box->addWidget(title);
    description=copyLabel();
    box->addWidget(description);
    auto* both=new QHBoxLayout;
    both->setSpacing(14);
    auto* left=new QScrollArea;
    left->setFrameShape(QFrame::NoFrame);
    left->setWidgetResizable(true);
    left->setMinimumWidth(276);
    left->setMaximumWidth(370);
    inputs=new QWidget;
    auto* pane=new QVBoxLayout(inputs);
    pane->setContentsMargins(0,0,8,0);
    pane->setSpacing(8);
    left->setWidget(inputs);
    mode=new QComboBox;
    mode->addItems({tr("Guided"),tr("Describe with local AI")});
    mode->setObjectName("fightDirectionMode");
    pane->addWidget(mode);
    provider=copyLabel();
    pane->addWidget(provider);
    prompt=new QPlainTextEdit;
    prompt->setMaximumHeight(126);
    prompt->setMinimumHeight(100);
    prompt->setObjectName("fightInstructions");
    prompt->setPlaceholderText(tr("A throws a jab. B blocks and counters with a left hook. A dodges, then lands a jumping kick."));
    pane->addWidget(prompt);
    style=new QComboBox;
    style->addItem(tr("Hand-to-hand"),"unarmed");
    style->addItem(tr("Blades"),"blades");
    style->addItem(tr("Mixed"),"mixed");
    style->setObjectName("fightStyle");
    pace=new QComboBox;
    pace->addItem(tr("Measured"),"measured");
    pace->addItem(tr("Flowing"),"flow");
    pace->addItem(tr("Rapid"),"rapid");
    pace->setCurrentIndex(1);
    pace->setObjectName("fightPace");
    auto* guide=new QWidget;
    auto* guideForm=new QFormLayout(guide);
    guideForm->setContentsMargins(0,0,0,0);
    guideForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    guideForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    guideForm->addRow(tr("Style"),style);
    guideForm->addRow(tr("Pace"),pace);
    pane->addWidget(guide);
    duration=new QDoubleSpinBox;
    duration->setObjectName("fightDirectionLength");
    duration->setRange(1.,30.);
    duration->setSingleStep(.5);
    duration->setSuffix(tr(" s"));
    duration->setValue(durationHint(instruction));
    variation=new QSpinBox;
    variation->setRange(1,99999);
    variation->setObjectName("fightVariation");
    variation->setToolTip(tr("Change to propose a different combination using the same controls."));
    auto* length=new QFormLayout;
    length->setRowWrapPolicy(QFormLayout::WrapLongRows);
    length->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    length->addRow(tr("Length"),duration);
    length->addRow(tr("Variation"),variation);
    pane->addLayout(length);
    links=new QCheckBox(tr("Add linking moves"));
    links->setChecked(false);
    links->setToolTip(tr("Keep the key attacks in order and add exchanges between them."));
    pane->addWidget(links);
    auto* videoRow=new QHBoxLayout;
    browse=new QPushButton(tr("Reference timing…"));
    browse->setObjectName("fightTimingBrowse");
    clear=new QPushButton(tr("Clear"));
    videoRow->addWidget(browse,1);
    videoRow->addWidget(clear);
    pane->addLayout(videoRow);
    source=copyLabel();
    pane->addWidget(source);
    offset=new QDoubleSpinBox;
    offset->setObjectName("fightReferenceStart");
    offset->setDecimals(3);
    offset->setRange(0.,86400.);
    offset->setPrefix(tr("Start   "));
    offset->setSuffix(tr(" s"));
    offset->setSingleStep(.25);
    pane->addWidget(offset);
    pane->addStretch();
    auto* rhs=new QWidget;
    auto* right=new QVBoxLayout(rhs);
    right->setContentsMargins(0,0,0,0);
    auto* sequenceLabel=new QLabel(tr("PROPOSED CONTACTS   ·   %1 FPS").arg(fps));
    right->addWidget(sequenceLabel);
    steps=new QTableWidget(0,5);
    steps->setObjectName("fightProposedContacts");
    steps->setHorizontalHeaderLabels({tr("Frame"),tr("Actor"),tr("Move"),tr("Reply"),tr("Camera")});
    steps->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    steps->horizontalHeader()->setStretchLastSection(true);
    steps->verticalHeader()->hide();
    steps->setEditTriggers(QAbstractItemView::NoEditTriggers);
    steps->setSelectionBehavior(QAbstractItemView::SelectRows);
    steps->setSelectionMode(QAbstractItemView::SingleSelection);
    steps->setShowGrid(false);
    steps->setAlternatingRowColors(true);
    steps->setMinimumSize(248,112);
    right->addWidget(steps,1);
    summary=copyLabel();
    summary->setMinimumHeight(49);
    summary->setObjectName("fightSummary");
    right->addWidget(summary);
    both->addWidget(left,4);
    both->addWidget(rhs,6);
    box->addLayout(both,1);
    auto* actions=new QHBoxLayout;
    build=new QPushButton(tr("Propose"));
    build->setObjectName("fightPropose");
    closeButton=new QPushButton(tr("Cancel"));
    apply=new QPushButton(tr("Use exchange"));
    apply->setObjectName("fightAccept");
    apply->setProperty("primary",true);
    actions->addWidget(build);
    actions->addStretch();
    actions->addWidget(closeButton);
    actions->addWidget(apply);
    box->addLayout(actions);
    for (auto* b:{closeButton,apply,build,browse,clear}) b->setAutoDefault(false);
    connect(browse,&QPushButton::clicked,this,[this]{
        const auto files=pickMediaFiles(this,tr("Choose a timing reference"),{},
            tr("Video (*.mp4 *.mov *.mkv *.avi *.m4v *.webm *.mts *.m2ts *.mpg *.mpeg)"),false);
        if (!files.isEmpty()) chooseReference(files.first());
    });
    connect(clear,&QPushButton::clicked,this,[this]{chooseReference({});});
    connect(mode,&QComboBox::currentIndexChanged,this,[this,guide]{
        guide->setVisible(mode->currentIndex()==0);
        revise();
    });
    connect(style,&QComboBox::currentIndexChanged,this,&FightDirection::revise);
    connect(pace,&QComboBox::currentIndexChanged,this,&FightDirection::revise);
    connect(prompt,&QPlainTextEdit::textChanged,this,&FightDirection::revise);
    connect(duration,&QDoubleSpinBox::valueChanged,this,&FightDirection::revise);
    connect(offset,&QDoubleSpinBox::valueChanged,this,&FightDirection::revise);
    connect(variation,&QSpinBox::valueChanged,this,&FightDirection::revise);
    connect(links,&QCheckBox::toggled,this,&FightDirection::revise);
    connect(closeButton,&QPushButton::clicked,this,&FightDirection::reject);
    connect(build,&QPushButton::clicked,this,&FightDirection::start);
    connect(apply,&QPushButton::clicked,this,[this]{if (!busy && !plan.isEmpty()) accept();});
    task.setProcessChannelMode(QProcess::SeparateChannels);
#ifdef Q_OS_WIN
    task.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args){args->flags|=CREATE_NO_WINDOW;});
#endif
    connect(&task,&QProcess::readyReadStandardOutput,this,&FightDirection::receive);
    connect(&task,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status){
        receive();
        complete(code==0 && status==QProcess::NormalExit);
    });
    connect(&task,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
        if (error==QProcess::FailedToStart) fail(task.errorString());
    });
    local.setProxy(QNetworkProxy::NoProxy);
    if (!instruction.trimmed().isEmpty()) {
        prompt->setPlainText(instruction);
        mode->setCurrentIndex(1);
    }
    chooseReference(video);
}

void FightDirection::updateFields()
{
    const bool ai=mode->currentIndex()==1;
    description->setText(ai?tr("Describe A and B. Review the attack order and replies before applying. Only your text goes to a local model."):
        tr("Choose a fighting style and pace. Preview the action list before changing the open take. You can undo the whole exchange."));
    prompt->setVisible(ai);
    provider->setVisible(ai);
    links->setVisible(ai);
    provider->setText(modelName.isEmpty()?(requestedModel.isEmpty()?tr("Auto · local Ollama"):requestedModel):modelName);
    clear->setVisible(!reference.isEmpty());
    offset->setVisible(!reference.isEmpty());
    inputs->setEnabled(!busy);
    apply->setEnabled(!busy && !plan.isEmpty());
    build->setEnabled(!busy && (!ai || (!prompt->toPlainText().trimmed().isEmpty() && prompt->toPlainText().size()<=1600)));
    closeButton->setText(busy?tr("Stop"):tr("Cancel"));
}

void FightDirection::setStatus(const QString& message,bool error)
{
    summary->setText(message.left(320));
    summary->setToolTip(message.toHtmlEscaped());
    summary->setStyleSheet(error?"color:#ffb38c;":"");
}

void FightDirection::revise()
{
    if (busy) return;
    plan={};
    cues={};
    steps->setRowCount(0);
    modelName.clear();
    const bool longText=mode->currentIndex()==1 && prompt->toPlainText().size()>1600;
    if (longText) setStatus(tr("Shorten the direction to 1,600 characters or fewer."),true);
    else setStatus(tr("Propose a sequence to review timing and roles. Your current plan stays intact until you choose Use exchange."));
    updateFields();
}

void FightDirection::chooseReference(const QString& file)
{
    reference=file;
    offset->setValue(0.);
    source->setText(file.isEmpty()?tr("Optional. Use a local clip to suggest timing from changes in motion."):
        tr("%1\nMotion bursts guide the timing. The video stays local. No pose transfer.").arg(
            fontMetrics().elidedText(QFileInfo(file).fileName(),Qt::ElideMiddle,225)));
    source->setToolTip(file.toHtmlEscaped());
    revise();
}

void FightDirection::start()
{
    if (busy || !build->isEnabled()) return;
    revise();
    busy=true;
    cancelled=false;
    updateFields();
    if (mode->currentIndex()==0) {
        run(QJsonObject{{"style",style->currentData().toString()},{"pace",pace->currentData().toString()},
                        {"outline",QJsonArray{}}});
        return;
    }
    setStatus(tr("Looking for an installed local model…"));
    ports=cazyOllamaPorts();
    if (!requestedModel.isEmpty() && ports.contains(preferredPort)) ports={preferredPort};
    else if (ports.removeOne(11434)) ports.prepend(11434);
    lookup();
}

void FightDirection::lookup()
{
    if (ports.isEmpty()) {
        fail(tr("No suitable local model responded. Choose Guided or check the model selected in AI Director."));
        return;
    }
    port=ports.takeFirst();
    auto* reply=local.get(cazyOllamaRequest(port,"tags",2400));
    request=reply;
    reply->setReadBufferSize(1024*1024+1);
    connect(reply,&QNetworkReply::readyRead,this,[reply]{
        if (reply->bytesAvailable()>1024*1024) reply->abort();
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply]{
        reply->deleteLater();
        if (request!=reply) return;
        request=nullptr;
        if (reply->error()==QNetworkReply::NoError && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200) {
            const auto tags=QJsonDocument::fromJson(reply->readAll()).object().value("models").toArray();
            modelName=localChoice(tags,requestedModel);
        }
        if (modelName.isEmpty()) { lookup(); return; }
        updateFields();
        generate();
    });
}

void FightDirection::generate()
{
    QFile file(":/motion-studio/combat_outline.json");
    if (!file.open(QIODevice::ReadOnly)) { fail(tr("Missing local action outline. Repair CAI.")); return; }
    const auto instructions=QJsonDocument::fromJson(file.readAll()).object();
    const auto schema=instructions.value("schema").toObject();
    const auto system=instructions.value("prompt").toString()+"\n"+QString::fromUtf8(QJsonDocument(schema).toJson(QJsonDocument::Compact));
    if (schema.isEmpty()) { fail(tr("Missing action schema.")); return; }
    const auto user=tr("%1 seconds. ").arg(duration->value())+prompt->toPlainText().trimmed();
    // The optional local timing clip and all project data stay outside this request.
    QJsonArray messages{QJsonObject{{"role","system"},{"content",system}},QJsonObject{{"role","user"},{"content",user}}};
    const QJsonObject options{{"temperature",0},{"num_predict",880},{"seed",9},{"num_ctx",4096}};
    const QJsonObject packet{{"model",modelName},{"messages",messages},{"stream",false},{"think",false},
                             {"format",schema},{"options",options},{"keep_alive","90s"}};
    setStatus(tr("Drafting the key exchanges with %1…").arg(modelName));
    auto* reply=local.post(cazyOllamaRequest(port,"chat",120000),QJsonDocument(packet).toJson(QJsonDocument::Compact));
    request=reply;
    reply->setReadBufferSize(128*1024+1);
    connect(reply,&QNetworkReply::readyRead,this,[reply]{
        if (reply->bytesAvailable()>128*1024) reply->abort();
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply]{
        reply->deleteLater();
        if (request!=reply) return;
        request=nullptr;
        if (reply->error()!=QNetworkReply::NoError || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200) {
            fail(tr("%1 could not write an outline. %2. Try Guided or another local model.")
                 .arg(modelName,reply->errorString()));
            return;
        }
        const auto answer=QJsonDocument::fromJson(reply->readAll()).object();
        const auto payload=answer.value("message").toObject().value("content").toString().toUtf8();
        const auto recipe=QJsonDocument::fromJson(payload).object();
        if (!answer["done"].toBool() || answer["done_reason"].toString()=="length"
            || recipe.size()!=3 || recipe.value("outline").toArray().isEmpty()
            || !recipe.contains("style") || !recipe.contains("pace") || recipe["outline"].toArray().size()>10) {
            fail(tr("The local model did not produce a complete outline. Try a shorter instruction or Guided."));
            return;
        }
        run(recipe);
    });
}

void FightDirection::run(QJsonObject recipe)
{
    if (!QFileInfo(interpreter).isFile()) { fail(tr("Locate Blender under Scene to enable local direction.")); return; }
    job=std::make_unique<QTemporaryDir>(QFileInfo(script).absoluteDir().filePath("direction-XXXXXX"));
    if (!job->isValid()) { fail(tr("Check free space in CAI storage.")); return; }
    recipe["links"]=mode->currentIndex()==0 || links->isChecked();
    recipe["variation"]=variation->value();
    QJsonObject input{{"mode","direction"},{"recipe",recipe},{"fps",rate},{"frames",qRound(rate*duration->value())}};
    if (!reference.isEmpty()) {
        input["reference"]=reference;
        input["startMs"]=qRound(offset->value()*1000.);
        input["ffmpeg"]=VideoExport::ffmpegExecutable();
        input["ffprobe"]=VideoExport::ffprobeExecutable();
    }
    setStatus(tr("Preparing the exchange…"));
    result={};
    task.setWorkingDirectory(job->path());
    task.start(interpreter,{"-I","-B","-u",script});
    if (!busy) return;
    task.write(QJsonDocument(input).toJson(QJsonDocument::Compact));
    task.closeWriteChannel();
}

void FightDirection::receive()
{
    while (task.canReadLine()) {
        auto row=QJsonDocument::fromJson(task.readLine()).object();
        const auto phase=row.value("phase").toString();
        if (cancelled) continue;
        if (phase=="reading") setStatus(tr("Checking the reference for cuts, holds and motion…"));
        else if (phase=="planning") setStatus(tr("Checking reach, footwork and timing…"));
        else if (phase=="proposal" || phase=="error" || phase=="cancelled") result=row;
    }
}

void FightDirection::complete(bool success)
{
    const auto errors=QString::fromUtf8(task.readAllStandardError()).trimmed().right(360);
    job.reset();
    if (cancelled) { fail(tr("Stopped. Your previous take is unchanged.")); return; }
    const auto proposal=result.value("plan").toObject();
    const auto beats=proposal.value("beats").toArray();
    if (!success || result.value("phase")!="proposal" || beats.isEmpty() || beats.size()>181
            || proposal["fps"].toInt()!=rate || proposal["frames"].toInt()!=qRound(rate*duration->value())) {
        fail(result.value("message").toString(errors.isEmpty()?tr("No valid exchange was returned."):errors));
        return;
    }
    const auto stats=result.value("summary").toObject();
    const auto keys=stats["keys"].toArray();
    const auto matched=stats["matched"].toArray();
    steps->setRowCount(int(beats.size()));
    for (int i=0;i<beats.size();++i) {
        const auto b=beats.at(i).toObject();
        const auto frame=b["frame"];
        const auto reply=b["response"].toString();
        QStringList columns{QString::number(frame.toInt()),b["actor"].toInt()?"B":"A",
            pretty(b["move"].toString())+" "+b["side"].toString(),reply=="evade"?tr("Side step"):pretty(reply),
            pretty(b["shot"].toString())};
        for (int c=0;c<columns.size();++c) {
            auto* cell=new QTableWidgetItem(columns.at(c));
            if (!c && matched.contains(frame)) {
                cell->setForeground(QColor("#57e3bf"));
                cell->setToolTip(tr("Aligned with a motion burst in the reference."));
            } else if (c==2 && keys.contains(frame)) {
                auto font=cell->font();
                font.setBold(true);
                cell->setFont(font);
                cell->setToolTip(tr("Key move from the local model."));
            }
            steps->setItem(i,c,cell);
        }
    }
    plan=proposal;
    busy=false;
    QStringList notes;
    notes<<tr("%1 beats   ·   %2 frames   ·   variation %3").arg(beats.size()).arg(plan["frames"].toInt())
        .arg(stats["variation"].toInt());
    if (!keys.isEmpty()) notes<<tr("%1 key moves in bold. %2 linking moves.").arg(keys.size()).arg(stats["linked"].toInt());
    if (!reference.isEmpty()) notes<<tr("%1 matched bursts in green   ·   %2 likely cuts").arg(matched.size()).arg(stats["cuts"].toInt());
    if (mode->currentIndex()==1) {
        cues=productionCues(prompt->toPlainText());
        QStringList changes;
        if (cues.contains("view")) changes<< (cues["view"]=="locked"?tr("Fixed camera"):tr("Directed camera"));
        if (cues.contains("accents")) changes<<tr("No visual accents");
        if (cues.contains("impactStyle")) changes<< (cues["impactStyle"]=="off"?tr("Trails only"):pretty(cues["impactStyle"].toString()));
        if (cues.contains("hitStop")) changes<<tr("Hit stop %1 fr").arg(cues["hitStop"].toInt());
        if (cues.contains("foley")) changes<< (cues["foley"].toDouble()>0.?tr("Sound on"):tr("Silent"));
        if (!changes.isEmpty()) notes<<changes.join(QStringLiteral("   \u00b7   "));
    }
    const auto issues=stats["warnings"].toArray();
    for (const auto& v:issues) notes<<v.toString();
    setStatus(notes.join('\n'),!issues.isEmpty());
    updateFields();
}

void FightDirection::fail(const QString& reason)
{
    busy=false;
    plan={};
    setStatus(reason,true);
    updateFields();
}

void FightDirection::cancel()
{
    cancelled=true;
    if (request) {
        auto* current=request.data();
        request=nullptr;
        current->abort();
        fail(tr("Stopped the local request. Your previous take is unchanged."));
    } else if (task.state()!=QProcess::NotRunning && job) {
        QFile stop(job->filePath("cancel"));
        if (stop.open(QIODevice::WriteOnly)) stop.close();
        setStatus(tr("Stopping the motion checks…"));
    }
}

void FightDirection::reject()
{
    if (busy) cancel();
    else QDialog::reject();
}

FightDirection::~FightDirection()
{
    if (request) QObject::disconnect(request,nullptr,this,nullptr);
    QObject::disconnect(&task,nullptr,this,nullptr);
    if (busy) cancel();
    if (task.state()!=QProcess::NotRunning && !task.waitForFinished(3600)) {
        task.kill();
        task.waitForFinished(1300);
    }
}

#include "../tests/fight_direction.inc"

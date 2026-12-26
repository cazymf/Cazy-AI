#include <QStandardItemModel>
#include <QFile>
#include <QTabWidget>
#include <QVBoxLayout>
#include "studio_fx.h"
#include <QScopedValueRollback>
#include <QHideEvent>
#include <QShowEvent>
#include <QKeyEvent>
#include "fight_studio.h"

#include "editor_style.h"
#include "fight_canvas.h"
#include "fight_direction.h"
#include "motion_studio.h"
#include "storage_paths.h"
#include "video_export.h"

#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDesktopServices>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QLockFile>
#include <QMap>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QSplitter>
#include <QStandardPaths>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QUuid>
#include <QVideoWidget>
#include <algorithm>
#include <utility>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
using Symbol=EditorStyle::Symbol;
const QString movieLabel = QObject::tr("Rendered movie");
QString displayName(QString key)
{
    key.replace('_',' ');
    if (!key.isEmpty()) key[0]=key.at(0).toUpper();
    return key;
}

QString projects()
{
    return QDir(cazyProjectsDirectory()).filePath("Fight Studio");
}

QPushButton* button(const char* key, const QString& caption, bool primary=false)
{
    auto* b=new QPushButton(caption);
    b->setObjectName(key);
    b->setAutoDefault(false);
    if (primary) b->setProperty("primary",true);
    return b;
}

QLabel* info(const QString& text={})
{
    auto* l=new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setWordWrap(true);
    l->setProperty("role","muted");
    l->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    return l;
}

QComboBox* combo(const char* key, const QStringList& values={})
{
    auto* c=new QComboBox;
    c->setObjectName(key);
    c->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    c->setMinimumWidth(98);
    c->setFocusPolicy(Qt::StrongFocus);
    for (const auto& value:values) c->addItem(displayName(value),value);
    return c;
}

QDoubleSpinBox* number(const char* key, double low, double high, double step=.05, int decimals=2)
{
    auto* s=new QDoubleSpinBox;
    s->setObjectName(key);
    s->setDecimals(decimals);
    s->setSingleStep(step);
    s->setRange(low,high);
    s->setKeyboardTracking(false);
    return s;
}

QFormLayout* form(QVBoxLayout* container)
{
    auto* f=new QFormLayout;
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    f->setRowWrapPolicy(QFormLayout::WrapLongRows);
    f->setSpacing(8);
    container->addLayout(f);
    return f;
}

QScrollArea* pane(QWidget* child)
{
    auto* scroll=new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(child);
    return scroll;
}

QString actorName(int index) { return index ? "B" : "A"; }
QString caption(int i,const QJsonObject& b)
{
    return QString("%1   %2  %3  ·  %4").arg(i+1,2,10,QChar('0')).arg(actorName(b["actor"].toInt()),
        displayName(b["move"].toString()),b["response"].toString());
}
}

FightStudio::FightStudio(QWidget* parent)
    : QDialog(parent), workspace(QDir(cazyTempDirectory().isEmpty()?QDir::tempPath():cazyTempDirectory())
                                .filePath("fight-workspace-XXXXXX"))
{
    setWindowTitle(tr("Fight Studio[*]"));
    setWindowFlags(Qt::Window | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setObjectName("fightStudio");
    resize(1160,734);
    addonFolder=QDir(MotionStudio::runtime()).filePath("mmd-4.5.14");
    createLayout();
    updateEnablement();
    debounce.setInterval(125);
    debounce.setSingleShot(true);
    clock.setTimerType(Qt::PreciseTimer);
    clock.setInterval(8);
    connect(&clock,&QTimer::timeout,this,[this] {
        const auto next=playStart+int(elapsed.elapsed()*fps()*playRate->currentData().toDouble()/1000.);
        if (next>=frames()) { stop(); setFrame(frames()-1); }
        else if (next!=cursor) setFrame(next);
    });
    connect(&debounce,&QTimer::timeout,this,[this] { launch("preview"); });
    process.setProcessChannelMode(QProcess::SeparateChannels);
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    connect(&process,&QProcess::readyReadStandardOutput,this,&FightStudio::readLines);
    connect(&process,&QProcess::readyReadStandardError,this,[this]{
        stderrTail=(stderrTail+process.readAllStandardError()).right(2400);
    });
    connect(&process,&QProcess::finished,this,[this](int code,QProcess::ExitStatus state) {
        readLines();
        finish(code==0 && state==QProcess::NormalExit,{});
    });
    connect(&process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
        if (error==QProcess::FailedToStart) finish(false,process.errorString());
    });
    const auto shortcut=[this](const QKeySequence& keys,auto run) {
        auto* s=new QShortcut(keys,this);
        s->setAutoRepeat(false);
        connect(s,&QShortcut::activated,this,run);
    };
    shortcut(QKeySequence::Undo,[this]{history(-1);});
    shortcut(QKeySequence::Redo,[this]{history(1);});
    shortcut(QKeySequence::Save,[this]{if (save->isEnabled()) savePlan();});
    shortcut(QKeySequence::Open,[this]{if (open->isEnabled()) openPlan();});
    shortcut(QKeySequence(Qt::Key_Space),[this]{togglePlay();});
    for (int step:{-1,1}) shortcut(QKeySequence(step<0?Qt::Key_Left:Qt::Key_Right),
        [this,step]{stop(); setFrame(cursor+step);});
}

void FightStudio::createLayout()
{
    auto* layout=new QVBoxLayout(this);
    layout->setContentsMargins(14,12,14,12);
    layout->setSpacing(10);
    auto* header=new QHBoxLayout;
    auto* name=new QLabel(tr("Fight Studio"));
    auto titleFont=name->font();
    titleFont.setPixelSize(19); titleFont.setWeight(QFont::DemiBold);
    name->setFont(titleFont);
    header->addWidget(name);
    header->addSpacing(10);
    newPlan=button("fightNew",tr("New"));
    direction=button("fightDirect",tr("Direct…"));
    direction->setToolTip(tr("Draft a new exchange from a prompt, fighting style or reference timing. Review before applying."));
    newMenu=new QMenu(this);
    newPlan->setMenu(newMenu);
    open=button("fightOpen",tr("Open"));
    save=button("fightSave",tr("Save plan…"));
    save->setToolTip(tr("Save timing, actions and shot settings in a portable .cazyfight file."));
    recover=button("fightRecover",tr("Recover draft…"));
    recoveryMenu=new QMenu(recover);
    recover->setMenu(recoveryMenu);
    refreshDrafts();
    header->addWidget(newPlan);
    header->addWidget(direction);
    header->addWidget(open);
    header->addWidget(save);
    header->addWidget(recover);
    undoButton=EditorStyle::tool(this,Symbol::Undo,tr("Undo (Ctrl+Z)"));
    redoButton=EditorStyle::tool(this,Symbol::Redo,tr("Redo (Ctrl+Y)"));
    header->addWidget(undoButton);
    header->addWidget(redoButton);
    header->addStretch(1);
    folder=button("fightFolder",tr("Files"));
    folder->setToolTip(tr("Open the latest render folder."));
    openScene=button("fightBlender",tr("Open in Blender"));
    header->addWidget(folder);
    header->addWidget(openScene);
    layout->addLayout(header);

    auto* split=new QSplitter;
    split->setChildrenCollapsible(false);
    split->setHandleWidth(10);
    auto* left=new QWidget;
    auto* center=new QVBoxLayout(left);
    center->setContentsMargins(0,0,0,0);
    center->setSpacing(8);
    auto* views=new QHBoxLayout;
    perspective=combo("fightView");
    perspective->addItems({tr("Shot camera"),tr("Fixed side"),tr("Overhead"),movieLabel});
    perspective->setMinimumWidth(146);
    perspective->setMaximumWidth(195);
    perspective->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    trail=new QCheckBox(tr("Paths"));
    trail->setToolTip(tr("Show the previous eight poses of the hands, feet or blade tips."));
    trail->setObjectName("fightPaths");
    headline=info();
    headline->setWordWrap(false);
    headline->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    views->addWidget(perspective);
    views->addWidget(trail);
    views->addWidget(headline,1);
    center->addLayout(views);
    monitor=new QStackedWidget;
    monitor->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    canvas=new FightCanvas;
    monitor->addWidget(canvas);
    movie=new QVideoWidget;
    movie->setAspectRatioMode(Qt::KeepAspectRatio);
    movie->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    player=new QMediaPlayer(this);
    player->setAudioOutput(new QAudioOutput(player));
    player->setVideoOutput(movie);
    monitor->addWidget(movie);
    center->addWidget(monitor,1);

    auto* transport=new QHBoxLayout;
    transport->setSpacing(5);
    play=EditorStyle::tool(this,Symbol::Play,tr("Play or pause (Space)"));
    play->setObjectName("fightPlay");
    play->setStyleSheet("QToolButton#fightPlay {background:#57e3bf; color:#092c25; border-radius:6px;}"
                        "QToolButton#fightPlay:hover {background:#83eed1;}"
                        "QToolButton#fightPlay:disabled {background:#38524e;}");
    play->setIcon(EditorStyle::icon(Symbol::Play,true));
    auto* previous=EditorStyle::tool(this,Symbol::Previous,tr("Previous frame (Left)"));
    auto* next=EditorStyle::tool(this,Symbol::Next,tr("Next frame (Right)"));
    scrub=new QSlider(Qt::Horizontal);
    scrub->setObjectName("fightScrub");
    scrub->setRange(0,0);
    currentTime=new QLabel("0 / 0");
    currentTime->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    playRate=combo("fightSpeed");
    for (double rate:{.25,.5,1.}) playRate->addItem(QString("%1×").arg(rate),rate);
    playRate->setCurrentIndex(2);
    playRate->setMaximumWidth(85);
    playRate->setMinimumWidth(76);
    transport->addWidget(previous);
    transport->addWidget(play);
    transport->addWidget(next);
    transport->addWidget(scrub,1);
    transport->addWidget(currentTime);
    transport->addWidget(playRate);
    center->addLayout(transport);
    auto* beatTools=new QHBoxLayout;
    beatTools->addWidget(EditorStyle::caption(tr("CONTACTS"),left));
    beatInfo=info(tr("Drag a diamond to retime"));
    beatInfo->setWordWrap(false);
    beatTools->addWidget(beatInfo,1);
    add=button("fightAdd",tr("+ Beat"));
    add->setToolTip(tr("Add a contact at the playhead or in the next available gap."));
    remove=button("fightRemove",tr("Remove"));
    beatTools->addWidget(add);
    beatTools->addWidget(remove);
    center->addLayout(beatTools);
    strip=new FightStrip;
    center->addWidget(strip);
    split->addWidget(left);
    inspector=new QTabWidget;
    inspector->setObjectName("fightTabs");
    inspector->setMinimumWidth(qBound(284,fontMetrics().horizontalAdvance(tr("Face, grip and hair"))+72,376));
    inspector->addTab(pane(createBeatPanel()),tr("Exchange"));
    inspector->addTab(pane(createProductionPanel()),tr("Scene"));
    inspector->addTab(createReviewPanel(),tr("Checks"));
    split->addWidget(inspector);
    split->setStretchFactor(0,1);
    split->setStretchFactor(1,0);
    split->setSizes({792,326});
    layout->addWidget(split,1);

    status=info(tr("Opening the contact editor…"));
    status->setObjectName("fightStatus");
    status->setMinimumWidth(140);
    status->setMaximumHeight(54);
    progress=new QProgressBar;
    progress->setMaximumWidth(148);
    progress->hide();
    auto* foot=new QHBoxLayout;
    foot->setSpacing(7);
    cancelButton=button("fightCancel",tr("Cancel"));
    makeScene=button("fightSceneOnly",tr("Build scene"));
    makeScene->setToolTip(tr("Save the editable Blender file without rendering the movie."));
    draw=button("fightRender",tr("Render MP4"),true);
    send=button("fightSend",tr("Send to timeline"));
    includeNotes=new QCheckBox(tr("Markers"));
    includeNotes->setChecked(true);
    includeNotes->setObjectName("fightIncludeNotes");
    includeNotes->setToolTip(tr("Also place beat markers at the movie's contact frames."));
    foot->addWidget(status,1);
    foot->addWidget(progress);
    foot->addWidget(cancelButton);
    foot->addWidget(makeScene);
    foot->addWidget(draw);
    foot->addWidget(includeNotes);
    foot->addWidget(send);
    layout->addLayout(foot);
    connect(open,&QPushButton::clicked,this,&FightStudio::openPlan);
    connect(direction,&QPushButton::clicked,this,&FightStudio::direct);
    connect(save,&QPushButton::clicked,this,&FightStudio::savePlan);
    connect(undoButton,&QToolButton::clicked,this,[this]{history(-1);});
    connect(redoButton,&QToolButton::clicked,this,[this]{history(1);});
    connect(strip,&FightStrip::selected,this,&FightStudio::chooseBeat);
    connect(strip,&FightStrip::scrubbed,this,[this](int frame) {stop();setFrame(frame);});
    connect(strip,&FightStrip::retimed,this,&FightStudio::retime);
    connect(add,&QPushButton::clicked,this,&FightStudio::addBeat);
    connect(remove,&QPushButton::clicked,this,&FightStudio::removeBeat);
    connect(trail,&QCheckBox::toggled,canvas,&FightCanvas::setTrails);
    connect(previous,&QToolButton::clicked,this,[this] {stop();setFrame(cursor-1);});
    connect(next,&QToolButton::clicked,this,[this] {stop();setFrame(cursor+1);});
    connect(play,&QToolButton::clicked,this,&FightStudio::togglePlay);
    connect(scrub,&QSlider::sliderPressed,this,&FightStudio::stop);
    connect(scrub,&QSlider::valueChanged,this,[this](int f){ if (!loading) { stop(); setFrame(f); }});
    connect(playRate,&QComboBox::currentIndexChanged,this,[this] {
        playStart=cursor; elapsed.restart(); player->setPlaybackRate(playRate->currentData().toDouble());
    });
    connect(perspective,&QComboBox::currentIndexChanged,this,&FightStudio::setView);
    connect(player,&QMediaPlayer::positionChanged,this,[this](qint64 ms) {
        if (movieActive && player->isPlaying()) setFrame(qRound(ms*fps()/1000.),false);
    });
    connect(player,&QMediaPlayer::mediaStatusChanged,this,[this](QMediaPlayer::MediaStatus s){
        if (movieActive && s==QMediaPlayer::EndOfMedia) { stop(); setFrame(frames()-1,false); }
    });
    connect(player,&QMediaPlayer::errorOccurred,this,[this] {
        if (movieActive) {
            perspective->setCurrentIndex(1);
            updateStatus(tr("Movie playback failed. Use Files to inspect the saved MP4."),true);
        }
    });
    connect(makeScene,&QPushButton::clicked,this,[this]{launch("scene");});
    connect(draw,&QPushButton::clicked,this,[this]{launch("render");});
    connect(cancelButton,&QPushButton::clicked,this,&FightStudio::cancel);
    connect(folder,&QPushButton::clicked,this,[this]{
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(latestFolder))) updateStatus(latestFolder,true);
    });
    connect(openScene,&QPushButton::clicked,this,[this]{
        if (!QFileInfo(scenePath).isFile() || !QProcess::startDetached(MotionStudio::blenderPath(),{"--disable-autoexec",scenePath}))
            updateStatus(tr("Could not open the saved scene. Check the Blender installation."),true);
    });
    connect(send,&QPushButton::clicked,this,[this]{
        stop();
        if (outputRevision==revision && !videoPath.isEmpty())
            emit sendToTimeline(videoPath,videoLength,fps(),includeNotes->isChecked()?canvas->timelineBeats():QJsonArray{});
    });
}


QWidget* FightStudio::createBeatPanel()
{
    auto* w=new QWidget;
    auto* box=new QVBoxLayout(w);
    box->setSpacing(10);
    beatIndex=combo("fightBeat");
    box->addWidget(beatIndex);
    auto* f=form(box);
    timing=new QSpinBox;
    timing->setKeyboardTracking(false);
    timing->setObjectName("fightContactFrame");
    timing->setToolTip(tr("Contact or closest miss, counting from frame zero."));
    actor=combo("fightActor");
    actor->addItems({tr("A   Renn"),tr("B   Maia")});
    attack=combo("fightAttack",{"jab","cross","hook","kick","slash","air_kick"});
    reply=combo("fightResponse",{"block","dodge","hit","evade"});
    reply->setItemText(3,tr("Side step"));
    reply->setItemText(2,tr("Take the hit"));
    side=combo("fightSide");
    side->addItem(tr("Left"),"L"); side->addItem(tr("Right"),"R");
    power=number("fightPower",.5,1.5);
    power->setSuffix("×");
    shot=combo("fightShot",{"auto","keep","wide","orbit","low","close","high","follow"});
    shot->setItemText(1,tr("Keep prior shot"));
    shot->setToolTip(tr("Override the shot during this exchange when Directed camera is active."));
    f->addRow(tr("Frame"),timing);
    f->addRow(tr("Attacker"),actor);
    f->addRow(tr("Move"),attack);
    f->addRow(tr("Response"),reply);
    f->addRow(tr("Side"),side);
    f->addRow(tr("Power"),power);
    f->addRow(tr("Shot"),shot);
    auto* more=button("fightFine",tr("Adjust contact +"));
    more->setCheckable(true);
    box->addWidget(more);
    auto* fine=new QWidget;
    auto* panel=new QVBoxLayout(fine);
    panel->setContentsMargins(0,0,0,0);
    auto* extra=form(panel);
    pressure=number("fightPressure",-1.,1.);
    stance=number("fightStance",.8,1.2);
    windup=number("fightWindup",.75,1.25);
    extra->addRow(tr("Advance"),pressure);
    extra->addRow(tr("Stance"),stance);
    extra->addRow(tr("Wind-up"),windup);
    for (int i=0;i<3;++i) {
        adjust[i]=number(i==0?"fightTargetX":i==1?"fightTargetY":"fightTargetZ",-40.,40.,.5,1);
        adjust[i]->setSuffix(" cm");
        extra->addRow(tr("Target %1").arg(QChar(char('X'+i))),adjust[i]);
    }
    panel->addWidget(info(tr("Move the shared contact in world space. X goes right, Y away from the fixed camera and Z up. Check reach after an adjustment.")));
    auto* reset=button("fightFineReset",tr("Reset adjustments"));
    panel->addWidget(reset);
    fine->hide();
    box->addWidget(fine);
    box->addWidget(info(tr("Click a diamond to see the contact. Give larger moves more time. A slash equips blades for the exchange.")));
    box->addStretch();
    connect(more,&QPushButton::toggled,fine,&QWidget::setVisible);
    connect(more,&QPushButton::toggled,this,[more](bool on){more->setText(on?tr("Adjust contact −"):tr("Adjust contact +"));});
    connect(reset,&QPushButton::clicked,this,[this] {
        loading=true;
        windup->setValue(1.); stance->setValue(1.); pressure->setValue(0.);
        for (auto* c : adjust) c->setValue(0.);
        loading=false;
        editBeat();
    });
    connect(beatIndex,&QComboBox::currentIndexChanged,this,[this](int i){ if (!loading) chooseBeat(i); });
    connect(timing,&QSpinBox::valueChanged,this,[this](int value) {if (!loading) retime(focus,value);});
    for (auto* c : {actor, attack,reply,side,shot})
        connect(c,&QComboBox::currentIndexChanged,this,&FightStudio::editBeat);
    for (auto* c : {power,pressure,stance,windup,adjust[0],adjust[1],adjust[2]})
        connect(c,&QDoubleSpinBox::valueChanged,this,&FightStudio::editBeat);
    return w;
}

QWidget* FightStudio::createProductionPanel()
{
    auto* w=new QWidget;
    auto* box=new QVBoxLayout(w);
    box->setSpacing(10);
    box->addWidget(EditorStyle::caption(tr("FIGHTERS"),w));
    for (int i=0;i<2;++i) {
        auto* row=new QHBoxLayout;
        row->setSpacing(4);
        row->addWidget(new QLabel(actorName(i)));
        auto* pick=chooseActor[i]=button(i?"fightCastB":"fightCastA",{});
        pick->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        row->addWidget(pick,1);
        auto* clear=clearActor[i]=button(i?"fightOriginalB":"fightOriginalA",tr("Reset"));
        row->addWidget(clear);
        box->addLayout(row);
        connect(pick,&QPushButton::clicked,this,[this,i] {
            stop();
            const auto file=QFileDialog::getOpenFileName(this,tr("Choose a trusted local character"),
                modelPaths[i],tr("Extracted MMD model (*.pmx *.pmd)"));
            if (!file.isEmpty()) selectModel(i,file);
        });
        connect(clear,&QPushButton::clicked,this,[this,i]{selectModel(i,{});});
    }
    performance=new QCheckBox(tr("Face, grip and hair"));
    performance->setToolTip(tr("Animate supported eyes, brows, fingers and a rear hair or ribbon chain. See Checks for the controls used."));
    performance->setObjectName("fightPerformance");
    box->addWidget(performance);
    connect(performance,&QCheckBox::toggled,this,[this] {
        canvas->setRigDrift({});
        if (!loading && !document.isEmpty()) apply(document,focus,cursor,false);
    });
    refreshCast();
    box->addWidget(info(tr("Choose a local PMX or PMD for Blender. Plans save the moves only. The pose view shows the shared skeleton.")));
    box->addWidget(EditorStyle::caption(tr("TIMING"),w));
    duration=new QSpinBox;
    duration->setObjectName("fightDuration");
    duration->setSuffix(tr(" frames"));
    duration->setKeyboardTracking(false);
    timebase=combo("fightFps");
    for (int hz:{24,30,60}) timebase->addItem(tr("%1 fps").arg(hz),hz);
    auto* rate=form(box);
    rate->addRow(tr("Frame rate"),timebase);
    rate->addRow(tr("Length"),duration);
    durationHint=info();
    box->addWidget(durationHint);
    box->addWidget(EditorStyle::caption(tr("RENDER"),w));
    auto* production=form(box);
    view=combo("fightCamera");
    view->addItem(tr("Directed"),"director"); view->addItem(tr("Fixed side"),"locked");
    stage=combo("fightStage",{"terrace","neutral","lantern"});
    stage->setItemText(0,tr("Solstice terrace"));
    stage->setItemText(1,tr("Neutral grid"));
    stage->setItemText(2,tr("Lantern port"));
    stage->setItemData(2,tr("Moonlit harbor with animated lights and water. Visible in Blender and rendered video."),Qt::ToolTipRole);
    resolution=combo("fightSize");
    resolution->addItem(tr("640 × 360"),360);
    resolution->addItem(tr("1280 × 720"),720);
    resolution->addItem(tr("1920 × 1080"),1080);
    samples=combo("fightSamples");
    for (int s:{4,8,16,32}) samples->addItem(tr("%1 samples").arg(s),s);
    accents=number("fightAccents",0.,1.5,.1,1);
    accents->setSpecialValueText(tr("Off"));
    accents->setSuffix("×");
    accents->setToolTip(tr("Blade arcs, strike accents and dust. Fixed camera always disables these."));
    production->addRow(tr("Camera"),view);
    production->addRow(tr("Stage"),stage);
    production->addRow(tr("Size"),resolution);
    production->addRow(tr("EEVEE"),samples);
    box->addWidget(EditorStyle::caption(tr("IMPACT"),w));
    auto* energy=form(box);
    impactStyle=combo("fightImpactStyle",{"surge","ink","classic","off"});
    impactStyle->setItemText(3,tr("Trails only"));
    impactStyle->setToolTip(tr("Surge adds pressure lines and debris. Ink uses directional brush strokes. Classic uses small glints. Misses never spark."));
    hitStop=new QSpinBox;
    hitStop->setObjectName("fightHitStop");
    hitStop->setRange(0,4);
    hitStop->setSuffix(tr(" fr"));
    hitStop->setSpecialValueText(tr("Off"));
    hitStop->setToolTip(tr("Maximum hold at a confirmed ground contact. Short recoveries and jumps can skip it. Later beats keep their timing."));
    foley=number("fightFoley",0.,2.,.1,1);
    foley->setSpecialValueText(tr("Off"));
    foley->setSuffix(accents->suffix());
    foley->setToolTip(tr("Render movement, landings and contact sounds into the movie and a separate stereo WAV. The pose viewer stays silent."));
    energy->addRow(tr("Look"),impactStyle);
    energy->addRow(tr("Accents"),accents);
    energy->addRow(tr("Hit stop"),hitStop);
    energy->addRow(tr("Fight sounds"),foley);
    box->addWidget(info(tr("Render with Fixed side and Neutral grid to check motion without cuts or accents.")));
    auto* simple=button("fightDiagnostic",tr("Clean review"));
    simple->setToolTip(tr("Inspect the original motion on a neutral stage without camera moves, accents, holds or sound. Undo to restore the shot."));
    box->addWidget(simple);
    connect(simple,&QPushButton::clicked,this,[this]{
        loading=true;
        view->setCurrentIndex(1); stage->setCurrentIndex(stage->findData("neutral"));
        hitStop->setValue(0); foley->setValue(0);
        loading=false; changeSettings(); perspective->setCurrentIndex(1);
    });
    locate=button("fightLocate",tr("Locate Blender…"));
    box->addWidget(locate);
    box->addStretch();
    connect(locate,&QPushButton::clicked,this,&FightStudio::chooseBlender);
    for (auto* c : {view,stage,resolution,samples,impactStyle})
        connect(c,&QComboBox::currentIndexChanged,this,&FightStudio::changeSettings);
    connect(accents,&QDoubleSpinBox::valueChanged,this,&FightStudio::changeSettings);
    connect(foley,&QDoubleSpinBox::valueChanged,this,&FightStudio::changeSettings);
    connect(hitStop,&QSpinBox::valueChanged,this,&FightStudio::changeSettings);
    connect(timebase,&QComboBox::currentIndexChanged,this,[this] {
        if (loading || document.isEmpty()) return;
        const int hz=timebase->currentData().toInt();
        changeClock(hz,qRound(frames()*double(hz)/fps()));
    });
    connect(duration,&QSpinBox::valueChanged,this,[this](int n){
        if (!loading) changeClock(fps(),n);
    });
    return w;
}

QWidget* FightStudio::createReviewPanel()
{
    auto* w=new QWidget;
    auto* box=new QVBoxLayout(w);
    box->setSpacing(9);
    reviewState=info();
    box->addWidget(reviewState);
    details=new QPlainTextEdit;
    details->setReadOnly(true);
    details->setMinimumSize(40,52);
    details->setObjectName("fightDetails");
    box->addWidget(details,1);
    box->addWidget(info(tr("Pose checks use joint and weapon targets. Cloth, blade thickness and mesh intersections still need visual review.")));
    return w;
}

bool FightStudio::rendering() const { return active=="scene" || active=="render"; }

bool FightStudio::ready() const
{
    return !document.isEmpty() && revision==previewRevision && !report.isEmpty();
}

void FightStudio::updateStatus(const QString& message, bool problem)
{
    status->setText(message);
    status->setToolTip(message.toHtmlEscaped());
    status->setStyleSheet(problem?"color:#ffb38c;":"");
}

void FightStudio::updateEnablement()
{
    const bool locked=rendering() || starting;
    const bool hasPlan=!document.isEmpty();
    const bool edit=!locked && hasPlan;
    const bool available=ready() && !locked && active.isEmpty();
    const bool output=revision==outputRevision;
    const bool hasVideo=output && !videoPath.isEmpty();
    for (auto* c : {newPlan,open,recover}) c->setEnabled(!locked && !examples.isEmpty());
    direction->setEnabled(available);
    save->setEnabled(edit);
    strip->setEnabled(edit);
    add->setEnabled(edit && beats().size()<181);
    remove->setEnabled(edit && beats().size()>1);
    inspector->widget(0)->setEnabled(edit);
    inspector->widget(1)->setEnabled(!locked);
    undoButton->setEnabled(edit && !undoList.isEmpty());
    redoButton->setEnabled(edit && !redoList.isEmpty());
    draw->setEnabled(available);
    makeScene->setEnabled(available);
    send->setEnabled(hasVideo && !locked);
    includeNotes->setEnabled(hasVideo && !locked);
    openScene->setEnabled(output && !locked && !scenePath.isEmpty());
    folder->setEnabled(!latestFolder.isEmpty());
    play->setEnabled(available);
    perspective->setEnabled(available);
    trail->setEnabled(available && !movieActive);
    cancelButton->setVisible(rendering());
    makeScene->setVisible(!rendering());
    progress->setVisible(rendering());
    cancelButton->setEnabled(!cancelled);
    if (auto* model=qobject_cast<QStandardItemModel*>(perspective->model()))
        if (auto* item=model->item(3)) item->setEnabled(hasVideo);
    setWindowModified(hasPlan && document!=saved);
}

void FightStudio::updateBeat()
{
    if (focus<0 || focus>=beats().size()) return;
    const QScopedValueRollback guard(loading,true);
    const auto b=beats().at(focus).toObject();
    beatIndex->setCurrentIndex(focus);
    timing->setRange(0,frames()-1);
    timing->setValue(b["frame"].toInt());
    actor->setCurrentIndex(b["actor"].toInt());
    for (const auto& pair : QList<QPair<QComboBox*,QString>>{{attack,"move"},{reply,"response"},{side,"side"},{shot,"shot"}}) {
        const int i=pair.first->findData(b[pair.second].toString("auto"));
        pair.first->setCurrentIndex(qMax(0,i));
    }
    power->setValue(b["power"].toDouble(1.));
    pressure->setValue(b["pressure"].toDouble(0.));
    stance->setValue(b["stance"].toDouble(1.));
    windup->setValue(b["windup"].toDouble(1.));
    const auto offsets=b["adjust"].toArray();
    for (int i=0;i<3;++i) adjust[i]->setValue(offsets.at(i).toDouble()*100.);
    strip->setPlan(plan(),focus);
}

void FightStudio::updateUi()
{
    const QScopedValueRollback guard(loading,true);
    const auto cfg=document.value("settings").toObject();
    canvas->setAccents(plan(),cfg);
    const auto entries=beats();
    beatIndex->clear();
    for (int i=0;i<entries.size();++i) beatIndex->addItem(caption(i,entries.at(i).toObject()));
    duration->setRange(fps(),30*fps());
    duration->setValue(frames());
    timebase->setCurrentIndex(timebase->findData(fps()));
    durationHint->setText(tr("%1 s   ·   frames 0 to %2").arg(frames()/double(fps()),0,'f',3).arg(frames()-1));
    view->setCurrentIndex(view->findData(cfg["view"].toString("director")));
    stage->setCurrentIndex(stage->findData(cfg["stage"].toString("terrace")));
    resolution->setCurrentIndex(resolution->findData(cfg["height"].toInt(720)));
    samples->setCurrentIndex(samples->findData(cfg["samples"].toInt(8)));
    accents->setValue(cfg["accents"].toDouble(1.));
    accents->setEnabled(view->currentIndex()==0);
    impactStyle->setCurrentIndex(impactStyle->findData(cfg["impactStyle"].toString("classic")));
    impactStyle->setEnabled(accents->isEnabled() && accents->value()>0.);
    hitStop->setValue(cfg["hitStop"].toInt());
    foley->setValue(cfg["foley"].toDouble());
    shot->setEnabled(view->currentIndex()==0);
    scrub->setRange(0,frames()-1);
    updateBeat();
    setFrame(cursor);
    updateEnablement();
}

void FightStudio::updateReview()
{
    const auto cast=report.value("cast").toObject();
    auto warnings=report["warnings"].toArray();
    for (const auto& v:cast.value("warnings").toArray()) warnings.append(v);
    const auto hits=report["contacts"].toArray();
    QStringList lines;
    reviewState->setText(tr("%1 contacts and misses   ·   %2 warnings").arg(hits.size()).arg(warnings.size()));
    lines<<tr("MAXIMUM TARGET ERROR")<<tr("%1 mm   ·   planted drift %2 mm")
        .arg(report["max_contact_error_mm"].toDouble(),0,'f',2).arg(report["max_plant_drift_mm"].toDouble(),0,'f',2);
    if (report.contains("holds")) {
        const auto holds=report["holds"].toArray();
        lines<<""<<tr("HIT STOP");
        if (holds.isEmpty()) lines<<tr("No safe grounded hold in this exchange.");
        for (const auto& h:holds) {
            const auto mark=h.toObject();
            lines<<tr("F%1   +%2 fr").arg(mark["frame"].toInt()).arg(mark["frames"].toInt());
        }
    }
    const auto sound=report.value("foley").toObject();
    if (!sound.isEmpty()) {
        lines<<""<<tr("FIGHT SOUNDS")<<tr("%1 events, %2 impacts   /   48 kHz stereo")
            .arg(sound["events"].toArray().size()).arg(sound["impacts"].toInt());
        for (const auto& n:sound["suppressed"].toArray())
            lines<<tr("F%1   Impact muted after the contact check.").arg(n.toInt());
    }
    if (!cast.isEmpty()) {
        lines<<""<<tr("IMPORTED RIG CHECK");
        for (const auto& v:cast.value("actors").toArray()) {
            const auto entry=v.toObject();
            lines<<tr("%1   %2").arg(actorName(entry["slot"].toInt()-1),entry["name"].toString())
                 <<tr("Grip %1 mm   ·   ankle %2 mm   ·   toe %3 mm")
                     .arg(entry["max_hand_drift_mm"].toDouble(),0,'f',1)
                     .arg(entry["max_foot_drift_mm"].toDouble(),0,'f',1)
                     .arg(entry["max_toe_drift_mm"].toDouble(),0,'f',1);
            QStringList animated;
            for (const auto& channel:entry["performance"].toArray()) animated<<channel.toString();
            if (!animated.isEmpty()) lines<<tr("Keyed controls   %1").arg(animated.join(", "));
        }
    }
    lines<<""<<tr("CONTACTS");
    for (const auto& hit:hits) {
        const auto b=hit.toObject();
        const auto value=b["error_mm"].isNull()
            ? tr("%1 mm clear").arg(b["clearance_mm"].toDouble(),0,'f',1)
            : tr("%1 mm error").arg(b["error_mm"].toDouble(),0,'f',1);
        lines<<tr("F%1   %2   %3").arg(b["frame"].toInt()).arg(b["response"].toString(),value);
        if (b.contains("hit_body_gap_mm"))
            lines<<tr("Off body by about %1 mm. Check the mark.").arg(b["hit_body_gap_mm"].toDouble(),0,'f',1);
        if (b.contains("path_clearance_mm"))
            lines<<tr("Step %1   %2 cm   ·   closest pass %3 mm").arg(b["step_side"].toString()).arg(qAbs(b["lateral_shift_mm"].toDouble())*.1,0,'f',1)
                .arg(b["path_clearance_mm"].toDouble(),0,'f',1);
        if (b.contains("launch")) lines<<tr("Lift %1   ·   peak %2   ·   land %3")
           .arg(b["launch"].toInt()).arg(b["apex"].toInt()).arg(b["landing"].toInt());
    }
    if (!warnings.isEmpty()) {
        lines<<""<<tr("REVIEW");
        for (const auto& v : warnings) lines<<v.toString();
    }
    lines<<""<<tr("SHOTS");
    for (const auto& framingEntry:framing.value("shots").toArray()) {
        const auto b=framingEntry.toObject();
        lines<<tr("F%1 to %2   %3").arg(b["first"].toInt()).arg(b["end"].toInt()-1).arg(displayName(b["kind"].toString()));
    }
    details->setPlainText(lines.join('\n'));
}


void FightStudio::setFrame(int value, bool seekMovie)
{
    cursor=qBound(0,value,frames()-1);
    const QSignalBlocker block(scrub);
    scrub->setValue(cursor);
    strip->setPlayhead(cursor);
    canvas->setFrame(cursor);
    if (movieActive && seekMovie) player->setPosition(qRound64(1000.*cursor/fps()));
    currentTime->setText(QString("%1 / %2").arg(cursor).arg(frames()-1));
    QString angle;
    for (const auto& v:framing["shots"].toArray()) {
        const auto s=v.toObject();
        if (s["first"].toInt()<=cursor && cursor<s["end"].toInt()) {
            angle=displayName(s["kind"].toString());
            break;
        }
    }
    if (perspective->currentIndex()==1 || perspective->currentIndex()==2)
        angle=perspective->currentText();
    headline->setText(tr("%1   ·   %2 s   ·   %3 fps").arg(angle).arg(cursor/double(fps()),0,'f',2).arg(fps()));
}

void FightStudio::stop()
{
    clock.stop();
    if (player->isPlaying()) player->pause();
    play->setIcon(EditorStyle::icon(Symbol::Play,true));
}

void FightStudio::togglePlay()
{
    if (!play->isEnabled()) return;
    if (clock.isActive() || player->isPlaying()) { stop(); return; }
    if (cursor>=frames()-1) setFrame(0);
    play->setIcon(EditorStyle::icon(Symbol::Pause,true));
    if (movieActive) {
        player->setPlaybackRate(playRate->currentData().toDouble());
        player->play();
        return;
    }
    playStart=cursor;
    elapsed.restart();
    clock.start();
}

void FightStudio::toggleMovie(bool enabled)
{
    stop();
    movieActive=enabled;
    if (enabled) {
        const auto url=QUrl::fromLocalFile(videoPath);
        if (player->source()!=url) player->setSource(url);
        monitor->setCurrentWidget(movie);
        player->setPosition(qRound64(cursor*1000./fps()));
        player->pause();
    } else {
        monitor->setCurrentWidget(canvas);
        canvas->setView(perspective->currentIndex());
    }
    updateEnablement();
}

void FightStudio::setView()
{
    if (perspective->currentIndex()==3 && (outputRevision!=revision || videoPath.isEmpty())) {
        perspective->setCurrentIndex(0); return;
    }
    toggleMovie(perspective->currentIndex()==3);
    setFrame(cursor);
}

void FightStudio::chooseBeat(int index)
{
    if (index<0 || index>=beats().size() || rendering()) return;
    stop();
    focus=index;
    updateBeat();
    setFrame(beats().at(index).toObject()["frame"].toInt());
}

namespace {
QString timingError(const QJsonObject& p)
{
    const int fps=p["fps"].toInt(), count=p["frames"].toInt();
    const auto beats=p["beats"].toArray();
    if (!QList<int>{24,30,60}.contains(fps) || count<fps || count>30*fps || beats.isEmpty() || beats.size()>181)
        return QObject::tr("Use 1 to 30 seconds at 24, 30 or 60 fps and at least one beat.");
    int previous=-1, rest=0;
    bool lastEvade=false;
    QString blades[2];
    for (const auto& v:beats) {
        const auto b=v.toObject();
        const int f=b["frame"].toInt(-1),who=b["actor"].toInt(-1);
        if (who<0 || who>1 || f<0 || f>=count) return QObject::tr("A beat falls outside this take.");
        const auto move=b["move"].toString();
        if (move=="slash") {
            if (!blades[who].isEmpty() && blades[who]!=b["side"].toString())
                return QObject::tr("Keep each actor’s sword in one hand for the take.");
            blades[who]=b["side"].toString();
        }
        const int prep=move=="air_kick" ? (4*fps+4)/5 : 0;
        const int release=move=="air_kick" ? (3*fps+4)/5 : 0;
        if (f-prep<0 || f+release>=count)
            return QObject::tr("An air kick needs %1 frames before contact and %2 after.").arg(prep).arg(release);
        const bool evading=b["response"].toString()=="evade";
        if (evading && f<(fps+4)/5)
            return QObject::tr("A side step needs at least %1 preparation frames.").arg((fps+4)/5);
        const int gap=qMax(evading || lastEvade?(fps+4)/5:(fps+5)/6,prep+rest);
        lastEvade=evading;
        if (previous>=0 && f-previous<gap)
            return QObject::tr("Leave at least %1 frames between these beats.").arg(gap);
        previous=f;
        rest=release;
    }
    return {};
}

QJsonObject withBeats(QJsonObject doc, const QJsonArray& beats)
{
    auto p=doc["plan"].toObject();
    p["beats"]=beats;
    doc["plan"]=p;
    return doc;
}
}

void FightStudio::retime(int index,int frame)
{
    if (loading || rendering() || index<0 || index>=beats().size()) return;
    auto entries=beats();
    auto r=entries.takeAt(index).toObject();
    r["frame"]=frame;
    int where=0;
    while (where<entries.size() && entries.at(where).toObject()["frame"].toInt()<frame) ++where;
    entries.insert(where,r);
    apply(withBeats(document,entries),where,frame);
}

void FightStudio::editBeat()
{
    if (loading || rendering() || document.isEmpty()) return;
    auto list=beats();
    auto b=list.at(focus).toObject();
    b["actor"]=actor->currentIndex();
    b["move"]=attack->currentData().toString();
    b["response"]=reply->currentData().toString();
    b["side"]=side->currentData().toString();
    b["power"]=power->value();
    b["shot"]=shot->currentData().toString();
    b["pressure"]=pressure->value();
    b["stance"]=stance->value();
    b["windup"]=windup->value();
    b["adjust"]=QJsonArray{adjust[0]->value()/100.,adjust[1]->value()/100.,adjust[2]->value()/100.};
    list.replace(focus,b);
    apply(withBeats(document,list),focus,b["frame"].toInt());
}

void FightStudio::addBeat()
{
    if (!add->isEnabled()) return;
    const auto old=beats();
    for (int distance=0;distance<frames();++distance) {
        const int at=cursor+distance<frames() ? cursor+distance : cursor+distance-frames();
        int index=0;
        while (index<old.size() && old.at(index).toObject()["frame"].toInt()<at) ++index;
        const int who=index?1-old.at(index-1).toObject().value("actor").toInt():0;
        auto list=old;
        list.insert(index,QJsonObject{{"frame",at},{"actor",who},{"move","jab"},{"response","block"},
                                      {"side","L"},{"power",1.}});
        const auto next=withBeats(document,list);
        if (!timingError(next.value("plan").toObject()).isEmpty()) continue;
        apply(next,index,at);
        inspector->setCurrentIndex(0);
        return;
    }
    updateStatus(tr("No clear interval. Increase the length in Scene or spread the beats."),true);
}

void FightStudio::removeBeat()
{
    if (!remove->isEnabled()) return;
    auto list=beats();
    list.removeAt(focus);
    const int where=qMin(focus,int(list.size())-1);
    apply(withBeats(document,list),where,list.at(where).toObject().value("frame").toInt());
}

void FightStudio::changeClock(int hz,int count)
{
    auto next=document;
    auto p=plan();
    auto entries=beats();
    if (hz!=fps()) {
        auto cfg=next["settings"].toObject();
        if (const int held=cfg["hitStop"].toInt();held>0) {
            cfg["hitStop"]=qBound(1,qRound(held*double(hz)/fps()),4);
            next["settings"]=cfg;
        }
        for (int i=0;i<entries.size();++i) {
            auto b=entries.at(i).toObject();
            b["frame"]=qRound(b["frame"].toInt()*double(hz)/fps());
            entries.replace(i,b);
        }
    }
    p["fps"]=hz; p["frames"]=count; p["beats"]=entries;
    next["plan"]=p;
    apply(next,focus,qRound(cursor*double(hz)/fps()));
}

void FightStudio::changeSettings()
{
    if (loading || rendering() || document.isEmpty()) return;
    auto next=document;
    next["settings"]=QJsonObject{{"view",view->currentData().toString()},{"stage",stage->currentData().toString()},
                                  {"samples",samples->currentData().toInt()},{"height",resolution->currentData().toInt()},
                                  {"accents",accents->value()},{"impactStyle",impactStyle->currentData().toString()},
                                  {"hitStop",hitStop->value()},{"foley",foley->value()}};
    apply(next,focus,cursor);
}

void FightStudio::remember()
{
    if (undoList.size()>=80) undoList.removeFirst();
    undoList.append({document,focus,cursor});
    redoList.clear();
}

void FightStudio::history(int delta)
{
    auto& src=delta<0?undoList:redoList;
    if (rendering() || src.isEmpty()) return;
    (delta<0?redoList:undoList).append({document,focus,cursor});
    const auto target=src.takeLast();
    apply(target.document,target.focus,target.cursor,false);
}

namespace { QString planError(const QJsonObject& value); }

void FightStudio::apply(const QJsonObject& value,int index,int at,bool change)
{
    if (rendering() || starting) return;
    const auto issue=planError(value);
    if (!issue.isEmpty()) {
        updateUi();
        updateStatus(issue,true);
        return;
    }
    if (change && value==document) { updateUi(); return; }
    if (change) remember();
    stop();
    if (movieActive) perspective->setCurrentIndex(0);
    player->setSource({});
    const auto poseSettings=[](const QJsonObject& doc) {
        const auto cfg=doc.value("settings").toObject();
        return std::pair{cfg.value("view").toString("director"),cfg.value("hitStop").toInt()};
    };
    const bool keepPoses=ready() && value.value("plan")==document.value("plan") && poseSettings(value)==poseSettings(document);
    document=value;
    ++revision;
    focus=qBound(0,index,int(beats().size())-1);
    cursor=qBound(0,at,frames()-1);
    if (keepPoses) {
        previewRevision=revision;
        report.remove("cast");
        report.remove("foley");
        updateReview();
        updateStatus(tr("Poses retained. Render to see the new scene settings."));
    } else {
        report={}; framing={};
        details->clear();
        reviewState->setText(tr("Waiting for pose checks…"));
        schedule();
    }
    updateUi();
    storeDraft();
}


namespace {
constexpr auto maxPlanBytes=128*1024;
bool keysOnly(const QJsonObject& object,const QStringList& names)
{
    for (auto it=object.begin();it!=object.end();++it)
        if (!names.contains(it.key())) return false;
    return true;
}
bool within(QJsonValue value,double low,double high)
{
    return value.isUndefined() || (value.isDouble() && value.toDouble()>=low && value.toDouble()<=high);
}
bool choice(QJsonValue value, const QStringList& choices)
{
    return value.isString() && choices.contains(value.toString());
}

// Validate data before asking the user to discard a working plan. Paths and
// scripts are never document properties, including paths to the cast.
QString planError(const QJsonObject& value)
{
    if (value.value("format")!="cazy-fight" || value.value("schema").toInt()!=1
            || !keysOnly(value,{"format","schema","plan","settings"}))
        return QObject::tr("Choose a version 1 Fight Studio plan.");
    const auto p=value["plan"].toObject();
    if (!keysOnly(p,{"fps","frames","beats"})) return QObject::tr("Unsupported timing options.");
    const auto timing=timingError(p);
    if (!timing.isEmpty()) return timing;
    int index=0;
    for (const auto& entry:p.value("beats").toArray()) {
        ++index;
        const auto b=entry.toObject();
        if (!keysOnly(b,{"frame","actor","move","response","side","power","shot","windup","stance","pressure","adjust"})
                || !choice(b["move"],{"jab","hook","cross","slash","kick","air_kick"})
                || !choice(b["response"],{"block","dodge","hit","evade"})
                || !choice(b["side"],{"L","R"})
                || (b.contains("shot") && !choice(b["shot"],{"auto","keep","low","high","close","orbit","follow","wide"}))
                || !within(b["power"],.5,1.5) || !within(b["pressure"],-1.,1.)
                || !within(b["windup"],.75,1.25) || !within(b["stance"],.8,1.2))
            return QObject::tr("Check the move, response and controls on beat %1.").arg(index);
        if (b.contains("adjust")) {
            const auto a=b["adjust"].toArray();
            if (a.size()!=3 || !std::all_of(a.begin(),a.end(),[](QJsonValue v){return within(v,-.4,.4);}))
                return QObject::tr("Check the target on beat %1. Use three offsets within ±40 cm.").arg(index);
        }
    }
    const auto s=value["settings"].toObject();
    if ((value.contains("settings") && !value["settings"].isObject())
            || !keysOnly(s,{"view","stage","height","samples","accents","impactStyle","hitStop","foley"})
            || (s.contains("impactStyle") && !choice(s["impactStyle"],{"classic","ink","surge","off"}))
            || (s.contains("hitStop") && (s["hitStop"].toInt(-1)<0 || s["hitStop"].toInt()>4))
            || !within(s["foley"],0.,2.)
            || (s.contains("view") && !choice(s["view"],{"director","locked"}))
            || (s.contains("stage") && !choice(s["stage"],{"terrace","neutral","lantern"}))
            || (s.contains("height") && !QList<int>{360,720,1080}.contains(s["height"].toInt()))
            || (s.contains("samples") && !QList<int>{4,8,16,32}.contains(s["samples"].toInt()))
            || !within(s["accents"],0.,1.5))
        return QObject::tr("Check the camera and output settings.");
    return {};
}

QJsonObject readObject(const QString& path,qint64 limit)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size()<2 || f.size()>limit) return {};
    const auto bytes=f.read(limit+1);
    return bytes.size()<=limit ? QJsonDocument::fromJson(bytes).object() : QJsonObject{};
}

QString draftKey(QString id) { return "fightStudio/drafts/"+id; }
std::unique_ptr<QLockFile> lockDraft(const QString& id)
{
    const auto uuid=QUuid(id);
    if (uuid.isNull() || id!=uuid.toString(QUuid::WithoutBraces)) return {};
    const auto root=cazyTempDirectory();
    if (root.isEmpty()) return {};
    auto lock=std::make_unique<QLockFile>(QDir(root).filePath("fight-"+id+".lock"));
    lock->setStaleLockTime(0);
    if (!lock->tryLock()) return {};
    return lock;
}
QString draftTime(const QString& id) { return "fightStudio/times/"+id; }
}

bool FightStudio::saveAt(const QString& path, QString& error)
{
    error=planError(document);
    if (!error.isEmpty()) return false;
    if (!path.endsWith(".cazyfight",Qt::CaseInsensitive)) {
        error=tr("Choose a file ending in .cazyfight.");
        return false;
    }
    QSaveFile f(path);
    auto bytes=QJsonDocument(document).toJson(QJsonDocument::Indented);
    if (bytes.size()>maxPlanBytes) bytes=QJsonDocument(document).toJson(QJsonDocument::Compact);
    if (bytes.size()>maxPlanBytes || !f.open(QIODevice::WriteOnly) || f.write(bytes)!=bytes.size() || !f.commit()) {
        error=tr("Could not save this plan. %1").arg(f.errorString());
        return false;
    }
    saved=document;
    presetName=QFileInfo(path).completeBaseName();
    setWindowTitle(tr("%1[*] — Fight Studio").arg(presetName));
    forgetDraft();
    updateEnablement();
    updateStatus(tr("Plan saved. Choose any local MMD actors again when reopening."));
    return true;
}

bool FightStudio::savePlan()
{
    stop();
    if (document.isEmpty() || rendering()) return false;
    QDir().mkpath(projects());
    auto path=QFileDialog::getSaveFileName(this,tr("Save fight plan"),QDir(projects()).filePath(presetName+".cazyfight"),
                                           tr("Fight Studio plan (*.cazyfight)"));
    if (path.isEmpty()) return false;
    if (!path.endsWith(".cazyfight",Qt::CaseInsensitive)) {
        path+=".cazyfight";
        if (QFileInfo::exists(path) && QMessageBox::question(this,tr("Replace plan?"),tr("Replace the existing plan %1?").arg(QFileInfo(path).fileName()),
                 QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return false;
    }
    QString error;
    if (saveAt(path,error)) return true;
    updateStatus(error,true);
    return false;
}

bool FightStudio::discardChanges(bool releaseDraft)
{
    if (rendering()) { updateStatus(tr("Cancel the running job or wait until it finishes."),true); return false; }
    stop();
    if (document.isEmpty() || document==saved) return true;
    const auto result=QMessageBox::question(this,tr("Save changes?"),tr("Save this fight plan before continuing?"),
         QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
    if (result==QMessageBox::Save) return savePlan();
    if (result!=QMessageBox::Discard) return false;
    if (releaseDraft) forgetDraft();
    return true;
}

bool FightStudio::openAt(const QString& path,QString& error)
{
    const auto value=readObject(path,maxPlanBytes);
    error=planError(value);
    if (!error.isEmpty() || !discardChanges()) return false;
    undoList.clear();
    redoList.clear();
    presetName=QFileInfo(path).completeBaseName();
    setWindowTitle(tr("%1[*] — Fight Studio").arg(presetName));
    saved=value;
    resetCast();
    apply(value,0,0,false);
    inspector->setCurrentIndex(0);
    return true;
}

void FightStudio::stageDirection(const QString& prompt,const QString& video)
{
    if (rendering()) {
        updateStatus(tr("Finish or stop the current render, then ask AI Director again."),true);
        return;
    }
    directionQueued=true;
    pendingPrompt=prompt;
    pendingVideo=video;
    if (direction->isEnabled()) QTimer::singleShot(0,this,&FightStudio::direct);
}

void FightStudio::direct()
{
    if (!direction->isEnabled() || !isVisible() || findChild<FightDirection*>()) return;
    stop();
    const QSettings settings;
    auto* dialog=new FightDirection(workspace.filePath("combat_job.py"),python(),fps(),
        pendingPrompt,pendingVideo,settings.value("director/model").toString(),settings.value("director/port").toInt(),this);
    pendingPrompt.clear();
    pendingVideo.clear();
    directionQueued=false;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog,&QDialog::accepted,this,[this,dialog]{
        auto proposed=document;
        proposed["plan"]=dialog->proposal();
        const auto cues=dialog->productionSettings();
        if (!cues.isEmpty()) {
            auto settings=proposed["settings"].toObject();
            for (auto i=cues.constBegin();i!=cues.constEnd();++i) settings[i.key()]=i.value();
            proposed["settings"]=settings;
        }
        apply(proposed,0,0);
        inspector->setCurrentIndex(0);
    });
    dialog->open();
}

void FightStudio::openPlan()
{
    stop();
    const auto path=QFileDialog::getOpenFileName(this,tr("Open fight plan"),projects(),tr("Fight Studio plan (*.cazyfight)"));
    QString error;
    if (!path.isEmpty() && !openAt(path,error) && !error.isEmpty()) updateStatus(error,true);
}

bool FightStudio::newExample(const QString& key)
{
    const QJsonObject defaults{{"impactStyle","surge"},{"hitStop",1},{"foley",1.}};
    const QJsonObject value{{"format","cazy-fight"},{"schema",1},{"plan",examples.value(key)},{"settings",defaults}};
    const auto issue=planError(value);
    if (!issue.isEmpty()) { updateStatus(issue,true); return false; }
    if (!discardChanges()) return false;
    undoList.clear();
    redoList.clear();
    saved=value;
    presetName=displayName(key);
    setWindowTitle(tr("%1[*] — Fight Studio").arg(presetName));
    resetCast();
    apply(value,0,0,false);
    inspector->setCurrentIndex(0);
    return true;
}

void FightStudio::refreshDrafts()
{
    QSettings settings;
    settings.beginGroup("fightStudio/drafts");
    const auto keys=settings.childKeys();
    settings.endGroup();
    QMultiMap<qint64,QString> drafts;
    for (const auto& key:keys) {
        if (key==draftId || !lockDraft(key)) continue;
        drafts.insert(-settings.value(draftTime(key)).toLongLong(),key);
    }
    recoveryMenu->clear();
    for (auto it=drafts.cbegin();it!=drafts.cend();++it) {
        const auto stamp=it.key()?QDateTime::fromMSecsSinceEpoch(-it.key()).toString("yyyy-MM-dd   HH:mm:ss"):tr("Earlier draft");
        const auto id=it.value();
        auto* action=recoveryMenu->addAction(stamp+"   ·   "+id.left(6));
        connect(action,&QAction::triggered,this,[this,id]{resumeDraft(id);});
    }
    recover->setVisible(!drafts.isEmpty());
}

void FightStudio::storeDraft()
{
    if (document.isEmpty() || document==saved) { forgetDraft(); return; }
    QSettings settings;
    if (draftId.isEmpty()) {
        draftId=QUuid::createUuid().toString(QUuid::WithoutBraces);
        draftLock=lockDraft(draftId);
        if (!draftLock) {
            draftId.clear();
            updateStatus(tr("Draft recovery is unavailable. Use Save plan to keep your changes."),true);
            return;
        }
    }
    settings.setValue(draftKey(draftId),QJsonDocument(document).toJson(QJsonDocument::Compact));
    settings.setValue(draftTime(draftId),QDateTime::currentMSecsSinceEpoch());
    settings.sync();
    if (settings.status()!=QSettings::NoError)
        updateStatus(tr("Draft recovery could not be saved. Use Save plan to keep your changes."),true);
}

void FightStudio::forgetDraft()
{
    if (draftId.isEmpty()) return;
    QSettings settings;
    settings.remove(draftKey(draftId));
    settings.remove(draftTime(draftId));
    settings.sync();
    draftLock.reset();
    draftId.clear();
}

void FightStudio::resumeDraft(const QString& id)
{
    if (id==draftId) return;
    auto claim=lockDraft(id);
    if (!claim) {
        updateStatus(tr("Another window is editing that draft."),true);
        return;
    }
    QSettings settings;
    const auto raw=settings.value(draftKey(id)).toByteArray();
    const auto value=raw.size()<=maxPlanBytes?QJsonDocument::fromJson(raw).object():QJsonObject{};
    if (!planError(value).isEmpty()) {
        updateStatus(tr("This recovery copy is unavailable or damaged."),true);
        return;
    }
    if (!discardChanges()) return;
    draftId=id;
    draftLock=std::move(claim);
    undoList.clear();
    redoList.clear();
    saved={};
    resetCast();
    presetName=tr("Recovered fight");
    setWindowTitle(tr("Recovered fight[*] — Fight Studio"));
    apply(value,0,0,false);
    refreshDrafts();
}

bool FightStudio::closeForExit(bool releaseDraft)
{
    if (rendering()) {
        if (!isVisible()) show();
        raise();
        updateStatus(tr("The render is still running. Cancel it or wait before closing."),true);
        return false;
    }
    return discardChanges(releaseDraft);
}

void FightStudio::closeEvent(QCloseEvent* event)
{
    if (!closeForExit()) { event->ignore(); return; }
    if (document!=saved) {
        undoList.clear(); redoList.clear();
        if (!saved.isEmpty()) apply(saved,0,0,false);
        else if (examples.contains("hands")) { document={}; newExample("hands"); }
    }
    event->accept();
}

void FightStudio::reject() { close(); }
void FightStudio::hideEvent(QHideEvent* event) { stop(); QDialog::hideEvent(event); }

void FightStudio::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    refreshDrafts();
    if (examples.isEmpty() && active.isEmpty()) launch("examples");
    else if (!document.isEmpty() && !ready() && active.isEmpty()) schedule();
}

void FightStudio::timelineError(const QString& reason) { updateStatus(reason,true); }
void FightStudio::placed() { stop(); hide(); }


FightStudio::~FightStudio()
{
    QObject::disconnect(&process,nullptr,this,nullptr);
    if (process.state()!=QProcess::NotRunning) {
        if (rendering()) cancel();
        else process.kill();
        if (!process.waitForFinished(5000)) { process.kill(); process.waitForFinished(1500); }
    }
    player->stop();
}

QString FightStudio::python() const
{
    const auto runtime=QDir(MotionStudio::runtime()).filePath("python/Scripts/python.exe");
    if (QFileInfo(runtime).isFile()) return runtime;
    const auto blender=MotionStudio::blenderPath();
    if (!blender.isEmpty()) {
        const auto base=QFileInfo(blender).absoluteDir();
        for (const auto& dir:base.entryList({"[456789].*"},QDir::Dirs,QDir::Name|QDir::Reversed)) {
            const auto candidate=base.filePath(dir+"/python/bin/python.exe");
            if (QFileInfo(candidate).isFile()) return candidate;
        }
    }
    return studioPython();
}

bool FightStudio::initialize()
{
    if (!workspace.isValid()) {
        updateStatus(tr("Cannot create a private working folder. Check your CAI storage settings."),true);
        return false;
    }
    for (const auto* name:{"combat_job.py","combat_solver.py","combat_camera.py","combat_scene.py",
                           "combat_stage.py","combat_lantern.py","combat_accents.py","combat_cast.py","combat_mmd.py",
                           "combat_director.py","combat_rhythm.py","combat_foley.py"}) {
        const auto path=workspace.filePath(name);
        if (!QFileInfo::exists(path) && !QFile::copy(QString(":/motion-studio/")+name,path)) {
            updateStatus(tr("Cannot prepare %1. Check free space or repair CAI.").arg(name),true);
            return false;
        }
    }
    return true;
}

void FightStudio::chooseBlender()
{
    stop();
    const auto path=QFileDialog::getOpenFileName(this,tr("Locate Blender"),MotionStudio::blenderPath(),
                                                 tr("Blender (blender.exe)"));
    if (path.isEmpty() || !QFileInfo(path).isExecutable()) return;
    if (QFileInfo(path).fileName().compare("blender.exe",Qt::CaseInsensitive)!=0) {
        updateStatus(tr("Choose the installed blender.exe."),true); return;
    }
    QSettings().setValue("motionStudio/blender",path);
    if (examples.isEmpty()) launch("examples");
    else if (!ready()) schedule();
    else updateStatus(tr("Blender path updated in CAI's animation studios."));
}

void FightStudio::schedule()
{
    canvas->clear(tr("Updating poses…"));
    updateStatus(tr("Updating the exchange…"));
    previewPending=true;
    debounce.start();
}

void FightStudio::launch(const QString& action)
{
    if (!active.isEmpty()) {
        if (action=="preview") previewPending=true;
        return;
    }
    const bool build=action=="render" || action=="scene";
    if (build && !ready()) return;
    if (action=="preview" && document.isEmpty()) return;
    if (!initialize()) return;
    const auto interpreter=python();
    if (interpreter.isEmpty()) {
        canvas->clear(tr("Locate Blender in Scene or set up the 3D Studio runtime."));
        inspector->setCurrentIndex(1);
        updateStatus(tr("No Python runtime found. Choose Blender 4.5 or newer under Scene."),true);
        return;
    }
    auto scratch=std::make_unique<QTemporaryDir>(workspace.filePath("task-XXXXXX"));
    if (!scratch->isValid()) { updateStatus(tr("Cannot create a working folder."),true); return; }
    QJsonObject request{{"mode",action}};
    if (action!="examples") request["document"]=document;
    if (build) {
        const auto blender=MotionStudio::blenderPath();
        if (!QFileInfo(blender).isFile()) {
            inspector->setCurrentIndex(1);
            updateStatus(tr("Choose Locate Blender under Scene to render this exchange."),true); return;
        }
        if (action=="render") {
            const auto ffmpeg=VideoExport::ffmpegExecutable();
            const auto ffprobe=VideoExport::ffprobeExecutable();
            if (!QFileInfo(ffmpeg).isFile() || !QFileInfo(ffprobe).isFile()) {
                updateStatus(tr("CAI needs FFmpeg and FFprobe to render and verify this clip."),true); return;
            }
            request["ffmpeg"]=ffmpeg;
            request["ffprobe"]=ffprobe;
        }
        if (!modelPaths[0].isEmpty() || !modelPaths[1].isEmpty()) {
            const auto addon=addonFolder;
            if (!QFileInfo(QDir(addon).filePath("ready")).isFile()) {
                updateStatus(tr("Install MMD Tools from MMD Studio before using a local character."),true); return;
            }
            for (const auto& path:modelPaths) if (!path.isEmpty() && !QFileInfo(path).isFile()) {
                updateStatus(tr("A selected MMD file is missing. Choose it again under Scene."),true); return;
            }
            request["models"]=QJsonArray{modelPaths[0],modelPaths[1]};
            request["addon"]=addon;
            request["performance"]=performance->isChecked();
        }
        if (!QDir().mkpath(projects())) { updateStatus(tr("Cannot create the Fight Studio project folder."),true); return; }
        QTemporaryDir take(QDir(projects()).filePath(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-")+"XXXXXX"));
        if (!take.isValid()) { updateStatus(tr("Cannot create a new render folder."),true); return; }
        take.setAutoRemove(false);
        workFolder=take.path();
        request["destination"]=workFolder;
        request["blender"]=blender;
        stop();
    }
    cancelled=false;
    starting=action=="examples";
    previewPending=false;
    scratchDir=std::move(scratch);
    active=action;
    runningRevision=revision;
    response={};
    stderrTail.clear();
    progress->setRange(0,0);
    updateEnablement();
    process.setWorkingDirectory(scratchDir->path());
    process.start(interpreter,{"-I","-B","-u",workspace.filePath("combat_job.py")});
    if (active.isEmpty()) return;
    process.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
    process.closeWriteChannel();
}

void FightStudio::readLines()
{
    while (process.canReadLine()) {
        const auto record=QJsonDocument::fromJson(process.readLine()).object();
        const auto phase=record.value("phase").toString();
        if (phase=="ready" || phase=="preview" || phase=="examples" || phase=="error" || phase=="cancelled") {
            response=record;
            continue;
        }
        if (cancelled || runningRevision!=revision) continue;
        if (phase=="solving") updateStatus(tr("Solving poses and checking contact…"));
        else if (phase=="building") updateStatus(tr("Building the editable Blender scene…"));
        else if (phase=="drawing") {
            const int count=record["count"].toInt();
            const int done=record["done"].toInt();
            progress->setRange(0,count);
            progress->setValue(done);
            updateStatus(tr("Rendering frame %1 of %2…").arg(done).arg(count));
        } else if (phase=="foley") {
            progress->setRange(0,0);
            updateStatus(tr("Mixing movement and contact sounds\u2026"));
        } else if (phase=="encode") {
            progress->setRange(0,0);
            updateStatus(record["fallback"].toBool()?tr("GPU encode unavailable. Encoding on CPU…"):tr("Encoding the MP4…"));
        } else if (phase=="checking") updateStatus(tr("Decoding the movie to check every frame…"));
    }
}

void FightStudio::cancel()
{
    if (!rendering() || !scratchDir || cancelled) return;
    QFile flag(scratchDir->filePath("cancel"));
    if (!flag.open(QIODevice::WriteOnly)) { updateStatus(tr("Could not request cancellation. Check the working folder."),true); return; }
    flag.close();
    cancelled=true;
    cancelButton->setEnabled(false);
    updateStatus(tr("Stopping the render…"));
}

void FightStudio::finish(bool normal,QString reason)
{
    if (active.isEmpty()) return;
    const auto done=active;
    const auto phase=response.value("phase").toString();
    const bool current=revision==runningRevision;
    const bool build=rendering();
    const bool aborted=cancelled || phase=="cancelled";
    active.clear();
    starting=false;
    if (reason.isEmpty()) reason=response.value("message").toString();
    if (reason.isEmpty()) reason=QString::fromUtf8(stderrTail).trimmed().right(512);
    if (reason.isEmpty()) reason=tr("The worker did not return a complete result.");
    bool ok=false;
    if (current && normal && !aborted) {
        if (done=="examples" && phase=="examples") {
            examples=response.value("plans").toObject();
            newMenu->clear();
            for (const auto& item:QList<QPair<QString,QString>>{{"hands",tr("Hand-to-hand")},{"sword",tr("Blade exchange")},{"rush",tr("Air kick and counter")}}) {
                if (examples.contains(item.first))
                    newMenu->addAction(item.second,this,[this,key=item.first]{newExample(key);});
            }
            ok=newExample("hands");
        } else if (done=="preview" && phase=="preview") {
            const auto result=readObject(scratchDir->filePath("preview.json"),32*1024*1024);
            const auto shots=result["framing"].toObject();
            const auto checks=result["report"].toObject();
            if (result["frames"].toArray().size()==frames() && shots["cameras"].toArray().size()==frames()
                    && checks["contacts"].toArray().size()==beats().size()) {
                previewRevision=runningRevision;
                report=checks;
                framing=shots;
                canvas->setMotion(result);
                setFrame(cursor);
                updateReview();
                const int warnings=checks["warnings"].toArray().size();
                updateStatus(warnings?tr("Review %1 motion warnings under Checks.").arg(warnings):
                    tr("Poses ready. Drag a diamond to retime an exchange."),warnings>0);
                ok=true;
            }
        } else if (build && phase=="ready") {
            const QDir dest(workFolder);
            const auto scene=dest.filePath("Fight.blend"), moviePath=dest.filePath("Fight.mp4");
            const auto summary=readObject(dest.filePath("Report.json"),2*1024*1024);
            const auto stageInfo=summary.value("stage").toObject();
            const auto delivery=summary.value("delivery").toObject();
            const auto length=response.value("durationMs").toInt();
            const bool render=done=="render";
            const bool soundOk=!document.value("settings").toObject()["foley"].toDouble()
                || (QFileInfo(dest.filePath("Foley.wav")).size()>44
                    && summary["foley"].toObject()["samples"].toInt()==frames()*(48000/fps())
                    && (!render || delivery["audio"].isObject()));
            if (soundOk && QFileInfo(scene).size()>1024 && stageInfo["actors"].toArray().size()==2
                    && stageInfo["frames"].toInt()==frames() && stageInfo["fps"].toInt()==fps()
                    && (!render || (QFileInfo(moviePath).size()>0 && delivery["frames"].toInt()==frames()
                    && qAbs(length-qRound(1000.*frames()/fps()))<=1))) {
                latestFolder=workFolder;
                scenePath=scene;
                if (outputRevision!=revision) videoPath.clear();
                outputRevision=revision;
                report["cast"]=stageInfo["cast"];
                canvas->setRigDrift(stageInfo["cast"].toObject()["contact_drift_mm"].toArray());
                report["foley"]=summary["foley"];
                updateReview();
                if (render) {
                    videoPath=moviePath;
                    videoLength=length;
                    toggleMovie(true);
                    perspective->setCurrentIndex(3);
                    setFrame(0);
                }
                const auto issues=report.value("cast").toObject().value("warnings").toArray();
                if (!issues.isEmpty()) inspector->setCurrentIndex(2);
                updateStatus(!issues.isEmpty()?tr("Scene saved with %1 rig warnings. See Checks.").arg(issues.size()):
                    render?tr("Saved and verified %1 frames.").arg(frames()):tr("Saved the editable Blender scene."),!issues.isEmpty());
                ok=true;
            }
        }
    }
    if (current && !ok) {
        if (aborted) updateStatus(tr("Stopped. No new clip was sent to the timeline."));
        else {
            if (build && QFileInfo(workFolder).isDir()) latestFolder=workFolder;
            if (!build) canvas->clear(tr("Preview unavailable. Check the details under Checks."));
            details->setPlainText(reason);
            reviewState->setText(tr("Could not finish this job"));
            if (done=="examples") inspector->setCurrentIndex(1);
            else inspector->setCurrentIndex(2);
            updateStatus(reason.left(114),true);
            status->setToolTip(reason.toHtmlEscaped());
        }
    }
    scratchDir.reset();
    updateEnablement();
    if (previewPending && !debounce.isActive() && active.isEmpty()) debounce.start();
    if (directionQueued && direction->isEnabled()) QTimer::singleShot(0,this,&FightStudio::direct);
}

void FightStudio::selectModel(int i,const QString& path)
{
    if (rendering() || starting || i<0 || i>1 || path==modelPaths[i]) return;
    if (!path.isEmpty() && (!QFileInfo(path).isFile() || !QFileInfo(path).isAbsolute()
            || !QStringList{"pmx","pmd"}.contains(QFileInfo(path).suffix().toLower()))) {
        updateStatus(tr("Choose an extracted PMX or PMD file on this PC."),true);
        return;
    }
    modelPaths[i]=path;
    refreshCast();
    if (!document.isEmpty()) apply(document,focus,cursor,false);
}

void FightStudio::refreshCast()
{
    canvas->setRigDrift({});
    const QScopedValueRollback guard(loading,true);
    const bool customActors=!modelPaths[0].isEmpty() || !modelPaths[1].isEmpty();
    performance->setVisible(customActors);
    if (!customActors) performance->setChecked(false);
    for (int i=0;i<2;++i) {
        auto* b=chooseActor[i];
        const bool custom=!modelPaths[i].isEmpty();
        auto label=custom?QFileInfo(modelPaths[i]).completeBaseName():i?tr("Maia"):tr("Renn");
        label=b->fontMetrics().elidedText(label,Qt::ElideMiddle,118);
        b->setText(label.replace("&","&&")+"…");
        b->setToolTip(custom?modelPaths[i].toHtmlEscaped():tr("Choose a local MMD character"));
        actor->setItemText(i,actorName(i)+"   "+(custom?QFileInfo(modelPaths[i]).completeBaseName():i?tr("Maia"):tr("Renn")));
        clearActor[i]->setEnabled(custom);
    }
}

void FightStudio::resetCast()
{
    modelPaths[0].clear();
    modelPaths[1].clear();
    refreshCast();
}

#include "../tests/fight_studio.inc"

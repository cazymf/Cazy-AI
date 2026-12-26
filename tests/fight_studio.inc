// Real Qt controls and resource-extracted workers, with optional Blender pass.
// The test only runs in an isolated preferences tree and a fresh output folder.
#include <QApplication>
#include <QThread>
#include <QVideoSink>
#include <QVideoFrame>
#include <QScrollBar>
#include <QMouseEvent>

bool FightStudio::verify(const QDir& scratch)
{
    if (!player->audioOutput()) return false;
    player->audioOutput()->setMuted(true);
    const auto check=[&](bool ok,const char* name){
        if (!ok) std::fprintf(stderr,"Fight Studio %s. Active=%s. Status=%s. %s\n",name,
            qPrintable(active),qPrintable(status->text()),qPrintable(details->toPlainText().left(220)));
        return ok;
    };
    const auto wait=[](auto condition,int ms=12000) {
        QElapsedTimer t; t.start();
        do {
            QApplication::processEvents(QEventLoop::AllEvents,25);
            if (condition()) return true;
            QThread::msleep(4);
        } while (t.elapsed()<ms);
        return false;
    };
    const auto settled=[this] {return active.isEmpty() && !debounce.isActive() && ready();};
    const auto snapshot=[&](const QString& tag){
        if (!qEnvironmentVariableIsSet("CAZY_TEST_FIGHT_OUTPUT")) return true;
        QApplication::processEvents();
        return grab().save(scratch.filePath(tag+".png"));
    };
    if (!check(wait(settled) && newMenu->actions().size()>=3 && inspector->currentIndex()==0,
               "did not load and solve all example plans")) return false;
    const auto initial=document;
    if (!check(impactStyle->currentData()=="surge" && hitStop->value()==1 && foley->value()==1.
            && report["holds"].isArray(),"missing impact defaults")) return false;
    auto classic=document;
    classic.remove("settings");
    apply(classic,0,0,false);
    if (!check(wait(settled) && impactStyle->currentData()=="classic" && !hitStop->value()
            && !foley->value() && !report.contains("holds"),"old plan gained new effects")) return false;
    apply(initial,0,0,false);
    if (!check(wait(settled),"new take after legacy plan")) return false;
    if (!check(beats().size()==7 && beats().at(0).toObject()["frame"].toInt()==11 && frames()==90
           && report["contacts"].toArray().size()==7 && !send->isEnabled(),"incorrect initial solver output")) return false;
    resize(1150,734);
    const auto cfg=document["settings"].toObject();
    const auto visibleImpact=[&](int n,int mode=0) {
        canvas->setView(mode);
        setFrame(n);
        const auto styled=canvas->grab().toImage();
        canvas->setAccents(plan(),QJsonObject{{"impactStyle","off"}});
        const bool visible=canvas->grab().toImage()!=styled;
        canvas->setAccents(plan(),cfg);
        return visible;
    };
    if (!check(visibleImpact(37) && !visibleImpact(45) && !visibleImpact(15) && !visibleImpact(18)
            && !visibleImpact(37,1) && !visibleImpact(37,2),"impact appeared outside a confirmed contact or in diagnostic view")) return false;
    canvas->setView(0);
    QJsonArray drift;
    for (int i=0;i<frames();++i) drift.append(i==37?12.:0.);
    const auto cleanMarks=canvas->timelineBeats();
    canvas->setRigDrift(drift);
    const auto gapMarks=canvas->timelineBeats();
    if (!check(!visibleImpact(37) && cleanMarks==beats() && gapMarks.size()==cleanMarks.size()
            && gapMarks.at(3).toObject()["frame"].toInt()==37 && gapMarks.at(3).toObject()["response"]=="check reach"
            && gapMarks.at(1)==cleanMarks.at(1) && beats()==cleanMarks,
            "a rig gap produced a confirmed cue or altered the original plan")) return false;
    canvas->setRigDrift({});
    chooseBeat(1);
    trail->setChecked(true);
    if (!check(snapshot("First"),"cannot save pose view")) return false;
    perspective->setCurrentIndex(2);
    reply->setCurrentIndex(reply->findData("evade"));
    if (!check(wait(settled) && qAbs(report["contacts"].toArray().at(1).toObject()["lateral_shift_mm"].toDouble())>100.,
               "sidestep did not move the guard")) return false;
    timing->setValue(16);
    if (!check(timing->value()==18,"sidestep spacing accepted overlapping marks")) return false;
    undoButton->click();
    if (!check(wait(settled) && document==initial,"sidestep did not undo")) return false;
    const auto original=canvas->grab().toImage();
    playRate->setCurrentIndex(0);
    play->click();
    if (!check(wait([this]{return cursor>19;},1100),"quarter speed playback did not advance")) return false;
    play->click();
    if (!check(!clock.isActive() && canvas->grab().toImage()!=original,"unchanged poses during playback")) return false;
    playRate->setCurrentIndex(2);
    perspective->setCurrentIndex(0);

    // Drag a contact, then attempt an invalid drop and exercise exact history.
    const auto start=strip->handle(0);
    const auto dx=(strip->handle(1).x()-start.x())/7.;
    auto mouse=[this](QEvent::Type event,QPointF pos) {
        QMouseEvent msg(event,pos,strip->mapToGlobal(pos),
            event==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
            event==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(strip,&msg);
    };
    mouse(QEvent::MouseButtonPress,start);
    mouse(QEvent::MouseMove,start+QPointF(dx,0));
    mouse(QEvent::MouseButtonRelease,start+QPointF(dx,0));
    if (!check(timing->value()==12 && cursor==12 && !ready() && !draw->isEnabled() && isWindowModified(),
               "drag did not set contact or invalidate stale output")) return false;
    const auto moved=document;
    timing->setValue(18);
    if (!check(document==moved && timing->value()==12 && undoList.size()==1,"colliding beat replaced an earlier edit")) return false;
    undoButton->click();
    if (!check(document==initial && !isWindowModified(),"undo did not return to saved version")) return false;
    redoButton->click();
    if (!check(document==moved && wait(settled) && report["contacts"].toArray().at(0).toObject()["frame"].toInt()==12,
               "redo lost contact timing")) return false;
    const auto id=draftId;
    if (!check(!id.isEmpty() && QJsonDocument::fromJson(QSettings().value(draftKey(id)).toByteArray()).object()==moved,
               "draft did not retain latest edit")) return false;
    // A different, running window must not be offered for recovery.
    const auto another=QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto held=lockDraft(another);
    QSettings().setValue(draftKey(another),QJsonDocument(moved).toJson(QJsonDocument::Compact));
    refreshDrafts();
    if (!check(held && recoveryMenu->isEmpty(),"in-use draft offered to another session")) return false;
    held.reset();
    refreshDrafts();
    if (!check(recoveryMenu->actions().size()==1,"older draft not discoverable")) return false;
    QString error;
    const auto path=scratch.filePath("Quick test.cazyfight");
    if (!check(saveAt(path,error) && !isWindowModified() && !QSettings().contains(draftKey(id)), "save did not retire the draft")) return false;
    if (!check(QSettings().contains(draftKey(another)),"saving one window discarded another recovery copy")) return false;
    resumeDraft(another);
    if (!check(document==moved && isWindowModified() && wait(settled)
            && saveAt(scratch.filePath("Recovered.cazyfight"),error) && !QSettings().contains(draftKey(another)),
               "could not recover and retire older draft independently")) return false;
    auto malformed=moved;
    malformed["models"]=QJsonArray{"from-file", "unexpected"};
    auto unknown=moved;
    auto bs=beats();
    auto bad=bs.at(1).toObject();
    bad["move"]="unknown";
    bs.replace(1,bad);
    unknown=withBeats(unknown,bs);
    auto wrong=moved;
    wrong["settings"]=QJsonObject{{"height",77}};
    auto wrongHold=moved,wrongSound=moved,wrongStyle=moved;
    wrongHold["settings"]=QJsonObject{{"hitStop",2.5}};
    wrongSound["settings"]=QJsonObject{{"foley",true}};
    wrongStyle["settings"]=QJsonObject{{"impactStyle","unsupported"}};
    for (const auto& broken:{malformed,unknown,wrong,wrongHold,wrongSound,wrongStyle}) {
        QFile file(scratch.filePath("bad.cazyfight"));
        if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(broken).toJson())<0) return false;
        file.close();
        if (!check(!openAt(file.fileName(),error) && !error.isEmpty() && document==moved && ready(),
                   "unsafe document displaced the open plan")) return false;
    }
    // Issue a replacement edit during the previous Python job. Verify the
    // reported clock and solve data come from the second document only.
    if (!check(newExample("sword"),"missing blade plan")) return false;
    debounce.stop();
    launch("preview");
    if (!check(!active.isEmpty() && openAt(path,error) && document==moved && !ready() && wait(settled)
            && report["contacts"].toArray().size()==7 && undoList.isEmpty(),"stale job won a plan switch")) return false;
    inspector->setCurrentIndex(1);
    impactStyle->setCurrentIndex(impactStyle->findData("ink"));
    foley->setValue(.4);
    if (!check(ready() && !debounce.isActive() && document["settings"].toObject()["impactStyle"]=="ink"
            && document["settings"].toObject()["foley"].toDouble()==.4,"re-solved for ink or sound")) return false;
    hitStop->setValue(3);
    if (!check(!ready() && wait(settled) && report.contains("holds") && snapshot("Impact"),"did not update pose holds")) return false;
    for (int i=0;i<3;++i) undoButton->click();
    if (!check(wait(settled) && document==moved,"impact controls failed to undo")) return false;
    stage->setCurrentIndex(stage->findData("lantern"));
    if (!check(ready() && !debounce.isActive() && active.isEmpty()
            && document["settings"].toObject()["stage"]=="lantern" &&
            QFileInfo(workspace.filePath("combat_lantern.py")).size()>0,
            "night stage was absent or invalidated solved motion")) return false;
    undoButton->click();
    if (!check(document==moved && ready(),"undo failed to restore the original stage")) return false;
    samples->setCurrentIndex(samples->findData(16));
    if (!check(ready() && !debounce.isActive() && active.isEmpty(),"render quality re-solved unchanged poses")) return false;
    undoButton->click();
    timebase->setCurrentIndex(timebase->findData(60));
    if (!check(frames()==180 && fps()==60 && timing->value()==24 && hitStop->value()==2,"rate conversion changed timing")) return false;
    duration->setValue(240);
    if (!check(frames()==240,"duration control failed")) return false;
    setFrame(215);
    add->click();
    if (!check(beats().size()==8 && timing->value()==215,"beat insertion failed")) return false;
    remove->click();
    if (!check(beats().size()==7,"beat removal failed")) return false;
    for (int i=0;i<4;++i) undoButton->click();
    if (!check(document==moved && !isWindowModified() && newExample("rush") && wait(settled),
               "history across rate and duration changes failed")) return false;
    chooseBeat(0);
    timing->setValue(20);
    if (!check(timing->value()==26 && report["contacts"].toArray().first().toObject()["launch"].toInt()==19,
               "accepted insufficient jump preparation")) return false;
    if (auto* fine=findChild<QPushButton*>("fightFine")) fine->click(); else return false;
    adjust[0]->setValue(1.5);
    windup->setValue(1.05);
    if (!check(wait(settled) && qAbs(beats().first().toObject()["adjust"].toArray().at(0).toDouble()-.015)<1.e-8,
               "fine offset not in metres")) return false;
    undoButton->click();
    undoButton->click();
    if (!check(wait(settled) && !isWindowModified(),"fine correction history failed")) return false;
    for (auto size:{QSize(1150,734),QSize(940,540)}) {
        resize(size);
        for (int tab=0;tab<3;++tab) {
            inspector->setCurrentIndex(tab);
            QApplication::processEvents();
            const auto key=QString("Air-%1-%2").arg(tab).arg(size.width());
            if (!check(snapshot(key),"could not inspect controls")) return false;
            auto* panel=qobject_cast<QScrollArea*>(inspector->currentWidget());
            if (panel && panel->horizontalScrollBar()->maximum()>0) {
                std::fprintf(stderr,"Panel %d uses %d px in a %d px viewport, target %d x %d\n",
                    tab,panel->widget()->minimumSizeHint().width(),panel->viewport()->width(),size.width(),size.height());
                return check(false,"horizontal clipping on inspector");
            }
        }
    }
    inspector->setCurrentIndex(1);
    if (auto* clean=findChild<QPushButton*>("fightDiagnostic")) clean->click(); else return false;
    if (!check(perspective->currentIndex()==1 && stage->currentData()=="neutral" && !accents->isEnabled() && !impactStyle->isEnabled()
            && foley->value()==0. && !hitStop->value() && wait(settled) && !report.contains("holds")
            && framing.value("shots").toArray().size()==1 && snapshot("Clean"),"fixed view was not stationary")) return false;
    undoButton->click();
    perspective->setCurrentIndex(0);
    if (!check(wait(settled),"camera undo failed")) return false;
    if (FightDirection::verify(scratch,workspace.filePath("combat_job.py"),python())) return false;
    const auto preserved=document;
    direction->click();
    auto* prompt=findChild<FightDirection*>();
    if (!check(prompt && prompt->isVisible(),"direction panel did not open")) return false;
    auto* suggest=prompt->findChild<QPushButton*>("fightPropose");
    auto* accept=prompt->findChild<QPushButton*>("fightAccept");
    if (!suggest || !accept) return false;
    suggest->click();
    if (!check(wait([&]{return suggest->isEnabled();}) && accept->isEnabled()
            && !prompt->proposal().isEmpty() && document==preserved,"draft changed the open take")) return false;
    const auto directed=prompt->proposal();
    accept->click();
    if (!check(wait(settled) && plan()==directed && document["settings"]==preserved["settings"]
            && beats().size()==report["contacts"].toArray().size(),"could not apply the exchange")) return false;
    undoButton->click();
    if (!check(wait(settled) && document==preserved && !isWindowModified(),"undo did not restore take")) return false;
    if (!qEnvironmentVariableIsSet("CAZY_TEST_FIGHT_RENDER")) return true;
    resize(1150,734);
    auto size=qEnvironmentVariableIntValue("CAZY_TEST_FIGHT_SIZE");
    resolution->setCurrentIndex(resolution->findData(size==1080?1080:size==720?720:360));
    if (qEnvironmentVariableIsSet("CAZY_TEST_FIGHT_60")) timebase->setCurrentIndex(timebase->findData(60));
    const auto pmx=qEnvironmentVariable("CAZY_TEST_FIGHT_PMX");
    if (!pmx.isEmpty()) {
        const auto runtime=qEnvironmentVariable("CAZY_TEST_FIGHT_ADDON");
        if (!runtime.isEmpty()) addonFolder=runtime;
        inspector->setCurrentIndex(1); // The Director returned to Exchange. Cast lives in Scene.
        selectModel(0,pmx);
        if (!check(performance->isVisible() && !performance->isChecked(),"performance opt-in was not explicit")) return false;
        performance->click();
        if (!check(modelPaths[0]==pmx,"custom MMD selection failed")) return false;
    }
    if (qEnvironmentVariableIsSet("CAZY_TEST_FIGHT_LANTERN"))
        stage->setCurrentIndex(stage->findData("lantern"));
    if (!check(wait(settled) && saveAt(scratch.filePath("Render.cazyfight"),error),"render plan could not be saved")) return false;
    // Start and stop a real external render after Blender has been launched.
    draw->click();
    if (!check(rendering() && !save->isEnabled() && !add->isEnabled()
            && wait([this]{return QFileInfo(QDir(workFolder).filePath("Blender.log")).exists() || active.isEmpty();})
            && rendering(),"did not start external job")) return false;
    const auto abandoned=workFolder;
    cancelButton->click();
    if (!check(wait([this]{return active.isEmpty();}) && !send->isEnabled()
            && !QFileInfo(QDir(abandoned).filePath("Fight.mp4")).exists(),"cancelled render was published")) return false;
    draw->click();
    if (!check(rendering() && workFolder!=abandoned && wait([this]{return active.isEmpty();},180000)
            && send->isEnabled() && movieActive && videoLength==3000 && QFileInfo(videoPath).size()>1024
            && QFileInfo(scenePath).size()>1024,"real render or independent audit failed")) return false;
    if (!check(QFileInfo(QDir(workFolder).filePath("Foley.wav")).size()>44
            && !report["foley"].toObject()["events"].toArray().isEmpty(),"fight sounds missing")) return false;
    if (!pmx.isEmpty() && !check(report.value("cast").toObject().value("actors").toArray().size()==2,
                               "imported rig audit missing")) return false;
    if (qEnvironmentVariableIsSet("CAZY_TEST_FIGHT_LIFE") && !check(
        !report.value("cast").toObject().value("actors").toArray().first().toObject().value("performance").toArray().isEmpty(),
        "expected performance controls were not animated")) return false;
    const auto videoUrl=player->source();
    play->click();
    if (!check(wait([this]{return movieActive && cursor>2 && movie->videoSink()->videoFrame().isValid();},5000)
            && !videoUrl.isEmpty() && player->hasAudio() && player->audioOutput()->isMuted(),"movie failed to play actual frames with an audio stream")) return false;
    if (!check(wait([this]{return cursor==frames()-1 && !player->isPlaying();},6000),
               "playback did not complete")) return false;
    stop();
    chooseBeat(0);
    if (!check(wait([this]{return qAbs(player->position()-qRound64(1000.*cursor/fps()))<50;}),
               "movie could not seek to impact")) return false;
    send->click();
    if (!check(!isVisible(),"send to timeline failed")) return false;
    adjust[0]->setValue(2.);
    return check(!send->isEnabled() && !movieActive && wait(settled) && !send->isEnabled(),
                  "old video remained sendable after an edit");
}

// Exercise the same controls, bundled worker and optional local text generation
// used by the workspace. No model download or service is required by CI.
int FightDirection::verify(const QDir& scratch,const QString& worker,const QString& python)
{
    const auto check=[](bool ok,const char* label,const QString& message={}) {
        if (!ok) std::fprintf(stderr,"Fight direction: %s. %s\n",label,qPrintable(message));
        return ok;
    };
    const auto wait=[](auto condition,int limit=12000) {
        QElapsedTimer time; time.start();
        do {
            QApplication::processEvents(QEventLoop::AllEvents,20);
            if (condition()) return true;
            QThread::msleep(4);
        } while (time.elapsed()<limit);
        return false;
    };
    const auto snapshot=[&scratch](FightDirection& w,const QString& name){
        if (!qEnvironmentVariableIsSet("CAZY_TEST_FIGHT_OUTPUT")) return true;
        QApplication::processEvents();
        return w.grab().save(scratch.filePath(name+".png"));
    };
    for (const auto* text:{"Fight studio: A dodges and counters","Create a 7.5-second fight with two actors",
                           "animate a duel","Plan a 12s combat sequence","Make an anime fight scene",
                           "Create a fight with surge impacts and sound",
                           "Please stage a 9s duel without sound effects"})
        if (!check(matches(text),"missed a direction",text)) return 1;
    for (const auto* text:{"Cut my recorded fight","Make a montage from a fight","create fight titles",
                           "recreate the fight footage","make the fight brighter","add a punch in zoom",
                           "make my fight clip louder","generate a thumbnail of the fight","make a fight transition",
                           "animate my fight title","animate a transition for this fight",
                           "make the fight sound quieter","create fight effects"})
        if (!check(!matches(text),"hijacked an editing request",text)) return 1;
    if (!check(durationHint("a 7.5-second fight")==7.5 && durationHint("8s")==8 &&
            durationHint("100 seconds")==30,"incorrect duration hints")) return 1;
    if (!check(productionCues("With ink impacts and sound. 2-frame hit stop, cinematic camera.")
            ==QJsonObject{{"impactStyle","ink"},{"hitStop",2},{"view","director"},{"foley",1.}},
            "explicit production cues lost")) return 1;
    if (!check(productionCues("Fixed side camera without sound effects, no impact effects and hit-stop off")
            ==QJsonObject{{"view","locked"},{"foley",0.},{"accents",0.},{"hitStop",0}},
            "negative production cues lost")) return 1;
    if (!check(productionCues("classic martial arts, a surge of energy and hit stop 12").isEmpty()
            && productionCues("no sound, hitstop for 3 frames, trails only")
            ==QJsonObject{{"foley",0.},{"hitStop",3},{"impactStyle","off"}},"unexpected production cues")) return 1;
    const QJsonArray entries{QJsonObject{{"name","qwen2.5-coder:7b"},{"size",1000}},
                             QJsonObject{{"name","gemma4:12b"},{"size",1200}},
                             QJsonObject{{"name","all-minilm:latest"},{"size",2}},
                             QJsonObject{{"name","other:text"},{"size",42},{"remote_host","remote"}}};
    if (!check(localChoice(entries,{})=="gemma4:12b" && localChoice(entries,"qwen2.5-coder:7b")=="qwen2.5-coder:7b"
        && localChoice(entries,"other:text").isEmpty() && localChoice(entries,"all-minilm:latest").isEmpty()
        && localChoice(entries,"missing").isEmpty(),"local model selection")) return 1;
    FightDirection d(worker,python,30,{},{},{},0,nullptr);
    d.setAttribute(Qt::WA_DontShowOnScreen);
    d.show();
    QApplication::processEvents();
    if (!check(!d.apply->isEnabled() && d.build->isEnabled() && d.mode->currentIndex()==0
            && !d.prompt->isVisible() && !d.clear->isVisible(),"unexpected initial mode")) return 1;
    d.duration->setValue(3.);
    d.style->setCurrentIndex(1);
    d.variation->setValue(19);
    d.build->click();
    if (!check(d.busy && !d.build->isEnabled() && !d.inputs->isEnabled() && !d.apply->isEnabled(),
            "controls were enabled during analysis")) return 1;
    if (!check(wait([&]{return !d.busy;}) && d.apply->isEnabled() && d.plan["fps"].toInt()==30
            && d.plan["frames"].toInt()==90 && d.steps->rowCount()>1
            && d.steps->rowCount()==d.plan["beats"].toArray().size() && snapshot(d,"Direction"),
            "guided planning",d.summary->text())) return 1;
    auto first=d.plan;
    d.duration->setValue(4.);
    if (!check(d.plan.isEmpty() && !d.apply->isEnabled() && d.steps->rowCount()==0,"stale proposal")) return 1;
    d.duration->setValue(3.);
    d.build->click();
    if (!check(wait([&]{return !d.busy;}) && d.plan==first,"unrepeatable variation",d.summary->text())) return 1;
    d.duration->setValue(30.);
    d.build->click();
    d.closeButton->click();
    if (!check(wait([&]{return !d.busy;}) && d.isVisible() && d.plan.isEmpty() && !d.apply->isEnabled()
            && d.build->isEnabled(),"cancel published an exchange",d.summary->text())) return 1;
    d.chooseReference(scratch.filePath("missing.mp4"));
    d.build->click();
    if (!check(wait([&]{return !d.busy;}) && d.plan.isEmpty() && d.clear->isVisible() && !d.apply->isEnabled(),
            "accepted unreadable reference")) return 1;
    d.clear->click();
    d.mode->setCurrentIndex(1);
    if (!check(!d.build->isEnabled() && d.prompt->isVisible() && !d.clear->isVisible(),"missing text accepted")) return 1;
    d.prompt->setPlainText(QString(1601,'x'));
    if (!check(!d.build->isEnabled(),"long prompt accepted")) return 1;
    d.close();
    const auto path=qEnvironmentVariable("CAZY_TEST_FIGHT_REFERENCE");
    const bool ai=qEnvironmentVariableIsSet("CAZY_TEST_FIGHT_AI");
    if (!ai && path.isEmpty()) return 0;
    const QString text=ai?QStringLiteral("A throws a jab which B blocks. B counters with a left hook. A dodges then A jumps and lands a strong air kick. Low camera on the jump."):QString();
    FightDirection live(worker,python,60,text,path,{},0,nullptr);
    live.setAttribute(Qt::WA_DontShowOnScreen);
    live.show();
    live.duration->setValue(6.);
    live.offset->setValue(16.8);
    live.build->click();
    if (!check(wait([&]{return !live.busy;},132000) && live.apply->isEnabled() &&
            live.plan["frames"].toInt()==360 && snapshot(live,"DirectionLive"),"live motion proposal",live.summary->text())) return 1;
    const auto stats=live.result["summary"].toObject();
    std::fprintf(stderr,"Director model %s. %s\n",qPrintable(live.modelName),qPrintable(live.summary->text()));
    if (!path.isEmpty() && !check(stats["sampled"].toInt()>0 && !stats["matched"].toArray().isEmpty(),
            "no reference timing detected")) return 1;
    if (ai) {
        const auto beats=live.plan["beats"].toArray();
        const auto a=beats.at(0).toObject(),b=beats.at(1).toObject(),c=beats.at(2).toObject();
        if (!check(beats.size()==3 && a["actor"].toInt()==0 && a["move"]=="jab" && a["response"]=="block"
            && b["actor"].toInt()==1 && b["move"]=="hook" && b["side"]=="L" && b["response"]=="dodge"
            && c["actor"].toInt()==0 && c["move"]=="air_kick" && c["response"]=="hit" && c["shot"]=="low",
            "unexpected live model interpretation",QString::fromUtf8(QJsonDocument(beats).toJson(QJsonDocument::Compact)))) return 1;
    }
    QFile output(scratch.filePath("Exchange.json"));
    if (!output.open(QIODevice::WriteOnly) || output.write(QJsonDocument(live.result).toJson())<1) return 1;
    live.apply->click();
    return !live.isVisible() && !live.proposal().isEmpty()?0:1;
}
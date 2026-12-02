#include "build_config.h"
#include "updater.h"
#include <QApplication>
#include <QMainWindow>
#include <QDockWidget>
#include <QLabel>
#include <QPushButton>
#include <QListWidget>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QStatusBar>
#include <QMenuBar>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QTimer>
#include <QSettings>
#include <QFileDialog>
#include <QSaveFile>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFileInfo>
#include <QSslSocket>
#include <QCloseEvent>

class Studio final: public QMainWindow {
public:
    Studio() {
        setWindowTitle("Cazy AI  |  v" CAZY_VERSION); resize(1240,780);
        setStyleSheet("QMainWindow,QWidget{background:#111722;color:#e5eaf3;font-size:13px} QDockWidget::title{background:#1e293b;padding:9px} QListWidget,QTextEdit{background:#182233;border:1px solid #344057;border-radius:6px;padding:6px} QPushButton{background:#7358c8;padding:10px;border:0;border-radius:5px;color:white} QPushButton:disabled{background:#293448;color:#8290a7} QMenuBar,QMenu{background:#1b2535} QMenu::item:selected{background:#7358c8} QProgressBar{border:1px solid #364258;text-align:center} QProgressBar::chunk{background:#a78bfa}");
        auto* monitor=new QLabel("CAZY AI\n\nNative C++ foundation\n\nPlayback and GPU compositor are not implemented yet.");
        monitor->setAlignment(Qt::AlignCenter); monitor->setStyleSheet("background:#090e16;color:#aab6cb;font-size:18px;border:1px solid #263247"); setCentralWidget(monitor);
        auto dock=[this](const QString& title,Qt::DockWidgetArea area,QWidget* body){ auto* d=new QDockWidget(title,this); d->setObjectName(title); d->setWidget(body); addDockWidget(area,d); return d; };
        auto* assets=new QWidget; auto* assetLayout=new QVBoxLayout(assets); auto* import=new QPushButton("Import media references"); media=new QListWidget; assetLayout->addWidget(import); assetLayout->addWidget(media); dock("MEDIA LIBRARY",Qt::LeftDockWidgetArea,assets);
        connect(import,&QPushButton::clicked,this,[this]{ const auto paths=QFileDialog::getOpenFileNames(this,"Add media references",{},"Media (*.mp4 *.mov *.mkv *.webm *.wav *.mp3 *.png *.jpg);;All files (*)"); for(const auto& p:paths) if(media->findItems(p,Qt::MatchExactly).isEmpty()){media->addItem(p);dirty=true;} });
        auto* ai=new QWidget; auto* aiLayout=new QVBoxLayout(ai); auto* intro=new QLabel("AI DIRECTOR\n\nThe editing action interface will be added in later versions. No AI model is connected."); intro->setWordWrap(true); auto* prompt=new QTextEdit; prompt->setPlaceholderText("AI commands will appear here in a future version"); prompt->setReadOnly(true); auto* generate=new QPushButton("Generate montage — not available"); generate->setEnabled(false); aiLayout->addWidget(intro); aiLayout->addWidget(prompt); aiLayout->addWidget(generate); dock("DIRECTOR",Qt::RightDockWidgetArea,ai);
        auto* timeline=new QLabel("Timeline foundation  •  No clips  •  Editing engine pending"); timeline->setMinimumHeight(120); timeline->setAlignment(Qt::AlignCenter); dock("TIMELINE",Qt::BottomDockWidgetArea,timeline);
        auto* f=menuBar()->addMenu("File"); f->addAction("New project",this,[this]{if(confirmDiscard()){media->clear();dirty=false;}}); f->addAction("Open project...",this,[this]{openProject();}); f->addAction("Save project...",this,[this]{saveProject();}); f->addSeparator(); f->addAction("Exit",this,&QWidget::close);
        auto* h=menuBar()->addMenu("Help"); h->addAction("Check for updates",this,[this]{updater.check(true);}); h->addAction("About Cazy AI",this,[this]{QMessageBox::information(this,"About","Cazy AI v" CAZY_VERSION "\nNative C++ starter • Qt 6\nIndependent of Cazy Studio");});
        auto* check=new QPushButton("Check for updates"); auto* bar=new QProgressBar; bar->setRange(0,100); bar->hide(); statusBar()->addPermanentWidget(bar); statusBar()->addPermanentWidget(check); statusBar()->showMessage("Foundation ready");
        connect(check,&QPushButton::clicked,this,[this]{updater.check(true);});
        connect(&updater,&Updater::status,this,[this,check](const QString& s){statusBar()->showMessage(s);check->setEnabled(!updater.busy());});
        connect(&updater,&Updater::updateAvailable,this,[this](const QString& v){ if(QMessageBox::question(this,"Update available","Download Cazy AI "+v+"?")==QMessageBox::Yes) updater.download(); });
        connect(&updater,&Updater::progress,this,[bar](qint64 n,qint64 total){bar->show();bar->setValue(total>0?int(100.0*n/total):0);});
        connect(&updater,&Updater::failed,this,[this,bar](const QString& s,bool interactive){bar->hide();if(interactive)QMessageBox::warning(this,"Update",s);});
        connect(&updater,&Updater::ready,this,[this,bar]{bar->hide();if(QMessageBox::question(this,"Install update","Installer verified. Install and close Cazy AI now?")==QMessageBox::Yes && confirmDiscard()) updater.install();});
        QSettings settings; restoreGeometry(settings.value("window/geometry").toByteArray()); restoreState(settings.value("window/state").toByteArray());
    }
    ~Studio() override { QSettings s; s.setValue("window/geometry",saveGeometry()); s.setValue("window/state",saveState()); }
    void startupCheck(){ updater.check(false); }
protected:
    void closeEvent(QCloseEvent* event) override { if(confirmDiscard())event->accept();else event->ignore(); }
private:
    QListWidget* media=nullptr; Updater updater; bool dirty=false;
    bool confirmDiscard(){if(!dirty)return true; auto choice=QMessageBox::question(this,"Unsaved project","Save current changes?",QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);if(choice==QMessageBox::Save)return saveProject();if(choice==QMessageBox::Discard){dirty=false;return true;}return false;}
    bool saveProject(){auto p=QFileDialog::getSaveFileName(this,"Save project",{},"Cazy AI project (*.cazyai)");if(p.isEmpty())return false;if(!p.endsWith(".cazyai",Qt::CaseInsensitive))p+=".cazyai";QJsonArray a;for(int i=0;i<media->count();++i)a.append(media->item(i)->text()); QJsonObject obj{{"format","cazy-ai"},{"schema",1},{"media",a}};QSaveFile out(p);auto bytes=QJsonDocument(obj).toJson();if(!out.open(QIODevice::WriteOnly)||out.write(bytes)!=bytes.size()||!out.commit()){QMessageBox::warning(this,"Save project","Could not save project");return false;}dirty=false;statusBar()->showMessage("Project saved");return true;}
    void openProject(){const auto p=QFileDialog::getOpenFileName(this,"Open project",{},"Cazy AI project (*.cazyai)");if(p.isEmpty())return;QFile in(p);if(!in.open(QIODevice::ReadOnly)||in.size()>16*1024*1024){QMessageBox::warning(this,"Open project","Cannot read project");return;} auto obj=QJsonDocument::fromJson(in.readAll()).object();if(obj.value("format").toString()!="cazy-ai"||obj.value("schema").toInt()!=1||!obj.value("media").isArray()){QMessageBox::warning(this,"Open project","Invalid or unsupported project");return;}if(!confirmDiscard())return;media->clear();for(const auto& x:obj.value("media").toArray())if(x.isString())media->addItem(x.toString());dirty=false;statusBar()->showMessage("Project opened");}
};
int main(int argc,char** argv){QApplication app(argc,argv);app.setOrganizationName("CazyAI");app.setApplicationName("CazyAI");app.setApplicationVersion(CAZY_VERSION); Studio studio; if(app.arguments().contains("--smoke-test")){if(!QSslSocket::supportsSsl())return 2;studio.show();QTimer::singleShot(300,&app,&QCoreApplication::quit);return app.exec();} studio.show();QTimer::singleShot(1200,&studio,[&studio]{studio.startupCheck();});return app.exec();}

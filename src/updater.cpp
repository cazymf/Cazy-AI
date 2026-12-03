#include "updater.h"
#include "build_config.h"
#include "storage_paths.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QVersionNumber>

Updater::Updater(QObject* parent): QObject(parent) {}
QNetworkRequest Updater::request(const QUrl& url) const {
    QNetworkRequest r(url);
    r.setRawHeader("User-Agent", QByteArray("CazyAI/")+CAZY_VERSION);
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
    r.setTransferTimeout(60000);
    return r;
}
void Updater::error(const QString& message,bool interactive) {
    active=false;
    emit status(message);
    emit failed(message,interactive);
}
void Updater::check(bool interactive) {
    if(active) return;
    active=true; interactiveCheck=interactive; assetUrl=QUrl(); expectedHash.clear(); downloadedPath.clear();
    emit status("Checking GitHub releases...");
    auto req=request(QUrl(QStringLiteral("https://api.github.com/repos/" CAZY_RELEASE_REPO "/releases/latest")));
    req.setRawHeader("Accept","application/vnd.github+json");
    req.setRawHeader("X-GitHub-Api-Version","2022-11-28");
    auto* reply=network.get(req);
    connect(reply,&QNetworkReply::finished,this,[this,reply] {
        const auto data=reply->readAll(); const auto err=reply->error(); const auto detail=reply->errorString(); reply->deleteLater();
        if(err!=QNetworkReply::NoError) { error("Update check unavailable: "+detail,interactiveCheck); return; }
        QJsonParseError parse; const auto doc=QJsonDocument::fromJson(data,&parse);
        if(parse.error!=QJsonParseError::NoError || !doc.isObject()) { error("Invalid GitHub release response",interactiveCheck); return; }
        const auto release=doc.object(); const auto tag=release.value("tag_name").toString();
        static const QRegularExpression semver("^v([0-9]+\\.[0-9]+\\.[0-9]+)$");
        auto match=semver.match(tag);
        if(!match.hasMatch() || release.value("draft").toBool() || release.value("prerelease").toBool()) { error("No valid stable release",interactiveCheck); return; }
        const auto latest=QVersionNumber::fromString(match.captured(1));
        if(latest<=QVersionNumber::fromString(QStringLiteral(CAZY_VERSION))) { active=false; emit status("You are up to date (v" CAZY_VERSION ")"); return; }
        const QString expected=QStringLiteral("https://github.com/" CAZY_RELEASE_REPO "/releases/download/")+tag+"/CazyAI-Setup.exe";
        for(const auto& value:release.value("assets").toArray()) {
            auto a=value.toObject(); if(a.value("name").toString()!="CazyAI-Setup.exe") continue;
            auto digest=a.value("digest").toString();
            static const QRegularExpression sha("^sha256:([0-9a-fA-F]{64})$");
            auto dm=sha.match(digest);
            auto size=a.value("size").toInteger();
            if(a.value("browser_download_url").toString()!=expected || !dm.hasMatch() || size<=0 || size>2LL*1024*1024*1024) continue;
            assetUrl=QUrl(expected); expectedHash=QByteArray::fromHex(dm.captured(1).toLatin1()); expectedSize=size; break;
        }
        if(assetUrl.isEmpty()) { error("Release has no verifiable Windows installer",interactiveCheck); return; }
        active=false; emit status("Update available: "+tag); emit updateAvailable(tag);
    });
}
void Updater::download() {
    if(active || assetUrl.isEmpty() || expectedHash.size()!=32) return;
    active=true; hash.reset(); emit status("Downloading update...");
    const auto cache = cazyCacheDirectory();
    if (cache.isEmpty()) { error("Cannot locate update folder"); return; }
    const QString folder=QDir(cache).filePath("updates");
    if(!QDir().mkpath(folder)) { error("Cannot create update folder"); return; }
    downloadedPath=folder+"/CazyAI-Setup-"+QString::fromLatin1(expectedHash.toHex())+".exe";
    file=std::make_unique<QSaveFile>(downloadedPath);
    if(!file->open(QIODevice::WriteOnly)) { file.reset(); error("Cannot save installer"); return; }
    auto* reply=network.get(request(assetUrl));
    auto written=std::make_shared<qint64>(0);
    auto writeFailed=std::make_shared<bool>(false);
    auto consume=[this,reply,written,writeFailed] {
        const auto bytes=reply->readAll();
        if(*writeFailed) return;
        *written+=bytes.size();
        if(*written>expectedSize || file->write(bytes)!=bytes.size()) { *writeFailed=true; return; }
        hash.addData(bytes);
    };
    connect(reply,&QNetworkReply::readyRead,this,consume);
    connect(reply,&QNetworkReply::downloadProgress,this,[this](qint64 n,qint64){ emit progress(n,expectedSize); });
    connect(reply,&QNetworkReply::finished,this,[this,reply,consume,written,writeFailed] {
        consume(); const bool valid=reply->error()==QNetworkReply::NoError && !*writeFailed && *written==expectedSize && hash.result()==expectedHash;
        reply->deleteLater();
        if(!valid) { file->cancelWriting(); file.reset(); error("Update download failed integrity verification; nothing installed"); return; }
        bool saved=file->commit(); file.reset();
        if(!saved) { error("Unable to finalize installer"); return; }
        active=false; emit status("Verified update ready to install"); emit ready();
    });
}
void Updater::install() {
    if(active || downloadedPath.isEmpty()) return;
    QFile installer(downloadedPath);
    QCryptographicHash verify(QCryptographicHash::Sha256);
    if(!installer.open(QIODevice::ReadOnly) || installer.size()!=expectedSize || !verify.addData(&installer) || verify.result()!=expectedHash) { error("Installer integrity check failed"); return; }
    installer.close();
    QStringList arguments;
    QDir deployment(QCoreApplication::applicationDirPath());
    if (deployment.dirName().compare("Application", Qt::CaseInsensitive) == 0 && deployment.cdUp()
        && deployment.dirName().compare("CazyAI", Qt::CaseInsensitive) == 0) {
        arguments << ("/DIR=" + QDir::toNativeSeparators(QCoreApplication::applicationDirPath()));
    }
    if (!QProcess::startDetached(downloadedPath, arguments)) { error("Could not start the installer"); return; }
    QCoreApplication::quit();
}

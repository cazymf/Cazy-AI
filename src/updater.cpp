#include "updater.h"
#include "build_config.h"
#include "storage_paths.h"
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QSettings>
#include <QVersionNumber>
#include <QUuid>
#include <limits>

namespace {
bool isDevelopmentPreview()
{
    return QFileInfo(QDir(QCoreApplication::applicationDirPath()).filePath(".cazy-development-preview")).isFile();
}

bool matchesInstaller(const QString& path, qint64 size, const QByteArray& checksum)
{
    QFile installer(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return installer.open(QIODevice::ReadOnly) && installer.size() == size
        && hash.addData(&installer) && hash.result() == checksum;
}
}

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
    if (isDevelopmentPreview()) {
        if (interactive)
            emit status("This development copy updates from the development branch.");
        return;
    }
    if(active) return;
    active=true; interactiveCheck=interactive; assetUrl=QUrl(); expectedHash.clear(); downloadedPath.clear();
    emit status("Checking GitHub releases...");
    const bool experimental = QSettings().value("updates/experimental", bool(CAZY_EXPERIMENTAL)).toBool();
    checkReleaseEndpoint(experimental);
}

void Updater::checkReleaseEndpoint(bool experimental, bool fallback) {
    const auto endpoint = experimental ? "/releases?per_page=30" : "/releases/latest";
    auto req=request(QUrl(QStringLiteral("https://api.github.com/repos/" CAZY_RELEASE_REPO) + endpoint));
    req.setRawHeader("Accept","application/vnd.github+json");
    req.setRawHeader("X-GitHub-Api-Version","2022-11-28");
    auto* reply=network.get(req);
    connect(reply,&QNetworkReply::finished,this,[this,reply,experimental,fallback] {
        const auto data=reply->readAll();
        const auto err=reply->error();
        const auto detail=reply->errorString();
        const int http=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto remaining=reply->rawHeader("X-RateLimit-Remaining");
        reply->deleteLater();
        QJsonParseError parse; const auto doc=QJsonDocument::fromJson(data,&parse);
        const bool valid=err==QNetworkReply::NoError && parse.error==QJsonParseError::NoError
            && (experimental ? doc.isArray() : doc.isObject());
        if(!valid) {
            if(experimental) {
                emit status("Experimental release list unavailable; checking stable release...");
                checkReleaseEndpoint(false,true);
                return;
            }
            auto reason=err!=QNetworkReply::NoError ? detail : QString("Invalid GitHub release response");
            if(http>0) reason += QString(" (HTTP %1)").arg(http);
            if(remaining=="0" || http==429) reason += " — GitHub API rate limit reached.";
            error("Update check unavailable: "+reason+"\nUse Help > Open GitHub releases to download the installer manually.",interactiveCheck);
            return;
        }
        static const QRegularExpression semver("^v([0-9]+\\.[0-9]+\\.[0-9]+)(?:-experimental\\.([1-9][0-9]*))?$");
        const auto version = [](const QRegularExpressionMatch& match) {
            const auto base = QVersionNumber::fromString(match.captured(1)).segments();
            auto parts = base;
            parts.append(match.captured(2).isEmpty() ? std::numeric_limits<int>::max() : match.captured(2).toInt());
            return QVersionNumber(parts);
        };
        auto latest = version(semver.match(QStringLiteral("v" CAZY_DISPLAY_VERSION)));
        QJsonObject release;
        for (const auto& item : experimental ? doc.array() : QJsonArray{doc.object()}) {
            const auto candidate = item.toObject();
            const auto match = semver.match(candidate.value("tag_name").toString());
            if (!match.hasMatch() || candidate.value("draft").toBool()
                || candidate.value("prerelease").toBool() != !match.captured(2).isEmpty())
                continue;
            if (CAZY_EXPERIMENTAL && match.captured(2).isEmpty() && match.captured(1) == QStringLiteral(CAZY_VERSION))
                continue;
            const auto candidateVersion = version(match);
            if (candidateVersion > latest) {
                latest = candidateVersion;
                release = candidate;
            }
        }
        if (release.isEmpty()) { active=false; emit status(fallback ? "No newer stable release; experimental channel could not be checked" : "No newer release on the selected channel"); return; }
        const auto tag = release.value("tag_name").toString();
        const QString installerName = release.value("prerelease").toBool() ? "CazyAI-Experimental-Setup.exe" : "CazyAI-Setup.exe";
        const QString expected=QStringLiteral("https://github.com/" CAZY_RELEASE_REPO "/releases/download/")+tag+"/"+installerName;
        for(const auto& value:release.value("assets").toArray()) {
            auto a=value.toObject(); if(a.value("name").toString()!=installerName) continue;
            auto digest=a.value("digest").toString();
            static const QRegularExpression sha("^sha256:([0-9a-fA-F]{64})$");
            auto dm=sha.match(digest);
            auto size=a.value("size").toInteger();
            if(a.value("browser_download_url").toString()!=expected || !dm.hasMatch() || size<=0) continue;
            assetUrl=QUrl(expected); expectedHash=QByteArray::fromHex(dm.captured(1).toLatin1()); expectedSize=size; break;
        }
        if(assetUrl.isEmpty()) { error("Release has no verifiable Windows installer",interactiveCheck); return; }
        active=false; emit status("Update available: "+tag); emit updateAvailable(tag);
    });
}
void Updater::download() {
    if(isDevelopmentPreview() || active || assetUrl.isEmpty() || expectedHash.size()!=32) return;
    active=true; hash.reset(); emit status("Downloading update...");
    const auto config = cazyStorageConfig();
    const auto cache = cazyCacheDirectory();
    const QStorageInfo cacheVolume(cache);
    const QStorageInfo primary(config.primary);
    if (!config.primary.isEmpty() && (!QFileInfo(config.primary).isDir() || !primary.isReady()
        || !primary.isValid() || primary.isReadOnly() || cacheVolume.rootPath() != primary.rootPath())) {
        error("The primary workspace is unavailable for the update download.");
        return;
    }
    if (cache.isEmpty()) { error("Cannot locate update folder"); return; }
    const QString folder=QDir(cache).filePath("updates");
    if(!QDir().mkpath(folder)) { error("Cannot create update folder"); return; }
    downloadedPath=folder+"/CazyAI-Setup-"+QString::fromLatin1(expectedHash.toHex())+".exe";
    if (matchesInstaller(downloadedPath, expectedSize, expectedHash)) {
        active = false;
        emit status("Verified update ready to install");
        emit ready();
        return;
    }
    const auto available = QStorageInfo(folder).bytesAvailable();
    const auto reserve = config.primary.isEmpty() ? 0 : config.reserveBytes;
    if (available < reserve || expectedSize > available - reserve) {
        error("The update download would cross the storage free-space reserve.");
        return;
    }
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
    if(isDevelopmentPreview() || active || downloadedPath.isEmpty()) return;
    if (!matchesInstaller(downloadedPath, expectedSize, expectedHash)) {
        error("Installer integrity check failed");
        return;
    }
    const QDir installation(QCoreApplication::applicationDirPath());
    const auto workspace = cazyStorageConfig().primary;
    if (!workspace.isEmpty() && installation.absolutePath().compare(QDir(workspace).filePath("App"), Qt::CaseInsensitive) == 0) {
        const QDir backup(QDir(workspace).filePath("Rollback/" + QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QDirIterator files(installation.absolutePath(), QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const auto path = files.next();
            const auto relative = installation.relativeFilePath(path);
            const auto destination = backup.filePath(relative);
            if (!QDir().mkpath(QFileInfo(destination).absolutePath()) || !QFile::copy(path, destination)) {
                error("Could not preserve the previous application for rollback.");
                return;
            }
        }
    }
    QStringList arguments;
    arguments << ("/DIR=" + QDir::toNativeSeparators(QCoreApplication::applicationDirPath()));
    if (!QProcess::startDetached(downloadedPath, arguments)) { error("Could not start the installer"); return; }
    QCoreApplication::quit();
}

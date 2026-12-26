#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QUrl>
#include <QNetworkRequest>
#include <memory>
class QJsonArray;
class Updater final : public QObject {
    Q_OBJECT
public:
    explicit Updater(QObject* parent=nullptr);
    void check(bool interactive);
    void download();
    // Starts verified Setup only. The editor owns consent and shutdown.
    bool install();
    bool busy() const { return active; }
signals:
    void status(const QString& message);
    void updateAvailable(const QString& version);
    void progress(qint64 received, qint64 total);
    void ready();
    void failed(const QString& message, bool interactive);
private:
    friend struct UpdateChannelTest;
    QNetworkAccessManager network;
    QUrl assetUrl;
    QByteArray expectedHash;
    QString downloadedPath;
    qint64 expectedSize=0;
    bool active=false;
    bool interactiveCheck=false;
    std::unique_ptr<QSaveFile> file;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    QNetworkRequest request(const QUrl& url) const;
    void error(const QString& message, bool interactive=true);
    void checkReleaseEndpoint(bool experimental);
    void checkStableManifest(const QString& apiError, bool experimental);
    void acceptReleases(const QJsonArray& releases, bool fallback, bool checkedExperimental = false);
    bool installerAllowed();
};

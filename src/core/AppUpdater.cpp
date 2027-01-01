#include "AppUpdater.h"

#include "VersionParser.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QSysInfo>
#include <QThread>
#include <QVersionNumber>

namespace {
#ifdef Q_OS_MACOS
QString macReleaseArchitecture()
{
    const QString architecture = QSysInfo::currentCpuArchitecture().toLower();
    if (architecture == QStringLiteral("arm64") || architecture == QStringLiteral("aarch64")) {
        return QStringLiteral("arm64");
    }
    if (architecture == QStringLiteral("x86_64") || architecture == QStringLiteral("amd64") ||
        architecture == QStringLiteral("x64")) {
        return QStringLiteral("x86_64");
    }
    return QString();
}
#endif

QUrl selectInstallerAsset(const QJsonArray &assets)
{
#ifndef Q_OS_MACOS
    QUrl fallbackExeUrl;
#endif
#ifdef Q_OS_MACOS
    QUrl genericDmgUrl;
    const QString expectedArchitecture = macReleaseArchitecture();
#endif

    for (const QJsonValue &value : assets) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject asset = value.toObject();
        const QString assetName = asset[QStringLiteral("name")].toString();
        const QUrl downloadUrl(asset[QStringLiteral("browser_download_url")].toString());

#ifdef Q_OS_WIN
        const QString expectedExt = QStringLiteral(".exe");
#elif defined(Q_OS_LINUX)
        const QString expectedExt = QStringLiteral(".AppImage");
#else
        const QString expectedExt = QStringLiteral(".dmg");
#endif

        if (!assetName.endsWith(expectedExt, Qt::CaseInsensitive) || !downloadUrl.isValid()) {
            continue;
        }

#ifdef Q_OS_MACOS
        const QString architectureMarker = QStringLiteral("-macos-%1.dmg").arg(expectedArchitecture);
        if (!expectedArchitecture.isEmpty() && assetName.endsWith(architectureMarker, Qt::CaseInsensitive)) {
            return downloadUrl;
        }
        if (assetName.startsWith(QStringLiteral("LzyDownloader-"), Qt::CaseInsensitive) &&
            !assetName.contains(QStringLiteral("-macos-"), Qt::CaseInsensitive)) {
            genericDmgUrl = downloadUrl;
        }
#else
        if (assetName.startsWith(QStringLiteral("LzyDownloader-"), Qt::CaseInsensitive)) {
            return downloadUrl;
        }
#endif

#ifndef Q_OS_MACOS
        if (!fallbackExeUrl.isValid()) {
            fallbackExeUrl = downloadUrl;
        }
#endif
    }

#ifdef Q_OS_MACOS
    return genericDmgUrl;
#else
    return fallbackExeUrl;
#endif
}

} // namespace

AppUpdater::AppUpdater(const QStringList &repoUrls, const QString &currentVersion, QObject *parent)
    : QObject(parent), m_repoUrls(repoUrls), m_currentVersion(currentVersion), m_currentUrlIndex(0),
      m_networkManager(new QNetworkAccessManager), m_networkThread(new QThread(this)) {
    m_networkManager->moveToThread(m_networkThread);
    connect(m_networkThread, &QThread::finished, m_networkManager, &QObject::deleteLater);
    m_networkThread->start();
}

AppUpdater::~AppUpdater()
{
    m_networkThread->quit();
    m_networkThread->wait();
}

void AppUpdater::checkForUpdates() {
    m_currentUrlIndex = 0;
    fetchNextUrl();
}

void AppUpdater::fetchNextUrl() {
    if (m_currentUrlIndex >= m_repoUrls.size()) {
        emit updateCheckFailed(tr("Could not find updates at any repository URL."));
        return;
    }

    QUrl url(QStringLiteral("%1/releases/latest").arg(m_repoUrls[m_currentUrlIndex]));
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("LzyDownloader"));
    request.setTransferTimeout(15000);
    const QPointer<AppUpdater> self(this);
    QMetaObject::invokeMethod(m_networkManager, [manager = m_networkManager, request, self]() {
        QNetworkReply *reply = manager->get(request);
        QObject::connect(reply, &QNetworkReply::finished, manager, [reply, self]() {
            const int networkError = static_cast<int>(reply->error());
            const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QUrl url = reply->request().url();
            const QString errorString = reply->errorString();
            const QByteArray data = reply->readAll();
            reply->deleteLater();
            if (self) {
                QMetaObject::invokeMethod(self, [self, networkError, statusCode, url, errorString, data]() {
                    if (self) self->onCheckFinished(networkError, statusCode, url, errorString, data);
                }, Qt::QueuedConnection);
            }
        });
    }, Qt::QueuedConnection);
}

void AppUpdater::onCheckFinished(int networkError, int statusCode, const QUrl &url,
                                 const QString &errorString, const QByteArray &data) {
    if (networkError != static_cast<int>(QNetworkReply::NoError)) {
        if (statusCode == 403) {
            qWarning() << "Update check rate-limited for URL:" << url;
        } else if (statusCode == 404) {
            qWarning() << "Update check repository not found for URL:" << url;
        } else {
            qWarning() << "Update check failed for URL:" << url << "Error:" << errorString;
        }

        // Try the next fallback URL quietly
        m_currentUrlIndex++;
        fetchNextUrl();
        return;
    }

    if (data.size() > 5 * 1024 * 1024) { // 5MB limit
        emit updateCheckFailed(tr("Update check response is too large."));
        return;
    }

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        emit updateCheckFailed(tr("Failed to parse release JSON: %1").arg(parseError.errorString()));
        return;
    }

    QJsonObject release = doc.object();
    if (!release.contains(QStringLiteral("tag_name")) || !release[QStringLiteral("tag_name")].isString()) {
        emit updateCheckFailed(tr("Invalid release JSON format: missing or empty tag_name."));
        return;
    }

    const QString remoteVersionTag = release[QStringLiteral("tag_name")].toString();
    const Version localVersion = Version::parse(m_currentVersion);
    const Version remoteVersion = Version::parse(remoteVersionTag);

    QString releaseNotes;
    if (release.contains(QStringLiteral("body")) && release[QStringLiteral("body")].isString()) {
        releaseNotes = release[QStringLiteral("body")].toString();
    }

    if (remoteVersion > localVersion) {
        qInfo() << "Update available! Local:" << localVersion.toString() << "Remote:" << remoteVersion.toString();
        if (!release.contains(QStringLiteral("assets")) || !release[QStringLiteral("assets")].isArray()) {
            emit updateCheckFailed(tr("Invalid release JSON format: missing assets."));
            return;
        }
        const QUrl downloadUrl = selectInstallerAsset(release[QStringLiteral("assets")].toArray());
        if (downloadUrl.isValid()) {
            emit updateAvailable(remoteVersionTag, releaseNotes, downloadUrl);
            return;
        }

        emit updateCheckFailed(tr("No suitable installer found in the latest release."));
    } else {
        emit noUpdateAvailable();
    }
}

void AppUpdater::downloadAndInstall(const QUrl &downloadUrl) {
    QNetworkRequest request(downloadUrl);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("LzyDownloader"));
    request.setTransferTimeout(300000); // 5 minutes for installer payload
    const QPointer<AppUpdater> self(this);
    QMetaObject::invokeMethod(m_networkManager, [manager = m_networkManager, request, self]() {
        QNetworkReply *reply = manager->get(request);
        QObject::connect(reply, &QNetworkReply::downloadProgress, manager,
                         [reply, self](qint64 bytesReceived, qint64 bytesTotal) {
            const qint64 maxSize = 250LL * 1024 * 1024; // 250 MB
            if (bytesTotal > maxSize || bytesReceived > maxSize) {
                reply->setProperty("payloadTooLarge", true);
                reply->abort();
            } else if (self) {
                QMetaObject::invokeMethod(self, [self, bytesReceived, bytesTotal]() {
                    if (self) emit self->downloadProgress(bytesReceived, bytesTotal);
                }, Qt::QueuedConnection);
            }
        });
        QObject::connect(reply, &QNetworkReply::finished, manager, [reply, self]() {
            const int networkError = static_cast<int>(reply->error());
            const QString errorString = reply->errorString();
            const bool payloadTooLarge = reply->property("payloadTooLarge").toBool();
            const QByteArray data = reply->readAll();
            reply->deleteLater();
            if (self) {
                QMetaObject::invokeMethod(self, [self, networkError, errorString, payloadTooLarge, data]() {
                    if (self) self->onDownloadFinished(networkError, errorString, payloadTooLarge, data);
                }, Qt::QueuedConnection);
            }
        });
    }, Qt::QueuedConnection);
}

void AppUpdater::onDownloadFinished(int networkError, const QString &errorString,
                                    bool payloadTooLarge, const QByteArray &data) {
    if (networkError != static_cast<int>(QNetworkReply::NoError)) {
        if (payloadTooLarge) {
            emit updateCheckFailed(tr("Download aborted: payload too large."));
        } else if (networkError != static_cast<int>(QNetworkReply::OperationCanceledError)) {
            emit updateCheckFailed(tr("Failed to download update: %1").arg(errorString));
        }
        return;
    }

    const QString tempPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    QString installerPath;
#ifdef Q_OS_WIN
    installerPath = QDir(tempPath).filePath(QStringLiteral("LzyDownloader-Setup.exe"));
#elif defined(Q_OS_LINUX)
    installerPath = QDir(tempPath).filePath(QStringLiteral("LzyDownloader-Update.AppImage"));
#elif defined(Q_OS_MACOS)
    installerPath = QDir(tempPath).filePath(QStringLiteral("LzyDownloader-Update.dmg"));
#else
    installerPath = QDir(tempPath).filePath(QStringLiteral("LzyDownloader-Update"));
#endif

    QSaveFile installerFile(installerPath);
    if (!installerFile.open(QIODevice::WriteOnly)) {
        emit updateCheckFailed(tr("Failed to save installer."));
        return;
    }

    installerFile.write(data);
    if (!installerFile.commit()) {
        emit updateCheckFailed(tr("Failed to save installer: %1").arg(installerFile.errorString()));
        return;
    }

#ifdef Q_OS_LINUX
    const QString appImagePath = QProcessEnvironment::systemEnvironment().value(QStringLiteral("APPIMAGE"));
    const QFileInfo appImageInfo(appImagePath);
    if (appImagePath.isEmpty() || !appImageInfo.isAbsolute() || !appImageInfo.isFile()) {
        QFile::remove(installerPath);
        emit updateCheckFailed(tr("Could not locate the AppImage you launched. The update was not installed."));
        qWarning() << "AppImage update aborted: APPIMAGE did not identify an existing file:" << appImagePath;
        return;
    }

    // Verify that we can create a file beside the current AppImage before asking
    // the main window to shut down downloads and hand control to the helper.
    QTemporaryFile writeProbe(QDir(appImageInfo.absolutePath()).filePath(QStringLiteral(".lzy-update-write-test-XXXXXX")));
    if (!writeProbe.open()) {
        QFile::remove(installerPath);
        emit updateCheckFailed(tr("The AppImage is in a folder that is not writable. Move it to a writable folder and try again."));
        qWarning() << "AppImage update aborted: cannot write beside" << appImagePath << writeProbe.errorString();
        return;
    }
    writeProbe.close();
    writeProbe.remove();

    const QString helperPath = QDir(tempPath).filePath(
        QStringLiteral("LzyDownloader-AppImageUpdate-%1.sh").arg(QCoreApplication::applicationPid()));
    const QString helperScript = QStringLiteral(
        "#!/bin/sh\n"
        "parent_pid=$1\n"
        "staged=$2\n"
        "target=$3\n"
        "log=$4\n"
        "replacement=\"${target}.lzy-update.$$\"\n"
        "log_line() { printf '%s\\n' \"$*\" >> \"$log\"; }\n"
        "trap 'rm -f \"$replacement\" \"$0\"' EXIT\n"
        "while kill -0 \"$parent_pid\" 2>/dev/null; do sleep 0.2; done\n"
        "if ! cp \"$staged\" \"$replacement\"; then log_line \"AppImage update failed: could not stage replacement beside $target\"; rm -f \"$replacement\"; exit 1; fi\n"
        "chmod --reference=\"$target\" \"$replacement\" || { log_line \"AppImage update failed: could not preserve executable permissions\"; rm -f \"$replacement\"; exit 1; }\n"
        "if ! mv -f \"$replacement\" \"$target\"; then log_line \"AppImage update failed: could not replace $target\"; rm -f \"$replacement\"; exit 1; fi\n"
        "rm -f \"$staged\"\n"
        "log_line \"AppImage updated in place: $target\"\n"
        "\"$target\" >/dev/null 2>&1 &\n");

    QSaveFile helperFile(helperPath);
    if (!helperFile.open(QIODevice::WriteOnly) ||
        helperFile.write(helperScript.toUtf8()) != helperScript.toUtf8().size() || !helperFile.commit()) {
        QFile::remove(installerPath);
        emit updateCheckFailed(tr("Failed to prepare the AppImage update helper."));
        qWarning() << "AppImage update aborted: could not write helper script" << helperPath;
        return;
    }
    QFile::setPermissions(helperPath, QFile::permissions(helperPath) | QFileDevice::ExeUser);

    const QString updateLogPath = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                                      .filePath(QStringLiteral("app-update.log"));
    QDir().mkpath(QFileInfo(updateLogPath).absolutePath());
    qInfo() << "Preparing AppImage update: staged=" << installerPath << "target=" << appImagePath
            << "helper_log=" << updateLogPath;

    emit downloadFinished();
    const bool helperStarted = QProcess::startDetached(
        QStringLiteral("/bin/sh"),
        {helperPath, QString::number(QCoreApplication::applicationPid()), installerPath, appImagePath, updateLogPath});
    if (!helperStarted) {
        QFile::remove(helperPath);
        QFile::remove(installerPath);
        emit updateCheckFailed(tr("Could not start the AppImage update helper. The current AppImage was not changed."));
        return;
    }
    emit installingUpdate();
    QCoreApplication::quit();
    return;
#endif

    emit downloadFinished();
    emit installingUpdate();

#ifdef Q_OS_WIN
    QStringList args;
    args << QStringLiteral("/S");
    args << QStringLiteral("/D=%1").arg(QDir::toNativeSeparators(QCoreApplication::applicationDirPath()));
    QProcess::startDetached(installerPath, args);
#elif defined(Q_OS_MACOS)
    QProcess::startDetached(QStringLiteral("/usr/bin/open"), {installerPath});
#else
    QFile::setPermissions(installerPath, QFile::permissions(installerPath) | QFileDevice::ExeUser);
    QProcess::startDetached(installerPath, QStringList());
#endif
    QCoreApplication::quit();
}

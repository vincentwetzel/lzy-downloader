#include "MainWindow.h"
#include "MainWindowHelpers.h"
#include "MainWindowUiBuilder.h"
#include "StartTab.h"
#include "ActiveDownloadsTab.h"
#include "AdvancedSettingsTab.h"
#include "DownloadHistoryTab.h"
#include "DownloadHistoryThumbnailPath.h"
#include "DownloadThumbnailCache.h"
#include "ui/advanced_settings/BinariesPage.h"

#include "core/version.h"
#include "core/AppUpdater.h"
#include "core/ConfigManager.h"
#include "core/DownloadManager.h"
#include "core/LocalApiServer.h"
#include "core/StartupWorker.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSharedPointer>
#include <QStatusBar>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QUrl>
#include <QSet>
#include <QtConcurrent/QtConcurrentRun>
#include <chrono>
#include <utility>

void MainWindow::connectDownloadManagerSignals()
{
    // CRITICAL: Explicitly flush state and tear down workers before quitting!
    // This compensates for QCoreApplication::quit() bypassing MainWindow::closeEvent
    // during automated headless shutdowns (like --server --exit-after).
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this]() {
        if (m_downloadManager) {
            qInfo() << "[MainWindow] aboutToQuit received; executing DownloadManager shutdown.";
            m_downloadManager->shutdown();
            qInfo() << "[MainWindow] DownloadManager shutdown completed before event loop termination.";
        }
    });

    QSharedPointer<QMap<QString, HistoryItemData>> historyStates = QSharedPointer<QMap<QString, HistoryItemData>>::create();
    QSharedPointer<QHash<QString, QString>> cachedThumbnailPaths = QSharedPointer<QHash<QString, QString>>::create();
    QSharedPointer<QSet<QString>> thumbnailCopyAttempts = QSharedPointer<QSet<QString>>::create();
    QSharedPointer<QHash<QString, quint64>> thumbnailGenerations = QSharedPointer<QHash<QString, quint64>>::create();

    auto publishCachedThumbnail = [this, historyStates, cachedThumbnailPaths, thumbnailCopyAttempts, thumbnailGenerations](
                                      const QString &id, const QString &cacheKey,
                                      const QString &cachedPath, quint64 generation, bool copied) {
        thumbnailCopyAttempts->remove(cacheKey);
        bool hasPendingCopy = false;
        const QString idPrefix = id + QLatin1Char('\0');
        for (const QString &pendingKey : std::as_const(*thumbnailCopyAttempts)) {
            if (pendingKey.startsWith(idPrefix)) {
                hasPendingCopy = true;
                break;
            }
        }
        if (thumbnailGenerations->value(id) != generation) {
            if (!historyStates->contains(id) && !hasPendingCopy) {
                thumbnailGenerations->remove(id);
            }
            return;
        }
        if (!copied) {
            qWarning() << "[DownloadHistory] Thumbnail cache copy failed for" << id;
            if (!historyStates->contains(id) && !hasPendingCopy) {
                thumbnailGenerations->remove(id);
            }
            return;
        }

        cachedThumbnailPaths->insert(cacheKey, cachedPath);
        if (historyStates->contains(id)) {
            (*historyStates)[id].thumbnailPath = cachedPath;
            if (m_activeDownloadsTab) {
                m_activeDownloadsTab->updateDownloadProgress(id, {
                    {QStringLiteral("thumbnail_path"), cachedPath}
                });
            }
        }
        if (auto *historyTab = findChild<DownloadHistoryTab *>(QStringLiteral("downloadHistoryTab"))) {
            historyTab->updateThumbnail(id, cachedPath);
        }
        if (!historyStates->contains(id) && !hasPendingCopy) {
            thumbnailGenerations->remove(id);
        }
    };

    auto cacheThumbnail = [this, historyStates, cachedThumbnailPaths, thumbnailCopyAttempts, thumbnailGenerations,
                           publishCachedThumbnail](const QString &id, const QString &originalPath) -> QString {
        if (originalPath.isEmpty()) {
            return originalPath;
        }
        const QUrl originalUrl(originalPath);
        const bool isRemoteUrl = !originalUrl.host().isEmpty()
            && (originalUrl.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0
                || originalUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0);
        const QString cacheKey = id + QLatin1Char('\0') + originalPath;
        if (thumbnailCopyAttempts->contains(cacheKey)) {
            return QString();
        }
        const quint64 generation = thumbnailGenerations->value(id) + 1;
        thumbnailGenerations->insert(id, generation);
        if (m_nonInteractiveLaunch) {
            return DownloadHistoryThumbnailPath::nonInteractiveReference(originalPath);
        }
        if (cachedThumbnailPaths->contains(cacheKey)) {
            return cachedThumbnailPaths->value(cacheKey);
        }

        const QString cacheDir = QDir(m_configManager->getConfigDir()).filePath(QStringLiteral("thumbnails"));
        QString cacheName = QFileInfo(originalPath).fileName();
        const QString sourceHash = QString::fromLatin1(
            QCryptographicHash::hash(originalPath.toUtf8(), QCryptographicHash::Sha256).toHex().left(12));
        if (isRemoteUrl) {
            QString suffix = QFileInfo(originalUrl.path()).suffix().toLower();
            static const QSet<QString> imageSuffixes = {
                QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"),
                QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("avif")
            };
            if (!imageSuffixes.contains(suffix)) {
                suffix = QStringLiteral("jpg");
            }
            cacheName = QStringLiteral("remote-thumbnail-%1.%2").arg(sourceHash, suffix);
        } else {
            cacheName = QStringLiteral("%1_%2").arg(sourceHash, cacheName);
        }
        const QString cachedPath = QDir(cacheDir).filePath(QStringLiteral("%1_%2").arg(id, cacheName));
        thumbnailCopyAttempts->insert(cacheKey);

        if (isRemoteUrl) {
            DownloadThumbnailCache::fetchRemote(originalUrl, cachedPath, this,
                [id, cacheKey, cachedPath, generation, publishCachedThumbnail](bool saved) {
                    publishCachedThumbnail(id, cacheKey, cachedPath, generation, saved);
            });
            return originalPath;
        }
        auto *watcher = new QFutureWatcher<bool>(this);
        connect(watcher, &QFutureWatcher<bool>::finished, this,
                [watcher, id, cachedPath, cacheKey, generation, publishCachedThumbnail]() {
            const bool copied = watcher->result();
            watcher->deleteLater();
            publishCachedThumbnail(id, cacheKey, cachedPath, generation, copied);
        });
        watcher->setFuture(QtConcurrent::run([cacheDir, originalPath, cachedPath]() {
            return DownloadThumbnailCache::copyLocalWhenReady(originalPath, cachedPath, cacheDir);
        }));
        return QString();
    };
    connect(m_downloadManager, &DownloadManager::downloadAddedToQueue, this, [this, historyStates, cacheThumbnail](const QVariantMap &itemData) {
        const QString id = itemData.value(QStringLiteral("id")).toString();
        HistoryItemData data;
        data.id = id;
        data.url = itemData.value(QStringLiteral("url")).toString();
        data.title = itemData.value(QStringLiteral("title")).toString();
        data.timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm AP"));

        if (itemData.contains(QStringLiteral("duration"))) {
            const int durationSecs = itemData.value(QStringLiteral("duration")).toInt();
            if (durationSecs > 0) {
                const int hours = durationSecs / 3600;
                const int minutes = (durationSecs % 3600) / 60;
                const int seconds = durationSecs % 60;
                if (hours > 0) {
                    data.duration = QStringLiteral("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'));
                } else {
                    data.duration = QStringLiteral("%1:%2").arg(minutes).arg(seconds, 2, 10, QLatin1Char('0'));
                }
            }
        } else if (itemData.contains(QStringLiteral("duration_string"))) {
            const QString durStr = itemData.value(QStringLiteral("duration_string")).toString();
            if (!durStr.isEmpty() && !durStr.contains(QLatin1Char(':'))) {
                data.duration = QStringLiteral("0:%1").arg(durStr.toInt(), 2, 10, QLatin1Char('0'));
            } else {
                data.duration = durStr;
            }
        }

        QVariantMap updatedItemData = itemData;
        const QString initialThumbnail = itemData.value(QStringLiteral("thumbnail_url"),
                                                        itemData.value(QStringLiteral("thumbnail_path"))).toString();
        if (!initialThumbnail.isEmpty()) {
            const QString originalPath = initialThumbnail;
            const QString finalPath = cacheThumbnail(id, originalPath);
            data.thumbnailPath = finalPath;
            if (!finalPath.isEmpty()) {
                updatedItemData.insert(QStringLiteral("thumbnail_path"), finalPath);
            }
        }

        (*historyStates)[id] = data;
        m_activeDownloadsTab->addDownloadItem(updatedItemData);
    });

    connect(m_downloadManager, &DownloadManager::downloadProgress, this, [this, historyStates, cacheThumbnail](const QString &id, const QVariantMap &progressData) {
        QVariantMap updatedProgress = progressData;
        if (historyStates->contains(id)) {
            if (progressData.contains(QStringLiteral("title"))) {
                (*historyStates)[id].title = progressData.value(QStringLiteral("title")).toString().trimmed();
            }
            const QString thumbnailUrl = progressData.value(QStringLiteral("thumbnail_url")).toString().trimmed();
            if (!thumbnailUrl.isEmpty()) {
                const QString stableUrl = cacheThumbnail(id, thumbnailUrl);
                if (!stableUrl.isEmpty()) {
                    (*historyStates)[id].thumbnailPath = stableUrl;
                }
            }
            if (progressData.contains(QStringLiteral("thumbnail_path"))) {
                const QString originalPath = progressData.value(QStringLiteral("thumbnail_path")).toString();
                const QString finalPath = cacheThumbnail(id, originalPath);
                if (!finalPath.isEmpty()) {
                    (*historyStates)[id].thumbnailPath =
                        DownloadHistoryThumbnailPath::applyCacheResult(
                            (*historyStates)[id].thumbnailPath, finalPath);
                    updatedProgress.insert(QStringLiteral("thumbnail_path"), finalPath);
                }
            }
            if (progressData.contains(QStringLiteral("total_bytes"))) {
                (*historyStates)[id].totalBytes = progressData.value(QStringLiteral("total_bytes")).toLongLong();
            } else if (progressData.contains(QStringLiteral("total_size")) && (*historyStates)[id].totalBytes == 0) {
                QString sizeStr = progressData.value(QStringLiteral("total_size")).toString();
                sizeStr.remove(QLatin1Char('~'));
                if (sizeStr.endsWith(QStringLiteral("MiB"))) {
                    (*historyStates)[id].totalBytes = static_cast<qint64>(sizeStr.remove(QStringLiteral("MiB")).trimmed().toDouble() * 1024 * 1024);
                } else if (sizeStr.endsWith(QStringLiteral("KiB"))) {
                    (*historyStates)[id].totalBytes = static_cast<qint64>(sizeStr.remove(QStringLiteral("KiB")).trimmed().toDouble() * 1024);
                } else if (sizeStr.endsWith(QStringLiteral("GiB"))) {
                    (*historyStates)[id].totalBytes = static_cast<qint64>(sizeStr.remove(QStringLiteral("GiB")).trimmed().toDouble() * 1024 * 1024 * 1024);
                }
            }
            if (progressData.contains(QStringLiteral("duration")) && (*historyStates)[id].duration.isEmpty()) {
            const int durationSecs = progressData.value(QStringLiteral("duration")).toInt();
                if (durationSecs > 0) {
                const int hours = durationSecs / 3600;
                const int minutes = (durationSecs % 3600) / 60;
                const int seconds = durationSecs % 60;
                    if (hours > 0) {
                        (*historyStates)[id].duration = QStringLiteral("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'));
                    } else {
                        (*historyStates)[id].duration = QStringLiteral("%1:%2").arg(minutes).arg(seconds, 2, 10, QLatin1Char('0'));
                    }
                }
            } else if (progressData.contains(QStringLiteral("duration_string")) && (*historyStates)[id].duration.isEmpty()) {
            const QString durStr = progressData.value(QStringLiteral("duration_string")).toString();
                if (!durStr.isEmpty() && !durStr.contains(QLatin1Char(':'))) {
                    (*historyStates)[id].duration = QStringLiteral("0:%1").arg(durStr.toInt(), 2, 10, QLatin1Char('0'));
                } else {
                    (*historyStates)[id].duration = durStr;
                }
            }
        }
        m_activeDownloadsTab->updateDownloadProgress(id, updatedProgress);
    });

    connect(m_downloadManager, &DownloadManager::downloadFinalPathReady, this, [historyStates](const QString &id, const QString &path) {
        if (historyStates->contains(id)) {
            (*historyStates)[id].filePath = path;
        }
    });

    connect(m_downloadManager, &DownloadManager::downloadFinished, this, [this, historyStates, thumbnailCopyAttempts, thumbnailGenerations](const QString &id, bool success, const QString &message) {
        Q_UNUSED(message);
        if (success && historyStates->contains(id)) {
            HistoryItemData &historyData = (*historyStates)[id];
            if (auto *historyTab = findChild<DownloadHistoryTab*>(QStringLiteral("downloadHistoryTab"))) {
                historyTab->addHistoryItem(historyData);
            }
        }
        historyStates->remove(id);
        const QString idPrefix = id + QLatin1Char('\0');
        bool hasPendingCopy = false;
        for (const QString &pendingKey : std::as_const(*thumbnailCopyAttempts)) {
            if (pendingKey.startsWith(idPrefix)) {
                hasPendingCopy = true;
                break;
            }
        }
        if (!hasPendingCopy) {
            thumbnailGenerations->remove(id);
        }
    });
    connect(m_downloadManager, &DownloadManager::downloadCancelled, this, [historyStates, thumbnailCopyAttempts, thumbnailGenerations](const QString &id) {
        historyStates->remove(id);
        const QString idPrefix = id + QLatin1Char('\0');
        for (const QString &pendingKey : std::as_const(*thumbnailCopyAttempts)) {
            if (pendingKey.startsWith(idPrefix)) {
                return;
            }
        }
        thumbnailGenerations->remove(id);
    });

    connect(m_downloadManager, &DownloadManager::downloadFinished,
            m_activeDownloadsTab, &ActiveDownloadsTab::onDownloadFinished);
    connect(m_downloadManager, &DownloadManager::downloadCancelled,
            m_activeDownloadsTab, &ActiveDownloadsTab::onDownloadCancelled);
    connect(m_downloadManager, &DownloadManager::downloadPaused,
            m_activeDownloadsTab, &ActiveDownloadsTab::onDownloadPaused);
    connect(m_downloadManager, &DownloadManager::downloadResumed,
            m_activeDownloadsTab, &ActiveDownloadsTab::onDownloadResumed);
    connect(m_downloadManager, &DownloadManager::downloadFinalPathReady,
            m_activeDownloadsTab, &ActiveDownloadsTab::onDownloadFinalPathReady);
    connect(m_downloadManager, &DownloadManager::downloadRemovedFromQueue,
            m_activeDownloadsTab, &ActiveDownloadsTab::removeDownloadItem);
    connect(m_downloadManager, &DownloadManager::playlistExpansionStarted,
            m_activeDownloadsTab, &ActiveDownloadsTab::addExpandingPlaylist);
    connect(m_downloadManager, &DownloadManager::playlistExpansionFinished,
            m_activeDownloadsTab, &ActiveDownloadsTab::removeExpandingPlaylist);
    connect(m_downloadManager, &DownloadManager::queueFinished, this, &MainWindow::onQueueFinished);
    connect(m_downloadManager, &DownloadManager::totalSpeedUpdated, this, &MainWindow::updateTotalSpeed);
    connect(m_downloadManager, &DownloadManager::videoQualityWarning, this, &MainWindow::onVideoQualityWarning);
    connect(m_downloadManager, &DownloadManager::downloadStatsUpdated, this, &MainWindow::onDownloadStatsUpdated);

    connect(m_downloadManager, &DownloadManager::downloadAddedToQueue, m_localApiServer, &LocalApiServer::onDownloadAdded);
    connect(m_downloadManager, &DownloadManager::downloadProgress, m_localApiServer, &LocalApiServer::onDownloadProgress);
    connect(m_downloadManager, &DownloadManager::downloadFinished, m_localApiServer, &LocalApiServer::onDownloadFinished);
    connect(m_downloadManager, &DownloadManager::downloadCancelled, m_localApiServer, &LocalApiServer::onDownloadCancelled);
    connect(m_downloadManager, &DownloadManager::downloadRemovedFromQueue, m_localApiServer, &LocalApiServer::onDownloadRemoved);
    connect(m_downloadManager, &DownloadManager::nonInteractiveRequestFailed,
            m_localApiServer, &LocalApiServer::onNonInteractiveRequestFailed);

    connectDiscordWebhookSignals();

    connectDownloadRequestUiSignals();
}

void MainWindow::releaseDeferredStartupBinaryUpdates()
{
    if (m_appUpdateInstalling || m_startupUpdateDetails.isEmpty() || !m_advancedSettingsTab) {
        return;
    }

    auto *binariesPage = m_advancedSettingsTab->findChild<BinariesPage*>();
    if (!binariesPage) {
        return;
    }

    for (auto it = m_startupUpdateDetails.begin(); it != m_startupUpdateDetails.end();) {
        const QString binaryName = it.key();
        bool started = false;
        if (m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("setup_completed"), false).toBool() &&
            m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("%1_update_available").arg(binaryName), false).toBool()) {
            started = binariesPage->tryAutomaticUpdate(binaryName);
        }
        if (started) {
            statusBar()->showMessage(tr("Updating app-managed %1 in the background.").arg(binaryName), 8000);
            it = m_startupUpdateDetails.erase(it);
        } else {
            ++it;
        }
    }
}

void MainWindow::retryDeferredClipboardAutoPaste()
{
    if (!m_deferredClipboardAutoPaste || m_appUpdateCheckPending ||
        !m_startupChecksFinished ||
        m_appUpdatePromptActive || m_appUpdateInstalling) {
        return;
    }

    const bool forceEnqueue = m_deferredClipboardForceEnqueue;
    m_deferredClipboardAutoPaste = false;
    m_deferredClipboardForceEnqueue = false;

    QTimer::singleShot(0, this, [this, forceEnqueue]() {
        handleClipboardAutoPaste(forceEnqueue);
    });
}

void MainWindow::showStartupBinarySetupIfReady()
{
    if (m_nonInteractiveLaunch || m_appUpdateCheckPending || m_appUpdatePromptActive || m_appUpdateInstalling ||
        !m_startupChecksFinished || m_startupSetupPresented) {
        return;
    }

    m_startupSetupPresented = true;

    QStringList attention = m_startupMissingBinaries;
    for (auto it = m_startupUpdateDetails.cbegin(); it != m_startupUpdateDetails.cend(); ++it) {
        if (!attention.contains(it.key())) {
            attention.append(it.key());
        }
    }
    if (!attention.isEmpty()) {
        showMissingBinariesDialog(attention, m_startupUpdateDetails);
    } else if (!m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("setup_completed"), false).toBool()) {
        m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("setup_completed"), true);
        m_configManager->save();
    }

    retryDeferredClipboardAutoPaste();
}

void MainWindow::queueDirectCliDownload()
{
    const QString cliUrl = MainWindowHelpers::directCliUrl();
    if (!cliUrl.isEmpty()) {
        QTimer::singleShot(std::chrono::milliseconds(500), this, [this, cliUrl]() {
            QVariantMap options;
            if (QCoreApplication::arguments().contains(QStringLiteral("--audio"))) {
                options.insert(QStringLiteral("type"), QStringLiteral("audio"));
            } else {
                options.insert(QStringLiteral("type"), QStringLiteral("video"));
            }
            MainWindowHelpers::applyNonInteractiveDownloadDefaults(options);
            onDownloadRequested(cliUrl, options);
        });
    }
}

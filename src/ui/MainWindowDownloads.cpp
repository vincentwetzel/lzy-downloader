#include "MainWindow.h"
#include "MainWindowHelpers.h"
#include "MainWindowUiBuilder.h"
#include "ActiveDownloadsTab.h"
#include "RuntimeSelectionDialog.h"
#include "DownloadSectionsDialog.h"

#include "core/version.h"
#include "core/ArchiveManager.h"
#include "core/ConfigManager.h"
#include "core/DownloadManager.h"
#include "core/ProcessUtils.h"
#include "core/UrlValidator.h"
#include "core/download_pipeline/YtDlpDownloadInfoExtractor.h"
#include "utils/UrlUtils.h"

#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QStatusBar>
#include <QTabWidget>

QString MainWindow::appVersion() const
{
    return QStringLiteral(APP_VERSION_STRING);
}

void MainWindow::onLocalApiEnqueueRequested(const QString &url, const QString &type, const QString &jobId, bool overrideArchive)
{
    QVariantMap options;
    options.insert(QStringLiteral("type"), type.isEmpty() ? QStringLiteral("video") : type);
    if (!jobId.isEmpty()) {
        options.insert(QStringLiteral("id"), jobId);
    }
    if (overrideArchive) {
        options.insert(QStringLiteral("override_archive"), true);
    }
    MainWindowHelpers::applyNonInteractiveDownloadDefaults(options);

    onDownloadRequested(url, options);
}

void MainWindow::onLocalApiEnqueueWithCookieFileRequested(const QString &url, const QString &type,
                                                          const QString &jobId, bool overrideArchive,
                                                          const QString &cookieFile)
{
    QVariantMap options;
    options.insert(QStringLiteral("type"), type.isEmpty() ? QStringLiteral("video") : type);
    if (!jobId.isEmpty()) {
        options.insert(QStringLiteral("id"), jobId);
    }
    if (overrideArchive) {
        options.insert(QStringLiteral("override_archive"), true);
    }
    options.insert(QStringLiteral("cookie_file"), cookieFile);
    MainWindowHelpers::applyNonInteractiveDownloadDefaults(options);

    onDownloadRequested(url, options);
}

void MainWindow::onLocalApiCancelRequested(const QString &jobId)
{
    qInfo() << "[LocalApi] Cancellation requested for job:" << jobId;
    m_downloadManager->cancelDownload(jobId);
}

void MainWindow::onDownloadRequested(const QString &urlText, const QVariantMap &options)
{
    const QString url = UrlUtils::extractUrl(urlText);
    const bool nonInteractive = m_nonInteractiveLaunch || MainWindowHelpers::isNonInteractiveRequest(options);

    if (MainWindowHelpers::blocksDownloadAdmissionForApplicationUpdate(
            m_appUpdateCheckPending, m_appUpdatePromptActive, m_appUpdateInstalling)) {
        const QString reason = tr("Downloads are temporarily paused while the application update check or handoff is in progress.");
        if (nonInteractive) {
            emit nonInteractiveRequestFailed(options.value(QStringLiteral("id")).toString(), url, reason);
        } else {
            statusBar()->showMessage(reason, 5000);
        }
        qInfo() << "Rejecting download request during application update handoff:" << url;
        return;
    }

    if (!m_pendingUrl.isEmpty()) {
        if (nonInteractive) {
            const QString reason = tr("Another download request is already being processed.");
            emit nonInteractiveRequestFailed(
                options.value(QStringLiteral("id")).toString(), url, reason);
            qWarning() << "Rejecting non-interactive download request while another metadata request is pending:"
                       << url << "Reason:" << reason;
        } else {
            QMessageBox::warning(this, tr("Please Wait"), tr("Currently fetching info for another download."));
        }
        return;
    }

    const QString type = options.value(QStringLiteral("type")).toString();
    QStringList missingBinaries;

    if (type == QStringLiteral("gallery")) {
        const QStringList required = {QStringLiteral("gallery-dl"), QStringLiteral("ffmpeg"), QStringLiteral("ffprobe")};
        for (const QString &bin : required) {
            const QString source = ProcessUtils::findBinary(bin, m_configManager).source;
            if (source == QStringLiteral("Not Found") || source == QStringLiteral("Invalid Custom")) {
                missingBinaries << bin;
            }
        }
    } else if (type == QStringLiteral("view_formats")) {
        const QString source = ProcessUtils::findBinary(QStringLiteral("yt-dlp"), m_configManager).source;
        if (source == QStringLiteral("Not Found") || source == QStringLiteral("Invalid Custom")) {
            missingBinaries << QStringLiteral("yt-dlp");
        }
    } else {
        const QStringList required = {QStringLiteral("yt-dlp"), QStringLiteral("ffmpeg"), QStringLiteral("ffprobe"), QStringLiteral("deno")};
        for (const QString &bin : required) {
            const QString source = ProcessUtils::findBinary(bin, m_configManager).source;
            if (source == QStringLiteral("Not Found") || source == QStringLiteral("Invalid Custom")) {
                missingBinaries << bin;
            }
        }

        const bool useAria2c = m_configManager->get(QStringLiteral("Metadata"), QStringLiteral("use_aria2c"), false).toBool();
        if (useAria2c) {
            const QString ariaSource = ProcessUtils::findBinary(QStringLiteral("aria2c"), m_configManager).source;
            if (ariaSource == QStringLiteral("Not Found") || ariaSource == QStringLiteral("Invalid Custom")) {
                qWarning() << "aria2c is enabled but missing. Auto-reverting to yt-dlp native downloader.";
                m_configManager->set(QStringLiteral("Metadata"), QStringLiteral("use_aria2c"), false);
                m_configManager->save();
            }
        }
    }

    if (!missingBinaries.isEmpty()) {
        if (nonInteractive) {
            emit nonInteractiveRequestFailed(
                options.value(QStringLiteral("id")).toString(),
                url,
                tr("Required binaries are missing: %1").arg(missingBinaries.join(QStringLiteral(", "))));
            qWarning() << "Cannot queue non-interactive download because required binaries are missing:"
                       << missingBinaries.join(", ") << "URL:" << url;
            return;
        }

        if (!showMissingBinariesDialog(missingBinaries)) {
            return;
        }

        missingBinaries.clear();
        const QStringList requiredAfterSetup = type == QStringLiteral("gallery")
            ? QStringList{QStringLiteral("gallery-dl"), QStringLiteral("ffmpeg"), QStringLiteral("ffprobe")}
            : type == QStringLiteral("view_formats")
                ? QStringList{QStringLiteral("yt-dlp")}
                : QStringList{QStringLiteral("yt-dlp"), QStringLiteral("ffmpeg"), QStringLiteral("ffprobe"), QStringLiteral("deno")};
        for (const QString &bin : requiredAfterSetup) {
            const QString source = ProcessUtils::resolveBinary(bin, m_configManager).source;
            if (source == QStringLiteral("Not Found") || source == QStringLiteral("Invalid Custom")) {
                missingBinaries << bin;
            }
        }
        if (!missingBinaries.isEmpty()) {
            return;
        }
    }

    QVariantMap mutableOptions = options;
    if (nonInteractive) {
        MainWindowHelpers::applyNonInteractiveDownloadDefaults(mutableOptions);
    }

    const bool runtimeSubs = m_configManager->get(QStringLiteral("Subtitles"), QStringLiteral("languages"), QStringLiteral("en")).toString().split(QLatin1Char(',')).contains(QStringLiteral("runtime"));

    if (runtimeSubs && !nonInteractive) {
        m_pendingUrl = url;
        m_pendingOptions = mutableOptions;
        statusBar()->showMessage(tr("Fetching media info for runtime selection..."));
        const QString ytDlpPath = ProcessUtils::findBinary(QStringLiteral("yt-dlp"), m_configManager).path;
        QStringList args;
        args << QStringLiteral("--dump-json") << QStringLiteral("--no-playlist") << url;
        m_runtimeExtractor->extract(ytDlpPath, args);
        return;
    }

    static const QRegularExpression fastTrackRe(QStringLiteral(R"(^(https?://)?(www\.)?(youtube\.com|youtu\.be|music\.youtube\.com|tiktok\.com|instagram\.com|twitter\.com|x\.com)/)"));
    if (fastTrackRe.match(url).hasMatch()) {
        enqueueDownloadFromUi(url, mutableOptions);
        m_uiBuilder->tabWidget()->setCurrentWidget(m_activeDownloadsTab);
        if (!nonInteractive) {
            m_activeDownloadsTab->scrollToNewestDownloadItem();
        }
        return;
    }

    m_pendingUrl = url;
    m_pendingOptions = mutableOptions;

    m_urlValidator->validate(url);
}

void MainWindow::enqueueDownloadFromUi(const QString &url, QVariantMap options)
{
    const bool nonInteractive = m_nonInteractiveLaunch || MainWindowHelpers::isNonInteractiveRequest(options);

    if (MainWindowHelpers::blocksDownloadAdmissionForApplicationUpdate(
            m_appUpdateCheckPending, m_appUpdatePromptActive, m_appUpdateInstalling)) {
        const QString reason = tr("Downloads are temporarily paused while the application update check or handoff is in progress.");
        if (nonInteractive) {
            emit nonInteractiveRequestFailed(options.value(QStringLiteral("id")).toString(), url, reason);
        } else {
            statusBar()->showMessage(reason, 5000);
        }
        qInfo() << "Rejecting queued download during application update handoff:" << url;
        return;
    }

    const bool configuredOverride = m_configManager->get(QStringLiteral("General"), QStringLiteral("override_archive"), false).toBool();
    const bool overrideArchive = options.value(QStringLiteral("override_archive"), configuredOverride).toBool();

    if (configuredOverride && !options.contains(QStringLiteral("override_archive"))) {
        options.insert(QStringLiteral("override_archive"), true);
    }

    if (!nonInteractive && !overrideArchive && m_downloadManager && m_downloadManager->isInArchive(url)) {
        const QMessageBox::StandardButton reply = QMessageBox::question(
            this,
            tr("Duplicate Download"),
            tr("The following URL is already in your download history:\n%1\n\nDo you want to download it again?").arg(url),
            QMessageBox::Yes | QMessageBox::No);
        if (reply == QMessageBox::No) {
            return;
        }
        options.insert(QStringLiteral("override_archive"), true);
    }

    m_downloadManager->enqueueDownload(url, options);
}

void MainWindow::onRuntimeInfoReady(const QVariantMap &info)
{
    statusBar()->clearMessage();
    if (m_nonInteractiveLaunch || MainWindowHelpers::isNonInteractiveRequest(m_pendingOptions)) {
        const QString pendingUrl = m_pendingUrl;
        QVariantMap options = m_pendingOptions;
        MainWindowHelpers::applyNonInteractiveDownloadDefaults(options);
        enqueueDownloadFromUi(pendingUrl, options);
        m_pendingUrl.clear();
        m_pendingOptions.clear();
        qInfo() << "Skipping runtime selection dialog for non-interactive request:" << pendingUrl;
        return;
    }

    const bool runtimeSubs = m_configManager->get(QStringLiteral("Subtitles"), QStringLiteral("languages"), QStringLiteral("en")).toString().split(QLatin1Char(',')).contains(QStringLiteral("runtime"));

    RuntimeSelectionDialog dialog(info, false, false, runtimeSubs, this);
    if (dialog.exec() == QDialog::Accepted) {
        QVariantMap opts = m_pendingOptions;
        if (runtimeSubs) {
            const QStringList subs = dialog.getSelectedSubtitles();
            if (!subs.isEmpty()) opts.insert(QStringLiteral("runtime_subtitles"), subs.join(QLatin1Char(',')));
        }
        enqueueDownloadFromUi(m_pendingUrl, opts);
        m_uiBuilder->tabWidget()->setCurrentWidget(m_activeDownloadsTab);
        m_activeDownloadsTab->scrollToNewestDownloadItem();
    }
    m_pendingUrl.clear();
    m_pendingOptions.clear();
}

void MainWindow::onRuntimeInfoError(const QString &error)
{
    statusBar()->clearMessage();
    if (m_nonInteractiveLaunch || MainWindowHelpers::isNonInteractiveRequest(m_pendingOptions)) {
        emit nonInteractiveRequestFailed(
            m_pendingOptions.value(QStringLiteral("id")).toString(),
            m_pendingUrl,
            error);
        qWarning() << "Runtime metadata extraction failed for non-interactive request:" << error;
    } else {
        QMessageBox::warning(this, tr("Extraction Error"), tr("Failed to fetch media info for runtime selection:\n%1").arg(error));
    }
    m_pendingUrl.clear();
    m_pendingOptions.clear();
}

void MainWindow::onDownloadSectionsRequested(const QString &url, const QVariantMap &options, const QVariantMap &infoJson)
{
    if (m_nonInteractiveLaunch || MainWindowHelpers::isNonInteractiveRequest(options)) {
        QVariantMap newOptions = options;
        newOptions.insert(QStringLiteral("download_sections_set"), true);
        qInfo() << "Skipping download sections dialog for non-interactive request:" << url;
        enqueueDownloadFromUi(url, newOptions);
        m_uiBuilder->tabWidget()->setCurrentWidget(m_activeDownloadsTab);
        return;
    }

    DownloadSectionsDialog dialog(infoJson, this);
    if (dialog.exec() == QDialog::Accepted) {
        const QString sections = dialog.getSectionsString();
        const QString sectionLabel = dialog.getFilenameLabel();
        QVariantMap newOptions = options;
        newOptions.insert(QStringLiteral("download_sections_set"), true);
        if (!sections.isEmpty()) {
            newOptions.insert(QStringLiteral("download_sections"), sections);
        }
        if (!sectionLabel.isEmpty()) {
            newOptions.insert(QStringLiteral("download_sections_label"), sectionLabel);
        }
        enqueueDownloadFromUi(url, newOptions);
        m_uiBuilder->tabWidget()->setCurrentWidget(m_activeDownloadsTab);
        m_activeDownloadsTab->scrollToNewestDownloadItem();
    } else {
        qInfo() << "Download sections selection cancelled by user for" << url;
    }
}

void MainWindow::onValidationFinished(bool isValid, const QString &error)
{
    if (isValid) {
        enqueueDownloadFromUi(m_pendingUrl, m_pendingOptions);
        m_uiBuilder->tabWidget()->setCurrentWidget(m_activeDownloadsTab);
        if (!m_nonInteractiveLaunch && !MainWindowHelpers::isNonInteractiveRequest(m_pendingOptions)) {
            m_activeDownloadsTab->scrollToNewestDownloadItem();
        }
    } else {
        if (m_nonInteractiveLaunch || MainWindowHelpers::isNonInteractiveRequest(m_pendingOptions)) {
            emit nonInteractiveRequestFailed(
                m_pendingOptions.value(QStringLiteral("id")).toString(),
                m_pendingUrl,
                error);
            qWarning() << "Non-interactive URL validation failed for" << m_pendingUrl << ":" << error;
        } else {
            QMessageBox::warning(this, tr("Invalid URL"), tr("The URL could not be validated:\n%1").arg(error));
        }
    }
    m_pendingUrl.clear();
    m_pendingOptions.clear();
}

void MainWindow::onYtDlpErrorPopup(const QString &id, const QString &errorType, const QString &userMessage, const QString &rawError, const QVariantMap &itemData)
{
    const QString url = itemData.value(QStringLiteral("url")).toString();
    const QVariantMap requestOptions = itemData.value(QStringLiteral("options")).toMap();
    const bool nonInteractive = m_nonInteractiveLaunch || MainWindowHelpers::isNonInteractiveRequest(requestOptions);
    QString clearUserMessage = userMessage;
    if (errorType == QStringLiteral("unavailable")) {
        clearUserMessage = tr("The site reported that this item is unavailable. This may be temporary, or the item may be restricted or removed. "
                              "Check that it opens in your browser, then retry. If it keeps failing, check for a yt-dlp update.");
    }
    const QString urlHtml = url.isEmpty() ? QString() : QStringLiteral("<br><br><a href=\"%1\">%1</a>").arg(url.toHtmlEscaped());
    const QString richUserMessage = clearUserMessage.toHtmlEscaped().replace(QStringLiteral("\n"), QStringLiteral("<br>"));

    QString cleanError = rawError;
    if (cleanError.startsWith(QStringLiteral("ERROR: "))) {
        cleanError = cleanError.mid(7);
    }
    static const QRegularExpression prefixRe(QStringLiteral("^\\[[^\\]]+\\]\\s*"));
    cleanError.remove(prefixRe);

    if (errorType == QStringLiteral("scheduled_livestream")) {
        if (nonInteractive) {
            QVariantMap newItemData = itemData;
            QVariantMap options = requestOptions;
            options.insert(QStringLiteral("wait_for_video"), true);
            options.insert(QStringLiteral("livestream_wait_min"), m_configManager->get(QStringLiteral("Livestream"), QStringLiteral("wait_for_video_min"), 60).toInt());
            options.insert(QStringLiteral("livestream_wait_max"), m_configManager->get(QStringLiteral("Livestream"), QStringLiteral("wait_for_video_max"), 300).toInt());
            MainWindowHelpers::applyNonInteractiveDownloadDefaults(options);
            newItemData.insert(QStringLiteral("options"), options);
            qInfo() << "Automatically waiting for scheduled livestream in non-interactive request:" << url;
            m_downloadManager->restartDownloadWithOptions(newItemData);
            return;
        }

        QMessageBox msgBox(this);
        msgBox.setWindowTitle(tr("Scheduled Livestream"));
        msgBox.setTextFormat(Qt::RichText);
        msgBox.setTextInteractionFlags(Qt::TextBrowserInteraction);
        msgBox.setText(QStringLiteral("%1%2").arg(richUserMessage, urlHtml));
        if (!cleanError.isEmpty()) {
            msgBox.setInformativeText(cleanError.toHtmlEscaped().replace(QStringLiteral("\n"), QStringLiteral("<br>")));
        }
        msgBox.setIcon(QMessageBox::Information);

        QPushButton *waitButton = msgBox.addButton(tr("Wait and Download When Available"), QMessageBox::AcceptRole);
        msgBox.addButton(QMessageBox::Cancel);

        msgBox.exec();

        if (msgBox.clickedButton() == waitButton) {
            QVariantMap newItemData = itemData;
            QVariantMap options = newItemData[QStringLiteral("options")].toMap();
            options.insert(QStringLiteral("wait_for_video"), true);

            int minWait;
            int maxWait;
            if (cleanError.contains(QStringLiteral("days"), Qt::CaseInsensitive) || cleanError.contains(QStringLiteral("hours"), Qt::CaseInsensitive)) {
                minWait = 1800;
                maxWait = 3600;
            } else if (cleanError.contains(QStringLiteral("minutes"), Qt::CaseInsensitive)) {
                minWait = 60;
                maxWait = 300;
            } else {
                minWait = m_configManager->get(QStringLiteral("Livestream"), QStringLiteral("wait_for_video_min"), 60).toInt();
                maxWait = m_configManager->get(QStringLiteral("Livestream"), QStringLiteral("wait_for_video_max"), 300).toInt();
            }

            options.insert(QStringLiteral("livestream_wait_min"), minWait);
            options.insert(QStringLiteral("livestream_wait_max"), maxWait);
            newItemData.insert(QStringLiteral("options"), options);
            m_downloadManager->restartDownloadWithOptions(newItemData);
        }
    } else {
        if (nonInteractive) {
            QString diagnostic = clearUserMessage.trimmed();
            if (!cleanError.trimmed().isEmpty() && diagnostic != cleanError.trimmed()) {
                if (!diagnostic.isEmpty()) {
                    diagnostic += QLatin1Char('\n');
                }
                diagnostic += cleanError.trimmed();
            }
            if (diagnostic.isEmpty()) {
                diagnostic = tr("Download failed.");
            }
            emit nonInteractiveRequestFailed(id, url, diagnostic);
            qWarning() << "Download error for non-interactive request:" << url << diagnostic;
            return;
        }

        QMessageBox msgBox(this);
        msgBox.setWindowTitle(tr("Download Error"));
        msgBox.setTextFormat(Qt::RichText);
        msgBox.setTextInteractionFlags(Qt::TextBrowserInteraction);
        msgBox.setText(QStringLiteral("%1%2").arg(richUserMessage, urlHtml));
        if (!cleanError.isEmpty()) {
            msgBox.setInformativeText(cleanError.toHtmlEscaped().replace(QStringLiteral("\n"), QStringLiteral("<br>")));
        }
        msgBox.setIcon(QMessageBox::Warning);
        msgBox.exec();
    }
}

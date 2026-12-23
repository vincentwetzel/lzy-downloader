#include "MainWindow.h"
#include "MainWindowHelpers.h"
#include "MainWindowUiBuilder.h"
#include "StartTab.h"
#include "ActiveDownloadsTab.h"
#include "FormatSelectionDialog.h"
#include "core/DownloadManager.h"
#include "core/LocalApiServer.h"
#include "core/PlaylistRangeDialog.h"
#include "core/UrlValidator.h"
#include <QDialog>
#include <QDebug>
#include <QMessageBox>
#include <QPushButton>
#include <QStringList>

void MainWindow::connectDownloadRequestUiSignals()
{
    // Non-interactive/API requests report duplicate failures through the
    // webhook signal.  Do not route the same event through the GUI warning
    // slot, especially when the API is hosted by an already-open GUI process.
    connect(m_downloadManager, &DownloadManager::duplicateDownloadDetected, this,
            [this](const QString &url, const QString &reason) {
                if (!m_nonInteractiveLaunch) {
                    m_startTab->onDuplicateDownloadDetected(url, reason);
                }
            });
    connect(m_downloadManager, &DownloadManager::nonInteractiveRequestFailed,
            this, &MainWindow::nonInteractiveRequestFailed);
    connect(m_downloadManager, &DownloadManager::ytDlpErrorPopupRequested, this, &MainWindow::onYtDlpErrorPopup);
    connect(m_downloadManager, &DownloadManager::downloadSectionsRequested, this, &MainWindow::onDownloadSectionsRequested);

    connect(m_downloadManager, &DownloadManager::playlistActionRequested, this,
            [this](const QString &url, int itemCount, const QVariantMap &options, const QList<QVariantMap> &expandedItems) {
                if (m_nonInteractiveLaunch || MainWindowHelpers::isNonInteractiveRequest(options)) {
                    qInfo() << "Non-interactive playlist request detected; queueing all playlist items for" << url << "count:" << itemCount;
                    m_downloadManager->processPlaylistSelection(url, QStringLiteral("Download All"), options, expandedItems);
                    m_uiBuilder->tabWidget()->setCurrentWidget(m_activeDownloadsTab);
                    return;
                }

                QMessageBox msgBox(this);
                msgBox.setIcon(QMessageBox::Question);
                msgBox.setWindowTitle(tr("Playlist Detected"));
                msgBox.setText(tr("This URL contains a playlist with %1 item(s).").arg(itemCount));
                msgBox.setInformativeText(tr("Do you want to queue every item or just the first one?"));

                QPushButton *downloadAllButton = msgBox.addButton(tr("Download All"), QMessageBox::AcceptRole);
                QPushButton *downloadPartButton = msgBox.addButton(tr("Download Part..."), QMessageBox::ActionRole);
                QPushButton *downloadSingleButton = msgBox.addButton(tr("Download Single Item"), QMessageBox::ActionRole);
                QPushButton *cancelButton = msgBox.addButton(QMessageBox::Cancel);

                msgBox.exec();

                QString action;
                QList<QVariantMap> itemsToProcess = expandedItems;

                if (msgBox.clickedButton() == downloadAllButton) {
                    action = QStringLiteral("Download All");
                } else if (msgBox.clickedButton() == downloadPartButton) {
                    PlaylistRangeDialog rangeDialog(expandedItems, this);
                    if (rangeDialog.exec() == QDialog::Accepted) {
                        itemsToProcess = rangeDialog.getSelectedItems();
                        if (!itemsToProcess.isEmpty()) {
                            action = QStringLiteral("Download Part");
                        } else {
                            action = QStringLiteral("Cancel");
                        }
                    } else {
                        action = QStringLiteral("Cancel");
                    }
                } else if (msgBox.clickedButton() == downloadSingleButton) {
                    action = QStringLiteral("Download Single Item");
                } else if (msgBox.clickedButton() == cancelButton) {
                    action = QStringLiteral("Cancel");
                }

                m_downloadManager->processPlaylistSelection(url, action, options, itemsToProcess);
                m_uiBuilder->tabWidget()->setCurrentWidget(m_activeDownloadsTab);
            });

    connect(m_downloadManager, &DownloadManager::formatSelectionRequested, this,
            [this](const QString &url, const QVariantMap &options, const QVariantMap &infoDict) {
                if (m_nonInteractiveLaunch || MainWindowHelpers::isNonInteractiveRequest(options)) {
                    QVariantMap newOptions = options;
                    newOptions.insert(QStringLiteral("runtime_format_selected"), true);
                    qInfo() << "Skipping runtime format dialog for non-interactive request:" << url;
                    enqueueDownloadFromUi(url, newOptions);
                    return;
                }

                FormatSelectionDialog dialog(infoDict, options, this);
                if (dialog.exec() == QDialog::Accepted) {
                    QStringList selectedFormats = dialog.getSelectedFormatIds();
                    if (!selectedFormats.isEmpty()) {
                        for (const QString &formatId : selectedFormats) {
                            QVariantMap newOptions = options;
                            newOptions.insert(QStringLiteral("runtime_format_selected"), true);
                            newOptions.insert(QStringLiteral("format"), formatId);
                            enqueueDownloadFromUi(url, newOptions);
                        }
                        m_uiBuilder->tabWidget()->setCurrentWidget(m_activeDownloadsTab);
                    }
                }
            });

    connect(m_activeDownloadsTab, &ActiveDownloadsTab::cancelDownloadRequested,
            m_downloadManager, &DownloadManager::cancelDownload);
    connect(m_activeDownloadsTab, &ActiveDownloadsTab::retryDownloadRequested,
            m_downloadManager, &DownloadManager::retryDownload);
    connect(m_activeDownloadsTab, &ActiveDownloadsTab::resumeDownloadRequested,
            m_downloadManager, &DownloadManager::resumeDownload);
    connect(m_activeDownloadsTab, &ActiveDownloadsTab::pauseDownloadRequested,
            m_downloadManager, &DownloadManager::pauseDownload);
    connect(m_activeDownloadsTab, &ActiveDownloadsTab::unpauseDownloadRequested,
            m_downloadManager, &DownloadManager::unpauseDownload);
    connect(m_activeDownloadsTab, &ActiveDownloadsTab::moveDownloadUpRequested,
            m_downloadManager, &DownloadManager::moveDownloadUp);
    connect(m_activeDownloadsTab, &ActiveDownloadsTab::moveDownloadDownRequested,
            m_downloadManager, &DownloadManager::moveDownloadDown);
    connect(m_activeDownloadsTab, &ActiveDownloadsTab::finishDownloadRequested,
            m_downloadManager, &DownloadManager::finishDownload);
    connect(m_activeDownloadsTab, &ActiveDownloadsTab::itemCleared,
            m_downloadManager, &DownloadManager::onItemCleared);

    connect(m_urlValidator, &UrlValidator::validationFinished, this, &MainWindow::onValidationFinished);
}

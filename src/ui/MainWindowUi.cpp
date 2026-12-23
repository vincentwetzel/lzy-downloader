#include "MainWindow.h"
#include "MainWindowHelpers.h"
#include "MainWindowUiBuilder.h"
#include "StartTab.h"
#include "ActiveDownloadsTab.h"
#include "AdvancedSettingsTab.h"
#include "DownloadHistoryTab.h"
#include "SortingTab.h"
#include "ToggleSwitch.h"
#include "ui/advanced_settings/BinariesPage.h"
#include "ui/MissingBinariesDialog.h"

#include "core/version.h"
#include "core/ConfigManager.h"
#include "core/DownloadManager.h"
#include "core/ProcessUtils.h"

#include <QApplication>
#include <QAction>
#include <QCloseEvent>
#include <QClipboard>
#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPalette>
#include <QProcess>
#include <QProgressDialog>
#include <QStyleFactory>
#include <QStyleHints>
#include <QUrl>
#include <QSignalBlocker>
#include <QSystemTrayIcon>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <chrono>

void MainWindow::setupUI()
{
    setWindowTitle(tr("LzyDownloader v%1").arg(QStringLiteral(APP_VERSION_STRING)));

    QWidget *centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);

    QVBoxLayout *mainLayout = new QVBoxLayout(centralWidget);

    m_startTab = new StartTab(m_configManager, m_extractorJsonParser, this);
    m_activeDownloadsTab = new ActiveDownloadsTab(m_configManager, this);
    DownloadHistoryTab *downloadHistoryTab = new DownloadHistoryTab(this);
    downloadHistoryTab->setObjectName(QStringLiteral("downloadHistoryTab"));
    // Load history data off-thread and defer row construction until startup
    // checks have completed. A large history can otherwise occupy the GUI
    // thread while its rows and thumbnails are constructed.
    downloadHistoryTab->setRenderingEnabled(false);
    downloadHistoryTab->loadHistoryAsync(
        QDir(m_configManager->getConfigDir()).filePath(QStringLiteral("download_history.json")));
    auto *sortingPlaceholder = new QWidget(this);
    auto *advancedSettingsPlaceholder = new QWidget(this);

    m_uiBuilder->build(this, mainLayout, m_startTab, m_activeDownloadsTab, downloadHistoryTab,
                       sortingPlaceholder, advancedSettingsPlaceholder);

    connect(m_uiBuilder->exitAfterSwitch(), &ToggleSwitch::toggled, this, [this](bool checked) {
        m_configManager->set(QStringLiteral("General"), QStringLiteral("exit_after"), checked);
        m_configManager->save();
    });

    connect(m_startTab, &StartTab::downloadRequested, this, &MainWindow::onDownloadRequested);
    connect(m_startTab, &StartTab::navigateToExternalBinaries, this, [this]() {
        ensureAdvancedSettingsTab();
        m_uiBuilder->tabWidget()->setCurrentWidget(m_advancedSettingsTab);
        m_advancedSettingsTab->navigateToCategory(QStringLiteral("External Binaries"));
    });
    connect(m_startTab, &StartTab::navigateToCookieSettings, this, [this]() {
        ensureAdvancedSettingsTab();
        m_uiBuilder->tabWidget()->setCurrentWidget(m_advancedSettingsTab);
        m_advancedSettingsTab->navigateToCategory(QStringLiteral("Authentication Access"));
    });
    connect(m_startTab, &StartTab::missingBinariesDetected, this, [this](const QStringList &missingBinaries) {
        if (m_nonInteractiveLaunch) {
            qWarning() << "Ignoring missing-binaries dialog request during non-interactive launch:"
                       << missingBinaries;
            return;
        }
        showMissingBinariesDialog(missingBinaries);
    });
    connect(m_uiBuilder->tabWidget(), &QTabWidget::currentChanged, this, [this, downloadHistoryTab](int index) {
        if (index == 2) {
            downloadHistoryTab->setRenderingEnabled(true);
        } else if (index == 3) {
            ensureSortingTab();
        } else if (index == 4) {
            ensureAdvancedSettingsTab();
        }
    });
}

void MainWindow::replaceLazyTab(int index, QWidget *tab)
{
    QTabWidget *tabs = m_uiBuilder->tabWidget();
    QWidget *placeholder = tabs->widget(index);
    const QString title = tabs->tabText(index);
    const bool wasCurrent = tabs->currentIndex() == index;
    {
        const QSignalBlocker blocker(tabs);
        tabs->removeTab(index);
        tabs->insertTab(index, tab, title);
        if (placeholder) {
            placeholder->deleteLater();
        }
    }
    if (wasCurrent) {
        tabs->setCurrentIndex(index);
    }
}

void MainWindow::ensureAdvancedSettingsTab()
{
    if (m_advancedSettingsTab) {
        return;
    }
    m_advancedSettingsTab = new AdvancedSettingsTab(m_configManager, this);
    connect(m_advancedSettingsTab, &AdvancedSettingsTab::themeChanged, this, &MainWindow::applyTheme);
    if (!m_ytDlpVersion.isEmpty()) {
        m_advancedSettingsTab->setYtDlpVersion(m_ytDlpVersion);
    }
    if (!m_galleryDlVersion.isEmpty()) {
        m_advancedSettingsTab->setGalleryDlVersion(m_galleryDlVersion);
    }
    replaceLazyTab(4, m_advancedSettingsTab);
}

void MainWindow::ensureSortingTab()
{
    if (m_sortingTab) {
        return;
    }
    m_sortingTab = new SortingTab(m_configManager, this);
    replaceLazyTab(3, m_sortingTab);
}

void MainWindow::setupTrayIcon()
{
    if (m_nonInteractiveLaunch) {
        qInfo() << "Skipping system tray setup for non-interactive launch.";
        return;
    }

    m_trayIcon = new QSystemTrayIcon(QIcon(QStringLiteral(":/app-icon")), this);
    m_trayIcon->setToolTip(QStringLiteral("LzyDownloader"));

    m_trayMenu = new QMenu(this);
    QAction *showAction = m_trayMenu->addAction(tr("Show"));
    connect(showAction, &QAction::triggered, this, &QWidget::showNormal);
    QAction *quitAction = m_trayMenu->addAction(tr("Quit"));
    connect(quitAction, &QAction::triggered, qApp, &QCoreApplication::quit);

    m_trayIcon->setContextMenu(m_trayMenu);
    m_trayIcon->show();

    connect(m_trayIcon, &QSystemTrayIcon::activated, this, &MainWindow::onTrayIconActivated);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_configManager) {
        event->accept();
        return;
    }

    const int activeCount = m_uiBuilder->activeDownloadsLabel()->property("count").toInt();
    const int queuedCount = m_uiBuilder->queuedDownloadsLabel()->property("count").toInt();

    if (!m_nonInteractiveLaunch && (activeCount > 0 || queuedCount > 0)) {
        QMessageBox::StandardButton reply;
        reply = QMessageBox::warning(this, tr("Downloads in Progress"),
                                     tr("There are downloads currently running or queued.\n\nAre you sure you want to exit?\nYour downloads will be safely saved and will resume the next time you start the application."),
                                     QMessageBox::Yes | QMessageBox::No);
        if (reply == QMessageBox::No) {
            event->ignore();
            return;
        }
    }

    qInfo() << "Main window close requested; shutting down active background tasks before exit.";
    if (m_downloadManager) {
        m_downloadManager->shutdown();
    }

    const QList<QProcess*> remainingProcesses = findChildren<QProcess*>();
    for (QProcess *process : remainingProcesses) {
        if (process && process->state() == QProcess::Running) {
            process->disconnect();
            ProcessUtils::terminateProcessTree(process);
        }
    }

    if (m_trayIcon && m_trayIcon->isVisible()) {
        m_trayIcon->hide();
    }
    event->accept();
    QApplication::quit();
}

bool MainWindow::event(QEvent *event)
{
    bool handled = QMainWindow::event(event);
    if (!m_configManager) {
        return handled;
    }

    const int autoPasteMode = m_configManager->get(QStringLiteral("General"), QStringLiteral("auto_paste_mode"), 0).toInt();

    if ((event->type() == QEvent::WindowActivate || event->type() == QEvent::Enter) && autoPasteMode == 1) {
        handleClipboardAutoPaste(false);
    } else if (event->type() == QEvent::Enter && autoPasteMode == 3) {
        // Hovering into the app is the trigger for this mode. Do not also
        // handle WindowActivate: a normal pointer entry can deliver both
        // events, which would enqueue the same clipboard URL twice.
        handleClipboardAutoPaste(true);
    }
    return handled;
}

void MainWindow::onClipboardChanged()
{
    if (!m_configManager) {
        return;
    }

    const int autoPasteMode = m_configManager->get(QStringLiteral("General"), QStringLiteral("auto_paste_mode"), 0).toInt();

    if (autoPasteMode == 2) {
        handleClipboardAutoPaste(false);
    } else if (autoPasteMode == 4) {
        handleClipboardAutoPaste(true);
    }
}

void MainWindow::handleClipboardAutoPaste(bool forceEnqueue)
{
    if (m_nonInteractiveLaunch) {
        return;
    }

    // AppUpdater's prompt uses a nested event loop. Hover and clipboard events
    // can therefore arrive while the update decision is still on screen. Do
    // not start a download that the installer will immediately have to kill;
    // replay the latest clipboard action once the update barrier is released.
    if (MainWindowHelpers::blocksClipboardAutoPasteForApplicationUpdate(
            m_appUpdateCheckPending, m_appUpdatePromptActive, m_appUpdateInstalling)) {
        m_deferredClipboardAutoPaste = true;
        m_deferredClipboardForceEnqueue = m_deferredClipboardForceEnqueue || forceEnqueue;
        return;
    }

    if (!m_startTab || !m_uiBuilder || !m_uiBuilder->tabWidget() || !m_startTab->isEnabled()) {
        return;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_lastAutoPasteTimestamp < 500) {
        return;
    }

    const QString clipboardText = m_clipboard->text().trimmed();
    if (clipboardText.isEmpty() || clipboardText == m_lastAutoPastedUrl) {
        return;
    }

    if (m_startTab->tryAutoPasteFromClipboard()) {
        m_lastAutoPastedUrl = clipboardText;
        m_lastAutoPasteTimestamp = QDateTime::currentMSecsSinceEpoch();

        if (m_uiBuilder->tabWidget()->currentWidget() != m_startTab) {
            m_uiBuilder->tabWidget()->setCurrentWidget(m_startTab);
        }
        m_startTab->focusUrlInput();

        if (forceEnqueue) {
            m_startTab->onDownloadButtonClicked();
        }
    }
}

void MainWindow::onTrayIconActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::Trigger) {
        if (isVisible()) {
            hide();
        } else {
            showNormal();
            activateWindow();
        }
    }
}

void MainWindow::onQueueFinished()
{
    if (!m_configManager) {
        return;
    }

    if (m_trayIcon && m_trayIcon->isVisible()) {
        m_trayIcon->showMessage(tr("Downloads Complete"), tr("All queued media downloads have finished."),
                                QSystemTrayIcon::Information, 3000);
    }

    const bool exitAfter = m_configManager->get(QStringLiteral("General"), QStringLiteral("exit_after"), false).toBool();
    qInfo() << "[MainWindow] queueFinished received."
            << "exit_after=" << exitAfter
            << "manager_idle=" << (m_downloadManager && m_downloadManager->isQueueIdle());
    if (exitAfter) {
        qInfo() << "[MainWindow] Exit-after enabled; waiting 2 seconds before requesting application quit.";
        QTimer::singleShot(std::chrono::seconds(2), this, [this]() {
            if (!m_configManager || !m_uiBuilder) {
                qWarning() << "[MainWindow] Exit-after timer cannot verify application state because UI/configuration is unavailable.";
                return;
            }

            const bool exitStillEnabled = m_configManager->get(QStringLiteral("General"), QStringLiteral("exit_after"), false).toBool();
            if (!exitStillEnabled) {
                qInfo() << "[MainWindow] Exit-after timer cancelled because the setting was turned off before shutdown.";
                return;
            }

            const int activeCount = m_uiBuilder->activeDownloadsLabel()->property("count").toInt();
            const int queuedCount = m_uiBuilder->queuedDownloadsLabel()->property("count").toInt();
            const bool managerIdle = m_downloadManager && m_downloadManager->isQueueIdle();
            qInfo() << "[MainWindow] Exit-after timer fired."
                    << "manager_idle=" << managerIdle
                    << "ui_active=" << activeCount
                    << "ui_queued=" << queuedCount;

            if (managerIdle) {
                qInfo() << "[MainWindow] Requesting application quit after confirmed manager-idle state.";
                QCoreApplication::quit();
                return;
            }

            qInfo() << "[MainWindow] Exit-after timer cancelled because manager state is still active."
                    << "UI active:" << activeCount << "UI queued:" << queuedCount;
        });
    }
}

void MainWindow::startStartupChecks()
{
    if (m_startupChecksStarted || !m_startupThread) {
        return;
    }
    m_startupChecksStarted = true;
    if (!m_nonInteractiveLaunch) {
        m_startupProgressDialog = new QProgressDialog(
            tr("Checking installed downloader tools and available updates…"),
            QString(), 0, 0, this);
        m_startupProgressDialog->setWindowTitle(tr("Startup Checks"));
        m_startupProgressDialog->setCancelButton(nullptr);
        m_startupProgressDialog->setAutoClose(false);
        m_startupProgressDialog->setAutoReset(false);
        m_startupProgressDialog->setMinimumDuration(0);
        m_startupProgressDialog->setWindowModality(Qt::NonModal);
        m_startupProgressDialog->setAccessibleName(tr("Startup checks progress"));
        m_startupProgressDialog->show();
    }
    m_startupThread->start();
}

bool MainWindow::showMissingBinariesDialog(const QStringList &binaryNames,
                                           const QHash<QString, QString> &updateDetails)
{
    if (binaryNames.isEmpty()) {
        return true;
    }

    if (m_nonInteractiveLaunch) {
        qWarning() << "Skipping missing-binaries dialog during non-interactive launch:"
                   << binaryNames.join(QStringLiteral(", "));
        return false;
    }

    ensureAdvancedSettingsTab();
    BinariesPage *binariesPage = m_advancedSettingsTab->findChild<BinariesPage*>();

    MissingBinariesDialog dialog(binaryNames, m_configManager, binariesPage, updateDetails, this);
    const bool accepted = dialog.exec() == QDialog::Accepted;
    const bool resolved = dialog.allBinariesResolved();

    if (resolved) {
        if (!m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("setup_completed"), false).toBool()) {
            m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("setup_completed"), true);
            m_configManager->save();
        }
        ProcessUtils::clearCache();
        if (m_startTab) {
            m_startTab->updateDynamicUI();
        }
        return true;
    }

    if (accepted) {
        qWarning() << "Missing binary setup dialog accepted before all binaries resolved:"
                   << binaryNames.join(", ");
    }
    return false;
}

void MainWindow::onVideoQualityWarning(const QString &title, const QString &url, const QString &message)
{
    if (m_nonInteractiveLaunch) {
        qWarning() << "Low quality video warning for non-interactive launch:" << url << message;
        return;
    }

    const QString displayTitle = title.trimmed().isEmpty() ? tr("Unknown title") : title.trimmed();
    const QUrl sourceUrl(url);
    const bool clickableSource = (sourceUrl.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0
                                  || sourceUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0)
                                 && !sourceUrl.host().isEmpty() && sourceUrl.isValid();
    const QString sourceText = clickableSource
        ? QStringLiteral("<a href=\"%1\">%2</a>").arg(url.toHtmlEscaped(), url.toHtmlEscaped())
        : url.toHtmlEscaped();
    const QString text = tr("<b>%1</b><br><br>Source video: %2<br><br>%3")
                             .arg(displayTitle.toHtmlEscaped(), sourceText, message.toHtmlEscaped());

    QMessageBox box(QMessageBox::Warning, tr("Low Quality Video"), text, QMessageBox::Ok, this);
    box.setTextFormat(Qt::RichText);
    if (auto *label = box.findChild<QLabel *>(QStringLiteral("qt_msgbox_label"))) {
        label->setTextInteractionFlags(Qt::TextBrowserInteraction);
        label->setOpenExternalLinks(true);
    }
    box.exec();
}

void MainWindow::applyTheme(const QString &themeName)
{
    qApp->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    bool useDarkTheme = false;
    if (themeName == QStringLiteral("Dark")) {
        useDarkTheme = true;
    } else if (themeName == QStringLiteral("System")) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        const auto colorScheme = qApp->styleHints()->colorScheme();
        useDarkTheme = (colorScheme == Qt::ColorScheme::Dark);
#else
        const QPalette defaultPalette = qApp->palette();
        useDarkTheme = (defaultPalette.color(QPalette::WindowText).lightness() > defaultPalette.color(QPalette::Window).lightness());
#endif
    }

    if (useDarkTheme) {
        QPalette darkPalette;
        darkPalette.setColor(QPalette::Window, QColor(53, 53, 53));
        darkPalette.setColor(QPalette::WindowText, Qt::white);
        darkPalette.setColor(QPalette::Base, QColor(25, 25, 25));
        darkPalette.setColor(QPalette::AlternateBase, QColor(58, 58, 58));
        darkPalette.setColor(QPalette::ToolTipBase, Qt::white);
        darkPalette.setColor(QPalette::ToolTipText, Qt::white);
        darkPalette.setColor(QPalette::Text, Qt::white);
        darkPalette.setColor(QPalette::PlaceholderText, QColor(185, 185, 185));
        darkPalette.setColor(QPalette::Button, QColor(58, 58, 58));
        darkPalette.setColor(QPalette::ButtonText, Qt::white);
        darkPalette.setColor(QPalette::BrightText, Qt::red);
        darkPalette.setColor(QPalette::Link, QColor(42, 130, 218));
        darkPalette.setColor(QPalette::Highlight, QColor(42, 130, 218));
        darkPalette.setColor(QPalette::HighlightedText, Qt::black);
        darkPalette.setColor(QPalette::Mid, QColor(75, 75, 75));
        qApp->setPalette(darkPalette);
    } else {
        QPalette lightPalette(QColor(240, 240, 240));
        lightPalette.setColor(QPalette::WindowText, Qt::black);
        lightPalette.setColor(QPalette::Base, Qt::white);
        lightPalette.setColor(QPalette::AlternateBase, QColor(246, 246, 246));
        lightPalette.setColor(QPalette::ToolTipBase, Qt::white);
        lightPalette.setColor(QPalette::ToolTipText, Qt::black);
        lightPalette.setColor(QPalette::Text, Qt::black);
        lightPalette.setColor(QPalette::PlaceholderText, QColor(90, 90, 90));
        lightPalette.setColor(QPalette::ButtonText, Qt::black);
        lightPalette.setColor(QPalette::BrightText, Qt::red);
        lightPalette.setColor(QPalette::Link, QColor(42, 130, 218));
        lightPalette.setColor(QPalette::Highlight, QColor(42, 130, 218));
        lightPalette.setColor(QPalette::HighlightedText, Qt::white);
        qApp->setPalette(lightPalette);
    }
}

void MainWindow::updateTotalSpeed(double speed)
{
    const double speedMb = speed / (1024.0 * 1024.0);
    m_uiBuilder->speedLabel()->setText(tr("Current Speed: %1 MB/s").arg(speedMb, 0, 'f', 2));
}

void MainWindow::onDownloadStatsUpdated(int queued, int active, int completed, int errors)
{
    m_uiBuilder->queuedDownloadsLabel()->setProperty("count", queued);
    m_uiBuilder->activeDownloadsLabel()->setProperty("count", active);

    m_uiBuilder->queuedDownloadsLabel()->setText(tr("Queued: %1").arg(queued));
    m_uiBuilder->activeDownloadsLabel()->setText(tr("Active: %1").arg(active));
    m_uiBuilder->completedDownloadsLabel()->setText(tr("Completed: %1").arg(completed));
    m_uiBuilder->errorDownloadsLabel()->setText(tr("Errors: %1").arg(errors));
}

void MainWindow::setYtDlpVersion(const QString &version)
{
    m_ytDlpVersion = version;
    if (m_advancedSettingsTab) {
        m_advancedSettingsTab->setYtDlpVersion(version);
    }
}

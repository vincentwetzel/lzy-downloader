#pragma once

#include <QMainWindow>
#include <QTabWidget>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QLabel>
#include <QCloseEvent>
#include <QVariant>
#include <QHash>
#include <QStringList>
#include <QThread> // Include QThread
#include <QClipboard> // Include QClipboard

// Forward declarations
class QEvent;
class QShowEvent;
class ConfigManager;
class DownloadManager;
class AppUpdater;
class UrlValidator;
class StartupWorker;
class ActiveDownloadsTab;
class AdvancedSettingsTab;
class StartTab;
class SortingTab;
class ExtractorJsonParser;
class YtDlpDownloadInfoExtractor;
class MainWindowUiBuilder;
class LocalApiServer;
class QProgressDialog;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(ExtractorJsonParser *extractorJsonParser, QWidget *parent = nullptr);
    ~MainWindow();

    QString appVersion() const;

public slots:
    void activateCoordinatorUi();
    void ensureCoordinatorApi();
    void enqueueCoordinatorDownload(const QString &url, const QString &type);

signals:
    void nonInteractiveRequestFailed(const QString &jobId, const QString &url, const QString &error);

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool event(QEvent *event) override;

private slots:
    void onDownloadRequested(const QString &url, const QVariantMap &options);
    void onValidationFinished(bool isValid, const QString &error);
    void onQueueFinished();
    void onTrayIconActivated(QSystemTrayIcon::ActivationReason reason);
    void onVideoQualityWarning(const QString &title, const QString &url, const QString &message);
    void applyTheme(const QString &themeName);
    void updateTotalSpeed(double speed);
    void onDownloadStatsUpdated(int queued, int active, int completed, int errors);
    void setYtDlpVersion(const QString &version);
    void onLocalApiEnqueueRequested(const QString &url, const QString &type, const QString &jobId, bool overrideArchive);
    void onLocalApiEnqueueWithCookieFileRequested(const QString &url, const QString &type,
                                                  const QString &jobId, bool overrideArchive,
                                                  const QString &cookieFile);
    void onLocalApiCancelRequested(const QString &jobId);
    void onClipboardChanged(); // New slot for clipboard changes
    void onRuntimeInfoReady(const QVariantMap &info);
    void onRuntimeInfoError(const QString &error);
    void onDownloadSectionsRequested(const QString &url, const QVariantMap &options, const QVariantMap &infoJson);
    void onYtDlpErrorPopup(const QString &id, const QString &errorType, const QString &userMessage, const QString &rawError, const QVariantMap &itemData);

private:
    void enqueueDownloadFromUi(const QString &url, QVariantMap options);
    void setupUI();
    void ensureAdvancedSettingsTab();
    void ensureSortingTab();
    void preloadSecondaryTabs();
    void replaceLazyTab(int index, QWidget *tab);
    void setupTrayIcon();
    void checkBinaries();
    void startStartupChecks();
    void setupLocalApiServer();
    void setupWindowsDebugConsole();
    void connectAppUpdaterSignals();
    void scheduleInitialSetup();
    void connectDownloadManagerSignals();
    void connectDownloadRequestUiSignals();
    void connectDiscordWebhookSignals();
    void connectStartupWorkerSignals();
    void queueDirectCliDownload();
    void releaseDeferredStartupBinaryUpdates();
    void retryDeferredClipboardAutoPaste();
    void showStartupBinarySetupIfReady();
    void handleClipboardAutoPaste(bool forceEnqueue = false); // Modified to accept forceEnqueue
    bool showMissingBinariesDialog(const QStringList &binaryNames,
                                   const QHash<QString, QString> &updateDetails = {});

    ConfigManager *m_configManager;
    DownloadManager *m_downloadManager;
    AppUpdater *m_appUpdater;
    UrlValidator *m_urlValidator;
    StartupWorker *m_startupWorker;
    QThread *m_startupThread; // New thread for the startup worker
    QProgressDialog *m_startupProgressDialog = nullptr;
    ExtractorJsonParser *m_extractorJsonParser;
    YtDlpDownloadInfoExtractor *m_runtimeExtractor;
    MainWindowUiBuilder *m_uiBuilder;
    LocalApiServer *m_localApiServer;
    QClipboard *m_clipboard; // New QClipboard member

    QTabWidget *m_tabWidget;
    ActiveDownloadsTab *m_activeDownloadsTab;
    AdvancedSettingsTab *m_advancedSettingsTab;
    SortingTab *m_sortingTab;
    StartTab *m_startTab;
    QLabel *m_speedLabel;
    QLabel *m_queuedDownloadsLabel;
    QLabel *m_activeDownloadsLabel;
    QLabel *m_completedDownloadsLabel;
    QLabel *m_errorDownloadsLabel;

    QSystemTrayIcon *m_trayIcon;
    QMenu *m_trayMenu;

    QString m_pendingUrl;
    QVariantMap m_pendingOptions;
    bool m_silentUpdateCheck;
    bool m_appUpdateCheckPending;
    bool m_appUpdatePromptActive;
    bool m_appUpdateInstalling;
    bool m_startupChecksFinished;
    bool m_startupSetupPresented;
    bool m_startupChecksScheduled = false;
    bool m_startupChecksStarted = false;
    bool m_nonInteractiveLaunch;
    QString m_ytDlpVersion;
    QString m_galleryDlVersion;
    QStringList m_startupMissingBinaries;
    QHash<QString, QString> m_startupUpdateDetails;
    QString m_lastAutoPastedUrl; // Track last auto-pasted URL to prevent duplicates
    qint64 m_lastAutoPasteTimestamp; // Timestamp of last auto-paste to enforce cooldown
    bool m_deferredClipboardAutoPaste;
    bool m_deferredClipboardForceEnqueue;
    bool m_skipInitialFocusAutoEnqueue;
};



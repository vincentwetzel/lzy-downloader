#include "AuthenticationPage.h"
#include "core/ConfigManager.h"
#include "core/YtDlpDiagnostics.h"
#include "utils/BrowserUtils.h"
#include "core/ProcessUtils.h"
#include <QVBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QComboBox>
#include <QLabel>
#include <QTimer>
#include <QMessageBox>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QCoreApplication>

AuthenticationPage::AuthenticationPage(ConfigManager *configManager, QWidget *parent)
    : QWidget(parent), m_configManager(configManager) {
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    QGroupBox *authGroup = new QGroupBox(tr("Authentication Access"), this);
    authGroup->setToolTip(tr("Choose a browser for authentication retries in yt-dlp and gallery-dl. Downloads start without browser cookies and use them only when the extractor reports an authentication requirement."));
    QFormLayout *authLayout = new QFormLayout(authGroup);

    QStringList installedBrowsers = BrowserUtils::getInstalledBrowsers();
    QStringList orderedBrowsers;

    QString firefoxName, chromeName;
    QMutableStringListIterator it(installedBrowsers);
    while (it.hasNext()) {
        QString browser = it.next();
        if (browser.compare(QStringLiteral("Firefox"), Qt::CaseInsensitive) == 0) { firefoxName = browser; it.remove(); }
        else if (browser.compare(QStringLiteral("Chrome"), Qt::CaseInsensitive) == 0) { chromeName = browser; it.remove(); }
    }
    if (!firefoxName.isEmpty()) orderedBrowsers.append(firefoxName);
    if (!chromeName.isEmpty()) orderedBrowsers.append(chromeName);

    std::sort(installedBrowsers.begin(), installedBrowsers.end(), [](const QString &s1, const QString &s2){
        return s1.compare(s2, Qt::CaseInsensitive) < 0;
    });
    orderedBrowsers.append(installedBrowsers);
    orderedBrowsers.append(tr("None"));

    m_cookiesBrowserCombo = new QComboBox(this);
    m_cookiesBrowserCombo->setToolTip(tr("Choose the browser whose cookies should be used if a video, audio, or gallery download reports an authentication requirement. Pick None to disable browser-cookie retries."));
    m_cookiesBrowserCombo->addItems(orderedBrowsers);
    QLabel *cookiesLabel = new QLabel(tr("Cookies from browser:"), this);
    cookiesLabel->setToolTip(m_cookiesBrowserCombo->toolTip());
    authLayout->addRow(cookiesLabel, m_cookiesBrowserCombo);

    layout->addWidget(authGroup);
    layout->addStretch();

    m_cookieCheckProcess = new QProcess(this);
    connect(m_cookieCheckProcess, &QProcess::started, this, &AuthenticationPage::onCookieCheckProcessStarted);
    connect(m_cookieCheckProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, &AuthenticationPage::onCookieCheckProcessFinished);
    connect(m_cookieCheckProcess, &QProcess::errorOccurred, this, &AuthenticationPage::onCookieCheckProcessErrorOccurred);
    connect(m_cookieCheckProcess, &QProcess::readyReadStandardOutput, this, &AuthenticationPage::onCookieCheckProcessReadyReadStandardOutput);
    connect(m_cookieCheckProcess, &QProcess::readyReadStandardError, this, &AuthenticationPage::onCookieCheckProcessReadyReadStandardError);

    m_cookieCheckTimeoutTimer = new QTimer(this);
    m_cookieCheckTimeoutTimer->setSingleShot(true);
    connect(m_cookieCheckTimeoutTimer, &QTimer::timeout, this, &AuthenticationPage::onCookieCheckTimeout);

    connect(m_cookiesBrowserCombo, &QComboBox::currentTextChanged, this, &AuthenticationPage::onCookiesBrowserChanged);
    connect(m_configManager, &ConfigManager::settingChanged, this, &AuthenticationPage::handleConfigSettingChanged);
}

AuthenticationPage::~AuthenticationPage() {
    if (m_cookieCheckProcess->state() != QProcess::NotRunning) {
        ProcessUtils::terminateProcessTree(m_cookieCheckProcess);
        m_cookieCheckProcess->kill();
        m_cookieCheckProcess->waitForFinished(1000);
    }
}

void AuthenticationPage::loadSettings() {
    QSignalBlocker b(m_cookiesBrowserCombo);
    m_lastSavedBrowser = m_configManager->get(QStringLiteral("General"), QStringLiteral("cookies_from_browser"), tr("None")).toString();
    if (m_lastSavedBrowser == tr("None") || m_lastSavedBrowser == QStringLiteral("None")) {
        m_lastSavedBrowser = m_configManager->get(QStringLiteral("General"), QStringLiteral("gallery_cookies_from_browser"), tr("None")).toString();
    }
    m_cookiesBrowserCombo->setCurrentText(m_lastSavedBrowser);
}

void AuthenticationPage::onCookiesBrowserChanged(const QString &text) {
    if (text == m_lastSavedBrowser) return;
    if (text.compare(QStringLiteral("None"), Qt::CaseInsensitive) == 0 || text.compare(tr("None"), Qt::CaseInsensitive) == 0) {
        m_lastSavedBrowser = text;
        m_configManager->set(QStringLiteral("General"), QStringLiteral("cookies_from_browser"), text);
        m_configManager->set(QStringLiteral("General"), QStringLiteral("gallery_cookies_from_browser"), text);
        return;
    }
    if (m_cookieCheckProcess->state() != QProcess::NotRunning) {
        m_cookieCheckProcess->setProperty("timedOut", true); // Re-use timedOut property to suppress popups on manual cancellation
        ProcessUtils::terminateProcessTree(m_cookieCheckProcess);
        m_cookieCheckProcess->waitForFinished(2000);
    }
    m_cookieCheckTimeoutTimer->stop();
    setCursor(Qt::WaitCursor);
    m_cookiesBrowserCombo->setEnabled(false);

    // Clear the timeout flag so previous timeouts don't suppress the next valid finish
    m_cookieCheckProcess->setProperty("timedOut", false);
    m_cookieCheckProcess->setProperty("cookie_check_output", QByteArray());

    QStringList args;
    args << QStringLiteral("--cookies-from-browser") << text.toLower() << QStringLiteral("--simulate") << QStringLiteral("--verbose") << QStringLiteral("https://www.youtube.com/watch?v=7x52ID-2H0E");

    ProcessUtils::FoundBinary denoBinary = ProcessUtils::findBinary(QStringLiteral("deno"), m_configManager);
    if (denoBinary.source != QStringLiteral("Not Found")) {
        args << QStringLiteral("--js-runtimes") << QStringLiteral("deno:%1").arg(denoBinary.path);
    }

    ProcessUtils::setProcessEnvironment(*m_cookieCheckProcess);
    m_cookieCheckProcess->start(ProcessUtils::findBinary(QStringLiteral("yt-dlp"), m_configManager).path, args);
}

void AuthenticationPage::onCookieCheckProcessStarted() { m_cookieCheckTimeoutTimer->start(30000); }
void AuthenticationPage::onCookieCheckProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    m_cookieCheckTimeoutTimer->stop();

    if (m_cookieCheckProcess->property("timedOut").toBool()) {
        return;
    }
    Q_UNUSED(exitCode);
    Q_UNUSED(exitStatus);

    unsetCursor();
    m_cookiesBrowserCombo->setEnabled(true);
    QString selectedBrowser = m_cookiesBrowserCombo->currentText();

    const QByteArray output = m_cookieCheckProcess->property("cookie_check_output").toByteArray();
    const QString diagnostic = QString::fromUtf8(output);
    const bool cookiesWereExtracted =
        YtDlpDiagnostics::browserCookiesWereExtracted(diagnostic, selectedBrowser);

    // This probe checks access to the browser cookie store. yt-dlp can extract
    // cookies successfully and then fail the sample site's unrelated media or
    // JavaScript challenge, so the process exit code alone is not sufficient.
    if (!cookiesWereExtracted) {
        const QString stderrOutput = QString::fromUtf8(output);
        QString errorMessage = (stderrOutput.contains(QStringLiteral("Unable to get cookie info"), Qt::CaseInsensitive) || stderrOutput.contains(QStringLiteral("database is locked"), Qt::CaseInsensitive))
            ? tr("Failed to access cookies for %1. The browser may be running, which can lock the cookie database. Please close %1 and try again.").arg(selectedBrowser)
            : tr("yt-dlp could not confirm cookie access for %1. Close the browser and try again. If it still fails, check the application log for details.").arg(selectedBrowser);
        QMessageBox::warning(this, tr("Cookie Access Failed"), errorMessage);
        loadSettings(); // Reset to last saved implicitly
    } else {
        m_lastSavedBrowser = selectedBrowser;
        m_configManager->set(QStringLiteral("General"), QStringLiteral("cookies_from_browser"), selectedBrowser);
        m_configManager->set(QStringLiteral("General"), QStringLiteral("gallery_cookies_from_browser"), selectedBrowser);

        const bool pipInstalledYtDlp = YtDlpDiagnostics::usesPipDistribution(diagnostic);
        const bool skippedEjsComponents = YtDlpDiagnostics::ejsComponentsWereSkipped(diagnostic);
        const bool challengeFailed = YtDlpDiagnostics::challengeSolvingFailed(diagnostic);
        if (skippedEjsComponents && challengeFailed) {
            const QString solverAdvice = pipInstalledYtDlp
                ? tr("This pip-based yt-dlp could not use its YouTube JavaScript challenge solver. In External Tools, choose Update for yt-dlp to install or refresh its default dependencies.")
                : tr("This yt-dlp installation could not use its YouTube JavaScript challenge solver. In External Tools, update or reinstall yt-dlp; some package builds do not include the solver.");
            QMessageBox::information(
                this,
                tr("Cookies Work; yt-dlp Needs Setup"),
                tr("Cookies from %1 were read successfully. %2 Then retry downloads.")
                    .arg(selectedBrowser, solverAdvice));
        }
    }
}
void AuthenticationPage::onCookieCheckProcessErrorOccurred(QProcess::ProcessError error) {
    m_cookieCheckTimeoutTimer->stop();

    if (m_cookieCheckProcess->property("timedOut").toBool()) {
        return;
    }

    // FailedToStart means it never started; we must handle it to unlock the UI.
    if (error != QProcess::FailedToStart && m_cookieCheckProcess->state() == QProcess::NotRunning) {
        return;
    }

    unsetCursor(); m_cookiesBrowserCombo->setEnabled(true);
    QMessageBox::critical(this, tr("Process Error"), error == QProcess::FailedToStart ? tr("Failed to start yt-dlp. Please ensure it is installed and configured in Advanced Settings.") : tr("An unknown error occurred: %1").arg(m_cookieCheckProcess->errorString()));
    loadSettings();
}
void AuthenticationPage::onCookieCheckProcessReadyReadStandardOutput() {
    const QByteArray data = m_cookieCheckProcess->readAllStandardOutput();
    m_cookieCheckProcess->setProperty("cookie_check_output",
        m_cookieCheckProcess->property("cookie_check_output").toByteArray() + data);
    qDebug().noquote() << "yt-dlp stdout:" << data;
}
void AuthenticationPage::onCookieCheckProcessReadyReadStandardError() { 
    QByteArray data = m_cookieCheckProcess->readAllStandardError();
    m_cookieCheckProcess->setProperty("cookie_check_output",
        m_cookieCheckProcess->property("cookie_check_output").toByteArray() + data);
    qWarning().noquote() << "yt-dlp stderr:" << data; 
}
void AuthenticationPage::onCookieCheckTimeout() {
    m_cookieCheckProcess->setProperty("timedOut", true);
    ProcessUtils::terminateProcessTree(m_cookieCheckProcess);
    unsetCursor();
    m_cookiesBrowserCombo->setEnabled(true);
    QMessageBox::warning(this, tr("Timed Out"), tr("The cookie check took too long to respond."));
    loadSettings();
}
void AuthenticationPage::handleConfigSettingChanged(const QString &section, const QString &key, const QVariant &value) {
    if (section == QStringLiteral("General") && (key == QStringLiteral("cookies_from_browser") || key == QStringLiteral("gallery_cookies_from_browser"))) {
        m_lastSavedBrowser = value.toString();
        if (m_cookiesBrowserCombo->currentText() != m_lastSavedBrowser) {
            QSignalBlocker b(m_cookiesBrowserCombo);
            m_cookiesBrowserCombo->setCurrentText(m_lastSavedBrowser);
        }
    }
}

#include "MissingBinariesDialog.h"

#include "advanced_settings/BinariesPage.h"
#include "core/ConfigManager.h"
#include "core/ProcessUtils.h"

#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPalette>
#include <QPushButton>
#include <QSet>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>

namespace {
bool isResolved(const ProcessUtils::FoundBinary &foundBinary)
{
    return foundBinary.source != QStringLiteral("Not Found") &&
        foundBinary.source != QStringLiteral("Invalid Custom");
}

QString wrappedPath(const QString &path)
{
    QString displayPath = QFileInfo(path).absoluteFilePath().toHtmlEscaped();
    displayPath.replace(QStringLiteral("\\"), QStringLiteral("\\\u200B"));
    displayPath.replace(QStringLiteral("/"), QStringLiteral("/\u200B"));
    return displayPath;
}
}

MissingBinariesDialog::MissingBinariesDialog(const QStringList &binaryNames,
                                             ConfigManager *configManager,
                                             BinariesPage *binariesPage,
                                             const QHash<QString, QString> &updateDetails,
                                             QWidget *parent)
    : QDialog(parent),
      m_binaryNames(normalizedBinaryList(binaryNames)),
      m_configManager(configManager),
      m_binariesPage(binariesPage),
      m_updateDetails(updateDetails),
      m_summaryLabel(nullptr),
      m_updateAllButton(nullptr),
      m_laterButton(nullptr)
{
    setWindowTitle(tr("Set Up Required Tools"));
    setMinimumWidth(860);
    setModal(true);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    setStyleSheet(QStringLiteral(
        "QDialog { background: palette(window); }"
        "QFrame#toolsCard { background: palette(alternate-base); border: 1px solid palette(mid); border-radius: 10px; }"
        "QLabel#setupTitle { color: palette(text); font-size: 20px; font-weight: 600; }"
        "QLabel#setupIntro { color: palette(text); font-size: 13px; padding-top: 0; }"
        "QLabel#sectionLabel { color: palette(text); font-size: 13px; font-weight: bold; }"
        "QLabel#setupSummary { color: palette(text); font-size: 12px; padding-top: 2px; }"
        "QLabel#columnHeader { color: palette(text); font-size: 11px; font-weight: bold; }"
        "QLabel#toolName { color: palette(text); font-size: 15px; font-weight: 600; }"
        "QLabel#statusLabel { color: palette(text); font-size: 12px; }"
        "QPushButton#primaryActionButton { background: palette(highlight); color: palette(highlighted-text); "
        "border: 2px solid palette(highlight); border-radius: 6px; padding: 7px 13px; font-weight: 600; }"
        "QPushButton#primaryActionButton:hover { border-color: palette(text); }"
        "QPushButton#primaryActionButton:pressed { background: palette(mid); border-color: palette(text); }"
        "QPushButton#primaryActionButton:disabled { background: palette(button); color: palette(placeholder-text); }"
        "QPushButton#secondaryActionButton { background: palette(button); color: palette(button-text); border: 1px solid palette(text); "
        "border-radius: 6px; padding: 8px 14px; }"
        "QPushButton#secondaryActionButton:hover { background: palette(alternate-base); border-color: palette(highlight); }"
        "QPushButton#secondaryActionButton:pressed { background: palette(mid); }"
        "QPushButton#secondaryActionButton:disabled { color: palette(placeholder-text); border-color: palette(mid); }"
        "QFrame#footerLine { color: palette(mid); }"));

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(28, 22, 28, 20);
    mainLayout->setSpacing(12);
    auto *titleLabel = new QLabel(tr("Download tools"), this);
    titleLabel->setObjectName(QStringLiteral("setupTitle"));
    mainLayout->addWidget(titleLabel);
    auto *introLabel = new QLabel(
        tr("Install missing tools or update existing ones."),
        this);
    introLabel->setObjectName(QStringLiteral("setupIntro"));
    introLabel->setWordWrap(true);
    introLabel->setMinimumWidth(0);
    introLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    mainLayout->addWidget(introLabel);

    auto *toolsSection = new QWidget(this);
    auto *sectionLayout = new QVBoxLayout(toolsSection);
    sectionLayout->setContentsMargins(0, 0, 0, 0);
    sectionLayout->setSpacing(6);
    auto *sectionLabel = new QLabel(tr("Tools"), toolsSection);
    sectionLabel->setObjectName(QStringLiteral("sectionLabel"));
    sectionLayout->addWidget(sectionLabel);

    auto *toolsGroup = new QFrame(toolsSection);
    toolsGroup->setObjectName(QStringLiteral("toolsCard"));
    toolsGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *grid = new QGridLayout(toolsGroup);
    grid->setContentsMargins(18, 16, 18, 18);
    grid->setHorizontalSpacing(20);
    grid->setVerticalSpacing(8);
    grid->setColumnMinimumWidth(0, 100);
    grid->setColumnMinimumWidth(2, 310);
    grid->setColumnStretch(1, 1);

    auto *toolHeader = new QLabel(tr("Tool"), toolsGroup);
    auto *statusHeader = new QLabel(tr("Status"), toolsGroup);
    auto *actionHeader = new QLabel(tr("Action"), toolsGroup);
    toolHeader->setObjectName(QStringLiteral("columnHeader"));
    statusHeader->setObjectName(QStringLiteral("columnHeader"));
    actionHeader->setObjectName(QStringLiteral("columnHeader"));
    grid->addWidget(toolHeader, 0, 0);
    grid->addWidget(statusHeader, 0, 1);
    grid->addWidget(actionHeader, 0, 2);

    int row = 1;
    for (const QString &binaryName : m_binaryNames) {
        auto *nameLabel = new QLabel(binaryName, toolsGroup);
        nameLabel->setObjectName(QStringLiteral("toolName"));
        nameLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        auto *statusLabel = new QLabel(tr("Checking..."), toolsGroup);
        statusLabel->setWordWrap(true);
        statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        statusLabel->setMinimumWidth(0);
        statusLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
        statusLabel->setTextFormat(Qt::RichText);
        statusLabel->setObjectName(QStringLiteral("statusLabel"));

        auto *actionButton = new QPushButton(toolsGroup);
        actionButton->setObjectName(QStringLiteral("primaryActionButton"));
        actionButton->setMinimumWidth(178);
        actionButton->setMinimumHeight(38);
        actionButton->setEnabled(m_binariesPage != nullptr);
        auto *browseButton = new QPushButton(tr("Browse..."), toolsGroup);
        browseButton->setObjectName(QStringLiteral("secondaryActionButton"));
        browseButton->setMinimumWidth(96);
        browseButton->setMinimumHeight(38);
        browseButton->setToolTip(tr("Select an existing %1 executable from disk.").arg(binaryName));
        browseButton->setEnabled(m_binariesPage != nullptr);

        auto *actionsLayout = new QHBoxLayout();
        actionsLayout->setContentsMargins(0, 0, 0, 0);
        actionsLayout->setSpacing(8);
        actionsLayout->setStretch(0, 1);
        actionsLayout->addWidget(actionButton);
        actionsLayout->addWidget(browseButton);
        auto *actionsWidget = new QWidget(toolsGroup);
        actionsWidget->setLayout(actionsLayout);

        grid->addWidget(nameLabel, row, 0);
        grid->addWidget(statusLabel, row, 1);
        grid->addWidget(actionsWidget, row, 2);
        m_rows.insert(binaryName, {statusLabel, actionButton, browseButton});

        connect(actionButton, &QPushButton::clicked, this, [this, binaryName]() {
            if (!m_binariesPage) {
                return;
            }
            const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binaryName, m_configManager);
            if (!isResolved(foundBinary)) {
                m_binariesPage->installRecommendedBinary(binaryName);
            } else {
                m_binariesPage->updateBinaryFor(binaryName,
                    !m_binariesPage->canUpdateBinaryAutomatically(binaryName));
            }
            refreshStatuses();
        });
        connect(browseButton, &QPushButton::clicked, this, [this, binaryName]() {
            if (m_binariesPage) {
                m_binariesPage->browseBinaryFor(binaryName);
                refreshStatuses();
            }
        });
        ++row;
    }
    sectionLayout->addWidget(toolsGroup);
    mainLayout->addWidget(toolsSection);

    auto *separator = new QFrame(this);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Plain);
    separator->setObjectName(QStringLiteral("footerLine"));
    mainLayout->addWidget(separator);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("setupSummary"));
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setMinimumWidth(0);
    m_summaryLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    mainLayout->addWidget(m_summaryLabel);

    auto *buttonsLayout = new QHBoxLayout();
    buttonsLayout->setSpacing(10);
    m_laterButton = new QPushButton(tr("Later"), this);
    m_laterButton->setObjectName(QStringLiteral("secondaryActionButton"));
    m_updateAllButton = new QPushButton(tr("Update All"), this);
    m_updateAllButton->setObjectName(QStringLiteral("primaryActionButton"));
    m_laterButton->setToolTip(tr("Close setup for now."));
    m_updateAllButton->setToolTip(tr("Install missing tools and update detected tools that can be updated automatically."));
    m_laterButton->setMinimumWidth(86);
    m_laterButton->setMinimumHeight(38);
    m_updateAllButton->setMinimumHeight(38);
    buttonsLayout->addWidget(m_laterButton);
    buttonsLayout->addStretch();
    buttonsLayout->addWidget(m_updateAllButton);
    mainLayout->addLayout(buttonsLayout);

    connect(m_laterButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_updateAllButton, &QPushButton::clicked, this, [this]() {
        if (allBinariesResolved()) {
            accept();
            return;
        }
        runUpdateAll();
    });

    if (m_binariesPage) {
        connect(m_binariesPage, &BinariesPage::binaryProcessStarted,
                this, &MissingBinariesDialog::handleBinaryProcessStarted);
        connect(m_binariesPage, &BinariesPage::binaryProcessFinished,
                this, &MissingBinariesDialog::handleBinaryProcessFinished);
    }

    refreshStatuses();
    adjustSize();
    resize(sizeHint());
}

bool MissingBinariesDialog::allBinariesResolved() const
{
    for (const QString &binaryName : m_binaryNames) {
        if (needsAttention(binaryName)) {
            return false;
        }
    }
    return true;
}

void MissingBinariesDialog::refreshStatuses()
{
    // Keep the shared resolution cache warm. Clearing it here makes every
    // status refresh synchronously run each binary's --version command on the
    // GUI thread (up to five seconds per binary).
    int missingCount = 0;
    int updateCount = 0;
    int manualUpdateCount = 0;
    const QString readyColor = palette().color(QPalette::Link).name();
    const QString attentionColor = palette().color(QPalette::Highlight).name();

    for (const QString &binaryName : m_binaryNames) {
        const BinaryRow row = m_rows.value(binaryName);
        if (!row.statusLabel) {
            continue;
        }

        const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binaryName, m_configManager);
        const bool resolved = isResolved(foundBinary);
        const bool updateAvailable = resolved && m_configManager->get(
            QStringLiteral("Binaries"), QStringLiteral("%1_update_available").arg(binaryName), false).toBool();

        if (m_runningBinaries.contains(binaryName)) {
            row.statusLabel->setText(tr("<b><span style='color:%1'>Updating…</span></b><br>"
                                        "The operation is running in the output window.").arg(attentionColor));
            if (row.actionButton) row.actionButton->setEnabled(false);
        } else if (m_failedBinaries.contains(binaryName)) {
            row.statusLabel->setText(tr("<b><span style='color:%1'>Operation failed</span></b><br>"
                                        "See the output window for details.").arg(attentionColor));
            if (row.actionButton) row.actionButton->setEnabled(true);
        } else if (!resolved) {
            ++missingCount;
            const bool invalidPath = foundBinary.source == QStringLiteral("Invalid Custom");
            row.statusLabel->setText(invalidPath
                ? tr("<b><span style='color:%1'>Invalid manual path</span></b><br>%2")
                    .arg(attentionColor, wrappedPath(foundBinary.path))
                : tr("<b><span style='color:%1'>Missing</span></b> — a new app-managed copy will be installed.")
                    .arg(attentionColor));
            if (row.actionButton) {
                const QString action = m_binariesPage
                    ? tr("Install: %1").arg(m_binariesPage->recommendedInstallLabel(binaryName))
                    : tr("Install unavailable");
                row.actionButton->setText(action);
                row.actionButton->setToolTip(tr("Install a new copy of %1 using the displayed method.").arg(binaryName));
                row.actionButton->setVisible(true);
            }
        } else if (updateAvailable) {
            ++updateCount;
            const bool canUpdate = m_binariesPage && m_binariesPage->canUpdateBinaryAutomatically(binaryName);
            if (!canUpdate) {
                ++manualUpdateCount;
            }
            const QString latestVersion = m_configManager->get(
                QStringLiteral("Binaries"), QStringLiteral("%1_latest_version").arg(binaryName)).toString();
            const QString updateText = latestVersion.isEmpty()
                ? tr("Update available")
                : tr("Update available (%1)").arg(latestVersion.toHtmlEscaped());
            row.statusLabel->setText(tr("<b><span style='color:%1'>%2</span></b><br>"
                                        "<b>Existing binary:</b> %3<br>%4")
                .arg(attentionColor, updateText, foundBinary.source.toHtmlEscaped(),
                     wrappedPath(foundBinary.path)));
            if (row.actionButton) {
                row.actionButton->setText(canUpdate ? tr("Update") : tr("Manual update..."));
                row.actionButton->setToolTip(canUpdate
                    ? tr("Update the detected %1 in its existing location.").arg(binaryName)
                    : tr("Show manual update options for the detected %1.").arg(binaryName));
                row.actionButton->setVisible(true);
            }
        } else {
            const QString readyText = m_recentlyUpdatedBinaries.contains(binaryName)
                ? tr("Updated successfully")
                : tr("Ready");
            row.statusLabel->setText(tr("<b><span style='color:%1'>%2</span></b><br>"
                                        "<b>Existing binary:</b> %3<br>%4")
                .arg(readyColor, readyText.toHtmlEscaped(), foundBinary.source.toHtmlEscaped(),
                     wrappedPath(foundBinary.path)));
            if (row.actionButton) {
                row.actionButton->setVisible(false);
            }
        }

        if (row.browseButton) {
            row.browseButton->setVisible(m_binariesPage != nullptr);
        }
        if (m_binariesPage) {
            m_binariesPage->refreshBinaryStatus(binaryName);
        }
    }

    const bool complete = allBinariesResolved();
    if (m_updateAllButton) {
        m_updateAllButton->setText(complete ? tr("Done") : tr("Update All"));
        m_updateAllButton->setEnabled((m_binariesPage != nullptr || complete) &&
                                      !m_updateAllRunning && m_runningBinaries.isEmpty());
    }
    if (m_summaryLabel) {
        if (complete) {
            m_summaryLabel->setText(tr("All tools are ready."));
        } else {
            QStringList summaryParts;
            if (missingCount > 0) {
                summaryParts << (missingCount == 1
                    ? tr("1 tool missing")
                    : tr("%1 tools missing").arg(missingCount));
            }
            if (updateCount > 0) {
                summaryParts << (updateCount == 1
                    ? tr("1 update available")
                    : tr("%1 updates available").arg(updateCount));
            }
            QString summary = summaryParts.join(tr(", ")) + QLatin1Char('.');
            if (manualUpdateCount > 0) {
                summary += QLatin1Char(' ');
                summary += manualUpdateCount == 1
                    ? tr("1 requires manual action.")
                    : tr("%1 require manual action.").arg(manualUpdateCount);
            }
            m_summaryLabel->setText(summary);
        }
    }
}

void MissingBinariesDialog::runUpdateAll()
{
    if (!m_binariesPage || !m_runningBinaries.isEmpty()) {
        return;
    }

    QStringList operations;
    for (const QString &binaryName : m_binaryNames) {
        const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binaryName, m_configManager);
        if (!isResolved(foundBinary)) {
            operations << binaryName;
        } else if (m_configManager->get(QStringLiteral("Binaries"),
                   QStringLiteral("%1_update_available").arg(binaryName), false).toBool() &&
                   m_binariesPage->canUpdateBinaryAutomatically(binaryName)) {
            operations << binaryName;
        }
    }

    if (operations.contains(QStringLiteral("ffmpeg"))) {
        operations.removeAll(QStringLiteral("ffprobe"));
    }
    if (operations.isEmpty()) {
        if (m_summaryLabel) {
            m_summaryLabel->setText(tr("The remaining updates need a manual choice. Use the action beside each tool."));
        }
        return;
    }

    m_pendingUpdateAll = operations;
    m_updateAllRunning = true;
    m_updateAllButton->setEnabled(false);
    startNextUpdateAllOperation();
    refreshStatuses();
}

void MissingBinariesDialog::startNextUpdateAllOperation()
{
    if (m_pendingUpdateAll.isEmpty()) {
        m_updateAllRunning = false;
        if (m_updateAllButton) m_updateAllButton->setEnabled(true);
        refreshStatuses();
        return;
    }

    const QString binaryName = m_pendingUpdateAll.takeFirst();
    const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binaryName, m_configManager);
    if (isResolved(foundBinary)) {
        m_binariesPage->updateBinaryFor(binaryName, false);
    } else {
        m_binariesPage->installRecommendedBinary(binaryName);
    }
    if (!m_runningBinaries.contains(binaryName)) {
        QTimer::singleShot(0, this, [this, binaryName]() {
            handleBinaryProcessFinished(binaryName, false);
        });
    }
}

void MissingBinariesDialog::handleBinaryProcessStarted(const QString &binaryName)
{
    m_runningBinaries.insert(binaryName);
    m_failedBinaries.remove(binaryName);
    refreshStatuses();
}

void MissingBinariesDialog::handleBinaryProcessFinished(const QString &binaryName, bool succeeded)
{
    m_runningBinaries.remove(binaryName);
    if (succeeded) {
        m_failedBinaries.remove(binaryName);
        m_recentlyUpdatedBinaries.insert(binaryName);
    } else {
        m_failedBinaries.insert(binaryName);
    }
    refreshStatuses();
    if (m_updateAllRunning) {
        startNextUpdateAllOperation();
    }
}

bool MissingBinariesDialog::needsAttention(const QString &binaryName) const
{
    const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binaryName, m_configManager);
    return !isResolved(foundBinary) || m_configManager->get(
        QStringLiteral("Binaries"), QStringLiteral("%1_update_available").arg(binaryName), false).toBool();
}

QStringList MissingBinariesDialog::unresolvedBinaries() const
{
    QStringList unresolved;
    for (const QString &binaryName : m_binaryNames) {
        const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binaryName, m_configManager);
        if (!isResolved(foundBinary)) {
            unresolved << binaryName;
        }
    }
    return unresolved;
}

QStringList MissingBinariesDialog::normalizedBinaryList(const QStringList &binaryNames)
{
    QStringList normalized;
    QSet<QString> seen;
    for (const QString &binaryName : binaryNames) {
        const QString trimmed = binaryName.trimmed();
        if (!trimmed.isEmpty() && !seen.contains(trimmed)) {
            normalized << trimmed;
            seen.insert(trimmed);
        }
    }
    return normalized;
}

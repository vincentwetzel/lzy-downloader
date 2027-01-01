#include "BinariesPage.h"

#include "core/ConfigManager.h"
#include "core/ProcessUtils.h"
#include "core/SmartBinaryResolver.h"
#include "core/BaseBinaryUpdater.h"

#include <QComboBox>
#include <QDesktopServices>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLayout>
#include <QLabel>
#include <QMargins>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>
#include <QTextEdit>
#include <QCheckBox>
#include <QTimer>
#include <QTextCursor>
#include <QTextOption>
#include <QPointer>
#include <QEvent>
#include <QFile>
#include <QSettings>
#include <QScrollBar>
#include <QRegularExpression>
#include <QScreen>
#include <QSysInfo>
#include <QUuid>

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace {
QString getWindowsAppsDir() {
    const QString localAppData = QProcessEnvironment::systemEnvironment().value(QStringLiteral("LOCALAPPDATA"));
    if (localAppData.isEmpty()) {
        return QString();
    }
    return QDir(localAppData).filePath(QStringLiteral("Microsoft/WindowsApps"));
}

QString powerShellSingleQuoted(const QString &path)
{
    QString escapedPath = QDir::toNativeSeparators(path);
    escapedPath.replace(QLatin1Char('\''), QStringLiteral("''"));
    return escapedPath;
}

QString powerShellEncodedCommand(const QString &script)
{
    QByteArray utf16Bytes;
    utf16Bytes.resize(script.length() * static_cast<int>(sizeof(char16_t)));
    std::memcpy(utf16Bytes.data(), script.utf16(), static_cast<std::size_t>(utf16Bytes.size()));
    return QString::fromLatin1(utf16Bytes.toBase64());
}

QString pythonForPipScript(const QString &scriptPath)
{
#ifdef Q_OS_WIN
    QDir scriptsDirectory = QFileInfo(scriptPath).dir();
    if (scriptsDirectory.dirName().compare(QStringLiteral("Scripts"), Qt::CaseInsensitive) == 0 &&
        scriptsDirectory.cdUp()) {
        for (const QString &name : {QStringLiteral("python.exe"), QStringLiteral("python3.exe")}) {
            const QString candidate = scriptsDirectory.filePath(name);
            if (QFileInfo::exists(candidate)) {
                return candidate;
            }
        }
    }
#else
    QFile script(scriptPath);
    if (script.open(QIODevice::ReadOnly)) {
        const QByteArray firstLine = script.readLine(512).trimmed();
        if (firstLine.startsWith("#!")) {
            const QStringList command = QString::fromUtf8(firstLine.mid(2)).simplified()
                                            .split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (!command.isEmpty()) {
                if (QFileInfo::exists(command.first())) {
                    return command.first();
                }
                if (QFileInfo(command.first()).fileName() == QStringLiteral("env")) {
                    for (qsizetype i = 1; i < command.size(); ++i) {
                        if (!command[i].startsWith(QLatin1Char('-'))) {
                            const QString candidate = QStandardPaths::findExecutable(command[i]);
                            if (!candidate.isEmpty()) {
                                return candidate;
                            }
                            break;
                        }
                    }
                }
            }
        }
    }
#endif
    return QString();
}
}

BinariesPage::BinariesPage(ConfigManager *configManager, QWidget *parent)
    : QWidget(parent), m_configManager(configManager) {
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    QScrollArea *scrollArea = new QScrollArea(this);
    // Keep the document at its natural height. With widgetResizable enabled,
    // QScrollArea expands the document to the viewport and the unused portion
    // becomes scrollable blank space when the list is scrolled to the bottom.
    scrollArea->setWidgetResizable(false);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scrollArea->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // The group box is the document. An intermediate QWidget/QVBoxLayout
    // feeds the group's expanded geometry back into the layout size hint,
    // which creates a false scroll range below the last binary row.
    QGroupBox *group = new QGroupBox(tr("External Binaries"), scrollArea);
    group->setToolTip(tr("Review detected tool locations, choose manual executable paths, install missing tools, or update installed tools."));
    group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    group->installEventFilter(this);

    QVBoxLayout *groupLayout = new QVBoxLayout(group);
    groupLayout->setSpacing(6);
    groupLayout->setContentsMargins(12, 0, 12, 10);

    QLabel *introLabel = new QLabel(
        tr("<b>REQUIRED:</b> yt-dlp, ffmpeg, ffprobe, deno<br>"
           "<b>OPTIONAL:</b> gallery-dl, aria2c<br><br>"
           "<b>Browse</b> sets a manual path override. <b>Clear Path</b> reverts to auto-detection.<br>"
           "<b>Install</b> offers a recommended private-copy installer when available, plus package-manager and official website options.<br><br>"
           "<span style='color: #d97706;'><b>Note:</b> If a package-manager install does not appear after Refresh, "
           "restart LzyDownloader or use Browse to select the installed executable.</span>"),
        group
    );

    introLabel->setWordWrap(true);
    introLabel->setTextFormat(Qt::RichText);
    introLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    introLabel->setMinimumWidth(0);
    introLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    introLabel->setToolTip(tr("Explains which external tools are required, which are optional, and how Browse, Clear Path, Install, and Refresh affect detection."));

    groupLayout->addWidget(introLabel);

    QGroupBox *managementGroup = new QGroupBox(tr("Automatic management"), group);
    managementGroup->setToolTip(tr("Choose whether LzyDownloader prefers its own tool copies and how often it may install updates."));
    QFormLayout *managementLayout = new QFormLayout(managementGroup);
    QLabel *preferenceLabel = new QLabel(tr("Tool preference:"), managementGroup);
    preferenceLabel->setToolTip(tr("Controls whether app-managed tools are preferred over discovered system tools."));
    QComboBox *preferenceCombo = new QComboBox(managementGroup);
    preferenceCombo->addItem(tr("Use system tools when available"), false);
    preferenceCombo->addItem(tr("Prefer LzyDownloader-managed tools"), true);
    preferenceCombo->setToolTip(tr("System tools remain supported. App-managed tools are stored in LzyDownloader's private bin folder."));
    preferenceCombo->setCurrentIndex(m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("prefer_app_managed"), false).toBool() ? 1 : 0);
    managementLayout->addRow(preferenceLabel, preferenceCombo);

    QLabel *frequencyLabel = new QLabel(tr("Automatic updates:"), managementGroup);
    frequencyLabel->setToolTip(tr("Controls how often app-managed tools may be updated after their startup version check."));
    QComboBox *frequencyCombo = new QComboBox(managementGroup);
    frequencyCombo->addItem(tr("Every launch"), QStringLiteral("launch"));
    frequencyCombo->addItem(tr("Once per day (recommended)"), QStringLiteral("daily"));
    frequencyCombo->addItem(tr("Once per week"), QStringLiteral("weekly"));
    frequencyCombo->setToolTip(tr("yt-dlp and gallery-dl are checked every launch. This setting limits automatic replacement of app-managed tools."));
    const QString savedFrequency = m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("automatic_update_frequency"), QStringLiteral("daily")).toString();
    frequencyCombo->setCurrentIndex(qMax(0, frequencyCombo->findData(savedFrequency)));
    managementLayout->addRow(frequencyLabel, frequencyCombo);
    connect(preferenceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, preferenceCombo](int) {
        m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("prefer_app_managed"), preferenceCombo->currentData().toBool());
        m_configManager->save();
        ProcessUtils::clearCache();
        for (const QString &binaryName : m_configKeys.keys()) {
            refreshBinaryStatus(binaryName);
        }
    });
    connect(frequencyCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, frequencyCombo](int) {
        m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("automatic_update_frequency"), frequencyCombo->currentData().toString());
        m_configManager->save();
    });
    groupLayout->addWidget(managementGroup);

    QPushButton *refreshButton = new QPushButton(tr("Refresh All Statuses"), group);
    refreshButton->setObjectName(QStringLiteral("refreshAllStatusesButton"));
    refreshButton->setToolTip(tr("Re-scan configured paths and auto-detected binaries.\nIf a newly installed package manager tool is still missing, restart the app to refresh the system PATH."));
    refreshButton->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);

    connect(refreshButton, &QPushButton::clicked, this, [this, refreshButton]() {
        refreshButton->setEnabled(false);
        m_binaryWarnings.clear();

        for (auto it = m_statusLabels.constBegin(); it != m_statusLabels.constEnd(); ++it) {
            it.value()->setText(tr("<b>Status:</b> Refreshing..."));
        }

        for (auto it = m_installButtons.constBegin(); it != m_installButtons.constEnd(); ++it) {
            it.value()->setEnabled(false);
        }

        for (auto it = m_updateButtons.constBegin(); it != m_updateButtons.constEnd(); ++it) {
            it.value()->setEnabled(false);
        }

        for (const QString &binaryName : m_configKeys.keys()) {
            if (QPushButton *clearBtn = this->findChild<QPushButton *>(QStringLiteral("%1_clearButton").arg(binaryName))) {
                clearBtn->setEnabled(false);
            }
        }

        qInfo() << "[BinariesPage] 'Refresh All Statuses' button clicked! Clearing warnings and ProcessUtils cache...";
        ProcessUtils::clearCache();

        constexpr int REFRESH_DELAY_MS = 150;
        QTimer::singleShot(REFRESH_DELAY_MS, this, [this, refreshButton]() {
            qInfo() << "[BinariesPage] Refresh delay completed. Re-loading settings...";
            for (const QString &binaryName : m_configKeys.keys()) {
                refreshBinaryStatus(binaryName);
            }
            refreshButton->setEnabled(true);
        });
    });

    groupLayout->addWidget(refreshButton, 0, Qt::AlignRight);

    setupRow(groupLayout, QStringLiteral("yt-dlp"), QStringLiteral("yt-dlp"), QStringLiteral("yt-dlp_path"), QStringLiteral("https://github.com/yt-dlp/yt-dlp-nightly-builds/releases/latest"), false);
    setupRow(groupLayout, QStringLiteral("ffmpeg"), QStringLiteral("ffmpeg"), QStringLiteral("ffmpeg_path"), QStringLiteral("https://ffmpeg.org/download.html"), false);
    setupRow(groupLayout, QStringLiteral("ffprobe"), QStringLiteral("ffprobe"), QStringLiteral("ffprobe_path"), QStringLiteral("https://ffmpeg.org/download.html"), false);
    setupRow(groupLayout, QStringLiteral("deno"), QStringLiteral("deno"), QStringLiteral("deno_path"), QStringLiteral("https://deno.com/"), false);
    setupRow(groupLayout, QStringLiteral("gallery-dl"), QStringLiteral("gallery-dl"), QStringLiteral("gallery-dl_path"), QStringLiteral("https://github.com/mikf/gallery-dl"), true);
    setupRow(groupLayout, QStringLiteral("aria2c"), QStringLiteral("aria2c"), QStringLiteral("aria2c_path"), QStringLiteral("https://github.com/aria2/aria2/releases"), true);

    scrollArea->setWidget(group);
    scrollArea->viewport()->installEventFilter(this);
    mainLayout->addWidget(scrollArea);
    // The document must match the viewport width so wrapped paths and status
    // text retain the available width without enabling horizontal scrolling.
    scheduleScrollDocumentResize();
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    connect(m_configManager, &ConfigManager::settingChanged, this, &BinariesPage::handleConfigSettingChanged);
}

bool BinariesPage::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::Resize) {
        auto *viewport = qobject_cast<QWidget *>(watched);
        auto *scrollArea = viewport ? qobject_cast<QScrollArea *>(viewport->parentWidget()) : nullptr;
        if (scrollArea) {
            scheduleScrollDocumentResize();
        }
    }
    if (event->type() == QEvent::LayoutRequest) {
        scheduleScrollDocumentResize();
    }
    return QWidget::eventFilter(watched, event);
}

void BinariesPage::scheduleScrollDocumentResize() {
    if (m_scrollResizeQueued) {
        return;
    }

    m_scrollResizeQueued = true;
    QTimer::singleShot(0, this, [this]() {
        m_scrollResizeQueued = false;
        if (QScrollArea *scrollArea = findChild<QScrollArea *>()) {
            resizeScrollDocument(scrollArea);
        }
    });
}

void BinariesPage::resizeScrollDocument(QScrollArea *scrollArea) {
    if (!scrollArea || !scrollArea->widget() || scrollArea->viewport()->width() <= 0) {
        return;
    }

    QWidget *scrollWidget = scrollArea->widget();
    QLayout *layout = scrollWidget->layout();
    if (!layout) {
        return;
    }

    // Clear the previous height constraint before measuring the layout at the
    // new wrapped width.
    scrollWidget->setMinimumHeight(0);
    scrollWidget->setMaximumHeight(QWIDGETSIZE_MAX);
    scrollWidget->setFixedWidth(scrollArea->viewport()->width());
    layout->invalidate();
    layout->activate();

    // Do not use QGroupBox::sizeHint() here. After QScrollArea has laid out a
    // tall viewport, that hint can retain the expanded child-row geometry.
    // Measuring the layout for its actual available width gives the natural
    // wrapped height and cannot redistribute an old surplus between rows.
    const QMargins groupMargins = scrollWidget->contentsMargins();
    const int layoutWidth = qMax(0, scrollWidget->width()
        - groupMargins.left() - groupMargins.right());
    int layoutHeight = layout->totalHeightForWidth(layoutWidth);
    if (layoutHeight < 0) {
        layoutHeight = layout->totalSizeHint().height();
    }
    const int contentHeight = groupMargins.top() + layoutHeight + groupMargins.bottom();
    if (scrollWidget->height() != contentHeight) {
        qDebug() << "[BinariesPage] Resizing scroll document from"
                 << scrollWidget->height() << "to" << contentHeight
                 << "at viewport width" << scrollArea->viewport()->width();
        scrollWidget->setFixedHeight(contentHeight);
    }
}


void BinariesPage::setupRow(QVBoxLayout *layout,
                            const QString &binaryName,
                            const QString &labelText,
                            const QString &configKey,
                            const QString &manualUrl,
                            bool optional) {
    m_configKeys.insert(binaryName, configKey);
    m_manualUrls.insert(binaryName, manualUrl);
    m_displayNames.insert(binaryName, labelText);

    if (optional) {
        m_optionalBinaries.insert(binaryName);
    }

    QGroupBox *rowGroup = new QGroupBox(layout->parentWidget());
    rowGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    rowGroup->installEventFilter(this);

    const QString title = optional ? tr("%1 (Optional)").arg(labelText) : labelText;
    rowGroup->setTitle(title);

    QFont groupFont = rowGroup->font();
    groupFont.setBold(true);
    rowGroup->setFont(groupFont);

    QHBoxLayout *rowLayout = new QHBoxLayout(rowGroup);
    rowLayout->setSpacing(12);
    rowLayout->setContentsMargins(10, 6, 10, 6);
    rowLayout->setAlignment(Qt::AlignTop);

    QLabel *statusLabel = new QLabel(rowGroup);
    statusLabel->setWordWrap(true);
    statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusLabel->setToolTip(tr("Shows whether %1 was found automatically, found through a manual override, or is missing.").arg(labelText));
    statusLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    statusLabel->setMinimumWidth(0);
    statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);

    QLabel *versionLabel = new QLabel(tr("Version: Unknown"), rowGroup);
    versionLabel->setWordWrap(true);
    versionLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    versionLabel->setToolTip(tr("Detected version reported by %1. Shows Unknown until a version check succeeds.").arg(labelText));
    versionLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    versionLabel->setMinimumWidth(0);
    versionLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);

    QString description;
    if (binaryName == QStringLiteral("yt-dlp")) {
        description = tr("Downloads video and audio from online platforms.");
    } else if (binaryName == QStringLiteral("ffmpeg")) {
        description = tr("Merges and converts media formats.");
    } else if (binaryName == QStringLiteral("ffprobe")) {
        description = tr("Analyzes media files and metadata.");
    } else if (binaryName == QStringLiteral("deno")) {
        description = tr("Executes JavaScript for solving anti-bot challenges.");
    } else if (binaryName == QStringLiteral("gallery-dl")) {
        description = tr("Downloads image galleries.");
    } else if (binaryName == QStringLiteral("aria2c")) {
        description = tr("Accelerates downloads using multiple connections.");
    }

    QLabel *descLabel = new QLabel(QStringLiteral("<i>%1</i>").arg(description), rowGroup);
    descLabel->setToolTip(tr("What LzyDownloader uses %1 for.").arg(labelText));
    descLabel->setWordWrap(true);
    descLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    descLabel->setMinimumWidth(0);
    descLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);

    QVBoxLayout *leftCol = new QVBoxLayout();
    leftCol->setSpacing(2);
    leftCol->setContentsMargins(0, 0, 0, 0);
    leftCol->setAlignment(Qt::AlignTop);
    leftCol->addWidget(descLabel);
    leftCol->addWidget(statusLabel);
    leftCol->addWidget(versionLabel);

    QPushButton *browseButton = new QPushButton(tr("Browse..."), rowGroup);
    QPushButton *clearButton = new QPushButton(tr("Clear Path"), rowGroup);
    clearButton->setObjectName(QStringLiteral("%1_clearButton").arg(binaryName));

    QPushButton *installButton = new QPushButton(tr("Install..."), rowGroup);
    QPushButton *updateButton = new QPushButton(tr("Update"), rowGroup);

    browseButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    clearButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    installButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    updateButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    if (binaryName == QStringLiteral("yt-dlp")) {
        updateButton->setObjectName(QStringLiteral("updateYtDlpButton"));
        updateButton->setToolTip(tr("Check for and install yt-dlp updates."));
    } else if (binaryName == QStringLiteral("gallery-dl")) {
        updateButton->setObjectName(QStringLiteral("updateGalleryDlButton"));
        updateButton->setToolTip(tr("Check for and install gallery-dl updates."));
    } else {
        updateButton->setToolTip(tr("Update %1.").arg(labelText));
    }

    QFont childFont = browseButton->font();
    childFont.setBold(false);

    browseButton->setFont(childFont);
    clearButton->setFont(childFont);
    installButton->setFont(childFont);
    updateButton->setFont(childFont);
    statusLabel->setFont(childFont);
    versionLabel->setFont(childFont);
    descLabel->setFont(childFont);

    browseButton->setToolTip(tr("Choose a specific %1 executable from disk to set a manual override.").arg(labelText));
    clearButton->setToolTip(tr("Remove the saved manual path for %1 and return to automatic detection.").arg(labelText));
    installButton->setToolTip(tr("Open detected package-manager options or the official download page for %1.").arg(labelText));

    QHBoxLayout *buttonLayout = new QHBoxLayout();
    buttonLayout->setSpacing(8);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    buttonLayout->setAlignment(Qt::AlignTop | Qt::AlignRight);
    buttonLayout->addWidget(updateButton);
    buttonLayout->addWidget(installButton);
    buttonLayout->addWidget(browseButton);
    buttonLayout->addWidget(clearButton);

    QVBoxLayout *rightCol = new QVBoxLayout();
    rightCol->setSpacing(0);
    rightCol->setContentsMargins(0, 0, 0, 0);
    rightCol->setAlignment(Qt::AlignTop | Qt::AlignRight);
    rightCol->addLayout(buttonLayout);

    rowLayout->addLayout(leftCol, 1);
    rowLayout->addLayout(rightCol, 0);

    layout->addWidget(rowGroup);

    m_statusLabels.insert(binaryName, statusLabel);
    m_versionLabels.insert(binaryName, versionLabel);
    m_installButtons.insert(binaryName, installButton);
    m_updateButtons.insert(binaryName, updateButton);

    connect(browseButton, &QPushButton::clicked, this, [this, binaryName]() {
        browseBinaryFor(binaryName);
    });

    connect(clearButton, &QPushButton::clicked, this, [this, binaryName]() {
        saveBinaryOverride(binaryName, QString());
    });

    connect(installButton, &QPushButton::clicked, this, [this, binaryName]() {
        installBinaryFor(binaryName);
    });

    connect(updateButton, &QPushButton::clicked, this, [this, binaryName]() {
        updateBinaryFor(binaryName);
    });
}

void BinariesPage::updateBinaryFor(const QString &binaryName, bool askForConfirmation,
                                   bool closeWhenFinished)
{
    const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binaryName, m_configManager);
    const QString pathLower = foundBinary.path.toLower();
    const QString pipPythonPath = binaryName == QStringLiteral("yt-dlp")
        ? pythonForPipScript(foundBinary.path)
        : QString();

    if (isAppManagedPath(foundBinary.path) &&
        (binaryName == QStringLiteral("yt-dlp") || binaryName == QStringLiteral("gallery-dl") ||
         binaryName == QStringLiteral("deno"))) {
        if (askForConfirmation) {
            installBinaryFor(binaryName);
        } else {
            installRecommendedBinary(binaryName, closeWhenFinished);
        }
        return;
    }

    QString manager;
    QString updateProgram;
    QStringList updateArgs;

    if (pathLower.contains(QStringLiteral("scoop"))) {
        manager = QStringLiteral("Scoop");
        updateProgram = QStringLiteral("scoop");
        if (binaryName == QStringLiteral("yt-dlp")) updateArgs = {QStringLiteral("update"), QStringLiteral("yt-dlp-nightly")};
        else if (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) updateArgs = {QStringLiteral("update"), QStringLiteral("ffmpeg")};
        else updateArgs = {QStringLiteral("update"), binaryName};
    } else if (pathLower.contains(QStringLiteral("windowsapps")) || pathLower.contains(QStringLiteral("winget"))) {
        manager = QStringLiteral("WinGet");
        updateProgram = QStringLiteral("winget");
        if (binaryName == QStringLiteral("gallery-dl")) updateArgs = {QStringLiteral("upgrade"), QStringLiteral("--id"), QStringLiteral("mikf.gallery-dl"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")};
        else if (binaryName == QStringLiteral("yt-dlp")) updateArgs = {QStringLiteral("upgrade"), QStringLiteral("--id"), QStringLiteral("yt-dlp.yt-dlp"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")};
        else if (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) updateArgs = {QStringLiteral("upgrade"), QStringLiteral("--id"), QStringLiteral("Gyan.FFmpeg"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")};
        else if (binaryName == QStringLiteral("aria2c")) updateArgs = {QStringLiteral("upgrade"), QStringLiteral("--id"), QStringLiteral("aria2.aria2"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")};
        else if (binaryName == QStringLiteral("deno")) {
            // Deno's self-updater can leave deno.old.exe and replace the
            // portable payload, so WinGet needs --force to replace it.
            updateArgs = {QStringLiteral("upgrade"), QStringLiteral("--id"), QStringLiteral("DenoLand.Deno"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements"), QStringLiteral("--force")};
        } else updateArgs = {QStringLiteral("upgrade"), binaryName, QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")};
    } else if (!pipPythonPath.isEmpty() || pathLower.contains(QStringLiteral("python")) ||
               pathLower.contains(QStringLiteral("pip")) || pathLower.contains(QStringLiteral("scripts")) ||
               pathLower.contains(QStringLiteral("site-packages"))) {
        manager = QStringLiteral("pip");
        QString pythonPath = pipPythonPath;
        if (pythonPath.isEmpty()) {
            pythonPath = QStandardPaths::findExecutable(QStringLiteral("python3"));
            if (pythonPath.isEmpty()) {
                pythonPath = QStandardPaths::findExecutable(QStringLiteral("python"));
            }
        }
        updateProgram = pythonPath.isEmpty() ? QStringLiteral("pip") : pythonPath;
        const QStringList pipPrefix = pythonPath.isEmpty()
            ? QStringList{}
            : QStringList{QStringLiteral("-m"), QStringLiteral("pip")};
        if (binaryName == QStringLiteral("yt-dlp")) {
            updateArgs = pipPrefix + QStringList{QStringLiteral("install"), QStringLiteral("-U"),
                                                 QStringLiteral("--pre"), QStringLiteral("yt-dlp[default]")};
        } else {
            updateArgs = pipPrefix + QStringList{QStringLiteral("install"), QStringLiteral("-U"), binaryName};
        }
    } else if (pathLower.contains(QStringLiteral("homebrew")) || pathLower.contains(QStringLiteral("cellar")) || pathLower.contains(QStringLiteral("linuxbrew"))) {
        manager = QStringLiteral("Homebrew");
        updateProgram = QStringLiteral("brew");
        if (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) updateArgs = {QStringLiteral("upgrade"), QStringLiteral("ffmpeg")};
        else updateArgs = {QStringLiteral("upgrade"), binaryName};
    } else if (pathLower.contains(QStringLiteral("chocolatey")) || pathLower.contains(QStringLiteral("choco"))) {
        manager = QStringLiteral("Chocolatey");
        updateProgram = QStringLiteral("choco");
        if (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) updateArgs = {QStringLiteral("upgrade"), QStringLiteral("-y"), QStringLiteral("ffmpeg")};
        else updateArgs = {QStringLiteral("upgrade"), QStringLiteral("-y"), binaryName};
    }

    const bool isStandalone = manager.isEmpty();
    if (isStandalone) {
        const bool isFfmpegBinary = binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe");
        const bool isAria2Binary = binaryName == QStringLiteral("aria2c");
        if (isFfmpegBinary || isAria2Binary) {
#ifdef Q_OS_LINUX
        if (isFfmpegBinary) {
            const QList<InstallOption> options = buildInstallOptions(binaryName);
            int appManagedIndex = -1;
            int systemIndex = -1;
            for (int i = 0; i < options.size(); ++i) {
                if (options.at(i).extraData.value(QStringLiteral("is_app_managed")).toBool()) {
                    appManagedIndex = i;
                } else if (systemIndex < 0) {
                    systemIndex = i;
                }
            }
            if (foundBinary.source != QStringLiteral("System PATH")) {
                systemIndex = -1;
            }

            if (askForConfirmation && (appManagedIndex >= 0 || systemIndex >= 0)) {
                QMessageBox msgBox(this);
                msgBox.setWindowTitle(tr("Update FFmpeg and FFprobe"));
                msgBox.setText(tr("Choose how to update FFmpeg and FFprobe."));
                msgBox.setInformativeText(tr("The system package option follows your Linux distribution’s package versions. "
                                             "The app-managed option installs a current Linux build in LzyDownloader’s private bin folder."));
                QPushButton *appManagedButton = appManagedIndex >= 0
                    ? msgBox.addButton(tr("Install app-managed build"), QMessageBox::AcceptRole) : nullptr;
                QPushButton *systemButton = systemIndex >= 0
                    ? msgBox.addButton(tr("Update system package"), QMessageBox::ActionRole) : nullptr;
                msgBox.addButton(QMessageBox::Cancel);
                msgBox.exec();
                if (msgBox.clickedButton() == appManagedButton) {
                    installRecommendedBinary(QStringLiteral("ffmpeg"), closeWhenFinished);
                } else if (msgBox.clickedButton() == systemButton) {
                    const InstallOption &option = options.at(systemIndex);
                    ProcessRunOptions opts;
                    opts.dialogTitle = tr("Updating FFmpeg and FFprobe");
                    opts.program = option.program;
                    opts.arguments = option.arguments;
                    opts.binaryName = QStringLiteral("ffmpeg");
                    opts.environmentOverrides = option.extraData.value(QStringLiteral("environment_overrides")).toMap();
                    opts.followUpProgram = option.extraData.value(QStringLiteral("follow_up_program")).toString();
                    opts.followUpArguments = option.extraData.value(QStringLiteral("follow_up_arguments")).toStringList();
                    opts.cleanupPath = option.extraData.value(QStringLiteral("cleanup_path")).toString();
                    opts.isUpdate = true;
                    runProcessWithLog(opts);
                }
                return;
            }

            const bool currentPathIsAppManaged = isAppManagedPath(foundBinary.path);
            if (currentPathIsAppManaged && appManagedIndex >= 0) {
                installRecommendedBinary(QStringLiteral("ffmpeg"), closeWhenFinished);
            } else if (systemIndex >= 0) {
                const InstallOption &option = options.at(systemIndex);
                ProcessRunOptions opts;
                opts.dialogTitle = tr("Updating FFmpeg and FFprobe");
                opts.program = option.program;
                opts.arguments = option.arguments;
                opts.binaryName = QStringLiteral("ffmpeg");
                opts.isUpdate = true;
                runProcessWithLog(opts);
            } else if (appManagedIndex >= 0) {
                installRecommendedBinary(QStringLiteral("ffmpeg"), closeWhenFinished);
            }
            return;
        }
#endif
#ifdef Q_OS_WIN
            if (isFfmpegBinary && isAppManagedPath(foundBinary.path)) {
                if (!askForConfirmation) {
                    installRecommendedBinary(binaryName, closeWhenFinished);
                    return;
                }
                QMessageBox msgBox(this);
                msgBox.setWindowTitle(tr("Update %1").arg(displayName(binaryName)));
                msgBox.setTextFormat(Qt::RichText);
                msgBox.setText(tr("A recommended update is available for <b>%1</b>.<br><br>"
                                 "How would you like to update?<br><br>"
                                 "<b>Automated Update (Recommended):</b> Downloads and installs the latest stable build of FFmpeg and FFprobe directly to your local application folder.<br>"
                                 "<b>Manual Update:</b> Opens the official download page in your web browser.")
                                  .arg(displayName(binaryName)));
                msgBox.setIcon(QMessageBox::Question);
                QPushButton *autoBtn = msgBox.addButton(tr("Automated Update"), QMessageBox::AcceptRole);
                QPushButton *manualBtn = msgBox.addButton(tr("Manual Update"), QMessageBox::ActionRole);
                msgBox.addButton(QMessageBox::Cancel);
                msgBox.exec();
                if (msgBox.clickedButton() == autoBtn) installBinaryFor(binaryName);
                else if (msgBox.clickedButton() == manualBtn) QDesktopServices::openUrl(QUrl(m_manualUrls.value(binaryName)));
                return;
            }
#endif
            if (!askForConfirmation) {
                qWarning() << "A manual update is required for" << binaryName << "at" << foundBinary.path;
                return;
            }
            QDesktopServices::openUrl(QUrl(m_manualUrls.value(binaryName)));
            QMessageBox::information(this, tr("Manual Update Required"),
                tr("The official download page for %1 was opened in your browser.\n\n"
                   "Please download the latest version, extract/install it, and use the 'Browse...' button to select the new executable.")
                    .arg(displayName(binaryName)));
            return;
        }

        manager = tr("Standalone");
        updateProgram = foundBinary.path;
        updateArgs = binaryName == QStringLiteral("deno")
            ? QStringList{QStringLiteral("upgrade")}
            : QStringList{QStringLiteral("-U")};
    }

    if (askForConfirmation) {
        QMessageBox msgBox(this);
        msgBox.setWindowTitle(tr("Update %1").arg(displayName(binaryName)));
        msgBox.setTextFormat(Qt::RichText);
        QString cmdPreview = updateProgram;
        for (const QString &arg : updateArgs) {
            cmdPreview += arg.contains(QLatin1Char(' '))
                ? QStringLiteral(" \"%1\"").arg(arg)
                : QStringLiteral(" %1").arg(arg);
        }
        const QString messageText = isStandalone
            ? tr("Would you like to run the built-in updater for <b>%1</b>?<br><br><code>%2</code>").arg(displayName(binaryName), cmdPreview)
            : tr("LzyDownloader detected that %1 is managed by <b>%2</b>.<br><br>Would you like to run the following update command now?<br><br><code>%3</code>").arg(displayName(binaryName), manager, cmdPreview);
        msgBox.setText(messageText);
        msgBox.setIcon(QMessageBox::Question);
        QPushButton *runButton = msgBox.addButton(tr("Run Update"), QMessageBox::AcceptRole);
        msgBox.addButton(QMessageBox::Cancel);
        msgBox.exec();
        if (msgBox.clickedButton() != runButton) return;
    }

    ProcessRunOptions opts;
    opts.dialogTitle = tr("Updating %1 via %2").arg(displayName(binaryName), manager);
    opts.program = updateProgram;
    opts.arguments = updateArgs;
    opts.binaryName = binaryName;
    opts.isAlias = false;
    opts.isUpdate = true;
    runProcessWithLog(opts);
}

QString BinariesPage::recommendedInstallLabel(const QString &binaryName) const
{
    const QList<InstallOption> options = buildInstallOptions(binaryName);
    if (options.isEmpty()) {
        return tr("Choose installation method");
    }

    const InstallOption &option = options.first();
    return option.extraData.value(QStringLiteral("is_app_managed")).toBool()
        ? tr("%1 (Recommended)").arg(option.label)
        : option.label;
}

bool BinariesPage::canUpdateBinaryAutomatically(const QString &binaryName) const
{
    const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binaryName, m_configManager);
    if (foundBinary.source == QStringLiteral("Not Found") ||
        foundBinary.source == QStringLiteral("Invalid Custom")) {
        return false;
    }

    const QString pathLower = foundBinary.path.toLower();
    const bool packageManaged = pathLower.contains(QStringLiteral("scoop")) ||
        pathLower.contains(QStringLiteral("windowsapps")) ||
        pathLower.contains(QStringLiteral("winget")) ||
        pathLower.contains(QStringLiteral("python")) ||
        pathLower.contains(QStringLiteral("pip")) ||
        pathLower.contains(QStringLiteral("scripts")) ||
        pathLower.contains(QStringLiteral("site-packages")) ||
        pathLower.contains(QStringLiteral("homebrew")) ||
        pathLower.contains(QStringLiteral("cellar")) ||
        pathLower.contains(QStringLiteral("linuxbrew")) ||
        pathLower.contains(QStringLiteral("chocolatey")) ||
        pathLower.contains(QStringLiteral("choco"));
    if (packageManaged) {
        return true;
    }

    if (binaryName == QStringLiteral("yt-dlp") || binaryName == QStringLiteral("gallery-dl") ||
        binaryName == QStringLiteral("deno")) {
        return true;
    }

#ifdef Q_OS_WIN
    return (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) &&
        isAppManagedPath(foundBinary.path);
#elif defined(Q_OS_LINUX)
    return (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) &&
        (isAppManagedPath(foundBinary.path) || foundBinary.source == QStringLiteral("System PATH"));
#else
    return false;
#endif
}

void BinariesPage::fetchBinaryVersion(const QString &binaryName, const QString &path) {
    if (path.isEmpty() || !m_versionLabels.contains(binaryName)) {
        return;
    }

    m_versionLabels[binaryName]->setText(tr("Version: Fetching..."));

    BaseBinaryUpdater *updater = m_updaters.value(binaryName);
    if (!updater) {
        updater = new BaseBinaryUpdater(binaryName, QString(), m_configManager, this);

        // Configure accurate version parsers to prevent saving raw multiline info
        if (binaryName == QStringLiteral("yt-dlp")) {
            updater->setVersionParser([](const QString &output) {
                return output.trimmed();
            });
        } else if (binaryName == QStringLiteral("gallery-dl")) {
            updater->setVersionParser([](const QString &output) {
                QStringList parts = output.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                return parts.isEmpty() ? QStringLiteral("0.0.0") : parts.last();
            });
        } else if (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) {
            updater->setVersionParser([](const QString &output) {
                QRegularExpression re(QStringLiteral("(?:ffmpeg|ffprobe) version (.*?)(?:\\s+Copyright|\\s+built|$)"));
                QRegularExpressionMatch match = re.match(output);
                return match.hasMatch() ? match.captured(1).trimmed() : QString();
            });
        } else if (binaryName == QStringLiteral("deno")) {
            updater->setVersionParser([](const QString &output) {
                QRegularExpression re(QStringLiteral("deno\\s+([0-9]+(?:\\.[0-9]+)+)"));
                QRegularExpressionMatch match = re.match(output);
                return match.hasMatch() ? match.captured(1) : QString();
            });
        } else if (binaryName == QStringLiteral("aria2c")) {
            updater->setVersionParser([](const QString &output) {
                QRegularExpression re(QStringLiteral("aria2c version (.*?)(?:\\s+Copyright|\\s+built|$)"));
                QRegularExpressionMatch match = re.match(output);
                return match.hasMatch() ? match.captured(1).trimmed() : QString();
            });
        }

        connect(updater, &BaseBinaryUpdater::versionFetched, this, [this, binaryName](const QString &version) {
            m_versionLabels[binaryName]->setText(tr("Version: %1").arg(version));
            scheduleScrollDocumentResize();
        });
        m_updaters.insert(binaryName, updater);
    }

    updater->fetchLocalVersionOnly();
}

QString BinariesPage::browseBinary(const QString &title) const {
    QString filter;
#ifdef Q_OS_WIN
    filter = tr("Executables (*.exe);;All Files (*.*)");
#else
    filter = tr("All Files (*)");
#endif
    return QFileDialog::getOpenFileName(const_cast<BinariesPage *>(this), title, QString(), filter);
}

void BinariesPage::browseBinaryFor(const QString &binaryName) {
    const QString path = browseBinary(tr("Select %1 executable").arg(displayName(binaryName)));
    if (!path.isEmpty()) {
        saveBinaryOverride(binaryName, path);
    }
}

void BinariesPage::installBinaryFor(const QString &binaryName) {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Install %1").arg(displayName(binaryName)));
    dialog.setToolTip(tr("Choose how to install %1.").arg(displayName(binaryName)));

    QVBoxLayout *layout = new QVBoxLayout(&dialog);

    QList<InstallOption> options = buildInstallOptions(binaryName);

    QLabel *infoLabel = new QLabel(&dialog);
    const bool hasAppManagedOption = std::any_of(options.cbegin(), options.cend(), [](const InstallOption &option) {
        return option.extraData.value(QStringLiteral("is_app_managed")).toBool();
    });
    if (options.isEmpty()) {
        infoLabel->setText(tr("No supported package managers were detected for %1. Please use the 'Download from Official Website' option.").arg(displayName(binaryName)));
    } else if (hasAppManagedOption) {
        const QString managedBinDir = QDir(m_configManager->getConfigDir()).filePath(QStringLiteral("bin"));
        infoLabel->setText(tr("Choose an installation method for %1. Options marked (Recommended) keep a private copy in %2; package-manager options install outside LzyDownloader.")
                               .arg(displayName(binaryName), QDir::toNativeSeparators(managedBinDir)));
    } else {
        infoLabel->setText(tr("Select an installation method for %1. Package-manager options were detected from this system.").arg(displayName(binaryName)));
    }
    infoLabel->setWordWrap(true);
    infoLabel->setToolTip(tr("Package-manager commands are launched through the system shell (cmd.exe on Windows)."));
    layout->addWidget(infoLabel);

    InstallOption manualOpt;
    manualOpt.label = tr("Download from Official Website");
    manualOpt.description = tr("Open the official download page in your web browser. This option does not install into LzyDownloader's private bin folder.");
    manualOpt.extraData.insert(QStringLiteral("is_manual_download"), true);
    options.append(manualOpt);

    QComboBox *optionsCombo = new QComboBox(&dialog);
    optionsCombo->setToolTip(tr("Choose an installation method."));
    optionsCombo->setObjectName(QStringLiteral("binaryInstallOptionsCombo"));
    for (const InstallOption &option : options) {
        const QString label = option.extraData.value(QStringLiteral("is_app_managed")).toBool()
            ? tr("%1 (Recommended)").arg(option.label)
            : option.label;
        optionsCombo->addItem(label);
    }
    layout->addWidget(optionsCombo);

    QLabel *descriptionLabel = new QLabel(&dialog);
    descriptionLabel->setWordWrap(true);
    descriptionLabel->setMinimumWidth(0);
    descriptionLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    descriptionLabel->setToolTip(tr("Summary of the selected install method."));
    layout->addWidget(descriptionLabel);

    QTextEdit *commandPreviewEdit = new QTextEdit(&dialog);
    commandPreviewEdit->setReadOnly(true);
    commandPreviewEdit->setAcceptRichText(false);
    commandPreviewEdit->setLineWrapMode(QTextEdit::WidgetWidth);
    commandPreviewEdit->setWordWrapMode(QTextOption::WrapAnywhere);
    commandPreviewEdit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    commandPreviewEdit->setMinimumHeight(60);
    commandPreviewEdit->setMaximumHeight(110);
    commandPreviewEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    commandPreviewEdit->setToolTip(tr("Command that will be launched when you choose Run Install Command. Long commands wrap to the dialog width."));
    layout->addWidget(commandPreviewEdit);

    auto updateSelectionText = [&]() {
        const InstallOption &option = options.at(optionsCombo->currentIndex());
        const QString description = option.extraData.value(QStringLiteral("is_app_managed")).toBool()
            ? tr("Recommended: %1").arg(option.description)
            : option.description;
        descriptionLabel->setText(description);
        if (option.extraData.value(QStringLiteral("is_manual_download")).toBool()) {
            commandPreviewEdit->setPlainText(tr("Command: Opens in default web browser"));
        } else {
            commandPreviewEdit->setPlainText(tr("Command: %1").arg(commandPreview(option)));
        }
    };

    connect(optionsCombo, &QComboBox::currentIndexChanged, &dialog, updateSelectionText);
    updateSelectionText();

    QDialogButtonBox *buttons = new QDialogButtonBox(&dialog);
    QPushButton *runButton = buttons->addButton(tr("Run Install"), QDialogButtonBox::AcceptRole);
    QPushButton *cancelButton = buttons->addButton(QDialogButtonBox::Cancel);
    runButton->setToolTip(tr("Execute the selected installation method."));
    cancelButton->setToolTip(tr("Close this installer dialog."));
    layout->addWidget(buttons);

    connect(runButton, &QPushButton::clicked, &dialog, [&]() {
        const InstallOption &option = options.at(optionsCombo->currentIndex());

        if (option.extraData.value(QStringLiteral("is_manual_download")).toBool()) {
            QDesktopServices::openUrl(QUrl(m_manualUrls.value(binaryName)));
                QMessageBox::information(
                &dialog,
                tr("Browser Download"),
                tr("The official download page for %1 was opened in your browser.\n\n"
                        "To keep it app-managed, place the executable in %2. Otherwise, place it somewhere permanent and use Browse to point LzyDownloader to it.")
                    .arg(displayName(binaryName), QDir::toNativeSeparators(
                        QDir(m_configManager->getConfigDir()).filePath(QStringLiteral("bin")))));
            dialog.accept();
            return;
        }

        ProcessRunOptions opts;
        opts.dialogTitle = tr("Installing %1").arg(displayName(binaryName));
        opts.program = option.program;
        opts.arguments = option.arguments;
        opts.binaryName = binaryName;
        opts.isAlias = option.extraData.value(QStringLiteral("is_windows_apps_alias")).toBool();
        if (option.extraData.contains(QStringLiteral("set_custom_path"))) {
            opts.setCustomPath = option.extraData.value(QStringLiteral("set_custom_path")).toString();
        }
        opts.environmentOverrides = option.extraData.value(QStringLiteral("environment_overrides")).toMap();
        opts.followUpProgram = option.extraData.value(QStringLiteral("follow_up_program")).toString();
        opts.followUpArguments = option.extraData.value(QStringLiteral("follow_up_arguments")).toStringList();
        opts.cleanupPath = option.extraData.value(QStringLiteral("cleanup_path")).toString();
        opts.isUpdate = false;

        runProcessWithLog(opts);
        dialog.accept();
    });

    connect(cancelButton, &QPushButton::clicked, &dialog, &QDialog::reject);

    dialog.exec();
}

void BinariesPage::installRecommendedBinary(const QString &binaryName, bool closeWhenFinished)
{
    const QList<InstallOption> options = buildInstallOptions(binaryName);
    if (options.isEmpty()) {
        qWarning() << "No automatic install option is available for" << binaryName;
        if (!closeWhenFinished) {
            QMessageBox::warning(this, tr("Automatic Install Unavailable"),
                                 tr("LzyDownloader could not find a supported automatic install method for %1 on this computer. "
                                    "Use the External Tools page to choose a manual installation method.")
                                     .arg(displayName(binaryName)));
        }
        return;
    }

    const InstallOption &option = options.first();
    ProcessRunOptions opts;
    opts.dialogTitle = tr("Installing %1").arg(displayName(binaryName));
    opts.program = option.program;
    opts.arguments = option.arguments;
    opts.binaryName = binaryName;
    opts.isAlias = option.extraData.value(QStringLiteral("is_windows_apps_alias")).toBool();
    opts.setCustomPath = option.extraData.value(QStringLiteral("set_custom_path")).toString();
    opts.environmentOverrides = option.extraData.value(QStringLiteral("environment_overrides")).toMap();
    opts.followUpProgram = option.extraData.value(QStringLiteral("follow_up_program")).toString();
    opts.followUpArguments = option.extraData.value(QStringLiteral("follow_up_arguments")).toStringList();
    opts.cleanupPath = option.extraData.value(QStringLiteral("cleanup_path")).toString();
    qInfo() << "Running recommended binary installation for" << binaryName << "using" << option.label;
    runProcessWithLog(opts);
}

bool BinariesPage::tryAutomaticUpdate(const QString &binaryName)
{
    const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binaryName, m_configManager);
    if (!isAppManagedPath(foundBinary.path) || !automaticUpdateIsDue(binaryName)) {
        return false;
    }

    if (binaryName != QStringLiteral("ffmpeg") && binaryName != QStringLiteral("ffprobe") &&
        binaryName != QStringLiteral("yt-dlp") && binaryName != QStringLiteral("gallery-dl") &&
        binaryName != QStringLiteral("deno")) {
        return false;
    }

    m_configManager->set(QStringLiteral("Binaries"),
                         QStringLiteral("%1_last_automatic_update").arg(binaryName),
                         QDateTime::currentDateTimeUtc().toSecsSinceEpoch());
    m_configManager->save();
    QTimer::singleShot(0, this, [this, binaryName]() {
        installRecommendedBinary(binaryName);
    });
    return true;
}

bool BinariesPage::automaticUpdateIsDue(const QString &binaryName) const
{
    const QString frequency = m_configManager->get(
        QStringLiteral("Binaries"), QStringLiteral("automatic_update_frequency"), QStringLiteral("daily")).toString();
    if (frequency == QStringLiteral("launch")) {
        return true;
    }
    const qint64 lastUpdate = m_configManager->get(
        QStringLiteral("Binaries"), QStringLiteral("%1_last_automatic_update").arg(binaryName), 0).toLongLong();
    const qint64 minimumSeconds = frequency == QStringLiteral("weekly") ? 7 * 24 * 60 * 60 : 24 * 60 * 60;
    return lastUpdate <= 0 || QDateTime::currentDateTimeUtc().toSecsSinceEpoch() - lastUpdate >= minimumSeconds;
}

bool BinariesPage::isAppManagedPath(const QString &path) const
{
    if (path.isEmpty() || !m_configManager) {
        return false;
    }
    const QString managedRoot = QDir(m_configManager->getConfigDir()).filePath(QStringLiteral("bin"));
    return QDir::cleanPath(path).startsWith(QDir::cleanPath(managedRoot), Qt::CaseInsensitive);
}

void BinariesPage::runProcessWithLog(const ProcessRunOptions &opts) {
    if (!opts.setCustomPath.isEmpty()) {
        const QString targetDirectory = QFileInfo(opts.setCustomPath).absolutePath();
        if (!QDir().mkpath(targetDirectory)) {
            const QString error = tr("Could not create the app-managed binary folder: %1").arg(targetDirectory);
            qWarning().noquote() << "[BinariesPage]" << opts.binaryName << error;
            QMessageBox::warning(this, tr("Binary Installation Failed"), error);
            emit binaryProcessFinished(opts.binaryName, false);
            return;
        }
    }

    auto *progressDialog = new QDialog(this);
    progressDialog->setWindowTitle(opts.dialogTitle);
    progressDialog->setWindowModality(Qt::NonModal);
    progressDialog->setWindowFlag(Qt::WindowStaysOnTopHint, true);
    const QRect availableGeometry = progressDialog->screen()->availableGeometry();
    const QSize maximumDialogSize(qMax(1, availableGeometry.width() * 9 / 10),
                                  qMax(1, availableGeometry.height() * 4 / 5));
    progressDialog->setMaximumSize(maximumDialogSize);
    progressDialog->resize(
        qMin(600, maximumDialogSize.width()),
        qMin(400, maximumDialogSize.height()));

    QVBoxLayout *pLayout = new QVBoxLayout(progressDialog);

    QTextEdit *outputEdit = new QTextEdit(progressDialog);
    outputEdit->setReadOnly(true);
    outputEdit->setFontFamily(QStringLiteral("Courier New"));
    outputEdit->setWordWrapMode(QTextOption::WrapAnywhere);
    pLayout->addWidget(outputEdit);

    auto *keepOpenCheck = new QCheckBox(tr("Keep output window open when finished"), progressDialog);
    pLayout->addWidget(keepOpenCheck);
    QDialogButtonBox *pButtons = new QDialogButtonBox(QDialogButtonBox::Close, progressDialog);
    QPushButton *closeBtn = pButtons->button(QDialogButtonBox::Close);
    closeBtn->setText(tr("Hide"));
    pLayout->addWidget(pButtons);

    auto *process = new QProcess(progressDialog);
    QPointer<QDialog> pDialog(progressDialog);
    connect(pButtons, &QDialogButtonBox::rejected, progressDialog, [progressDialog, process]() {
        if (process->state() == QProcess::NotRunning) {
            progressDialog->deleteLater();
        } else {
            progressDialog->hide();
        }
    });

    ProcessUtils::setProcessEnvironment(*process);
    process->setProcessChannelMode(QProcess::MergedChannels);

    connect(progressDialog, &QDialog::rejected, process, [process, progressDialog]() {
        if (process->state() == QProcess::NotRunning) {
            progressDialog->deleteLater();
        } else {
            progressDialog->hide();
        }
    });
    connect(progressDialog, &QDialog::destroyed, process, [process, opts]() {
        if (process->state() != QProcess::NotRunning) {
            ProcessUtils::terminateProcessTree(process);
            process->kill();
        }
        if (!opts.cleanupPath.isEmpty()) {
            QFile::remove(opts.cleanupPath);
        }
    });

    if (opts.isAlias) {
        QProcessEnvironment env = process->processEnvironment();
        const QString windowsAppsPath = getWindowsAppsDir();
        if (!windowsAppsPath.isEmpty()) {
            const QString currentPath = env.value(QStringLiteral("PATH"));
            env.insert(QStringLiteral("PATH"), QStringLiteral("%1;%2").arg(windowsAppsPath, currentPath));
            process->setProcessEnvironment(env);
        }
    }

    if (!opts.environmentOverrides.isEmpty()) {
        QProcessEnvironment env = process->processEnvironment();
        for (auto it = opts.environmentOverrides.cbegin(); it != opts.environmentOverrides.cend(); ++it) {
            env.insert(it.key(), it.value().toString());
        }
        process->setProcessEnvironment(env);
    }

    QStringList commandParts;
    if (opts.program.contains(QLatin1Char(' '))) {
        commandParts << QStringLiteral("\"%1\"").arg(opts.program);
    } else {
        commandParts << opts.program;
    }
    for (const QString &arg : opts.arguments) {
        if (arg.contains(QLatin1Char(' '))) {
            commandParts << QStringLiteral("\"%1\"").arg(arg);
        } else {
            commandParts << arg;
        }
    }
    const QString fullCommand = commandParts.join(QLatin1Char(' '));

    connect(process, &QProcess::readyReadStandardOutput, process, [process, outputEdit, pDialog]() {
        if (!pDialog) return;
        QByteArray buffer = process->property("outputBuffer").toByteArray();
        buffer.append(process->readAllStandardOutput());
        qsizetype lastDelimiter = qMax(buffer.lastIndexOf('\n'), buffer.lastIndexOf('\r'));
        if (lastDelimiter != -1) {
            QString output = QString::fromUtf8(buffer.constData(), lastDelimiter + 1);
            buffer.remove(0, lastDelimiter + 1);
            outputEdit->moveCursor(QTextCursor::End);
            outputEdit->insertPlainText(output);
            outputEdit->moveCursor(QTextCursor::End);
        }
        process->setProperty("outputBuffer", buffer);
    });

    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this, process, outputEdit, closeBtn, keepOpenCheck, opts, pDialog](int exitCode, QProcess::ExitStatus exitStatus) {
        if (!pDialog) return;
        QByteArray buffer = process->property("outputBuffer").toByteArray();
        if (!buffer.isEmpty()) {
            outputEdit->moveCursor(QTextCursor::End);
            outputEdit->insertPlainText(QString::fromUtf8(buffer));
            process->setProperty("outputBuffer", QByteArray());
        }

        const bool shouldStartFollowUp = exitStatus == QProcess::NormalExit && exitCode == 0 &&
            !opts.followUpProgram.isEmpty() && !process->property("followUpStarted").toBool();
        if (shouldStartFollowUp) {
            process->setProperty("followUpStarted", true);
            outputEdit->moveCursor(QTextCursor::End);
            outputEdit->insertPlainText(tr("\n--- Download completed. Starting installation step... ---\n"));
            outputEdit->insertPlainText(tr("Running command: %1\n\n").arg(
                opts.followUpProgram + QLatin1Char(' ') + opts.followUpArguments.join(QLatin1Char(' '))));
            process->start(opts.followUpProgram, opts.followUpArguments);
            process->closeWriteChannel();
            return;
        }

        pDialog->setWindowFlag(Qt::WindowStaysOnTopHint, false);
        closeBtn->setText(tr("Close"));
        const QString logText = outputEdit->toPlainText();
        if (!opts.cleanupPath.isEmpty()) {
            QFile::remove(opts.cleanupPath);
        }
        if (exitStatus == QProcess::NormalExit && exitCode == 0) {
            outputEdit->moveCursor(QTextCursor::End);
            outputEdit->insertPlainText(tr("\n--- Process completed successfully. ---\n"));

            m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("%1_update_available").arg(opts.binaryName), false);
            if (opts.binaryName == QStringLiteral("ffmpeg")) {
                m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("ffprobe_update_available"), false);
            } else if (opts.binaryName == QStringLiteral("ffprobe")) {
                m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("ffmpeg_update_available"), false);
            }
            m_configManager->save();

            if (!opts.setCustomPath.isEmpty()) {
#ifndef Q_OS_WIN
                if (QFile::exists(opts.setCustomPath)) {
                    QFile::setPermissions(opts.setCustomPath, QFile::permissions(opts.setCustomPath) | QFileDevice::ExeUser | QFileDevice::ExeGroup | QFileDevice::ExeOther);
                }
#endif
                this->saveBinaryOverride(opts.binaryName, opts.setCustomPath);
                
                if (opts.binaryName == QStringLiteral("ffmpeg") || opts.binaryName == QStringLiteral("ffprobe")) {
                    QFileInfo binInfo(opts.setCustomPath);
                    const QString siblingName = (opts.binaryName == QStringLiteral("ffmpeg"))
                        ? QStringLiteral("ffprobe")
                        : QStringLiteral("ffmpeg");
                    QString siblingFileName = siblingName;
#ifdef Q_OS_WIN
                    siblingFileName += QStringLiteral(".exe");
#endif
                    QString siblingPath = binInfo.dir().filePath(siblingFileName);
                    QString siblingKey = (opts.binaryName == QStringLiteral("ffmpeg")) ? QStringLiteral("ffprobe") : QStringLiteral("ffmpeg");
                    this->saveBinaryOverride(siblingKey, siblingPath);
                }
            }

            ProcessUtils::clearCache();
            this->setBinaryWarning(opts.binaryName, QString());
            this->refreshBinaryStatus(opts.binaryName);
            if (opts.binaryName == QStringLiteral("ffmpeg")) this->refreshBinaryStatus(QStringLiteral("ffprobe"));
            else if (opts.binaryName == QStringLiteral("ffprobe")) this->refreshBinaryStatus(QStringLiteral("ffmpeg"));

            if (!opts.isUpdate) {
                const ProcessUtils::FoundBinary refreshedBinary = ProcessUtils::findBinary(opts.binaryName, m_configManager);
                if (refreshedBinary.source == QStringLiteral("Not Found") ||
                    refreshedBinary.source == QStringLiteral("Invalid Custom")) {
                    outputEdit->moveCursor(QTextCursor::End);
                    outputEdit->insertPlainText(tr("\nThe installer finished, but LzyDownloader could not detect %1 yet. "
                                                    "Restart the app or use Browse to select its executable.\n")
                                                    .arg(displayName(opts.binaryName)));
                }
            }

            emit binaryProcessFinished(opts.binaryName, true);

            if (pDialog && !opts.isUpdate &&
                logText.contains(QStringLiteral("Ignoring invalid distribution ~"), Qt::CaseInsensitive)) {
                outputEdit->moveCursor(QTextCursor::End);
                outputEdit->insertPlainText(tr("\nPython reported a possibly locked or invalid package directory. "
                                                "Review the output and use the External Tools page if repair is needed.\n"));
            }
            if (pDialog && !pDialog->isVisible()) {
                pDialog->show();
                pDialog->raise();
                pDialog->activateWindow();
            }
            if (pDialog && !keepOpenCheck->isChecked()) {
                QTimer::singleShot(2500, pDialog, [pDialog]() {
                    if (pDialog) pDialog->deleteLater();
                });
            }
        } else {
            outputEdit->moveCursor(QTextCursor::End);
            outputEdit->insertPlainText(tr("\n--- Process failed with exit code %1. ---\n").arg(exitCode));
            qWarning().noquote() << "[BinariesPage] Installer failed for" << opts.binaryName
                                 << "exit_code=" << exitCode
                                 << "exit_status=" << static_cast<int>(exitStatus)
                                 << "output:\n" << logText.right(12000);
            emit binaryProcessFinished(opts.binaryName, false);
            if (pDialog && !pDialog->isVisible()) {
                pDialog->show();
                pDialog->raise();
                pDialog->activateWindow();
            }
            if (logText.contains(QStringLiteral("Permission denied"), Qt::CaseInsensitive) ||
                logText.contains(QStringLiteral("Access is denied"), Qt::CaseInsensitive)) {
                outputEdit->moveCursor(QTextCursor::End);
                outputEdit->insertPlainText(tr("\nPermission was denied. Updating this binary may require elevated permissions.\n"));
            }
        }
    });

    connect(process, &QProcess::errorOccurred, this, [this, process, outputEdit, closeBtn, opts, pDialog](QProcess::ProcessError error) {
        if (!pDialog) return;
        // On Windows, WinGet returns HRESULT-style failure codes with the
        // high bit set. Qt may report those exits as CrashExit and emit
        // errorOccurred before finished(); the finished handler already
        // presents the useful exit code and captured command output.
        if (error != QProcess::FailedToStart) {
            return;
        }
        pDialog->setWindowFlag(Qt::WindowStaysOnTopHint, false);
        closeBtn->setText(tr("Close"));
        if (!opts.cleanupPath.isEmpty()) {
            QFile::remove(opts.cleanupPath);
        }
        outputEdit->moveCursor(QTextCursor::End);
        outputEdit->insertPlainText(tr("\n--- Process error: %1 ---\n").arg(process->errorString()));
        emit binaryProcessFinished(opts.binaryName, false);
        if (pDialog && !pDialog->isVisible()) {
            pDialog->show();
            pDialog->raise();
            pDialog->activateWindow();
        }
    });

    outputEdit->insertPlainText(tr("Running command: %1\n\n").arg(fullCommand));
#ifdef Q_OS_WIN
    if (opts.isUpdate) {
        const bool isStandalone = !opts.program.toLower().contains(QStringLiteral("scoop")) &&
                                  !opts.program.toLower().contains(QStringLiteral("winget")) &&
                                  !opts.program.toLower().contains(QStringLiteral("pip")) &&
                                  !opts.program.toLower().contains(QStringLiteral("brew")) &&
                                  !opts.program.toLower().contains(QStringLiteral("choco"));
        if (isStandalone) {
            process->start(opts.program, opts.arguments);
        } else {
            process->start(QStringLiteral("cmd"), {QStringLiteral("/C"), fullCommand});
        }
    } else {
        QStringList cmdArgs;
        cmdArgs << QStringLiteral("/C") << fullCommand;
        process->start(QStringLiteral("cmd"), cmdArgs);
    }
#else
    process->start(opts.program, opts.arguments);
#endif

    process->closeWriteChannel();
    progressDialog->show();
    progressDialog->raise();
    emit binaryProcessStarted(opts.binaryName);
}

void BinariesPage::setBinaryWarning(const QString &binaryName, const QString &details) {
    if (details.isEmpty()) {
        m_binaryWarnings.remove(binaryName);
    } else {
        m_binaryWarnings.insert(binaryName, details);
    }
    refreshBinaryStatus(binaryName);
}

void BinariesPage::saveBinaryOverride(const QString &binaryName, const QString &path) {
    qInfo() << "[BinariesPage::saveBinaryOverride] Override path updated for:" << binaryName << "to:" << path;
    const QString configKey = m_configKeys.value(binaryName);
    if (configKey.isEmpty()) {
        return;
    }

    ProcessUtils::clearCache();
    m_binaryWarnings.remove(binaryName);

    QStringList keysToClear;
    keysToClear << QStringLiteral("Binaries/%1_update_available").arg(binaryName)
                << QStringLiteral("Binaries/%1_latest_version").arg(binaryName)
                << QStringLiteral("Binaries/%1_auto_detected").arg(binaryName);

    if (path.isEmpty()) {
        keysToClear << QStringLiteral("Binaries/%1").arg(configKey);
        if (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) {
            const QString siblingName = (binaryName == QStringLiteral("ffmpeg")) ? QStringLiteral("ffprobe") : QStringLiteral("ffmpeg");
            const QString siblingKey = (binaryName == QStringLiteral("ffmpeg")) ? QStringLiteral("ffprobe_path") : QStringLiteral("ffmpeg_path");
            keysToClear << QStringLiteral("Binaries/%1").arg(siblingKey)
                        << QStringLiteral("Binaries/%1_update_available").arg(siblingName)
                        << QStringLiteral("Binaries/%1_latest_version").arg(siblingName)
                        << QStringLiteral("Binaries/%1_auto_detected").arg(siblingName);
            m_binaryWarnings.remove(siblingName);
        }
    }

    for (const QString &keyPath : keysToClear) {
        const QStringList parts = keyPath.split(QLatin1Char('/'));
        if (parts.size() == 2) {
            m_configManager->remove(parts[0], parts[1]);
        }
    }

    for (QSettings::Format format : {QSettings::NativeFormat, QSettings::IniFormat}) {
        QSettings settings(format, QSettings::UserScope, QStringLiteral("LzyDownloader"), QStringLiteral("LzyDownloader"));
        for (const QString &keyPath : keysToClear) {
            settings.remove(keyPath);
        }
        settings.sync();
    }

    if (!path.isEmpty()) {
        m_configManager->set(QStringLiteral("Binaries"), configKey, path);
        // A path selected by Browse or installed through the explicit installer is
        // an intentional override, even when it points at the app-managed folder.
        // Marking it as auto-detected lets startup rediscovery replace it with a
        // system copy when the preference is system-first, which made a successful
        // FFmpeg update appear to have done nothing.
        m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("%1_auto_detected").arg(binaryName), false);
    }
    m_configManager->save();
}

void BinariesPage::loadSettings() {
    for (auto it = m_statusLabels.constBegin(); it != m_statusLabels.constEnd(); ++it) {
        showConfiguredBinaryStatus(it.key());
    }
}

void BinariesPage::handleConfigSettingChanged(const QString &section, const QString &key, const QVariant &value) {
    if (section != QStringLiteral("Binaries")) {
        return;
    }

    if (key == QStringLiteral("ffmpeg_system_package_managed")) {
        refreshBinaryStatus(QStringLiteral("ffmpeg"));
        refreshBinaryStatus(QStringLiteral("ffprobe"));
        return;
    }

    QString binaryName;
    for (auto it = m_configKeys.constBegin(); it != m_configKeys.constEnd(); ++it) {
        if (key == it.value()
            || key == QStringLiteral("%1_auto_detected").arg(it.key())
            || key == QStringLiteral("%1_update_available").arg(it.key())
            || key == QStringLiteral("%1_latest_version").arg(it.key())) {
            binaryName = it.key();
            break;
        }
    }
    if (binaryName.isEmpty() || !m_statusLabels.contains(binaryName)) {
        return;
    }

    showConfiguredBinaryStatus(binaryName);
}

void BinariesPage::showConfiguredBinaryStatus(const QString &binaryName)
{
    QLabel *statusLabel = m_statusLabels.value(binaryName);
    QPushButton *installButton = m_installButtons.value(binaryName);
    QPushButton *updateButton = m_updateButtons.value(binaryName);
    QPushButton *clearButton = findChild<QPushButton *>(QStringLiteral("%1_clearButton").arg(binaryName));
    const QString configKey = m_configKeys.value(binaryName);
    if (!statusLabel || !installButton || !updateButton || configKey.isEmpty()) {
        return;
    }

    const QString path = m_configManager->get(QStringLiteral("Binaries"), configKey).toString().trimmed();
    const bool autoDetected = m_configManager->get(
        QStringLiteral("Binaries"), QStringLiteral("%1_auto_detected").arg(binaryName), true).toBool();
    const bool hasWarning = m_binaryWarnings.contains(binaryName)
        || m_configManager->get(QStringLiteral("Binaries"),
                                QStringLiteral("%1_update_available").arg(binaryName), false).toBool();
    QString warningDetails = m_binaryWarnings.value(binaryName);
    if (warningDetails.isEmpty() && hasWarning) {
        const QString latestVersion = m_configManager->get(
            QStringLiteral("Binaries"), QStringLiteral("%1_latest_version").arg(binaryName)).toString();
        warningDetails = latestVersion.isEmpty()
            ? tr("An update is available.")
            : tr("A newer version (%1) is available.").arg(latestVersion);
    }

    const bool configured = !path.isEmpty();
    installButton->setEnabled(true);
    installButton->setVisible(!configured);
    updateButton->setEnabled(true);
    bool showFfmpegSourceChoice = false;
#ifdef Q_OS_LINUX
    showFfmpegSourceChoice = configured &&
        (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) &&
        autoDetected && !isAppManagedPath(path);
#endif
    updateButton->setVisible(configured && (hasWarning || showFfmpegSourceChoice));
    if (clearButton) {
        clearButton->setEnabled(configured && !autoDetected);
        clearButton->setVisible(true);
    }

    if (!configured) {
        const bool optional = m_optionalBinaries.contains(binaryName);
        const QString note = optional
            ? tr("This is an optional enhancement.")
            : tr("This binary is required for core functionality.");
        const QString label = optional
            ? tr("Optional tool not configured")
            : tr("Required tool not configured");
        statusLabel->setText(tr("<b>Status:</b> %1. %2<br>Use Refresh All Statuses to discover installed tools.")
                                 .arg(label.toHtmlEscaped(), note.toHtmlEscaped()));
        if (QLabel *versionLabel = m_versionLabels.value(binaryName)) {
            versionLabel->setText(tr("Version: Unknown"));
        }
    } else {
        QString displayPath = path.toHtmlEscaped();
        displayPath.replace(QStringLiteral("\\"), QStringLiteral("\\\u200B"));
        displayPath.replace(QStringLiteral("/"), QStringLiteral("/\u200B"));
        const QString state = hasWarning
            ? tr("Configured; update recommended: %1").arg(warningDetails.toHtmlEscaped())
            : tr("Configured path (%1)").arg(autoDetected ? tr("auto-detected") : tr("manual override"));
        statusLabel->setText(tr("<b>Status:</b> %1<br><b>Path:</b> %2")
                                 .arg(state, displayPath));
    }
    scheduleScrollDocumentResize();
}

void BinariesPage::refreshBinaryStatus(const QString &binaryName) {
    QLabel *statusLabel = m_statusLabels.value(binaryName);
    QPushButton *installButton = m_installButtons.value(binaryName);
    QLabel *versionLabel = m_versionLabels.value(binaryName);
    QPushButton *updateButton = m_updateButtons.value(binaryName);
    QPushButton *clearButton = this->findChild<QPushButton*>(QStringLiteral("%1_clearButton").arg(binaryName));

    if (!statusLabel || !installButton || !versionLabel || !updateButton) {
        return;
    }

    // Use findBinary to benefit from cached resolutions
    const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binaryName, m_configManager);

    // Save auto-detected path to INI if not already set, ensuring alignment across all lookups
    const QString configKey = m_configKeys.value(binaryName);
    if (!configKey.isEmpty()) {
        const QString existingPath = m_configManager->get(QStringLiteral("Binaries"), configKey).toString();
        if (existingPath.isEmpty() && foundBinary.source != QStringLiteral("Not Found") && foundBinary.source != QStringLiteral("Invalid Custom") && !foundBinary.path.isEmpty()) {
            qInfo() << "[BinariesPage::refreshBinaryStatus] Saving auto-detected path for" << binaryName << "to INI:" << foundBinary.path;
            m_configManager->set(QStringLiteral("Binaries"), configKey, foundBinary.path);
            m_configManager->save();
            ProcessUtils::clearCache(); // Invalidate cache so subsequent lookups fetch the saved path
        }
    }

    const bool hasWarning = m_binaryWarnings.contains(binaryName) || m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("%1_update_available").arg(binaryName), false).toBool();
    QString warningDetails = m_binaryWarnings.value(binaryName);
    if (warningDetails.isEmpty() && m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("%1_update_available").arg(binaryName), false).toBool()) {
        QString latestVer = m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("%1_latest_version").arg(binaryName)).toString();
        if (!latestVer.isEmpty()) {
            warningDetails = tr("A newer version (%1) is available.").arg(latestVer);
        } else {
            warningDetails = tr("An update is available.");
        }
    }

    qDebug() << "[BinariesPage] refreshBinaryStatus:" << binaryName << "- source:" << foundBinary.source << "| path:" << foundBinary.path;

    QString displayPath = foundBinary.path.toHtmlEscaped();
    // Insert a zero-width space after path separators so QLabel can properly word-wrap long paths without spaces
    displayPath.replace(QStringLiteral("\\"), QStringLiteral("\\\u200B"));
    displayPath.replace(QStringLiteral("/"), QStringLiteral("/\u200B"));

    const bool isInstalled = (foundBinary.source != QStringLiteral("Not Found") && foundBinary.source != QStringLiteral("Invalid Custom"));
    const bool hasCustomPath = !m_configManager->get(QStringLiteral("Binaries"), m_configKeys.value(binaryName)).toString().isEmpty();

    const QString pathLower = foundBinary.path.toLower();
    const bool isPackageManaged = pathLower.contains(QStringLiteral("scoop")) || pathLower.contains(QStringLiteral("windowsapps")) || pathLower.contains(QStringLiteral("winget")) ||
                            pathLower.contains(QStringLiteral("python")) || pathLower.contains(QStringLiteral("pip")) || pathLower.contains(QStringLiteral("scripts")) || pathLower.contains(QStringLiteral("site-packages")) ||
                            pathLower.contains(QStringLiteral("homebrew")) || pathLower.contains(QStringLiteral("cellar")) || pathLower.contains(QStringLiteral("linuxbrew")) ||
                            pathLower.contains(QStringLiteral("chocolatey")) || pathLower.contains(QStringLiteral("choco"));
    const bool supportsUpdate = true;

    // Re-enable in case they were disabled by "Refresh All Statuses"
    installButton->setEnabled(true);
    updateButton->setEnabled(true);
    if (clearButton) {
        clearButton->setEnabled(hasCustomPath);
    }

    // Standardize button visibility across all binaries
    installButton->setVisible(!isInstalled);
    bool showFfmpegSourceChoice = false;
#ifdef Q_OS_LINUX
    showFfmpegSourceChoice = isInstalled &&
        (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) &&
        foundBinary.source == QStringLiteral("System PATH");
#endif
    updateButton->setVisible(isInstalled && supportsUpdate && (hasWarning || showFfmpegSourceChoice));
    if (clearButton) {
        clearButton->setVisible(true);
    }

    if (foundBinary.source == QStringLiteral("Not Found")) {
        const bool isOptional = m_optionalBinaries.contains(binaryName);
        const QString requiredText = isOptional ? tr("This is an optional enhancement.") : tr("This binary is required for core functionality.");

        const QString statusPrefix = isOptional
            ? QStringLiteral("<span style='color: #d97706;'>Missing optional tool</span>")
            : QStringLiteral("<span style='color: #dc2626;'>Missing required tool</span>");

        statusLabel->setText(tr("<b>Status:</b> %1. %2").arg(statusPrefix, requiredText));
        versionLabel->setText(tr("Version: Unknown"));
    } else if (foundBinary.source == QStringLiteral("Invalid Custom")) {
        const bool isOptional = m_optionalBinaries.contains(binaryName);
        const QString statusPrefix = isOptional
            ? QStringLiteral("<span style='color: #d97706;'>Manual path not found for optional tool</span>")
            : QStringLiteral("<span style='color: #dc2626;'>Manual path not found for required tool</span>");
        statusLabel->setText(tr("<b>Status:</b> %1 (invalid manual override)<br><b>Path:</b> %2").arg(statusPrefix, displayPath));
        versionLabel->setText(tr("Version: Unknown"));
    } else if (foundBinary.source == QStringLiteral("Custom")) {
        const QString locationDescription = isAppManagedPath(foundBinary.path)
            ? tr("app-managed copy")
            : tr("manual override");
        if (hasWarning) {
            const QString statusPrefix = QStringLiteral("<span style='color: #d97706;'>Update Recommended</span>");
            statusLabel->setText(tr("<b>Status:</b> %1 (%2)<br><b>Details:</b> %3<br><b>Path:</b> %4").arg(statusPrefix, locationDescription, warningDetails.toHtmlEscaped(), displayPath));
        } else {
            const QString statusPrefix = QStringLiteral("<span style='color: #16a34a;'>Found</span>");
            statusLabel->setText(tr("<b>Status:</b> %1 (%2)<br><b>Path:</b> %3").arg(statusPrefix, locationDescription, displayPath));
        }
        fetchBinaryVersion(binaryName, foundBinary.path);
    } else {
        const bool distroManagedFfmpeg = (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) &&
            m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("ffmpeg_system_package_managed"), false).toBool();
        if (hasWarning) {
            const QString statusPrefix = QStringLiteral("<span style='color: #d97706;'>Update Recommended</span>");
            statusLabel->setText(tr("<b>Status:</b> %1 (auto-detected via %2)<br><b>Details:</b> %3<br><b>Path:</b> %4").arg(statusPrefix, foundBinary.source, warningDetails.toHtmlEscaped(), displayPath));
        } else if (distroManagedFfmpeg) {
            const QString statusPrefix = QStringLiteral("<span style='color: #16a34a;'>Found</span>");
            statusLabel->setText(tr("<b>Status:</b> %1 (managed by your Linux package manager)<br><b>Path:</b> %2")
                                     .arg(statusPrefix, displayPath));
        } else {
            const QString statusPrefix = QStringLiteral("<span style='color: #16a34a;'>Found</span>");
            statusLabel->setText(tr("<b>Status:</b> %1 (auto-detected via %2)<br><b>Path:</b> %3").arg(statusPrefix, foundBinary.source, displayPath));
        }
        fetchBinaryVersion(binaryName, foundBinary.path);
    }

    // Status/path/version text can reflow rows after the initial page layout.
    // Queue one natural-height measurement after the complete row update.
    scheduleScrollDocumentResize();
}

QList<BinariesPage::InstallOption> BinariesPage::buildInstallOptions(const QString &binaryName) const {
    QList<InstallOption> options;
    const QString display = displayName(binaryName);
    const QString managedRoot = m_configManager ? m_configManager->getConfigDir() : QString();
    const QString managedBinDir = QDir(managedRoot).filePath(QStringLiteral("bin"));

    auto markAsAppManaged = [&managedBinDir](InstallOption &option, const QString &targetPath) {
        option.extraData.insert(QStringLiteral("is_app_managed"), true);
        option.extraData.insert(QStringLiteral("set_custom_path"), targetPath);
        option.description = QObject::tr("Install a private copy in %1.")
                                 .arg(QDir::toNativeSeparators(managedBinDir));
    };
    auto setWindowsValidatedPromotion = [](InstallOption &option,
                                           const QString &candidatePath,
                                           const QString &targetPath,
                                           const QString &versionArgument) {
        const QString validationScript = QStringLiteral(
            "$ErrorActionPreference = 'Stop'; "
            "$candidate = %1; "
            "try { "
            "  if (-not (Test-Path -LiteralPath $candidate -PathType Leaf)) { throw 'Downloaded executable is missing'; }; "
            "  & $candidate %2; "
            "  if ($LASTEXITCODE -ne 0) { throw 'Downloaded executable failed its version check'; }; "
            "  Move-Item -LiteralPath $candidate -Destination %3 -Force; "
            "} catch { Remove-Item -LiteralPath $candidate -Force -ErrorAction SilentlyContinue; throw }"
        ).arg(powerShellSingleQuoted(candidatePath), versionArgument,
              powerShellSingleQuoted(targetPath));
        option.extraData.insert(QStringLiteral("follow_up_program"), QStringLiteral("powershell.exe"));
        option.extraData.insert(QStringLiteral("follow_up_arguments"), QStringList{
            QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"),
            QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
            QStringLiteral("-EncodedCommand"), powerShellEncodedCommand(validationScript)});
    };

    // OS-gating so users don't see macOS/Linux-only managers on Windows and vice versa.
    auto isWindows = []() -> bool {
#ifdef Q_OS_WIN
        return true;
#else
        return false;
#endif
    };
    auto isMacOS = []() -> bool {
#ifdef Q_OS_MACOS
        return true;
#else
        return false;
#endif
    };
    auto isLinux = []() -> bool {
#ifdef Q_OS_LINUX
        return true;
#else
        return false;
#endif
    };

    auto findInstallExecutable = [](const QString &program) {
        QStringList searchPaths = QProcessEnvironment::systemEnvironment()
            .value(QStringLiteral("PATH"))
            .split(QDir::listSeparator(), Qt::SkipEmptyParts);
#ifndef Q_OS_WIN
        searchPaths << QStringLiteral("/usr/local/bin")
                    << QStringLiteral("/opt/homebrew/bin")
                    << QStringLiteral("/opt/local/bin")
                    << QStringLiteral("/usr/bin")
                    << QStringLiteral("/bin");
#endif
        return QStandardPaths::findExecutable(program, searchPaths);
    };

    auto addOptionIfPresent = [&](const QString &program, const QStringList &arguments, const QString &description) {
        QString programPath;
        bool isWindowsAppsAlias = false;

        // First try standard PATH lookup
        QString foundPath = findInstallExecutable(program);
        if (!foundPath.isEmpty()) {
            programPath = foundPath;
        }

        // On Windows, many tools live in the WindowsApps execution-alias directory
        // which is NOT in PATH. These are 0-byte stubs that only work through shell
        // alias resolution — they crash if invoked by full path directly.
        // Mark them so the launch code can handle them correctly.
        if (programPath.isEmpty()) {
            const QString localAppData = QProcessEnvironment::systemEnvironment().value(QStringLiteral("LOCALAPPDATA"));
            if (!localAppData.isEmpty()) {
                const QString windowsApps = QDir(localAppData).filePath(QStringLiteral("Microsoft/WindowsApps/%1.exe").arg(program));
                if (QFile::exists(windowsApps)) {
                    // Don't store the full path — keep the bare name and flag as alias.
                    // The launch code will prepend WindowsApps to PATH so the alias
                    // resolves correctly via shell magic.
                    programPath = program;
                    isWindowsAppsAlias = true;
                }
            }
        }

        if (programPath.isEmpty()) {
            return;
        }

        InstallOption option;
        option.label = tr("%1 (%2)").arg(program, display);
        option.description = description;
        option.program = programPath;
        option.arguments = arguments;
        option.extraData.insert(QStringLiteral("is_windows_apps_alias"), isWindowsAppsAlias);
        options.append(option);
    };

    auto addAptInstallOption = [&](const QString &package, const QString &description) {
        if (!isLinux()) {
            return;
        }

        const QString pkexecPath = findInstallExecutable(QStringLiteral("pkexec"));
        if (!pkexecPath.isEmpty()) {
            addOptionIfPresent(QStringLiteral("pkexec"),
                               {QStringLiteral("apt-get"), QStringLiteral("install"),
                                QStringLiteral("-y"), package}, description);
            return;
        }

        // Keep a visible fallback for root sessions and systems without a
        // PolicyKit agent. Non-root failures are shown in the install output.
        addOptionIfPresent(QStringLiteral("apt-get"),
                           {QStringLiteral("install"), QStringLiteral("-y"), package}, description);
    };

    if (binaryName == QStringLiteral("yt-dlp")) {
        // Stage and validate the GitHub nightly before replacing the managed copy.
        QString downloaderPath = findInstallExecutable(QStringLiteral("curl"));
        const bool useWget = downloaderPath.isEmpty();
        if (useWget) {
            downloaderPath = findInstallExecutable(QStringLiteral("wget"));
        }
        if (!downloaderPath.isEmpty() && !managedRoot.isEmpty()) {
            InstallOption opt;
            opt.label = tr("%1 (yt-dlp nightly)").arg(QFileInfo(downloaderPath).fileName());
            opt.extraData.insert(QStringLiteral("is_windows_apps_alias"), false);
            QString executableName = QStringLiteral("yt-dlp");
            QString downloadUrl = QStringLiteral("https://github.com/yt-dlp/yt-dlp-nightly-builds/releases/latest/download/yt-dlp");
#ifdef Q_OS_WIN
            executableName += QStringLiteral(".exe");
            downloadUrl += QStringLiteral(".exe");
#elif defined(Q_OS_MACOS)
            downloadUrl += QStringLiteral("_macos");
#elif defined(Q_OS_LINUX)
            downloadUrl += QStringLiteral("_linux");
#endif
            const QString targetPath = QDir(managedBinDir).filePath(executableName);
            QString downloadPath = targetPath + QStringLiteral(".lzy-download-") +
                                   QUuid::createUuid().toString(QUuid::WithoutBraces);
#ifdef Q_OS_WIN
            downloadPath += QStringLiteral(".exe");
#endif
            opt.program = downloaderPath;
            if (useWget) {
                opt.arguments = {QStringLiteral("--tries=3"), QStringLiteral("--output-document"),
                                 downloadPath, downloadUrl};
            } else {
                opt.arguments = {QStringLiteral("--fail"), QStringLiteral("--location"),
                                 QStringLiteral("--silent"), QStringLiteral("--show-error"),
                                 QStringLiteral("--retry"), QStringLiteral("3"),
                                 QStringLiteral("--create-dirs"), QStringLiteral("--output"),
                                 downloadPath, downloadUrl};
            }
#ifndef Q_OS_WIN
            const QString shellPath = findInstallExecutable(QStringLiteral("sh"));
            if (!shellPath.isEmpty()) {
                const QString validationScript = QStringLiteral(
                    "set -eu; candidate=$1; target=$2; "
                    "trap 'rm -f \"$candidate\"' EXIT; "
                    "chmod +x \"$candidate\"; \"$candidate\" --version >/dev/null; "
                    "mv -f \"$candidate\" \"$target\"");
                opt.extraData.insert(QStringLiteral("follow_up_program"), shellPath);
                opt.extraData.insert(QStringLiteral("follow_up_arguments"), QStringList{
                    QStringLiteral("-c"), validationScript, QStringLiteral("lzy-binary-install"),
                    downloadPath, targetPath});
                markAsAppManaged(opt, targetPath);
                options.append(opt);
            }
#else
            setWindowsValidatedPromotion(opt, downloadPath, targetPath, QStringLiteral("--version"));
            markAsAppManaged(opt, targetPath);
            options.append(opt);
#endif
        }

        if (isWindows()) addOptionIfPresent(QStringLiteral("scoop"), {QStringLiteral("install"), QStringLiteral("yt-dlp-nightly")}, tr("Install yt-dlp (nightly) with Scoop. Requires the 'extras' bucket (`scoop bucket add extras`)."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("winget"), {QStringLiteral("install"), QStringLiteral("--id"), QStringLiteral("yt-dlp.yt-dlp"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")}, tr("Install yt-dlp (stable) with WinGet."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("choco"), {QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("yt-dlp")}, tr("Install yt-dlp (stable) with Chocolatey."));
        addAptInstallOption(QStringLiteral("yt-dlp"), tr("Install yt-dlp with the Ubuntu/Debian package manager."));
        if (isMacOS() || isLinux()) addOptionIfPresent(QStringLiteral("brew"), {QStringLiteral("install"), QStringLiteral("yt-dlp"), QStringLiteral("--HEAD")}, tr("Install yt-dlp (latest from master) with Homebrew."));
    } else if (binaryName == QStringLiteral("ffmpeg") || binaryName == QStringLiteral("ffprobe")) {
#ifdef Q_OS_LINUX
        const QString architecture = QSysInfo::currentCpuArchitecture().toLower();
        const bool supportedArchitecture = architecture == QStringLiteral("x86_64") ||
            architecture == QStringLiteral("amd64") || architecture == QStringLiteral("x64");
        if (!managedRoot.isEmpty() && supportedArchitecture) {
            const QString curlPath = findInstallExecutable(QStringLiteral("curl"));
            const QString pythonPath = findInstallExecutable(QStringLiteral("python3"));
            const QString shellPath = findInstallExecutable(QStringLiteral("sh"));
            const QString tarPath = findInstallExecutable(QStringLiteral("tar"));
            if (!curlPath.isEmpty() && !pythonPath.isEmpty() && !shellPath.isEmpty() && !tarPath.isEmpty()) {
                const QString targetPath = QDir(managedBinDir).filePath(QStringLiteral("ffmpeg"));
                InstallOption opt;
                opt.label = tr("App-managed FFmpeg and FFprobe (Linux x86_64)");
                opt.program = shellPath;
                const QString installScript = QStringLiteral(
                    "set -eu; python=$1; curl=$2; api=$3; bin_dir=$4; tar=$5; "
                    "tmp=$(mktemp -d); trap 'rm -rf \"$tmp\"' EXIT; "
                    "asset_url=$(\"$curl\" -fsSL --retry 3 \"$api\" | \"$python\" -c 'import json,re,sys; d=json.load(sys.stdin); a=[]; "
                    "[(a.append(((int(m.group(1)),int(m.group(2)),int(m.group(3) or 0),int(m.group(4)),int(m.group(5))),x.get(\"browser_download_url\",\"\")))) "
                    "for x in d.get(\"assets\",[]) if (m:=re.search(r\"^ffmpeg-n(\\d+)\\.(\\d+)(?:-(\\d+)-g[0-9a-f]+)?-linux64-lgpl-(\\d+)\\.(\\d+)\\.tar\\.xz$\",x.get(\"name\",\"\")))]; "
                    "print(max(a)[1] if a else \"\")'); "
                    "if [ -z \"$asset_url\" ]; then echo 'No supported Linux FFmpeg release asset was found' >&2; exit 1; fi; "
                    "archive=\"$tmp/ffmpeg.tar.xz\"; \"$curl\" -fL --retry 3 --retry-all-errors --output \"$archive\" \"$asset_url\"; "
                    "\"$tar\" -xJf \"$archive\" -C \"$tmp\"; "
                    "ffmpeg_src=$(find \"$tmp\" -type f -path '*/bin/ffmpeg' -print -quit); "
                    "ffprobe_src=$(find \"$tmp\" -type f -path '*/bin/ffprobe' -print -quit); "
                    "if [ -z \"$ffmpeg_src\" ] || [ -z \"$ffprobe_src\" ]; then echo 'FFmpeg archive did not contain both executables' >&2; exit 1; fi; "
                    "mkdir -p \"$bin_dir\"; ffmpeg_stage=\"$bin_dir/ffmpeg.lzy-update.$$\"; ffprobe_stage=\"$bin_dir/ffprobe.lzy-update.$$\"; "
                    "trap 'rm -rf \"$tmp\"; rm -f \"$ffmpeg_stage\" \"$ffprobe_stage\"' EXIT; "
                    "cp \"$ffmpeg_src\" \"$ffmpeg_stage\"; cp \"$ffprobe_src\" \"$ffprobe_stage\"; chmod +x \"$ffmpeg_stage\" \"$ffprobe_stage\"; "
                    "\"$ffmpeg_stage\" -version >/dev/null 2>&1; \"$ffprobe_stage\" -version >/dev/null 2>&1; "
                    "mv -f \"$ffmpeg_stage\" \"$bin_dir/ffmpeg\"; mv -f \"$ffprobe_stage\" \"$bin_dir/ffprobe\"; "
                    "echo 'App-managed FFmpeg and FFprobe installed successfully.'");
                opt.arguments = {QStringLiteral("-c"), installScript, QStringLiteral("lzy-ffmpeg-installer"),
                                 pythonPath, curlPath,
                                 QStringLiteral("https://api.github.com/repos/FFmpeg-Builds/FFmpeg-Builds/releases/latest"),
                                 managedBinDir, tarPath};
                opt.extraData.insert(QStringLiteral("is_windows_apps_alias"), false);
                markAsAppManaged(opt, targetPath);
                options.append(opt);
            }
        }
#endif
        if (isWindows() && !managedRoot.isEmpty()) {
            const QString targetPath = QDir(managedBinDir).filePath(QStringLiteral("%1.exe").arg(binaryName));
            InstallOption opt;
            opt.label = tr("PowerShell (FFmpeg/FFprobe stable essentials)");
            opt.program = QStringLiteral("powershell");
                
                QString rawScript = QStringLiteral(
                    "$ErrorActionPreference = 'Stop'; "
                    "$progressPreference = 'SilentlyContinue'; "
                    "[Net.ServicePointManager]::SecurityProtocol = 'Tls12, Tls13'; "
                    "$binDir = '%1'; "
                    "if (!(Test-Path $binDir)) { New-Item -ItemType Directory -Path $binDir -Force }; "
                    "$installId = [guid]::NewGuid().ToString('N'); "
                    "$zipPath = Join-Path $env:TEMP ('lzy-downloader-ffmpeg-' + $installId + '.zip'); "
                    "Write-Host 'Downloading FFmpeg release...'; "
                    "Invoke-WebRequest -Uri 'https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip' -OutFile $zipPath; "
                    "Write-Host 'Extracting archive...'; "
                    "$extractDir = Join-Path $env:TEMP ('lzy-downloader-ffmpeg-' + $installId); "
                    "if (Test-Path $extractDir) { Remove-Item -Recurse -Force $extractDir }; "
                    "Expand-Archive -Path $zipPath -DestinationPath $extractDir -Force; "
                     "$ffmpegExe = Get-ChildItem -Path $extractDir -Filter 'ffmpeg.exe' -Recurse | Select-Object -First 1; "
                     "$ffprobeExe = Get-ChildItem -Path $extractDir -Filter 'ffprobe.exe' -Recurse | Select-Object -First 1; "
                     "if ($ffmpegExe -and $ffprobeExe) { "
                     "  function Install-FfmpegBinary($source, $name) { "
                     "    $target = Join-Path $binDir $name; "
                     "    $stagedName = ($name -replace '\\.exe$', '') + '.lzy-update-' + $installId + '.exe'; "
                     "    $staged = Join-Path $binDir $stagedName; "
                     "    Copy-Item -Path $source -Destination $staged -Force; "
                     "    & $staged -version | Out-Null; "
                     "    if ($LASTEXITCODE -ne 0) { Remove-Item -Path $staged -Force -ErrorAction SilentlyContinue; throw ('Downloaded ' + $name + ' failed its version check') }; "
                     "    $lastError = $null; "
                     "    for ($attempt = 1; $attempt -le 60; $attempt++) { "
                     "      try { "
                     "        Move-Item -Path $staged -Destination $target -Force -ErrorAction Stop; "
                     "        return; "
                     "      } catch { "
                     "        $lastError = $_; Start-Sleep -Seconds 1; "
                     "      } "
                     "    } "
                     "    if (Test-Path $staged) { Remove-Item -Path $staged -Force -ErrorAction SilentlyContinue }; "
                     "    throw ('Timed out replacing ' + $name + ': ' + $lastError.Exception.Message); "
                     "  }; "
                     "  Install-FfmpegBinary $ffmpegExe.FullName 'ffmpeg.exe'; "
                     "  Install-FfmpegBinary $ffprobeExe.FullName 'ffprobe.exe'; "
                     "  Write-Host 'FFmpeg and FFprobe installed successfully!'; "
                    "} else { "
                    "  throw 'Failed to locate binaries inside archive'; "
                    "}; "
                    "Remove-Item -Force $zipPath; "
                    "Remove-Item -Recurse -Force $extractDir"
            ).arg(powerShellSingleQuoted(managedBinDir));

            opt.arguments = {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"), QStringLiteral("-EncodedCommand"), powerShellEncodedCommand(rawScript)};
            opt.extraData.insert(QStringLiteral("is_windows_apps_alias"), false);
            markAsAppManaged(opt, targetPath);
            options.append(opt);
        }

        if (isWindows()) addOptionIfPresent(QStringLiteral("winget"), {QStringLiteral("install"), QStringLiteral("--id"), QStringLiteral("Gyan.FFmpeg"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")}, tr("Install FFmpeg (includes ffprobe) with WinGet."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("choco"), {QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("ffmpeg")}, tr("Install FFmpeg (includes ffprobe) with Chocolatey."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("scoop"), {QStringLiteral("install"), QStringLiteral("ffmpeg")}, tr("Install FFmpeg (includes ffprobe) with Scoop."));
        addAptInstallOption(QStringLiteral("ffmpeg"), tr("Install FFmpeg (includes ffprobe) with apt."));
        if (isLinux()) addOptionIfPresent(QStringLiteral("dnf"), {QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("ffmpeg")}, tr("Install FFmpeg (includes ffprobe) with dnf."));
        if (isLinux()) addOptionIfPresent(QStringLiteral("pacman"), {QStringLiteral("-S"), QStringLiteral("--noconfirm"), QStringLiteral("ffmpeg")}, tr("Install FFmpeg (includes ffprobe) with pacman."));
        if (isMacOS() || isLinux()) addOptionIfPresent(QStringLiteral("brew"), {QStringLiteral("install"), QStringLiteral("ffmpeg")}, tr("Install FFmpeg (includes ffprobe) with Homebrew."));
    } else if (binaryName == QStringLiteral("gallery-dl")) {
        // gallery-dl distributes a standalone executable for Windows.
        if (isWindows() && !managedRoot.isEmpty()) {
            const QString curlPath = QStandardPaths::findExecutable(QStringLiteral("curl"));
            if (!curlPath.isEmpty()) {
                const QString targetPath = QDir(managedBinDir).filePath(QStringLiteral("gallery-dl.exe"));
                const QString downloadPath = QDir(managedBinDir).filePath(
                    QStringLiteral("gallery-dl.lzy-download-%1.exe")
                        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
                InstallOption opt;
                opt.label = tr("curl (gallery-dl standalone)");
                opt.program = curlPath;
                opt.arguments = {
                    QStringLiteral("--fail"), QStringLiteral("--location"),
                    QStringLiteral("--silent"), QStringLiteral("--show-error"),
                    QStringLiteral("--retry"), QStringLiteral("3"),
                    QStringLiteral("--create-dirs"),
                    QStringLiteral("--output"), downloadPath,
                    QStringLiteral("https://github.com/mikf/gallery-dl/releases/latest/download/gallery-dl.exe")};
                setWindowsValidatedPromotion(opt, downloadPath, targetPath, QStringLiteral("--version"));
                opt.extraData.insert(QStringLiteral("is_windows_apps_alias"), false);
                markAsAppManaged(opt, targetPath);
                options.append(opt);
            }
        }

        if (isWindows()) addOptionIfPresent(QStringLiteral("winget"), {QStringLiteral("install"), QStringLiteral("--id"), QStringLiteral("mikf.gallery-dl"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")}, tr("Install gallery-dl (stable) with WinGet."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("winget"), {QStringLiteral("install"), QStringLiteral("--id"), QStringLiteral("mikf.gallery-dl.Nightly"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")}, tr("Install gallery-dl (nightly) with WinGet."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("choco"), {QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("gallery-dl")}, tr("Install gallery-dl with Chocolatey."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("scoop"), {QStringLiteral("install"), QStringLiteral("gallery-dl")}, tr("Install gallery-dl with Scoop."));
        addAptInstallOption(QStringLiteral("gallery-dl"), tr("Install gallery-dl with the Ubuntu/Debian package manager."));
        if (isMacOS() || isLinux()) addOptionIfPresent(QStringLiteral("brew"), {QStringLiteral("install"), QStringLiteral("gallery-dl")}, tr("Install gallery-dl with Homebrew."));
    } else if (binaryName == QStringLiteral("aria2c")) {
        if (isWindows()) addOptionIfPresent(QStringLiteral("winget"), {QStringLiteral("install"), QStringLiteral("--id"), QStringLiteral("aria2.aria2"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")}, tr("Install aria2 with WinGet."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("choco"), {QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("aria2")}, tr("Install aria2 with Chocolatey."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("scoop"), {QStringLiteral("install"), QStringLiteral("aria2")}, tr("Install aria2 with Scoop."));
        addAptInstallOption(QStringLiteral("aria2"), tr("Install aria2 with apt."));
        if (isLinux()) addOptionIfPresent(QStringLiteral("dnf"), {QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("aria2")}, tr("Install aria2 with dnf."));
        if (isLinux()) addOptionIfPresent(QStringLiteral("pacman"), {QStringLiteral("-S"), QStringLiteral("--noconfirm"), QStringLiteral("aria2")}, tr("Install aria2 with pacman."));
        if (isMacOS() || isLinux()) addOptionIfPresent(QStringLiteral("brew"), {QStringLiteral("install"), QStringLiteral("aria2")}, tr("Install aria2 with Homebrew."));
    } else if (binaryName == QStringLiteral("deno")) {
        if (!managedRoot.isEmpty()) {
#ifdef Q_OS_WIN
            const QString targetPath = QDir(managedBinDir).filePath(QStringLiteral("deno.exe"));
            InstallOption opt;
            opt.label = tr("PowerShell (Deno stable)");
            opt.program = QStringLiteral("powershell");
            const QString rawScript = QStringLiteral(
                "$ErrorActionPreference = 'Stop'; "
                "$progressPreference = 'SilentlyContinue'; "
                "[Net.ServicePointManager]::SecurityProtocol = 'Tls12, Tls13'; "
                "$binDir = '%1'; "
                "if (!(Test-Path $binDir)) { New-Item -ItemType Directory -Path $binDir -Force | Out-Null }; "
                "$target = Join-Path $binDir 'deno.exe'; "
                "$installId = [guid]::NewGuid().ToString('N'); "
                "$staged = Join-Path $binDir ('deno.lzy-update-' + $installId + '.exe'); "
                "$zipPath = Join-Path $env:TEMP ('lzy-downloader-deno-' + $installId + '.zip'); "
                "$extractDir = Join-Path $env:TEMP ('lzy-downloader-deno-' + $installId); "
                "if (Test-Path $extractDir) { Remove-Item -Recurse -Force $extractDir }; "
                "$architecture = [System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString(); "
                "$asset = if ($architecture -eq 'Arm64') { 'deno-aarch64-pc-windows-msvc.zip' } else { 'deno-x86_64-pc-windows-msvc.zip' }; "
                 "$curlPath = (Get-Command curl.exe -ErrorAction Stop).Source; "
                 "$version = (& $curlPath -fsSL --retry 3 --retry-all-errors 'https://dl.deno.land/release-latest.txt' | Out-String).Trim(); "
                 "if ($LASTEXITCODE -ne 0) { throw ('Failed to fetch Deno release version with curl (exit code ' + $LASTEXITCODE + ')') }; "
                 "if ([string]::IsNullOrWhiteSpace($version)) { throw 'Deno did not return a release version' }; "
                 "$downloadUrl = if ($version -like '*-*') { 'https://dl.deno.land/release/' + $version + '/' + $asset } else { 'https://github.com/denoland/deno/releases/download/' + $version + '/' + $asset }; "
                 "Write-Host 'Downloading Deno release...'; "
                 "& $curlPath -fL --retry 3 --retry-all-errors --output $zipPath $downloadUrl; "
                 "if ($LASTEXITCODE -ne 0) { throw ('Failed to download Deno release with curl (exit code ' + $LASTEXITCODE + ')') }; "
                "Expand-Archive -Path $zipPath -DestinationPath $extractDir -Force; "
                "$denoExe = Get-ChildItem -Path $extractDir -Filter 'deno.exe' -Recurse | Select-Object -First 1; "
                "if (!$denoExe) { throw 'Failed to locate deno.exe inside archive' }; "
                "Copy-Item -Path $denoExe.FullName -Destination $staged -Force; "
                "& $staged --version | Out-Null; "
                "if ($LASTEXITCODE -ne 0) { Remove-Item -Path $staged -Force -ErrorAction SilentlyContinue; throw 'Downloaded Deno failed its version check' }; "
                "$lastError = $null; "
                "for ($attempt = 1; $attempt -le 60; $attempt++) { try { Move-Item -Path $staged -Destination $target -Force -ErrorAction Stop; $lastError = $null; break } catch { $lastError = $_; Start-Sleep -Seconds 1 } }; "
                "if ($lastError) { if (Test-Path $staged) { Remove-Item -Path $staged -Force -ErrorAction SilentlyContinue }; throw ('Timed out replacing deno.exe: ' + $lastError.Exception.Message) }; "
                "Remove-Item -Force $zipPath -ErrorAction SilentlyContinue; "
                "Remove-Item -Recurse -Force $extractDir -ErrorAction SilentlyContinue; "
                "Write-Host 'Deno installed successfully!'").arg(powerShellSingleQuoted(managedBinDir));
            opt.arguments = {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"), QStringLiteral("-EncodedCommand"), powerShellEncodedCommand(rawScript)};
            opt.extraData.insert(QStringLiteral("is_windows_apps_alias"), false);
            markAsAppManaged(opt, targetPath);
            options.append(opt);
#else
            QString downloaderPath = findInstallExecutable(QStringLiteral("curl"));
            const bool useWget = downloaderPath.isEmpty();
            if (useWget) {
                downloaderPath = findInstallExecutable(QStringLiteral("wget"));
            }
            const QString shellPath = findInstallExecutable(QStringLiteral("sh"));
            if (!downloaderPath.isEmpty() && !shellPath.isEmpty()) {
                const QString targetPath = QDir(managedBinDir).filePath(QStringLiteral("deno"));
                const QString installerPath = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                    .filePath(QStringLiteral("lzy-downloader-deno-%1-install.sh")
                                  .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
                const QString stagedRoot = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                    .filePath(QStringLiteral("lzy-downloader-deno-%1")
                                  .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
                const QString stagedBinary = targetPath + QStringLiteral(".lzy-update-") +
                    QUuid::createUuid().toString(QUuid::WithoutBraces);
                InstallOption opt;
                opt.label = tr("Deno official installer");
                opt.program = downloaderPath;
                if (useWget) {
                    opt.arguments = {QStringLiteral("--tries=3"), QStringLiteral("--output-document"),
                                     installerPath, QStringLiteral("https://deno.land/install.sh")};
                } else {
                    opt.arguments = {QStringLiteral("--fail"), QStringLiteral("--silent"),
                                     QStringLiteral("--show-error"), QStringLiteral("--location"),
                                     QStringLiteral("--retry"), QStringLiteral("3"),
                                     QStringLiteral("--output"), installerPath,
                                     QStringLiteral("https://deno.land/install.sh")};
                }
                const QString installScript = QStringLiteral(
                    "set -eu; installer=$1; install_root=$2; target=$3; staged=$4; "
                    "trap 'rm -f \"$installer\" \"$staged\"; rm -rf \"$install_root\"' EXIT; "
                    "DENO_INSTALL=\"$install_root\" sh \"$installer\"; "
                    "candidate=\"$install_root/bin/deno\"; "
                    "if [ ! -f \"$candidate\" ]; then echo 'Deno installer did not create deno' >&2; exit 1; fi; "
                    "chmod +x \"$candidate\"; \"$candidate\" --version >/dev/null; "
                    "mkdir -p \"$(dirname \"$target\")\"; cp \"$candidate\" \"$staged\"; "
                    "chmod +x \"$staged\"; \"$staged\" --version >/dev/null; "
                    "mv -f \"$staged\" \"$target\"");
                opt.extraData.insert(QStringLiteral("follow_up_program"), shellPath);
                opt.extraData.insert(QStringLiteral("follow_up_arguments"), QStringList{
                    QStringLiteral("-c"), installScript, QStringLiteral("lzy-deno-installer"),
                    installerPath, stagedRoot, targetPath, stagedBinary});
                QVariantMap environmentOverrides;
                environmentOverrides.insert(QStringLiteral("CI"), QStringLiteral("1"));
                opt.extraData.insert(QStringLiteral("environment_overrides"), environmentOverrides);
                markAsAppManaged(opt, targetPath);
                options.append(opt);
            }
#endif
        }
        if (isWindows()) addOptionIfPresent(QStringLiteral("winget"), {QStringLiteral("install"), QStringLiteral("--id"), QStringLiteral("DenoLand.Deno"), QStringLiteral("--exact"), QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")}, tr("Install Deno with WinGet."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("choco"), {QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("deno")}, tr("Install Deno with Chocolatey."));
        if (isWindows()) addOptionIfPresent(QStringLiteral("scoop"), {QStringLiteral("install"), QStringLiteral("deno")}, tr("Install Deno with Scoop."));
        if (isMacOS() || isLinux()) addOptionIfPresent(QStringLiteral("brew"), {QStringLiteral("install"), QStringLiteral("deno")}, tr("Install Deno with Homebrew."));
    }

    return options;
}

QString BinariesPage::commandPreview(const InstallOption &option) const {
    QStringList commandParts;
    if (option.program.contains(QLatin1Char(' '))) {
        commandParts << QStringLiteral("\"%1\"").arg(option.program);
    } else {
        commandParts << option.program;
    }
    for (const QString &arg : option.arguments) {
        if (arg.contains(QLatin1Char(' '))) {
            commandParts << QStringLiteral("\"%1\"").arg(arg);
        } else {
            commandParts << arg;
        }
    }
    return commandParts.join(QLatin1Char(' '));
}

QString BinariesPage::displayName(const QString &binaryName) const {
    return m_displayNames.value(binaryName, binaryName);
}

void BinariesPage::setGalleryDlVersion(const QString &version) {
    if (m_versionLabels.contains(QStringLiteral("gallery-dl"))) {
        m_versionLabels[QStringLiteral("gallery-dl")] ->setText(tr("Version: %1").arg(version));
    }
}

void BinariesPage::setYtDlpVersion(const QString &version) {
    if (m_versionLabels.contains(QStringLiteral("yt-dlp"))) {
        m_versionLabels[QStringLiteral("yt-dlp")] ->setText(tr("Version: %1").arg(version));
    }
}

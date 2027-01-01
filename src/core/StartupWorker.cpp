#include "StartupWorker.h"
#include "core/ProcessUtils.h"
#include "VersionParser.h"
#include "core/SmartBinaryResolver.h"
#include "core/BaseBinaryUpdater.h"
#include "core/SystemPackageUpdateChecker.h"
#include "core/LinuxFfmpegBuildVersion.h"

#include <QDebug> // Ensure this is included
#include <QMetaObject>
#include <QProcess>
#include <QRegularExpression>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>

StartupWorker::StartupWorker(ConfigManager *configManager, ExtractorJsonParser *extractorJsonParser, QObject *parent)
    : QObject(parent),
      m_configManager(configManager),
      m_extractorJsonParser(extractorJsonParser),
      m_ytDlpCheckDone(false),
      m_galleryDlCheckDone(false),
      m_ffmpegCheckDone(false),
      m_denoCheckDone(false),
      m_extractorsCheckDone(false),
      m_finishedEmitted(false)
{
    if (m_extractorJsonParser) {
        connect(m_extractorJsonParser, &ExtractorJsonParser::extractorsReady, this, &StartupWorker::onExtractorsReady);
    } else {
        qWarning() << "StartupWorker initialized with null ExtractorJsonParser.";
    }
}

StartupWorker::~StartupWorker()
{
    if (m_ytDlpUpdater) {
        m_ytDlpUpdater.release()->deleteLater();
    }
    if (m_galleryDlUpdater) {
        m_galleryDlUpdater.release()->deleteLater();
    }
    if (m_ffmpegUpdater) {
        m_ffmpegUpdater.release()->deleteLater();
    }
    if (m_denoUpdater) {
        m_denoUpdater.release()->deleteLater();
    }
}

/**
 * @brief Scans system, local, and user environment directories to resolve and validate external dependency binaries.
 * 
 * This function will attempt to automatically discover optimal versions of all required and optional 
 * external executables unless a manual user override is detected.
 * 
 * @param configManager The active configuration manager instance.
 * @param worker The parent startup worker instance to emit validation signals from.
 */
static void resolveAndValidateBinaries(ConfigManager *configManager, StartupWorker *worker) {
    qInfo() << "[StartupWorker::resolveAndValidateBinaries] Checking and logging binary statuses...";
    if (!configManager || !worker) {
        qWarning() << "[StartupWorker::resolveAndValidateBinaries] Aborting: configManager or worker is null.";
        return;
    }
    QStringList missing;
    const QStringList allBinaries = {QStringLiteral("yt-dlp"), QStringLiteral("ffmpeg"), QStringLiteral("ffprobe"), QStringLiteral("gallery-dl"), QStringLiteral("aria2c"), QStringLiteral("deno")};
    const QStringList requiredBinaries = {QStringLiteral("yt-dlp"), QStringLiteral("ffmpeg"), QStringLiteral("ffprobe"), QStringLiteral("deno")};

    // CRITICAL FIX: Clear the binary cache at startup to force fresh discovery
    // This ensures we re-scan all locations instead of trusting potentially outdated INI entries
    qInfo() << "[StartupWorker::resolveAndValidateBinaries] Clearing binary cache to force fresh startup discovery...";
    ProcessUtils::clearCache();

    bool anyPathSaved = false;
    for (const QString &binary : allBinaries) {
        // Force a fresh resolution by clearing the INI-saved path temporarily
        // This ensures we discover ALL available candidates and pick the best by version
        const QString configKey = binary + QStringLiteral("_path");
        const QString autoKey = binary + QStringLiteral("_auto_detected");
        const QString savedPath = configManager->get(QStringLiteral("Binaries"), configKey).toString();
        const bool isAutoDetected = configManager->get(QStringLiteral("Binaries"), autoKey, true).toBool();

        // Temporarily clear the saved path if auto-detected, so resolveBinary() performs a full discovery scan
        if (isAutoDetected) {
            configManager->set(QStringLiteral("Binaries"), configKey, QString());
        }

        const ProcessUtils::FoundBinary foundBinary = ProcessUtils::resolveBinary(binary, configManager);
        
        if (foundBinary.source == QStringLiteral("Not Found") || foundBinary.source == QStringLiteral("Invalid Custom")) {
            qWarning() << "[StartupWorker::resolveAndValidateBinaries] " << binary << "NOT FOUND or invalid.";
            // Restore the saved path since discovery failed
            if (!savedPath.isEmpty()) {
                configManager->set(QStringLiteral("Binaries"), configKey, savedPath);
                configManager->set(QStringLiteral("Binaries"), autoKey, isAutoDetected);
            }
            if (requiredBinaries.contains(binary)) {
                missing << binary;
            }
        } else {
            qInfo() << "[StartupWorker::resolveAndValidateBinaries] resolved successfully:" << binary 
                    << "source:" << foundBinary.source << "path:" << foundBinary.path;

            // Save the freshly discovered best binary to INI (may differ from previously saved path)
            if (!foundBinary.path.isEmpty()) {
                qInfo() << "[StartupWorker::resolveAndValidateBinaries] Saving auto-detected binary path for" << binary << "to INI:" << foundBinary.path;
                configManager->set(QStringLiteral("Binaries"), configKey, foundBinary.path);
                configManager->set(QStringLiteral("Binaries"), autoKey, foundBinary.source != QStringLiteral("Custom"));
                anyPathSaved = true;
            } else if (!savedPath.isEmpty()) {
                // If discovery didn't find anything but we had a saved path, restore it
                configManager->set(QStringLiteral("Binaries"), configKey, savedPath);
                configManager->set(QStringLiteral("Binaries"), autoKey, isAutoDetected);
            }
        }
    }
    if (anyPathSaved) {
        configManager->save();
        ProcessUtils::clearCache(); // Invalidate cache so subsequent findBinary calls fetch from the newly saved INI path
    }
    qInfo() << "[StartupWorker::resolveAndValidateBinaries] Missing required binaries list:" << missing;
    emit worker->binariesChecked(missing);
}

/**
 * @brief Initiates the asynchronous system checks, update queries, and extractor list generations.
 * 
 * Connects updates for major binaries and handles completing the startup process flow.
 * All tasks run asynchronously to maintain UI thread responsiveness.
 */
void StartupWorker::start() {
    qInfo() << "[StartupWorker::start] >>> STARTUP CHECK SEQUENCE INITIATED <<<";

    auto handleFinished = [this](const QString &binaryName, Updater::UpdateStatus status, const QString &message, bool onlyCheck, BaseBinaryUpdater* updater, bool *checkDoneFlag, const std::function<void()>& onCheckSettled = nullptr) {
        if (status == Updater::UpdateStatus::UpdateAvailable || status == Updater::UpdateStatus::UpToDate) {
            bool available = (status == Updater::UpdateStatus::UpdateAvailable);
            m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("%1_update_available").arg(binaryName), available);
            const QString latestVer = updater ? updater->property("remoteVersionTag").toString() : QString();
            if (available && !latestVer.isEmpty()) {
                m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("%1_latest_version").arg(binaryName), latestVer);
            }
            if (onlyCheck) {
                if (available) {
                    m_configManager->save();
                    
                    QString alertMsg;
                    if (binaryName == QStringLiteral("ffmpeg")) {
                        alertMsg = tr("Installed FFmpeg version is outdated. The latest stable version is %1. Please update it.").arg(latestVer);
                    } else if (binaryName == QStringLiteral("deno")) {
                        alertMsg = tr("Installed Deno version is outdated. The latest stable version is %1. Please update it.").arg(latestVer);
                    } else {
                        alertMsg = tr("A newer version of %1 is available. The latest stable version is %2. Please update it.").arg(binaryName, latestVer);
                    }
                    emit binaryUpdateRequired(binaryName, alertMsg);
                } else {
                    m_configManager->save();
                }
            } else {
                m_configManager->save();
                if (available) {
                    qWarning() << message;
                    emit binaryUpdateRequired(binaryName, message);
                } else {
                    qInfo() << message;
                }
            }
        } else {
            qWarning() << QStringLiteral("%1 auto-update failed:").arg(binaryName) << message;
            emit binaryUpdateRequired(binaryName, tr("Update check or auto-update failed: %1").arg(message));
        }
        // Extractor metadata is bundled with the application and does not
        // depend on the binary update result. Complete that startup branch
        // even when yt-dlp is missing or its version probe fails; otherwise
        // the overall startup barrier can never emit finished().
        if (onCheckSettled) {
            onCheckSettled();
        }
        if (checkDoneFlag) {
            *checkDoneFlag = true;
        }
        this->checkAllFinished();
    };

    // Inline helper to initialize and connect updaters, eliminating duplicate boilerplate
    auto setupUpdater = [this, &handleFinished](
        std::unique_ptr<BaseBinaryUpdater> &updater,
        const QString &name,
        const QString &repo,
        const std::function<QString(const QString&)> &parser,
        bool onlyCheck,
        bool *checkDoneFlag,
        const std::function<void()>& onCheckSettled = nullptr)
    {
        if (!updater) {
            updater = std::make_unique<BaseBinaryUpdater>(name, repo, m_configManager);
            updater->setVersionParser(parser);
            if (onlyCheck) {
                updater->setProperty("onlyCheck", true);
            }
            if (name == QStringLiteral("yt-dlp")) {
                connect(updater.get(), &BaseBinaryUpdater::versionFetched, this, &StartupWorker::ytDlpVersionFetched);
            } else if (name == QStringLiteral("gallery-dl")) {
                connect(updater.get(), &BaseBinaryUpdater::versionFetched, this, &StartupWorker::galleryDlVersionFetched);
            }
            connect(updater.get(), &BaseBinaryUpdater::updateFinished, this, [this, name, onlyCheck, ptr = updater.get(), checkDoneFlag, onCheckSettled, handleFinished](Updater::UpdateStatus status, const QString &message) {
                handleFinished(name, status, message, onlyCheck, ptr, checkDoneFlag, onCheckSettled);
            });
        }
    };

    setupUpdater(m_ytDlpUpdater, QStringLiteral("yt-dlp"), QStringLiteral("yt-dlp/yt-dlp-nightly-builds"), [](const QString &output) {
        return output.trimmed();
    }, false, &m_ytDlpCheckDone, [this]() {
        qInfo() << QStringLiteral("Starting extractor list generation.");
        if (m_extractorJsonParser) {
            QMetaObject::invokeMethod(m_extractorJsonParser, &ExtractorJsonParser::startGeneration, Qt::QueuedConnection);
        } else {
            m_extractorsCheckDone = true;
        }
    });

    setupUpdater(m_galleryDlUpdater, QStringLiteral("gallery-dl"), QStringLiteral("mikf/gallery-dl"), [](const QString &output) {
        QStringList parts = output.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        return parts.isEmpty() ? QStringLiteral("0.0.0") : parts.last();
    }, false, &m_galleryDlCheckDone);

    setupUpdater(m_ffmpegUpdater, QStringLiteral("ffmpeg"),
#ifdef Q_OS_LINUX
        QStringLiteral("FFmpeg-Builds/FFmpeg-Builds"), [](const QString &output) {
            return LinuxFfmpegBuildVersion::fromExecutableOutput(output);
        }, true, &m_ffmpegCheckDone);
#else
        QStringLiteral("GyanD/codexffmpeg"), [](const QString &output) {
            static const QRegularExpression re(QStringLiteral("ffmpeg version (.*?)(?:\\s+Copyright|\\s+built|$)"));
            const QRegularExpressionMatch match = re.match(output);
            return match.hasMatch() ? match.captured(1).trimmed() : QString();
        }, true, &m_ffmpegCheckDone);
#endif

    setupUpdater(m_denoUpdater, QStringLiteral("deno"), QStringLiteral("https://dl.deno.land/release-latest.txt"), [](const QString &output) {
        static const QRegularExpression re(QStringLiteral("deno\\s+([0-9]+(?:\\.[0-9]+)+)"));
        QRegularExpressionMatch match = re.match(output);
        return match.hasMatch() ? match.captured(1) : QString();
    }, true, &m_denoCheckDone);

    resolveAndValidateBinaries(m_configManager, this);
    checkFfmpegAndDenoVersions();
    checkYtDlpUpdate();
    checkGalleryDlUpdate();
}

void StartupWorker::checkFfmpegAndDenoVersions() {
    qInfo() << "[StartupWorker::checkFfmpegAndDenoVersions] Probing local FFmpeg and Deno versions...";
#ifdef Q_OS_LINUX
    const ProcessUtils::FoundBinary ffmpeg = ProcessUtils::resolveBinary(QStringLiteral("ffmpeg"), m_configManager);
    const QString managedBinDir = QDir(m_configManager->getConfigDir()).filePath(QStringLiteral("bin"));
    const bool systemAutoDetected = ffmpeg.source == QStringLiteral("System PATH") &&
        m_configManager->get(QStringLiteral("Binaries"), QStringLiteral("ffmpeg_auto_detected"), true).toBool() &&
        !QDir::cleanPath(ffmpeg.path).startsWith(QDir::cleanPath(managedBinDir) + QDir::separator());
    if (systemAutoDetected) {
        const SystemPackageUpdateState package = SystemPackageUpdateChecker::check(
            QStringLiteral("ffmpeg"), ffmpeg.path,
            [](const QString &program, const QStringList &arguments, int timeoutMs) {
                PackageCommandResult result;
                const QString resolvedProgram = QStandardPaths::findExecutable(program);
                if (resolvedProgram.isEmpty()) {
                    return result;
                }
                QProcess process;
                process.setProcessChannelMode(QProcess::MergedChannels);
                process.start(resolvedProgram, arguments);
                if (!process.waitForStarted(qMin(timeoutMs, 5000)) || !process.waitForFinished(timeoutMs)) {
                    return result;
                }
                result.started = process.exitStatus() == QProcess::NormalExit;
                result.exitCode = process.exitCode();
                result.standardOutput = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
                return result;
            });
        m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("ffmpeg_system_package_managed"), package.known);
        const bool updateAvailable = package.known && package.updateAvailable;
        m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("ffmpeg_update_available"), updateAvailable);
        if (package.known && updateAvailable) {
            m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("ffmpeg_latest_version"), package.candidateVersion);
            emit binaryUpdateRequired(QStringLiteral("ffmpeg"),
                tr("Your Linux package manager has FFmpeg %1 available; the installed version is older.").arg(package.candidateVersion));
            qInfo() << "System FFmpeg update available from" << package.manager << "candidate:" << package.candidateVersion;
        } else {
            m_configManager->remove(QStringLiteral("Binaries"), QStringLiteral("ffmpeg_latest_version"));
            qInfo() << "Skipping upstream FFmpeg comparison for system-managed binary; package candidate check available="
                    << package.known << "update_available=" << updateAvailable;
        }
        m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("ffprobe_update_available"), updateAvailable);
        if (package.known && updateAvailable) {
            m_configManager->set(QStringLiteral("Binaries"), QStringLiteral("ffprobe_latest_version"), package.candidateVersion);
        } else {
            m_configManager->remove(QStringLiteral("Binaries"), QStringLiteral("ffprobe_latest_version"));
        }
        m_configManager->save();
        m_ffmpegCheckDone = true;
    } else
#endif
    if (m_ffmpegUpdater) {
        QMetaObject::invokeMethod(m_ffmpegUpdater.get(), &BaseBinaryUpdater::checkForUpdate, Qt::QueuedConnection);
    } else {
        m_ffmpegCheckDone = true;
    }
    if (m_denoUpdater) {
        QMetaObject::invokeMethod(m_denoUpdater.get(), &BaseBinaryUpdater::checkForUpdate, Qt::QueuedConnection);
    } else {
        m_denoCheckDone = true;
    }
}

void StartupWorker::checkYtDlpUpdate() {
    qInfo() << QStringLiteral("Checking for yt-dlp updates.");
    QMetaObject::invokeMethod(m_ytDlpUpdater.get(), &BaseBinaryUpdater::checkForUpdate, Qt::QueuedConnection);
}

void StartupWorker::checkGalleryDlUpdate() {
    qInfo() << QStringLiteral("Checking for gallery-dl updates.");
    QMetaObject::invokeMethod(m_galleryDlUpdater.get(), &BaseBinaryUpdater::checkForUpdate, Qt::QueuedConnection);
}

void StartupWorker::onExtractorsReady() {
    qInfo() << QStringLiteral("Extractor list generation finished.");
    m_extractorsCheckDone = true;
    this->checkAllFinished();
}

void StartupWorker::checkAllFinished() {
    if (!m_finishedEmitted && m_ytDlpCheckDone && m_galleryDlCheckDone && m_extractorsCheckDone && m_ffmpegCheckDone && m_denoCheckDone) {
        m_finishedEmitted = true;
        qInfo() << QStringLiteral("Startup checks finished.");
        emit finished();
    }
}

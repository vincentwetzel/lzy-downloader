#include "GalleryDlWorker.h"
#include "core/ConfigManager.h"
#include "core/DownloadTempCleanup.h"
#include "core/ProcessUtils.h"
#include <QCoreApplication>
#include <QDir>
#include <QDebug>
#include <QFile>
#include <QRegularExpression>
#include <QFileInfo>
#include <QProcess>
#include <QDateTime>

namespace {
QString outputDirectoryFromArgs(const QStringList &args)
{
    for (qsizetype i = 0; i + 1 < args.size(); ++i) {
        if ((args.at(i) == QStringLiteral("--directory") || args.at(i) == QStringLiteral("-D"))) {
            return args.at(i + 1);
        }
    }
    return QString();
}
}

GalleryDlWorker::GalleryDlWorker(const QString &id, const QStringList &args, ConfigManager *configManager, QObject *parent)
    : QObject(parent), m_configManager(configManager), m_id(id), m_args(args)
{
    m_process = new QProcess(this);

    connect(m_process, &QProcess::readyReadStandardOutput, this, &GalleryDlWorker::onReadyReadStandardOutput);
    connect(m_process, &QProcess::readyReadStandardError, this, &GalleryDlWorker::onReadyReadStandardError);
    connect(m_process, &QProcess::finished, this, &GalleryDlWorker::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &GalleryDlWorker::onProcessError);
}

void GalleryDlWorker::start()
{
    m_diagnosticTail.clear();
    const QString galleryDlPath = resolveExecutablePath(QStringLiteral("gallery-dl"));
    if (galleryDlPath.isEmpty()) {
        (void)DownloadTempCleanup::removeEmptyOwnedDirectory(m_id, outputDirectoryFromArgs(m_args));
        emit finished(m_id, false, tr("gallery-dl executable was not found."), QString(), QVariantMap());
        return;
    }

    // Enforce UTF-8 output to prevent Unicode path mangling in stdout
    ProcessUtils::setProcessEnvironment(*m_process);

    // Emit initial progress
    emit progressUpdated(m_id, {
        {QStringLiteral("progress"), 0},
        {QStringLiteral("status"), tr("Starting gallery-dl...")}
    });

    m_process->setWorkingDirectory(QFileInfo(galleryDlPath).absolutePath());
    m_process->start(galleryDlPath, m_args);
    m_process->closeWriteChannel(); // Prevent hanging if it expects stdin (e.g. for captchas/auth)
}

void GalleryDlWorker::killProcess()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        disconnect(m_process, &QProcess::readyReadStandardOutput, this, &GalleryDlWorker::onReadyReadStandardOutput);
        disconnect(m_process, &QProcess::readyReadStandardError, this, &GalleryDlWorker::onReadyReadStandardError);
        ProcessUtils::terminateProcessTree(m_process);
        m_process->kill(); // Forcefully kill the QProcess instance as fallback
    }

    // A stopped gallery download may have created its UUID directory before
    // producing any files. Remove that empty container, but preserve any
    // partial gallery data for resume/manual cleanup.
    (void)DownloadTempCleanup::removeEmptyOwnedDirectory(m_id, outputDirectoryFromArgs(m_args));
}

void GalleryDlWorker::onReadyReadStandardOutput()
{
    if (!m_process) {
        return;
    }

    m_outputBuffer.append(m_process->readAllStandardOutput());

    // Find the last complete line ending
    qsizetype lastNewline = m_outputBuffer.lastIndexOf('\n');
    qsizetype lastCarriageReturn = m_outputBuffer.lastIndexOf('\r');
    qsizetype lastDelimiter = qMax(lastNewline, lastCarriageReturn);

    if (lastDelimiter == -1) {
        return; // No complete line yet, wait for more data
    }

    // Extract all complete lines and leave any partial line in the buffer
    QByteArray completeData = m_outputBuffer.left(lastDelimiter + 1);
    m_outputBuffer.remove(0, lastDelimiter + 1);

    completeData.replace('\r', '\n');
    const QList<QByteArray> lines = completeData.split('\n');

    // Match file paths on Windows (C:\...), UNC (\\server\...), and Unix (/home/...)
    static const QRegularExpression pathRe(QStringLiteral(R"((?:(?:[A-Za-z]:[/\\])|(?:[/\\]{2}[\w.-]+[/\\])|(?:/[A-Za-z0-9_.-]+?/))[^\n]+\.(?:jpg|jpeg|png|gif|webp|webm|mp4|mkv|avi|mov|pdf|zip|txt|mp3|ogg|flac|wav|svg|bmp|tiff|gifv|mpd|m3u8|vtt|ass|srt|json|xml|html|torrent|cbz|cbr|epub))"), QRegularExpression::CaseInsensitiveOption);

    for (const QByteArray &line : lines) {
        const QByteArray trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        QString trimmedLine = QString::fromUtf8(trimmed);

        emit outputReceived(m_id, trimmedLine);

        // Check if this line contains a downloaded file path
        QRegularExpressionMatch match = pathRe.match(trimmedLine);
        if (match.hasMatch()) {
            QString filePath = match.captured(0).trimmed();
            if (!filePath.isEmpty() && filePath != m_lastFile) {
                m_lastFile = filePath;
                QFileInfo fi(m_lastFile);

                int current = m_process->property("gallery_current_file").toInt() + 1;
                m_process->setProperty("gallery_current_file", current);
                int total = m_process->property("gallery_total_files").toInt();

                int percentage = -1;
                if (total > 0) {
                    percentage = qMin(100, static_cast<int>((static_cast<double>(current) / total) * 100));
                }

                qint64 now = QDateTime::currentMSecsSinceEpoch();
                qint64 lastEmit = m_process->property("last_file_emit").toLongLong();

                constexpr qint64 THROTTLE_INTERVAL_MS = 300;
                if (now - lastEmit > THROTTLE_INTERVAL_MS) { // Throttle for webhook/UI updates
                    m_process->setProperty("last_file_emit", now);
                    QString statusText = total > 0 ? tr("Downloading file %1 of %2: %3").arg(current).arg(total).arg(fi.fileName()) : tr("Downloading file %1: %2").arg(current).arg(fi.fileName());
                    emit progressUpdated(m_id, {
                        {QStringLiteral("progress"), percentage},
                        {QStringLiteral("status"), statusText},
                        {QStringLiteral("current_file"), m_lastFile}
                    });
                }
            }
        }
    }
}

void GalleryDlWorker::onReadyReadStandardError()
{
    if (!m_process) {
        return;
    }

    m_errorBuffer.append(m_process->readAllStandardError());

    qsizetype lastNewline = m_errorBuffer.lastIndexOf('\n');
    qsizetype lastCarriageReturn = m_errorBuffer.lastIndexOf('\r');
    qsizetype lastDelimiter = qMax(lastNewline, lastCarriageReturn);

    if (lastDelimiter == -1) {
        return;
    }

    QByteArray completeData = m_errorBuffer.left(lastDelimiter + 1);
    m_errorBuffer.remove(0, lastDelimiter + 1);

    completeData.replace('\r', '\n');
    const QList<QByteArray> lines = completeData.split('\n');

    for (const QByteArray &line : lines) {
        const QByteArray trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        QString trimmedLine = QString::fromUtf8(trimmed);

        m_diagnosticTail.append(trimmedLine);

        emit outputReceived(m_id, trimmedLine);

        if (trimmedLine.startsWith(QStringLiteral("[")) && trimmedLine.contains(QStringLiteral("] "))) {
            // Ignore debug lines to reduce noise
            if (trimmedLine.contains(QStringLiteral("[debug]"), Qt::CaseInsensitive)) {
                continue;
            }

            qsizetype lastBracket = trimmedLine.indexOf(QStringLiteral("] "), 0);
            if (lastBracket != -1) {
                QString message = trimmedLine.mid(lastBracket + 2).trimmed();
                if (!message.isEmpty()) {
                    // Attempt to extract a total count from info messages
                    static const QRegularExpression totalRe(QStringLiteral(R"((\d+)\s+(?:items?|posts?|media|files?|images?|videos?))"), QRegularExpression::CaseInsensitiveOption);
                    QRegularExpressionMatch match = totalRe.match(message);
                    if (match.hasMatch()) {
                        int newTotal = match.captured(1).toInt();
                        if (newTotal > m_process->property("gallery_total_files").toInt()) {
                            m_process->setProperty("gallery_total_files", newTotal);
                        }
                    }

                    emit progressUpdated(m_id, {
                        {QStringLiteral("status"), message}
                    });
                }
            }
        }
    }

}

void GalleryDlWorker::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_process) {
        onReadyReadStandardOutput();
        onReadyReadStandardError();
    }

    // Process any remaining buffered output that lacked a trailing newline
    if (!m_outputBuffer.isEmpty()) {
        QString remainder = QString::fromUtf8(m_outputBuffer).trimmed();
        if (!remainder.isEmpty()) emit outputReceived(m_id, remainder);
        m_outputBuffer.clear();
    }
    if (!m_errorBuffer.isEmpty()) {
        QString remainder = QString::fromUtf8(m_errorBuffer).trimmed();
        if (!remainder.isEmpty()) {
            m_diagnosticTail.append(remainder);
            emit outputReceived(m_id, remainder);
        }
        m_errorBuffer.clear();
    }

    constexpr int EXIT_CODE_SUCCESS = 0;
    constexpr int EXIT_CODE_PARTIAL_OR_SKIPPED = 101;
    bool success = (exitStatus == QProcess::NormalExit) && (exitCode == EXIT_CODE_SUCCESS || exitCode == EXIT_CODE_PARTIAL_OR_SKIPPED);

    // If we got an error but actually downloaded files (common with Instagram/Twitter limits), treat as partial success
    bool partialSuccess = !success && !m_lastFile.isEmpty() && exitStatus == QProcess::NormalExit;

    if (!success && !partialSuccess) {
        const QString stderrOutput = m_diagnosticTail.join(QStringLiteral("\n")).trimmed();
        if (exitStatus == QProcess::NormalExit
            && retryWithBrowserCookiesIfAuthenticationRequired(stderrOutput)) {
            return;
        }
        QString errorMsg = stderrOutput;
        if (exitStatus == QProcess::CrashExit) {
            if (!errorMsg.isEmpty()) errorMsg.append(QStringLiteral("\n"));
            errorMsg.append(tr("Process crashed: %1").arg(m_process->errorString()));
        }
        qWarning() << "GalleryDlWorker failed. Exit code:" << exitCode << "Stderr:" << stderrOutput;
        emit finished(m_id, false, tr("gallery-dl failed: %1").arg(errorMsg.isEmpty() ? tr("Unknown error") : errorMsg), QString(), QVariantMap());
        return;
    }

    // Emit final progress before finishing
    emit progressUpdated(m_id, {
        {QStringLiteral("progress"), 100},
        {QStringLiteral("status"), partialSuccess ? tr("Finalizing (with warnings)...") : tr("Finalizing...")}
    });

    const QString outputDirectory = outputDirectoryFromArgs(m_args);

    QString message = partialSuccess ? tr("Gallery download completed with some warnings.") : tr("Download completed successfully.");
    emit finished(m_id, true, message, outputDirectory, QVariantMap());
}

bool GalleryDlWorker::retryWithBrowserCookiesIfAuthenticationRequired(const QString &diagnostic)
{
    if (m_retriedWithBrowserCookies || !m_configManager
        || m_args.contains(QStringLiteral("--cookies-from-browser"))
        || m_args.contains(QStringLiteral("--cookies"))) {
        return false;
    }

    static const QRegularExpression authenticationRegex(
        QStringLiteral("login required|log[ -]?in required|sign[ -]?in required|"
                       "authentication required|not authenticated|unauthorized|http(?: error)? 401|"
                       "cookies? (?:are )?(?:required|needed)|requires? (?:a )?login|"
                       "please (?:log|sign) in"),
        QRegularExpression::CaseInsensitiveOption);
    if (!authenticationRegex.match(diagnostic).hasMatch()) {
        return false;
    }

    QString browser = m_configManager->get(QStringLiteral("General"),
        QStringLiteral("gallery_cookies_from_browser"), QStringLiteral("None")).toString().trimmed();
    if (browser.isEmpty() || browser.compare(QStringLiteral("None"), Qt::CaseInsensitive) == 0) {
        browser = m_configManager->get(QStringLiteral("General"),
            QStringLiteral("cookies_from_browser"), QStringLiteral("None")).toString().trimmed();
    }
    if (browser.isEmpty() || browser.compare(QStringLiteral("None"), Qt::CaseInsensitive) == 0) {
        return false;
    }

    m_retriedWithBrowserCookies = true;
    const qsizetype urlIndex = m_args.isEmpty() ? -1 : m_args.size() - 1;
    if (urlIndex >= 0) {
        m_args.insert(urlIndex, QStringLiteral("--cookies-from-browser"));
        m_args.insert(urlIndex + 1, browser.toLower());
    } else {
        m_args << QStringLiteral("--cookies-from-browser") << browser.toLower();
    }

    qWarning() << "[GalleryDlWorker] Authentication requirement detected for" << m_id
               << "; retrying once with the configured browser cookies.";
    emit progressUpdated(m_id, {
        {QStringLiteral("progress"), -1},
        {QStringLiteral("status"), tr("Sign-in appears to be required; retrying with browser cookies...")}
    });
    start();
    return true;
}

void GalleryDlWorker::onProcessError(QProcess::ProcessError processError)
{
    if (processError == QProcess::FailedToStart) {
        qWarning() << "GalleryDlWorker failed to start process:" << m_process->errorString();
        (void)DownloadTempCleanup::removeEmptyOwnedDirectory(m_id, outputDirectoryFromArgs(m_args));
        emit finished(m_id, false, tr("Failed to start gallery-dl process. Please check if it's installed and in your PATH, or configure the path in settings."), QString(), QVariantMap());
    }
}

QString GalleryDlWorker::resolveExecutablePath(const QString &name) const
{
    // Remove .exe suffix for ProcessUtils
    QString baseName = name;
    if (baseName.endsWith(QStringLiteral(".exe"))) {
        baseName.chop(4);
    }

    ProcessUtils::FoundBinary found = ProcessUtils::findBinary(baseName, m_configManager);

    if (found.source == QStringLiteral("Not Found") || found.source == QStringLiteral("Invalid Custom")) {
        return QString();
    }

    return found.path;
}

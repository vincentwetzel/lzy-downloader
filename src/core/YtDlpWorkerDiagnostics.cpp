#include "YtDlpWorker.h"

#include "core/DownloadTempCleanup.h"

#include <QDebug>
#include <QRegularExpression>
#include <QTimer>

namespace {

const QRegularExpression &fatalDownloadRegex()
{
    static const QRegularExpression regex(
        QStringLiteral("this video is unavailable|"
                       "video unavailable|"
                       "video is private|"
                       "private video|"
                       "this video has been removed|"
                       "this content is no longer available|"
                       "requested tweet is unavailable|"
                       "requested content was removed|"
                       "suspended|"
                       "violating youtube's terms of service|"
                       "not available in your country|"
                       "no video formats found|"
                       "sign in to confirm|"
                       "did not get any data blocks|"
                       "fragment not found|"
                       "error reading header|"
                       "invalid data found when processing input|"
                       "error opening input files|"
                       "no space left on device|"
                       "not enough space|"
                       "disk full|"
                       "error code:\\s*-28|"
                       "errno\\s*28"),
        QRegularExpression::CaseInsensitiveOption);
    return regex;
}

template <typename Predicate>
bool anyDiagnosticMatches(const QStringList &lines, Predicate predicate)
{
    for (const QString &line : lines) {
        if (predicate(line)) {
            return true;
        }
    }
    return false;
}

bool isMissingExternalDownloaderOutputDiagnostic(const QString &diagnostic)
{
    if (!diagnostic.contains(QStringLiteral("Unable to download video"), Qt::CaseInsensitive)
        || !diagnostic.contains(QStringLiteral(".part"), Qt::CaseInsensitive)) {
        return false;
    }

    const bool fileNotFound = diagnostic.contains(QStringLiteral("FileNotFoundError"), Qt::CaseInsensitive)
                              || diagnostic.contains(QStringLiteral("[WinError 2]"), Qt::CaseInsensitive)
                              || diagnostic.contains(QStringLiteral("[WinError 3]"), Qt::CaseInsensitive);
    const bool missingPath = diagnostic.contains(QStringLiteral("cannot find the path specified"), Qt::CaseInsensitive)
                             || diagnostic.contains(QStringLiteral("cannot find the file specified"), Qt::CaseInsensitive)
                             || diagnostic.contains(QStringLiteral("no such file or directory"), Qt::CaseInsensitive);
    return fileNotFound && missingPath;
}

void removeArgumentAndValue(QStringList &arguments, const QString &flag)
{
    qsizetype index = arguments.indexOf(flag);
    while (index >= 0) {
        arguments.removeAt(index);
        if (index < arguments.size()) {
            arguments.removeAt(index);
        }
        index = arguments.indexOf(flag);
    }
}

}

bool YtDlpWorker::isIncompleteMediaDiagnosticLine(const QString &line) const
{
    if (line.isEmpty()) {
        return false;
    }

    if (line.contains(QStringLiteral("did not get any data blocks"), Qt::CaseInsensitive)) {
        return line.startsWith(QStringLiteral("ERROR:"), Qt::CaseInsensitive) ||
               line.startsWith(QStringLiteral("[download]"), Qt::CaseInsensitive);
    }
    if (line.contains(QStringLiteral("fragment not found"), Qt::CaseInsensitive)) {
        return line.startsWith(QStringLiteral("[download]"), Qt::CaseInsensitive) ||
               line.startsWith(QStringLiteral("ERROR:"), Qt::CaseInsensitive);
    }
    if (line.contains(QStringLiteral("error reading header"), Qt::CaseInsensitive)) {
        return line.startsWith(QStringLiteral("[in#"), Qt::CaseInsensitive) ||
               line.startsWith(QStringLiteral("ERROR:"), Qt::CaseInsensitive) ||
               line.contains(QStringLiteral("ffmpeg"), Qt::CaseInsensitive);
    }
    if (line.contains(QStringLiteral("invalid data found when processing input"), Qt::CaseInsensitive)) {
        return line.startsWith(QStringLiteral("[in#"), Qt::CaseInsensitive) ||
               line.startsWith(QStringLiteral("ERROR:"), Qt::CaseInsensitive) ||
               line.contains(QStringLiteral("error opening input"), Qt::CaseInsensitive);
    }
    return false;
}

bool YtDlpWorker::hasFatalDownloadDiagnostic(bool allowRecoveredLiveFragmentErrors) const
{
    const auto recoveredFragmentError = [allowRecoveredLiveFragmentErrors](const QString &line) {
        return allowRecoveredLiveFragmentErrors
               && (line.contains(QStringLiteral("Did not get any data blocks"), Qt::CaseInsensitive)
                   || line.contains(QStringLiteral("fragment not found; Skipping fragment"), Qt::CaseInsensitive));
    };
    const auto hasFatal = [&recoveredFragmentError](const QStringList &lines) {
        return anyDiagnosticMatches(lines, [&recoveredFragmentError](const QString &line) {
            return !recoveredFragmentError(line) && fatalDownloadRegex().match(line).hasMatch();
        });
    };
    const auto hasIncomplete = [this, &recoveredFragmentError](const QStringList &lines) {
        return anyDiagnosticMatches(lines, [this, &recoveredFragmentError](const QString &line) {
            return !recoveredFragmentError(line) && isIncompleteMediaDiagnosticLine(line);
        });
    };
    return hasFatal(m_errorLines.lines()) || hasFatal(m_allOutputLines.lines())
           || hasIncomplete(m_errorLines.lines()) || hasIncomplete(m_allOutputLines.lines());
}

bool YtDlpWorker::hasIncompleteMediaDiagnostic() const
{
    const auto matches = [this](const QString &line) {
        return isIncompleteMediaDiagnosticLine(line);
    };
    return anyDiagnosticMatches(m_errorLines.lines(), matches) || anyDiagnosticMatches(m_allOutputLines.lines(), matches);
}

bool YtDlpWorker::retryWithoutAria2cIfTransientFailure(const QString &diagnostic)
{
    if (m_retriedWithoutAria2c || !m_args.contains(QStringLiteral("--external-downloader"))) {
        return false;
    }

    static const QRegularExpression transientAria2Error(
        QStringLiteral("aria2c exited with code\\s+(?:2|5|6|29)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch errorMatch = transientAria2Error.match(diagnostic);
    static const QRegularExpression aria2CodeOneError(
        QStringLiteral("aria2c exited with code\\s+1\\b"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression aria2ForbiddenResponse(
        QStringLiteral("aria2c exited with code\\s+22\\b"),
        QRegularExpression::CaseInsensitiveOption);
    const bool codeOneFailure = aria2CodeOneError.match(diagnostic).hasMatch();
    static const QRegularExpression forbiddenHttpStatus(QStringLiteral("\\bstatus\\s*=\\s*403\\b"),
                                                        QRegularExpression::CaseInsensitiveOption);
    const bool forbiddenResponseFailure = aria2ForbiddenResponse.match(diagnostic).hasMatch()
                                          && diagnostic.contains(QStringLiteral("The response status is not successful"),
                                                                 Qt::CaseInsensitive)
                                          && forbiddenHttpStatus.match(diagnostic).hasMatch();
    const bool eofFailure = codeOneFailure
                            && diagnostic.contains(QStringLiteral("Got EOF from the server"), Qt::CaseInsensitive);
    const bool unreachableNetworkFailure = codeOneFailure
                                           && diagnostic.contains(QStringLiteral("Network problem has occurred"), Qt::CaseInsensitive)
                                           && diagnostic.contains(QStringLiteral("unreachable network"), Qt::CaseInsensitive);
    const bool missingOutput = isMissingExternalDownloaderOutputDiagnostic(diagnostic);
    if (!errorMatch.hasMatch() && !eofFailure && !unreachableNetworkFailure && !forbiddenResponseFailure
        && !missingOutput) {
        return false;
    }

    if (forbiddenResponseFailure && !m_retriedAria2cForbiddenResponse) {
        m_retriedAria2cForbiddenResponse = true;
        cleanupMetadataSidecarsBeforeStart();
        if (m_process) {
            m_process->setProperty("accumulated_stderr", QString());
        }

        qWarning() << "[YtDlpWorker] aria2c received HTTP 403 for" << m_id
                   << "; retrying once with aria2c after refreshing media metadata.";

        QVariantMap progressData;
        progressData.insert(QStringLiteral("status"),
                            tr("aria2c received an HTTP 403 response; retrying once with a fresh media request..."));
        progressData.insert(QStringLiteral("progress"), -1);
        emit progressUpdated(m_id, progressData);

        QTimer::singleShot(RECOVERY_RETRY_DELAY_MS, this, [this]() {
            if (!m_finishEmitted) {
                cleanupMetadataSidecarsBeforeStart();
                start();
            }
        });
        return true;
    }

    m_retriedWithoutAria2c = true;
    m_recoveryDiagnostic = missingOutput
        ? tr("aria2c returned without the expected temporary media file before native fallback.")
        : eofFailure
            ? tr("aria2c lost the remote connection before native fallback.")
            : unreachableNetworkFailure
                ? tr("aria2c encountered an unreachable network before native fallback.")
                : forbiddenResponseFailure
                        ? tr("aria2c received HTTP 403 again after one aria2c retry.")
                        : tr("aria2c exited with transient error code %1 before native fallback.")
                              .arg(errorMatch.captured(0).section(QLatin1Char(' '), -1));
    removeArgumentAndValue(m_args, QStringLiteral("--external-downloader"));
    removeArgumentAndValue(m_args, QStringLiteral("--external-downloader-args"));

    cleanupMetadataSidecarsBeforeStart();
    if (m_process) {
        m_process->setProperty("accumulated_stderr", QString());
    }

    qWarning() << "[YtDlpWorker] Recoverable aria2c output failure detected for" << m_id
               << "; retrying once with yt-dlp's native downloader.";

    QVariantMap progressData;
    progressData.insert(QStringLiteral("status"),
                        missingOutput
                            ? tr("aria2c did not leave its expected media output; retrying with the native downloader...")
                            : eofFailure
                                ? tr("aria2c lost the remote connection; retrying with the native downloader...")
                                : unreachableNetworkFailure
                                    ? tr("aria2c encountered an unreachable network; retrying with the native downloader...")
                                    : forbiddenResponseFailure
                                        ? tr("aria2c received HTTP 403 again; retrying with the native downloader...")
                                        : tr("aria2c encountered a temporary server or network error; retrying with the native downloader..."));
    progressData.insert(QStringLiteral("progress"), -1);
    emit progressUpdated(m_id, progressData);

    QTimer::singleShot(RECOVERY_RETRY_DELAY_MS, this, [this]() {
        if (!m_finishEmitted) {
            // A short second pass handles Windows scanners or child-process
            // teardown that still held the metadata sidecar during the first
            // cleanup attempt. Media partials are deliberately preserved.
            cleanupMetadataSidecarsBeforeStart();
            start();
        }
    });
    return true;
}

bool YtDlpWorker::retryForRateLimitProxyDisconnect(const QString &diagnostic)
{
    if (m_retriedRateLimitProxyDisconnect) {
        return false;
    }

    static const QRegularExpression proxyDisconnect(
        QStringLiteral("unable to connect to (?:the )?proxy"),
        QRegularExpression::CaseInsensitiveOption);
    if (!proxyDisconnect.match(diagnostic).hasMatch()) {
        return false;
    }

    m_retriedRateLimitProxyDisconnect = true;
    cleanupMetadataSidecarsBeforeStart();
    if (m_process) {
        m_process->setProperty("accumulated_stderr", QString());
    }

    qWarning() << "[YtDlpWorker] The app-managed rate-limit proxy disconnected for" << m_id
               << "; retrying once with the current downloader.";
    QVariantMap progressData;
    progressData.insert(QStringLiteral("status"), tr("The rate-limit proxy disconnected; retrying once..."));
    progressData.insert(QStringLiteral("progress"), -1);
    emit progressUpdated(m_id, progressData);

    QTimer::singleShot(RECOVERY_RETRY_DELAY_MS, this, [this]() {
        if (!m_finishEmitted) {
            cleanupMetadataSidecarsBeforeStart();
            start();
        }
    });
    return true;
}

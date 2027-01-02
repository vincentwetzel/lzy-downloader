#include "DownloadManager.h"

#include "DownloadQueueManager.h"
#include "utils/ExtractorJsonParser.h"
#include <QMetaObject>

bool DownloadManager::tryPivotDownload(const QString &id, const QString &failureMessage, bool fromGallery)
{
    if (!m_extractorJsonParser || !m_queueManager || m_isShuttingDown || !m_activeItems.contains(id)) {
        return false;
    }

    const DownloadItem activeItem = m_activeItems.value(id);
    if (activeItem.options.value(QStringLiteral("has_pivoted")).toBool()) {
        return false;
    }

    const QString normalizedMessage = failureMessage.toCaseFolded();
    const QString currentType = activeItem.options.value(QStringLiteral("type")).toString();
    const QString targetType = fromGallery ? QStringLiteral("video") : QStringLiteral("gallery");
    const bool typeCanPivot = fromGallery
        ? currentType == QStringLiteral("gallery")
        : (currentType == QStringLiteral("video") || currentType == QStringLiteral("audio"));
    const bool triggerMatches = fromGallery
        ? normalizedMessage.contains(QStringLiteral("no suitable extractor"))
        : (normalizedMessage.contains(QStringLiteral("unsupported url"))
           || normalizedMessage.contains(QStringLiteral("no video formats found"))
           || normalizedMessage.contains(QStringLiteral("no video in this post")));
    if (!typeCanPivot || !triggerMatches) {
        return false;
    }

    const QJsonObject targetExtractors = fromGallery
        ? m_extractorJsonParser->getYtDlpExtractors()
        : m_extractorJsonParser->getGalleryDlExtractors();
    if (targetExtractors.isEmpty()
        || !ExtractorJsonParser::extractorMatchesUrl(targetExtractors, activeItem.url)) {
        return false;
    }

    DownloadItem pivotedItem = m_activeItems.take(id);
    pivotedItem.options.insert(QStringLiteral("type"), targetType);
    pivotedItem.options.insert(QStringLiteral("has_pivoted"), true);
    pivotedItem.options.remove(QStringLiteral("is_failed"));
    pivotedItem.options.remove(QStringLiteral("is_stopped"));
    adjustActiveDownloadCount(-1);

    // Reuse the existing row and ID so UI/API clients see this as the same job.
    // Queue insertion schedules worker admission through the normal manager path.
    m_queueManager->enqueueDownload(pivotedItem, false);
    emit downloadProgress(id, {{QStringLiteral("status"),
                                fromGallery ? tr("Pivoting to Video Download...")
                                            : tr("Pivoting to Gallery Download...")}});
    m_queueManager->saveQueueStateAsync(m_activeItems);
    return true;
}

void DownloadManager::onYtDlpErrorDetected(const QString &id, const QString &errorType,
                                           const QString &userMessage, const QString &rawError)
{
    if (!m_activeItems.contains(id)) {
        qWarning() << "onYtDlpErrorDetected called for inactive/unknown ID:" << id;
        return;
    }

    QVariantMap itemData;
    const DownloadItem &item = m_activeItems.value(id);
    const QString downloadType = item.options.value(QStringLiteral("type")).toString();
    const bool canFallBackToGallery = errorType == QStringLiteral("no_video_formats")
        && !item.options.value(QStringLiteral("has_pivoted")).toBool()
        && (downloadType == QStringLiteral("video") || downloadType == QStringLiteral("audio"))
        && m_extractorJsonParser
        && ExtractorJsonParser::extractorMatchesUrl(
            m_extractorJsonParser->getGalleryDlExtractors(), item.url);
    if (canFallBackToGallery) {
        qInfo() << "Suppressing yt-dlp no-video popup because gallery-dl fallback is available for" << id;
        return;
    }

    itemData.insert(QStringLiteral("id"), item.id);
    itemData.insert(QStringLiteral("url"), item.url);
    itemData.insert(QStringLiteral("options"), item.options);
    itemData.insert(QStringLiteral("playlistIndex"), item.playlistIndex);
    QMetaObject::invokeMethod(this, [this, id, errorType, userMessage, rawError, itemData]() {
        emit ytDlpErrorPopupRequested(id, errorType, userMessage, rawError, itemData);
    }, Qt::QueuedConnection);
}

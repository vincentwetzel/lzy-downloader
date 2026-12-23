#pragma once

#include <QUrl>
#include <QString>

namespace DownloadHistoryThumbnailPath {
inline QString applyCacheResult(const QString &existingPath, const QString &cachedPath)
{
    return cachedPath.isEmpty() ? existingPath : cachedPath;
}

inline QString nonInteractiveReference(const QString &candidate)
{
    const QUrl url(candidate);
    if (url.isValid() && !url.host().isEmpty()
        && (url.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0
            || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0)) {
        return url.toString(QUrl::FullyEncoded);
    }
    return QString();
}
}

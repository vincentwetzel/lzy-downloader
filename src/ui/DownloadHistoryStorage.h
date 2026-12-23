#pragma once

#include "DownloadHistoryTab.h"

namespace DownloadHistoryStorage {
constexpr int MAX_ITEMS = 500;
LoadedHistory loadHistoryFromPath(const QString &path);
bool saveHistoryToPath(const QString &path, const QList<HistoryItemData> &items);
QSet<QString> legacyThumbnailPathsForIds(const QString &directory, const QSet<QString> &ids);
QSet<QString> pruneCache(const QString &directory, QSet<QString> retiredPaths, const QSet<QString> &retainedPaths,
                         QSet<QString> retiredIds, const QSet<QString> &retainedIds, const QString &currentSession);
}

#pragma once

#include "DownloadHistoryTab.h"

namespace DownloadHistoryStorage {
constexpr int MAX_ITEMS = 500;
LoadedHistory loadHistoryFromPath(const QString &path);
bool saveHistoryToPath(const QString &path, const QList<HistoryItemData> &items);
QSet<QString> pruneCache(const QString &directory, QSet<QString> retiredPaths, const QSet<QString> &retainedPaths,
                         const QString &currentSession);
}

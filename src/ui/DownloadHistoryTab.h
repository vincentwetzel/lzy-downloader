#pragma once

#include <QList>
#include <QMultiHash>
#include <QSet>
#include <QThreadPool>
#include <QWidget>

class DownloadHistoryList;
class ConfigManager;
template<class T> class QFutureWatcher;

struct HistoryItemData {
    QString id;
    QString title;
    QString url;
    QString filePath;
    QString timestamp;
    QString thumbnailPath;
    qint64 totalBytes = 0;
    QString duration;
    QString galleryPreviewPath;
};

struct LoadedHistory {
    QList<HistoryItemData> items;
    QSet<QString> trimmedPaths;
    QSet<QString> trimmedIds;
    bool readable = false;
    bool trimmed = false;
};

class DownloadHistoryTab : public QWidget {
    Q_OBJECT
public:
    explicit DownloadHistoryTab(QWidget *parent = nullptr, ConfigManager *config = nullptr);
    ~DownloadHistoryTab() override;

    void loadHistory(const QString &filePath);
    void saveHistory();
    void loadHistoryAsync(const QString &filePath);
    void updateThumbnail(const QString &id, const QString &thumbnailPath);
    void setRenderingEnabled(bool enabled);
    QString allocateCachePath(const QString &id, const QString &suffix);
    void releaseCachePaths(const QString &id);

public slots:
    void addHistoryItem(const HistoryItemData &data);
    void clearHistory();

private:
    void beginLoad(const QString &path);
    void finishPendingLoad();
    void finishLoad(LoadedHistory loaded);
    void saveHistoryAsync();
    void startWrite(bool writeJson = true);
    void collectWriteResult();
    void flushWrites();

    QThreadPool m_thumbnailPool;
    QString m_historyFilePath;
    QList<HistoryItemData> m_historyItems;
    DownloadHistoryList *m_list;
    const QString m_cacheSession;
    QMultiHash<QString, QString> m_activeCachePaths;
    QSet<QString> m_retiredPaths;
    QSet<QString> m_retiredIds;
    bool m_renderingEnabled = true;
    bool m_clearDuringLoad = false;
    bool m_dirty = false;
    bool m_checkInterruptedCopies = false;
    QFutureWatcher<LoadedHistory> *m_load = nullptr;
    QFutureWatcher<QSet<QString>> *m_writer = nullptr;
};

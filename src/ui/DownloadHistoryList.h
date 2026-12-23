#pragma once

#include <QTableWidget>
#include <QSet>
#include <QTimer>

class QThreadPool;
class ConfigManager;
struct HistoryItemData;

/** Materializes interactive rows only around the visible portion of the history. */
class DownloadHistoryList : public QTableWidget {
public:
    DownloadHistoryList(const QList<HistoryItemData> &items, QThreadPool *pool, ConfigManager *config, QWidget *parent);
    void refresh(bool enabled);
    void updateThumbnail(const QString &id, const QString &path);

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateVisibleRows();
    const QList<HistoryItemData> &m_items;
    QThreadPool *m_pool;
    QSet<int> m_visibleRows;
    QTimer m_refresh;
    QString m_ffmpegPath;
};

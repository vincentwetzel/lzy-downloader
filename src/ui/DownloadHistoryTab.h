#pragma once

#include <QWidget>
#include <QString>
#include <QList>
#include <QFutureWatcher>
#include <QThreadPool>

class QVBoxLayout;
class QScrollArea;
class QResizeEvent;
class QShowEvent;

struct HistoryItemData {
    QString id;
    QString title;
    QString url;
    QString filePath;
    QString timestamp;
    QString thumbnailPath;
    qint64 totalBytes = 0;
    QString duration;
};

class DownloadHistoryTab : public QWidget {
    Q_OBJECT
public:
    explicit DownloadHistoryTab(QWidget *parent = nullptr);
    ~DownloadHistoryTab() override;

    void loadHistory(const QString &filePath);
    void loadHistoryAsync(const QString &filePath);
    void saveHistory() const;
    void updateThumbnail(const QString &id, const QString &thumbnailPath);
    void setRenderingEnabled(bool enabled);

public slots:
    void addHistoryItem(const HistoryItemData &data);
    void clearHistory();

private:
    void saveHistoryAsync();
    void startHistorySave(const QString &path, const QList<HistoryItemData> &items);
    void rebuildHistoryRows();
    void appendHistoryRows(int generation);
    void updateHistoryContentHeight();

    QScrollArea *m_scrollArea;
    QWidget *m_scrollWidget;
    QVBoxLayout *m_listLayout;

    QString m_historyFilePath;
    QList<HistoryItemData> m_historyItems;
    QList<HistoryItemData> m_historyRenderItems;
    int m_historyRenderIndex = 0;
    int m_historyRenderTarget = 0;
    int m_historyRenderedCount = 0;
    int m_historyRenderGeneration = 0;
    bool m_renderingEnabled = true;
    bool m_historyRenderScheduled = false;
    QThreadPool m_thumbnailPool;
    QFutureWatcher<void> *m_historySaveWatcher = nullptr;
    bool m_hasPendingHistorySave = false;
    QString m_pendingHistoryPath;
    QList<HistoryItemData> m_pendingHistoryItems;

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
};

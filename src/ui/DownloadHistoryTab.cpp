#include "DownloadHistoryTab.h"
#include "DownloadHistoryStorage.h"
#include "DownloadHistoryList.h"

#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QUuid>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <utility>

DownloadHistoryTab::DownloadHistoryTab(QWidget *parent, ConfigManager *config) : QWidget(parent),
    m_cacheSession(QUuid::createUuid().toString(QUuid::WithoutBraces)) {
    m_thumbnailPool.setMaxThreadCount(2);
    m_thumbnailPool.setThreadPriority(QThread::LowestPriority);
    m_thumbnailPool.setExpiryTimeout(30000);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    
    // Controls Layout
    QHBoxLayout *controlsLayout = new QHBoxLayout();
    QLabel *titleLabel = new QLabel(tr("<b>Download History</b>"), this);
    QPushButton *clearBtn = new QPushButton(tr("Clear History"), this);
    clearBtn->setToolTip(tr("Clear all history entries (does not delete downloaded files)"));
    
    connect(clearBtn, &QPushButton::clicked, this, &DownloadHistoryTab::clearHistory);
    
    controlsLayout->addWidget(titleLabel);
    controlsLayout->addStretch();
    controlsLayout->addWidget(clearBtn);
    
    mainLayout->addLayout(controlsLayout);
    
    m_list = new DownloadHistoryList(m_historyItems, &m_thumbnailPool, config, this);
    mainLayout->addWidget(m_list, 1);
}

DownloadHistoryTab::~DownloadHistoryTab()
{
    finishPendingLoad();
    flushWrites();
}

void DownloadHistoryTab::finishPendingLoad()
{
    if (m_load) {
        m_load->waitForFinished();
        auto loaded = m_load->result();
        delete std::exchange(m_load, nullptr);
        finishLoad(std::move(loaded));
    }
}

void DownloadHistoryTab::flushWrites()
{
    while (m_writer) {
        m_writer->waitForFinished();
        collectWriteResult();
        if (m_dirty) startWrite();
    }
}

void DownloadHistoryTab::beginLoad(const QString &path)
{
    finishPendingLoad();
    flushWrites();
    m_historyFilePath = path;
    m_historyItems.clear();
    m_retiredPaths.clear();
    m_retiredIds.clear();
    m_clearDuringLoad = false;
    m_list->refresh(m_renderingEnabled);
}

void DownloadHistoryTab::saveHistory()
{
    finishPendingLoad();
    saveHistoryAsync();
    flushWrites();
}

void DownloadHistoryTab::loadHistory(const QString &path)
{
    beginLoad(path);
    finishLoad(DownloadHistoryStorage::loadHistoryFromPath(path));
}

void DownloadHistoryTab::loadHistoryAsync(const QString &path)
{
    beginLoad(path);
    m_load = new QFutureWatcher<LoadedHistory>(this);
    connect(m_load, &QFutureWatcher<LoadedHistory>::finished, this, [this]() {
        auto *watcher = std::exchange(m_load, nullptr);
        watcher->deleteLater();
        finishLoad(watcher->result());
    });
    m_load->setFuture(QtConcurrent::run(DownloadHistoryStorage::loadHistoryFromPath, path));
}

void DownloadHistoryTab::finishLoad(LoadedHistory loaded)
{
    m_retiredPaths.unite(loaded.trimmedPaths);
    m_retiredIds.unite(loaded.trimmedIds);
    if (m_clearDuringLoad) {
        for (const auto &item : loaded.items) {
            m_retiredPaths.insert(item.thumbnailPath);
            m_retiredIds.insert(item.id);
        }
    } else {
        m_historyItems.append(loaded.items);
        while (m_historyItems.size() > DownloadHistoryStorage::MAX_ITEMS) {
            const HistoryItemData evicted = m_historyItems.takeLast();
            m_retiredPaths.insert(evicted.thumbnailPath);
            m_retiredIds.insert(evicted.id);
        }
    }
    m_list->refresh(m_renderingEnabled);
    m_checkInterruptedCopies = loaded.readable;
    if (m_dirty || loaded.trimmed || loaded.readable) startWrite(m_dirty || loaded.trimmed);
}

void DownloadHistoryTab::setRenderingEnabled(bool enabled)
{
    if (m_renderingEnabled == enabled) return;
    m_renderingEnabled = enabled;
    m_list->refresh(enabled);
}

QString DownloadHistoryTab::allocateCachePath(const QString &id, const QString &suffix)
{
    static const QRegularExpression extension(QStringLiteral("^[a-z0-9]{1,8}$"));
    const QString safeSuffix = extension.match(suffix).hasMatch() ? suffix : QStringLiteral("jpg");
    const QString name = QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral("_history-")
        + m_cacheSession + QLatin1Char('.') + safeSuffix;
    const QString path = QFileInfo(m_historyFilePath).dir().filePath(QStringLiteral("thumbnails/") + name);
    m_activeCachePaths.insert(id, path);
    return path;
}

void DownloadHistoryTab::releaseCachePaths(const QString &id)
{
    const auto paths = m_activeCachePaths.values(id);
    if (paths.isEmpty()) return;
    m_activeCachePaths.remove(id);
    for (const QString &path : paths) m_retiredPaths.insert(path);
    saveHistoryAsync();
}

void DownloadHistoryTab::updateThumbnail(const QString &id, const QString &path)
{
    bool changed = false;
    for (HistoryItemData &item : m_historyItems) {
        if (item.id == id && item.thumbnailPath != path) {
            m_retiredPaths.insert(item.thumbnailPath);
            item.thumbnailPath = path;
            changed = true;
        }
    }
    if (!changed) return;
    m_list->updateThumbnail(id, path);
    saveHistoryAsync();
}

void DownloadHistoryTab::saveHistoryAsync()
{
    m_dirty = true;
    if (!m_load && !m_writer && !m_historyFilePath.isEmpty()) startWrite();
}

void DownloadHistoryTab::collectWriteResult()
{
    auto *writer = std::exchange(m_writer, nullptr);
    disconnect(writer, nullptr, this, nullptr);
    m_retiredPaths.unite(writer->result());
    writer->deleteLater();
}

void DownloadHistoryTab::startWrite(bool writeJson)
{
    m_dirty = false;
    auto retired = std::exchange(m_retiredPaths, {});
    const auto retiredIds = std::exchange(m_retiredIds, {});
    QSet<QString> retained;
    QSet<QString> retainedIds;
    for (const QString &path : std::as_const(m_activeCachePaths)) retained.insert(path);
    const QString reconcile = std::exchange(m_checkInterruptedCopies, false) ? m_cacheSession : QString();
    m_writer = new QFutureWatcher<QSet<QString>>(this);
    connect(m_writer, &QFutureWatcher<QSet<QString>>::finished, this, [this]() {
        collectWriteResult();
        if (m_dirty) startWrite();
    });
    m_writer->setFuture(QtConcurrent::run([path = m_historyFilePath, items = m_historyItems, retained,
                                          retired, retiredIds, retainedIds, reconcile, writeJson]() mutable {
        const QString cacheDirectory = QFileInfo(path).dir().filePath(QStringLiteral("thumbnails"));
        retired.unite(DownloadHistoryStorage::legacyThumbnailPathsForIds(cacheDirectory, retiredIds));
        if (writeJson && !DownloadHistoryStorage::saveHistoryToPath(path, items)) {
            return retired;
        }
        for (const HistoryItemData &item : items) {
            retained.insert(item.thumbnailPath);
            retainedIds.insert(item.id);
        }
        return DownloadHistoryStorage::pruneCache(cacheDirectory, retired, retained, retiredIds, retainedIds, reconcile);
    }));
}

void DownloadHistoryTab::addHistoryItem(const HistoryItemData &data)
{
    m_historyItems.prepend(data);
    if (m_historyItems.size() > DownloadHistoryStorage::MAX_ITEMS) {
        const HistoryItemData evicted = m_historyItems.takeLast();
        m_retiredPaths.insert(evicted.thumbnailPath);
        m_retiredIds.insert(evicted.id);
    }
    m_list->refresh(m_renderingEnabled);
    saveHistoryAsync();
}

void DownloadHistoryTab::clearHistory()
{
    m_clearDuringLoad = m_load != nullptr;
    for (const auto &item : std::as_const(m_historyItems)) {
        m_retiredPaths.insert(item.thumbnailPath);
        m_retiredIds.insert(item.id);
    }
    m_historyItems.clear();
    m_list->refresh(m_renderingEnabled);
    saveHistoryAsync();
}

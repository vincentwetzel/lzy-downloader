#include "DownloadHistoryTab.h"
#include "DownloadHistoryStorage.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QFrame>
#include <QPixmap>
#include <QImageReader>
#include <QDesktopServices>
#include <QUrl>
#include <QFileInfo>
#include <QPushButton>
#include <QDateTime>
#include <QPalette>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShowEvent>
#include <QTimer>
#include <QThread>
#include <QRunnable>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>
#include <functional>
#include <utility>

namespace {
constexpr int HISTORY_RENDER_BATCH_SIZE = 2;
constexpr int HISTORY_RENDER_INTERVAL_MS = 16;

void decodeAndApplyThumbnail(QThreadPool *pool, const QString &thumbnailPath,
                             QLabel *thumbnailLabel, std::function<QImage()> decode)
{
    if (!pool || !thumbnailLabel) {
        return;
    }

    QPointer<QLabel> label(thumbnailLabel);
    QCoreApplication *application = QCoreApplication::instance();
    pool->start(QRunnable::create([thumbnailPath, label, application, decode = std::move(decode)]() {
        QImage image = decode();
        if (!image.isNull()) {
            image = image.scaled(QSize(120, 68), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        if (!application) {
            return;
        }
        QMetaObject::invokeMethod(application, [label, image, thumbnailPath]() {
            if (!label || label->property("thumbnailPath").toString() != thumbnailPath) {
                return;
            }
            if (!image.isNull()) {
                label->setPixmap(QPixmap::fromImage(image));
            } else {
                label->setText(QObject::tr("No Image"));
            }
        }, Qt::QueuedConnection);
    }), static_cast<int>(QThread::LowestPriority));
}
}

// A widget to represent a single history item
class DownloadHistoryItemWidget : public QFrame {
public:
    explicit DownloadHistoryItemWidget(const HistoryItemData &data, QThreadPool *thumbnailPool,
                                       QWidget *parent = nullptr)
        : QFrame(parent), m_thumbnailPool(thumbnailPool) {
        setProperty("historyId", data.id);
        setFrameShape(QFrame::StyledPanel);
        setFrameShadow(QFrame::Raised);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        QHBoxLayout *mainLayout = new QHBoxLayout(this);
        // Thumbnail
        QLabel *thumbnailLabel = new QLabel(this);
        thumbnailLabel->setObjectName(QStringLiteral("thumbnailLabel"));
        thumbnailLabel->setProperty("thumbnailPath", data.thumbnailPath);
        thumbnailLabel->setFixedSize(120, 68);
        thumbnailLabel->setAlignment(Qt::AlignCenter);
        if (!data.thumbnailPath.isEmpty()) {
            if (data.thumbnailPath.startsWith(QStringLiteral("http://")) || data.thumbnailPath.startsWith(QStringLiteral("https://"))) {
                QNetworkAccessManager *manager = qApp->findChild<QNetworkAccessManager*>(QStringLiteral("sharedThumbnailManager"));
                if (!manager) {
                    manager = new QNetworkAccessManager(qApp);
                    manager->setObjectName(QStringLiteral("sharedThumbnailManager"));
                }
                QNetworkRequest request(QUrl(data.thumbnailPath));
                request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
                request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("LzyDownloader"));
                request.setTransferTimeout(15000);
                QNetworkReply *reply = manager->get(request);
                connect(reply, &QNetworkReply::finished, reply, &QNetworkReply::deleteLater);
                connect(reply, &QNetworkReply::finished, this, [this, thumbnailLabel, reply, thumbnailPath = data.thumbnailPath]() {
                    if (reply->error() == QNetworkReply::NoError) {
                        const QByteArray imageData = reply->readAll();
                        decodeAndApplyThumbnail(m_thumbnailPool, thumbnailPath, thumbnailLabel,
                                                [imageData]() { return QImage::fromData(imageData); });
                    } else {
                        thumbnailLabel->setText(tr("No Image"));
                    }
                });
            } else if (!data.thumbnailPath.isEmpty()) {
                loadThumbnailAsync(data.thumbnailPath, thumbnailLabel);
            } else {
                thumbnailLabel->setText(tr("No Image"));
            }
        } else {
            thumbnailLabel->setText(tr("No Image"));
        }
        mainLayout->addWidget(thumbnailLabel);
        // Info Layout
        QVBoxLayout *infoLayout = new QVBoxLayout();
        QLabel *titleLabel = new QLabel(data.title.isEmpty() ? tr("Unknown Title") : data.title, this);
        titleLabel->setMinimumWidth(0);
        titleLabel->setTextFormat(Qt::PlainText);
        QFont titleFont = titleLabel->font();
        titleFont.setBold(true);
        titleLabel->setFont(titleFont);
        titleLabel->setWordWrap(true);
        QLabel *urlLabel = new QLabel(this);
        urlLabel->setMinimumWidth(0);
        urlLabel->setWordWrap(true);
        const QUrl sourceUrl(data.url);
        const bool canOpenSourceUrl = sourceUrl.isValid()
            && !sourceUrl.scheme().isEmpty()
            && !sourceUrl.host().isEmpty()
            && (sourceUrl.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0
                || sourceUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0);
        if (canOpenSourceUrl) {
            const QString escapedUrl = data.url.toHtmlEscaped();
            urlLabel->setText(QStringLiteral("<a href=\"%1\">%1</a>").arg(escapedUrl));
            urlLabel->setTextFormat(Qt::RichText);
            urlLabel->setOpenExternalLinks(true);
            urlLabel->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
            urlLabel->setCursor(Qt::PointingHandCursor);
            urlLabel->setToolTip(tr("Open the original source URL"));
        } else {
            urlLabel->setText(data.url);
            urlLabel->setTextFormat(Qt::PlainText);
            urlLabel->setToolTip(tr("Original source URL is unavailable"));
        }
        QFont urlFont = urlLabel->font();
        urlFont.setPointSize(qMax(8, urlFont.pointSize() - 1));
        urlLabel->setFont(urlFont);
        QString sizeStr = data.totalBytes > 0 ? tr("%1 MB").arg(QString::number(data.totalBytes / (1024.0 * 1024.0), 'f', 2)) : tr("Unknown Size");
        QString detailsText;
        if (!data.duration.isEmpty()) {
            detailsText = tr("%1 • %2 • %3").arg(data.timestamp, sizeStr, data.duration);
        } else {
            detailsText = tr("%1 • %2").arg(data.timestamp, sizeStr);
        }
        QLabel *detailsLabel = new QLabel(detailsText, this);

        infoLayout->addWidget(titleLabel);
        infoLayout->addWidget(urlLabel);
        infoLayout->addWidget(detailsLabel);
        infoLayout->addStretch();
        mainLayout->addLayout(infoLayout, 1);
        // Action Buttons
        QVBoxLayout *actionLayout = new QVBoxLayout();
        QPushButton *openFileBtn = new QPushButton(tr("Open File"), this);
        openFileBtn->setToolTip(tr("Open the downloaded file"));
        connect(openFileBtn, &QPushButton::clicked, this, [data, this]() {
            if (QFileInfo::exists(data.filePath)) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(data.filePath));
            }
        });
        
        QPushButton *openFolderBtn = new QPushButton(tr("Open Folder"), this);
        openFolderBtn->setToolTip(tr("Open the folder containing the file"));
        connect(openFolderBtn, &QPushButton::clicked, this, [data, this]() {
            QFileInfo fi(data.filePath);
            if (fi.exists()) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absolutePath()));
            }
        });
        
        actionLayout->addWidget(openFileBtn);
        actionLayout->addWidget(openFolderBtn);
        actionLayout->addStretch();
        
        mainLayout->addLayout(actionLayout);
    }

    void updateThumbnail(const QString &thumbnailPath)
    {
        if (thumbnailPath.isEmpty()) {
            return;
        }

        QLabel *thumbnailLabel = findChild<QLabel *>(QStringLiteral("thumbnailLabel"));
        if (!thumbnailLabel) {
            return;
        }

        thumbnailLabel->setProperty("thumbnailPath", thumbnailPath);
        loadThumbnailAsync(thumbnailPath, thumbnailLabel);
    }

private:
    void loadThumbnailAsync(const QString &thumbnailPath, QLabel *thumbnailLabel)
    {
        decodeAndApplyThumbnail(m_thumbnailPool, thumbnailPath, thumbnailLabel, [thumbnailPath]() {
            QImageReader reader(thumbnailPath);
            reader.setAutoTransform(true);
            return reader.read();
        });
    }

    QThreadPool *m_thumbnailPool;
};

DownloadHistoryTab::DownloadHistoryTab(QWidget *parent) : QWidget(parent) {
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
    
    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidgetResizable(false);
    m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    m_scrollWidget = new QWidget(m_scrollArea);
    m_listLayout = new QVBoxLayout(m_scrollWidget);
    m_listLayout->setAlignment(Qt::AlignTop);
    m_listLayout->setSpacing(8);
    
    m_scrollArea->setWidget(m_scrollWidget);
    mainLayout->addWidget(m_scrollArea, 1);

    m_historySaveWatcher = new QFutureWatcher<void>(this);
    connect(m_historySaveWatcher, &QFutureWatcher<void>::finished, this, [this]() {
        if (!m_hasPendingHistorySave) {
            return;
        }
        const QString path = m_pendingHistoryPath;
        const QList<HistoryItemData> items = std::move(m_pendingHistoryItems);
        m_pendingHistoryPath.clear();
        m_hasPendingHistorySave = false;
        startHistorySave(path, items);
    });
}

DownloadHistoryTab::~DownloadHistoryTab()
{
    if (m_historySaveWatcher && m_historySaveWatcher->isRunning()) {
        m_historySaveWatcher->waitForFinished();
    }
    if (m_hasPendingHistorySave) {
        DownloadHistoryStorage::saveHistoryToPath(m_pendingHistoryPath, m_pendingHistoryItems);
    }
}

void DownloadHistoryTab::loadHistory(const QString &filePath) {
    m_historyFilePath = filePath;
    m_historyItems = DownloadHistoryStorage::loadHistoryFromPath(filePath);
    rebuildHistoryRows();
}

void DownloadHistoryTab::loadHistoryAsync(const QString &filePath) {
    m_historyFilePath = filePath;
    auto *watcher = new QFutureWatcher<QList<HistoryItemData>>(this);
    connect(watcher, &QFutureWatcher<QList<HistoryItemData>>::finished, this, [this, watcher]() {
        m_historyItems = watcher->result();
        watcher->deleteLater();
        rebuildHistoryRows();
    });
    watcher->setFuture(QtConcurrent::run(DownloadHistoryStorage::loadHistoryFromPath, filePath));
}

void DownloadHistoryTab::setRenderingEnabled(bool enabled)
{
    if (m_renderingEnabled == enabled) {
        return;
    }
    m_renderingEnabled = enabled;
    ++m_historyRenderGeneration;
    if (enabled) {
        rebuildHistoryRows();
    } else {
        m_historyRenderItems.clear();
        m_historyRenderIndex = 0;
        m_historyRenderTarget = 0;
        m_historyRenderedCount = 0;
        m_historyRenderScheduled = false;
        m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_scrollArea->setMinimumHeight(0);
        m_scrollArea->setMaximumHeight(QWIDGETSIZE_MAX);
        m_scrollWidget->setMinimumHeight(0);
        m_scrollWidget->setMaximumHeight(QWIDGETSIZE_MAX);
        QLayoutItem *item;
        while ((item = m_listLayout->takeAt(0)) != nullptr) {
            if (item->widget()) {
                delete item->widget();
            }
            delete item;
        }
        updateHistoryContentHeight();
    }
}
void DownloadHistoryTab::rebuildHistoryRows()
{
    ++m_historyRenderGeneration;
    m_historyRenderScheduled = false;
    if (!m_renderingEnabled) {
        return;
    }

    QLayoutItem *item;
    while ((item = m_listLayout->takeAt(0)) != nullptr) {
        if (item->widget()) {
            item->widget()->deleteLater();
        }
        delete item;
    }
    m_historyRenderItems = m_historyItems;
    m_historyRenderIndex = 0;
    m_historyRenderedCount = 0;
    m_historyRenderTarget = m_historyRenderItems.size();
    m_scrollArea->setMinimumHeight(0);
    m_scrollArea->setMaximumHeight(QWIDGETSIZE_MAX);
    m_scrollWidget->setMinimumHeight(0);
    m_scrollWidget->setMaximumHeight(QWIDGETSIZE_MAX);
    // Reserve the scrollbar width before rows are measured so wrapped titles
    // do not all reflow when the growing history first becomes scrollable.
    m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    if (m_historyRenderTarget > 0) {
        m_historyRenderScheduled = true;
        appendHistoryRows(m_historyRenderGeneration);
    } else {
        m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        updateHistoryContentHeight();
    }
}

void DownloadHistoryTab::appendHistoryRows(int generation)
{
    if (!m_renderingEnabled || generation != m_historyRenderGeneration) {
        return;
    }

    for (int count = 0;
         count < HISTORY_RENDER_BATCH_SIZE && m_historyRenderIndex < m_historyRenderTarget;
         ++count, ++m_historyRenderIndex) {
        auto *itemWidget = new DownloadHistoryItemWidget(
            m_historyRenderItems[m_historyRenderIndex], &m_thumbnailPool, m_scrollWidget);
        m_listLayout->insertWidget(m_historyRenderedCount, itemWidget);
        ++m_historyRenderedCount;
    }
    updateHistoryContentHeight();
    if (m_historyRenderIndex < m_historyRenderTarget) {
        QTimer::singleShot(HISTORY_RENDER_INTERVAL_MS, this,
                           [this, generation]() { appendHistoryRows(generation); });
    } else {
        m_historyRenderScheduled = false;
        m_historyRenderItems.clear();
        updateHistoryContentHeight();
        QTimer::singleShot(0, this, [this, generation]() {
            if (generation == m_historyRenderGeneration
                && m_scrollArea->verticalScrollBar()->maximum() == 0) {
                m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            }
        });
    }
}

void DownloadHistoryTab::updateHistoryContentHeight()
{
    const int contentWidth = qMax(0, m_scrollArea->viewport()->width());
    m_scrollWidget->resize(contentWidth, m_scrollWidget->height());
    m_listLayout->activate();
    const auto margins = m_listLayout->contentsMargins();
    int contentHeight = margins.top() + margins.bottom();
    int rowCount = 0;
    for (int index = 0; index < m_listLayout->count(); ++index) {
        QWidget *row = m_listLayout->itemAt(index)->widget();
        if (row) {
            contentHeight += row->sizeHint().height();
            ++rowCount;
        }
    }
    contentHeight += qMax(0, rowCount - 1) * qMax(0, m_listLayout->spacing());
    m_scrollWidget->resize(contentWidth, qMax(0, contentHeight));
}

void DownloadHistoryTab::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (!m_historyRenderScheduled) {
        updateHistoryContentHeight();
    }
}

void DownloadHistoryTab::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_historyRenderScheduled) {
        updateHistoryContentHeight();
    }
}

void DownloadHistoryTab::saveHistory() const {
    DownloadHistoryStorage::saveHistoryToPath(m_historyFilePath, m_historyItems);
}

void DownloadHistoryTab::updateThumbnail(const QString &id, const QString &thumbnailPath)
{
    const auto updateSnapshot = [&id, &thumbnailPath](QList<HistoryItemData> &items) {
        for (HistoryItemData &item : items) {
            if (item.id == id) {
                item.thumbnailPath = thumbnailPath;
            }
        }
    };
    updateSnapshot(m_historyItems);
    updateSnapshot(m_historyRenderItems);
    saveHistoryAsync();

    for (QFrame *frame : m_scrollWidget->findChildren<QFrame *>()) {
        if (frame->property("historyId").toString() == id) {
            static_cast<DownloadHistoryItemWidget *>(frame)->updateThumbnail(thumbnailPath);
            break;
        }
    }
}

void DownloadHistoryTab::saveHistoryAsync()
{
    if (m_historyFilePath.isEmpty() || !m_historySaveWatcher) {
        return;
    }

    if (m_historySaveWatcher->isRunning()) {
        m_pendingHistoryPath = m_historyFilePath;
        m_pendingHistoryItems = m_historyItems;
        m_hasPendingHistorySave = true;
        return;
    }

    startHistorySave(m_historyFilePath, m_historyItems);
}

void DownloadHistoryTab::startHistorySave(const QString &path, const QList<HistoryItemData> &items)
{
    m_historySaveWatcher->setFuture(QtConcurrent::run([path, items]() {
        DownloadHistoryStorage::saveHistoryToPath(path, items);
    }));
}

void DownloadHistoryTab::addHistoryItem(const HistoryItemData &data) {
    m_historyItems.insert(0, data);
    if (m_historyItems.size() > 500) {
        m_historyItems.removeLast();
    }
    saveHistoryAsync();

    if (m_renderingEnabled) {
        DownloadHistoryItemWidget *itemWidget = new DownloadHistoryItemWidget(
            data, &m_thumbnailPool, m_scrollWidget);
        // Insert at index 0 so newest items appear at the top
        m_listLayout->insertWidget(0, itemWidget);
        ++m_historyRenderedCount;
    }

    while (m_renderingEnabled && m_listLayout->count() > 500) {
        QLayoutItem *item = m_listLayout->takeAt(m_listLayout->count() - 1);
        if (item && item->widget()) {
            item->widget()->deleteLater();
        }
        delete item;
        m_historyRenderedCount = qMax(0, m_historyRenderedCount - 1);
    }
    if (m_renderingEnabled) {
        if (!m_historyRenderScheduled) {
            updateHistoryContentHeight();
        }
    }
}

void DownloadHistoryTab::clearHistory() {
    ++m_historyRenderGeneration;
    m_historyRenderItems.clear();
    m_historyRenderIndex = 0;
    m_historyRenderTarget = 0;
    m_historyRenderedCount = 0;
    m_historyRenderScheduled = false;
    m_historyItems.clear();
    m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    saveHistoryAsync();
    
    m_scrollWidget->setUpdatesEnabled(false);
    QLayoutItem *item;
    while ((item = m_listLayout->takeAt(0)) != nullptr) {
        if (item->widget()) {
            item->widget()->deleteLater();
        }
        delete item;
    }
    m_scrollWidget->setUpdatesEnabled(true);
    updateHistoryContentHeight();
}

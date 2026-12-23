#include "DownloadHistoryTab.h"
#include "DownloadHistoryList.h"
#include "core/GalleryFiles.h"
#include "core/ConfigManager.h"
#include <QHeaderView>
#include <QScrollBar>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QFrame>
#include <QPixmap>
#include <QDesktopServices>
#include <QUrl>
#include <QFileInfo>
#include <QPushButton>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>
#include <QTimer>
#include <QThread>
#include <QRunnable>
#include <QThreadPool>
#include <functional>
#include <utility>

namespace {
constexpr int ROW_SPACING = 8;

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
                                       const QString &ffmpegPath, QWidget *parent = nullptr)
        : QFrame(parent), m_thumbnailPool(thumbnailPool), m_ffmpegPath(ffmpegPath) {
        setProperty("historyId", data.id);
        setFrameShape(QFrame::StyledPanel);
        setFrameShadow(QFrame::Raised);
        // Let wrapped labels determine the row height at the viewport width.
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        QHBoxLayout *mainLayout = new QHBoxLayout(this);
        // Thumbnail
        QLabel *thumbnailLabel = new QLabel(this);
        thumbnailLabel->setObjectName(QStringLiteral("thumbnailLabel"));
        QString preview = data.thumbnailPath;
        if (preview.isEmpty()) preview = data.galleryPreviewPath;
        const bool legacyFile = preview.isEmpty();
        if (legacyFile) preview = data.filePath;
        thumbnailLabel->setProperty("thumbnailPath", preview);
        thumbnailLabel->setFixedSize(120, 68);
        thumbnailLabel->setAlignment(Qt::AlignCenter);
        if (!preview.isEmpty()) {
            if (!data.thumbnailPath.isEmpty() && (preview.startsWith(QStringLiteral("http://"))
                || preview.startsWith(QStringLiteral("https://")))) {
                QNetworkAccessManager *manager = qApp->findChild<QNetworkAccessManager*>(QStringLiteral("sharedThumbnailManager"));
                if (!manager) {
                    manager = new QNetworkAccessManager(qApp);
                    manager->setObjectName(QStringLiteral("sharedThumbnailManager"));
                }
                QNetworkRequest request{QUrl(preview)};
                request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
                request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("LzyDownloader"));
                request.setTransferTimeout(15000);
                QNetworkReply *reply = manager->get(request);
                connect(this, &QObject::destroyed, reply, &QNetworkReply::abort);
                connect(reply, &QNetworkReply::finished, reply, &QNetworkReply::deleteLater);
                connect(reply, &QNetworkReply::finished, this, [this, thumbnailLabel, reply, thumbnailPath = preview]() {
                    if (thumbnailLabel->property("thumbnailPath").toString() != thumbnailPath) return;
                    if (reply->error() == QNetworkReply::NoError) {
                        const QByteArray imageData = reply->readAll();
                        decodeAndApplyThumbnail(m_thumbnailPool, thumbnailPath, thumbnailLabel,
                                                [imageData]() { return QImage::fromData(imageData); });
                    } else {
                        thumbnailLabel->setText(tr("No Image"));
                    }
                });
            } else {
                loadThumbnailAsync(preview, thumbnailLabel, legacyFile, data.galleryPreviewPath);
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
            if (!data.filePath.isEmpty()) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(data.filePath));
            }
        });

        QPushButton *openFolderBtn = new QPushButton(tr("Open Folder"), this);
        openFolderBtn->setToolTip(tr("Open the folder containing the file"));
        connect(openFolderBtn, &QPushButton::clicked, this, [data, this]() {
            QFileInfo fi(data.filePath);
            if (!data.filePath.isEmpty()) {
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
    void loadThumbnailAsync(const QString &thumbnailPath, QLabel *thumbnailLabel, bool imageOnly = false,
                            const QString &gallerySource = {})
    {
        decodeAndApplyThumbnail(m_thumbnailPool, thumbnailPath, thumbnailLabel, [thumbnailPath, imageOnly, gallerySource, ffmpeg = m_ffmpegPath]() {
            if (imageOnly && !GalleryFiles::hasImageSuffix(thumbnailPath)) return QImage();
            QImage preview = GalleryFiles::readPreview(thumbnailPath, ffmpeg);
            if (preview.isNull() && !gallerySource.isEmpty() && gallerySource != thumbnailPath)
                preview = GalleryFiles::readPreview(gallerySource, ffmpeg);
            return preview;
        });
    }

    QThreadPool *m_thumbnailPool;
    QString m_ffmpegPath;
};


DownloadHistoryList::DownloadHistoryList(const QList<HistoryItemData> &items, QThreadPool *pool,
                                         ConfigManager *config, QWidget *parent)
    : QTableWidget(0, 1, parent), m_items(items), m_pool(pool)
{
    if (config) {
        m_ffmpegPath = config->get(QStringLiteral("Binaries"), QStringLiteral("ffmpeg_path")).toString();
        connect(config, &ConfigManager::settingChanged, this, [this](const QString &section, const QString &key,
                                                                   const QVariant &value) {
            if (section == QStringLiteral("Binaries") && key == QStringLiteral("ffmpeg_path")
                && m_ffmpegPath != value.toString()) {
                m_ffmpegPath = value.toString();
                if (rowCount() > 0) refresh(true);
            }
        });
    }
    horizontalHeader()->hide();
    verticalHeader()->hide();
    horizontalHeader()->setStretchLastSection(true);
    verticalHeader()->setDefaultSectionSize(96);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setSelectionMode(QAbstractItemView::NoSelection);
    setShowGrid(false);
    setFrameShape(QFrame::NoFrame);
    m_refresh.setSingleShot(true);
    connect(&m_refresh, &QTimer::timeout, this, &DownloadHistoryList::updateVisibleRows);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() { m_refresh.start(0); });
}

void DownloadHistoryList::refresh(bool enabled)
{
    for (int row : std::as_const(m_visibleRows)) removeCellWidget(row, 0);
    m_visibleRows.clear();
    setRowCount(enabled ? static_cast<int>(m_items.size()) : 0);
    m_refresh.start(0);
}

void DownloadHistoryList::showEvent(QShowEvent *event)
{
    QTableWidget::showEvent(event);
    m_refresh.start(0);
}

void DownloadHistoryList::resizeEvent(QResizeEvent *event)
{
    QTableWidget::resizeEvent(event);
    m_refresh.start(0);
}

void DownloadHistoryList::updateVisibleRows()
{
    const int first = rowAt(0);
    if (first < 0 || !isVisible()) return;
    const int last = rowAt(viewport()->height() - 1);
    const int begin = qMax(0, first - 1);
    const int end = last < 0 ? rowCount() - 1 : qMin(rowCount() - 1, last + 1);
    const bool atBottom = verticalScrollBar()->maximum() > 0
        && verticalScrollBar()->value() == verticalScrollBar()->maximum();
    for (auto it = m_visibleRows.begin(); it != m_visibleRows.end();) {
        if (*it < begin || *it > end) {
            removeCellWidget(*it, 0);
            it = m_visibleRows.erase(it);
        } else {
            ++it;
        }
    }
    for (int row = begin; row <= end; ++row) {
        QWidget *cell = cellWidget(row, 0);
        if (!cell) {
            cell = new QWidget;
            auto *layout = new QVBoxLayout(cell);
            layout->setContentsMargins(ROW_SPACING, ROW_SPACING / 2, ROW_SPACING, ROW_SPACING / 2);
            layout->addWidget(new DownloadHistoryItemWidget(m_items.at(row), m_pool, m_ffmpegPath, cell));
            setCellWidget(row, 0, cell);
            m_visibleRows.insert(row);
        }
        const int height = cell->layout()->totalHeightForWidth(columnWidth(0));
        if (height > 0 && rowHeight(row) != height) {
            setRowHeight(row, height);
            m_refresh.start(0);
        }
    }
    if (atBottom) {
        updateGeometries();
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    }
}

void DownloadHistoryList::updateThumbnail(const QString &id, const QString &path)
{
    for (int row : std::as_const(m_visibleRows)) {
        if (m_items.at(row).id == id) {
            auto *item = cellWidget(row, 0)->layout()->itemAt(0)->widget();
            static_cast<DownloadHistoryItemWidget *>(item)->updateThumbnail(path);
        }
    }
}

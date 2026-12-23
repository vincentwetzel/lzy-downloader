#include "BaseTest.h"
#include "core/ConfigManager.h"
#include "core/GalleryFiles.h"
#include "ui/DownloadHistoryStorage.h"
#include "core/YtDlpWorker.h"
#include "ui/DownloadHistoryTab.h"
#include "ui/DownloadHistoryThumbnailPath.h"
#include "ui/DownloadThumbnailCache.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QMetaObject>
#include <QNetworkProxy>
#include <QTableWidget>
#include <QUuid>
#include <QScrollBar>
#include <QSignalSpy>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QTest>
#include <QtConcurrent/QtConcurrentRun>

class TestableThumbnailWorker : public YtDlpWorker {
    Q_OBJECT
public:
    explicit TestableThumbnailWorker(ConfigManager *config)
        : YtDlpWorker(QStringLiteral("thumbnail-metadata-test"), {}, config) {}

    void setInfoJsonPath(const QString &path) { m_infoJsonPath = path; }
};

class TestDownloadHistoryThumbnails : public BaseTest {
    Q_OBJECT
private slots:
    void init() { BaseTest::init(); }
    void cleanup() { BaseTest::cleanup(); }

    void nonInteractiveHistoryKeepsOnlyRemoteThumbnailReferences()
    {
        const QString thumbnailUrl = QStringLiteral("https://images.example.test/thumbnail.jpg");
        QCOMPARE(DownloadHistoryThumbnailPath::nonInteractiveReference(thumbnailUrl), thumbnailUrl);
        QCOMPARE(DownloadHistoryThumbnailPath::nonInteractiveReference(
                     QStringLiteral("temporary-thumbnail.jpg")), QString());
        QCOMPARE(DownloadHistoryThumbnailPath::applyCacheResult(thumbnailUrl, QString()), thumbnailUrl);
    }

    void cacheWaitsForCompleteLocalImage()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString sourcePath = QDir(tempDir.path()).filePath(QStringLiteral("pending.jpg"));
        const QString cacheDir = QDir(tempDir.path()).filePath(QStringLiteral("cache"));
        const QString cachedPath = QDir(cacheDir).filePath(QStringLiteral("cached.jpg"));

        QFile partial(sourcePath);
        QVERIFY2(partial.open(QIODevice::WriteOnly), qPrintable(partial.errorString()));
        QCOMPARE(partial.write("partial"), qint64(7));
        partial.close();

        QImage image(24, 16, QImage::Format_RGB32);
        image.fill(Qt::green);
        bool sourceWritten = false;
        QTimer::singleShot(250, this, [&image, &sourcePath, &sourceWritten]() {
            sourceWritten = image.save(sourcePath, "JPG");
        });
        const auto future = QtConcurrent::run([sourcePath, cachedPath, cacheDir]() {
            return DownloadThumbnailCache::copyLocalWhenReady(sourcePath, cachedPath, cacheDir);
        });
        QTRY_VERIFY_WITH_TIMEOUT(future.isFinished(), 5000);
        QVERIFY(sourceWritten);
        QVERIFY(future.result());
        QCOMPARE(QImage(cachedPath).size(), image.size());
    }

    void infoJsonPublishesStableThumbnailUrl()
    {
        const QString infoPath = QDir(getTempDir()).filePath(QStringLiteral("thumbnail-info.json"));
        QFile infoFile(infoPath);
        QVERIFY2(infoFile.open(QIODevice::WriteOnly), qPrintable(infoFile.errorString()));
        const QByteArray json = R"({"thumbnail":"","thumbnails":[{"url":"https://images.example.test/first.jpg"},{"url":"https://images.example.test/latest.jpg?sig=example"}]})";
        QCOMPARE(infoFile.write(json), qint64(json.size()));
        infoFile.close();

        TestableThumbnailWorker worker(getConfigManager());
        worker.setInfoJsonPath(infoPath);
        QSignalSpy progressSpy(&worker, &YtDlpWorker::progressUpdated);
        QVERIFY(QMetaObject::invokeMethod(&worker, "readInfoJsonWithRetry", Qt::DirectConnection));
        QVERIFY(!progressSpy.isEmpty());
        QCOMPARE(progressSpy.last().at(1).toMap().value(QStringLiteral("thumbnail_url")).toString(),
                 QStringLiteral("https://images.example.test/latest.jpg?sig=example"));
    }

    void historyRendersPersistedRemoteThumbnailReference()
    {
        // Keep the synthetic loopback image server out of any system proxy.
        QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy));
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QImage image(24, 16, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QByteArray imageBytes;
        QBuffer imageBuffer(&imageBytes);
        QVERIFY(imageBuffer.open(QIODevice::WriteOnly));
        QVERIFY(image.save(&imageBuffer, "PNG"));
        int requestCount = 0;
        connect(&server, &QTcpServer::newConnection, &server, [&server, &requestCount, imageBytes]() {
            ++requestCount;
            QTcpSocket *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [socket, imageBytes]() {
                socket->readAll();
                const QByteArray response = "HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: "
                    + QByteArray::number(imageBytes.size()) + "\r\nConnection: close\r\n\r\n" + imageBytes;
                socket->write(response);
                socket->disconnectFromHost();
            });
        });

        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString historyPath = QDir(tempDir.path()).filePath(QStringLiteral("history.json"));
        const QString thumbnailUrl = QStringLiteral("http://127.0.0.1:%1/thumbnail.png").arg(server.serverPort());
        QJsonObject item;
        item.insert(QStringLiteral("id"), QStringLiteral("remote-thumbnail"));
        item.insert(QStringLiteral("title"), QStringLiteral("Remote thumbnail"));
        item.insert(QStringLiteral("thumbnailPath"), thumbnailUrl);
        const QByteArray historyJson = QJsonDocument(QJsonArray{item}).toJson();
        QFile historyFile(historyPath);
        QVERIFY2(historyFile.open(QIODevice::WriteOnly), qPrintable(historyFile.errorString()));
        QCOMPARE(historyFile.write(historyJson), qint64(historyJson.size()));
        historyFile.close();

        DownloadHistoryTab tab;
        tab.show();
        tab.loadHistory(historyPath);
        QTRY_VERIFY(tab.findChild<QLabel *>(QStringLiteral("thumbnailLabel")));
        QLabel *thumbnailLabel = nullptr;
        for (QLabel *label : tab.findChildren<QLabel *>()) {
            if (label->size() == QSize(120, 68)) {
                thumbnailLabel = label;
                break;
            }
        }
        QVERIFY(thumbnailLabel != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(requestCount > 0, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(!thumbnailLabel->pixmap(Qt::ReturnByValue).isNull(), 5000);
        QCOMPARE(thumbnailLabel->pixmap(Qt::ReturnByValue).size(), QSize(102, 68));
    }

    void historyScrollEndsAtLastRow()
    {
        const QString historyPath = QDir(getTempDir()).filePath(QStringLiteral("history.json"));
        QJsonArray items;
        for (int i = 0; i < 500; ++i) {
            QJsonObject item;
            item.insert(QStringLiteral("id"), QString::number(i));
            item.insert(QStringLiteral("title"),
                        QStringLiteral("A lengthy download title with several words ").repeated(i % 3 + 1));
            item.insert(QStringLiteral("url"), QStringLiteral("https://example.test/media/%1").arg(i));
            items.append(item);
        }
        QFile historyFile(historyPath);
        QVERIFY(historyFile.open(QIODevice::WriteOnly));
        QVERIFY(historyFile.write(QJsonDocument(items).toJson()) > 0);
        historyFile.close();

        DownloadHistoryTab tab;
        tab.resize(940, 980);
        tab.show();
        tab.loadHistoryAsync(historyPath);

        auto *list = tab.findChild<QTableWidget *>();
        QVERIFY(list);
        QTRY_COMPARE(list->rowCount(), 500);
        QTRY_VERIFY(list->cellWidget(0, 0));
        QVERIFY(tab.findChildren<QLabel *>(QStringLiteral("thumbnailLabel")).size() < 20);
        auto *bar = list->verticalScrollBar();
        for (const QSize size : {QSize(1280, 980), QSize(560, 420), QSize(940, 680)}) {
            tab.resize(size);
            list->scrollToBottom();
            QTRY_VERIFY(list->cellWidget(499, 0));
            QTRY_COMPARE(bar->value(), bar->maximum());
            QWidget *last = list->cellWidget(499, 0);
            QTRY_COMPARE(last->mapTo(list->viewport(), QPoint(0, last->height())).y(), list->viewport()->height());
            QWidget *frame = last->layout()->itemAt(0)->widget();
            QCOMPARE(last->height() - frame->geometry().bottom() - 1, last->layout()->contentsMargins().bottom());
        }
        tab.clearHistory();
        QTRY_COMPARE(bar->maximum(), 0);
        tab.addHistoryItem(HistoryItemData{QStringLiteral("only-item"), QStringLiteral("Only item")});
        QTRY_COMPARE(list->rowCount(), 1);
        QCOMPARE(bar->maximum(), 0);
    }

    void evictionAndClearRetireOnlyUnreferencedCacheFiles()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QDir root(temp.path());
        QVERIFY(root.mkdir(QStringLiteral("thumbnails")));
        const QString path = root.filePath(QStringLiteral("download_history.json"));
        const auto cacheFile = [&root]() {
            return root.filePath(QStringLiteral("thumbnails/") + QUuid::createUuid().toString(QUuid::WithoutBraces)
                                 + QStringLiteral("_cover.jpg"));
        };
        const QString evicted = cacheFile(), shared = cacheFile(), unrelated = cacheFile();
        const QString original = root.filePath(QFileInfo(cacheFile()).fileName());
        for (const QString &name : {evicted, shared, unrelated, original}) {
            QFile file(name);
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        QList<HistoryItemData> items;
        for (int i = 0; i < 500; ++i) {
            HistoryItemData item;
            item.id = QString::number(i);
            item.thumbnailPath = i == 499 ? evicted : i == 0 ? original : shared;
            items.append(item);
        }
        QVERIFY(DownloadHistoryStorage::saveHistoryToPath(path, items));
        DownloadHistoryTab tab;
        tab.setRenderingEnabled(false);
        tab.loadHistoryAsync(path);
        tab.addHistoryItem({QStringLiteral("new"), QStringLiteral("New")});
        QTRY_VERIFY(!QFile::exists(evicted));
        const auto saved = DownloadHistoryStorage::loadHistoryFromPath(path).items;
        QCOMPARE(saved.size(), 500);
        QCOMPARE(saved.first().id, QStringLiteral("new"));
        tab.updateThumbnail(QStringLiteral("1"), original);
        QVERIFY(QFile::exists(shared));
        const QString pending = tab.allocateCachePath(QStringLiteral("pending"), QStringLiteral("jpg"));
        QFile copy(pending);
        QVERIFY(copy.open(QIODevice::WriteOnly));
        copy.close();
        tab.clearHistory();
        QTRY_VERIFY(!QFile::exists(shared));
        QVERIFY(QFile::exists(pending));
        tab.releaseCachePaths(QStringLiteral("pending"));
        QTRY_VERIFY(!QFile::exists(pending));
        QVERIFY(QFile::exists(original));
        QVERIFY(QFile::exists(unrelated));
        QCOMPARE(DownloadHistoryStorage::loadHistoryFromPath(path).items.size(), 0);
    }

    void historyEvictionRemovesAllLegacyThumbnailVariantsForDownload()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QDir root(temp.path());
        QVERIFY(root.mkdir(QStringLiteral("thumbnails")));
        const QString path = root.filePath(QStringLiteral("download_history.json"));
        const QString evictedId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString retainedId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString legacyPrefix = root.filePath(QStringLiteral("thumbnails/") + evictedId + QLatin1Char('_'));
        const QString duplicateJpg = legacyPrefix + QStringLiteral("video-title.jpg");
        const QString convertedJpg = legacyPrefix + evictedId + QStringLiteral("_video-title.jpg");
        const QString originalWebp = legacyPrefix + QStringLiteral("video-title.webp");
        const QString ytDlpImage = legacyPrefix + QStringLiteral("video-title.image");
        const QString retainedThumbnail = root.filePath(QStringLiteral("thumbnails/") + retainedId
                                                        + QStringLiteral("_video-title.jpg"));
        const QString retainedStaleVariant = root.filePath(QStringLiteral("thumbnails/") + retainedId
                                                           + QStringLiteral("_video-title.webp"));
        for (const QString &name : {duplicateJpg, convertedJpg, originalWebp, ytDlpImage,
                                    retainedThumbnail, retainedStaleVariant}) {
            QFile file(name);
            QVERIFY(file.open(QIODevice::WriteOnly));
        }

        QList<HistoryItemData> items;
        for (int i = 0; i < DownloadHistoryStorage::MAX_ITEMS; ++i) {
            HistoryItemData item;
            item.id = i == DownloadHistoryStorage::MAX_ITEMS - 1 ? evictedId : QString::number(i);
            item.thumbnailPath = i == DownloadHistoryStorage::MAX_ITEMS - 1 ? duplicateJpg : QString();
            if (i == 0) {
                item.id = retainedId;
                item.thumbnailPath = retainedThumbnail;
            }
            items.append(item);
        }
        QVERIFY(DownloadHistoryStorage::saveHistoryToPath(path, items));

        DownloadHistoryTab tab;
        tab.setRenderingEnabled(false);
        tab.loadHistory(path);
        tab.addHistoryItem({QStringLiteral("new"), QStringLiteral("New item")});
        QTRY_VERIFY(!QFile::exists(duplicateJpg));
        QVERIFY(!QFile::exists(convertedJpg));
        QVERIFY(!QFile::exists(originalWebp));
        QVERIFY(!QFile::exists(ytDlpImage));
        QVERIFY(QFile::exists(retainedThumbnail));
        QVERIFY(QFile::exists(retainedStaleVariant));
        QCOMPARE(DownloadHistoryStorage::loadHistoryFromPath(path).items.size(), DownloadHistoryStorage::MAX_ITEMS);
    }

    void galleryPreviewUsesImageFromThisDownload()
    {
        QTemporaryDir temp;
        QDir root(temp.path());
        QVERIFY(root.mkpath(QStringLiteral("download/nested")));
        QImage photo(24, 16, QImage::Format_RGB32);
        photo.fill(Qt::blue);
        QVERIFY(photo.save(root.filePath(QStringLiteral("unrelated.png"))));
        QDir download(root.filePath(QStringLiteral("download")));
        QVERIFY(GalleryFiles::previewRelativePath(download).isEmpty());
        QVERIFY(photo.save(download.filePath(QStringLiteral("nested/photo.png"))));
        QCOMPARE(GalleryFiles::previewRelativePath(download), QStringLiteral("nested/photo.png"));
    }
    void legacyAndFinalizedGalleryImagesRenderWithoutCacheCopies()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QDir root(temp.path());
        QVERIFY(root.mkdir(QStringLiteral("thumbnails")));
        const QString source = root.filePath(QStringLiteral("thumbnails/") + QUuid::createUuid().toString(QUuid::WithoutBraces)
                                             + QStringLiteral("_photo.png"));
        QImage photo(90, 60, QImage::Format_RGB32);
        photo.fill(Qt::red);
        QVERIFY(photo.save(source));
        HistoryItemData legacy;
        legacy.filePath = source;
        legacy.id = QStringLiteral("legacy");
        HistoryItemData gallery;
        gallery.id = QStringLiteral("gallery");
        gallery.filePath = root.path();
        gallery.galleryPreviewPath = source;
        const QString path = root.filePath(QStringLiteral("history.json"));
        QVERIFY(DownloadHistoryStorage::saveHistoryToPath(path, {legacy, gallery}));
        DownloadHistoryTab tab;
        tab.resize(800, 400);
        tab.show();
        tab.loadHistoryAsync(path);
        QTRY_COMPARE(tab.findChildren<QLabel *>(QStringLiteral("thumbnailLabel")).size(), 2);
        for (auto *label : tab.findChildren<QLabel *>(QStringLiteral("thumbnailLabel")))
            QTRY_VERIFY(!label->pixmap(Qt::ReturnByValue).isNull());
        tab.clearHistory();
        tab.saveHistory();
        QVERIFY(QFile::exists(source));
    }

    void videoOnlyGalleryUsesFrameWhenFfmpegIsAvailable()
    {
        const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
        if (ffmpeg.isEmpty()) QSKIP("FFmpeg is required for the video preview fixture");
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QDir root(temp.path());
        const QString path = root.filePath(QStringLiteral("clip.mp4"));
        QProcess generator;
        generator.setStandardInputFile(QProcess::nullDevice());
        generator.setStandardOutputFile(QProcess::nullDevice());
        generator.setStandardErrorFile(QProcess::nullDevice());
        generator.start(ffmpeg, {QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
            QStringLiteral("color=c=blue:s=320x180"), QStringLiteral("-frames:v"), QStringLiteral("1"),
            QStringLiteral("-c:v"), QStringLiteral("mpeg4"), path});
        QVERIFY2(generator.waitForFinished(5000), qPrintable(generator.errorString()));
        QCOMPARE(generator.exitCode(), 0);
        QCOMPARE(GalleryFiles::previewRelativePath(root), QStringLiteral("clip.mp4"));
        const QImage preview = GalleryFiles::readPreview(path, ffmpeg);
        QVERIFY(!preview.isNull());
        QVERIFY(preview.width() <= 120 && preview.height() <= 68);
    }

    void interruptedSessionCopiesAreReconciledAfterRestart()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QDir root(temp.path());
        QVERIFY(root.mkdir(QStringLiteral("thumbnails")));
        const QString path = root.filePath(QStringLiteral("history.json"));
        QString retained, orphan;
        {
            DownloadHistoryTab tab;
            tab.loadHistory(path);
            retained = tab.allocateCachePath(QStringLiteral("finished"), QStringLiteral("jpg"));
            orphan = tab.allocateCachePath(QStringLiteral("interrupted"), QStringLiteral("jpg"));
            for (const QString &name : {retained, orphan}) {
                QFile file(name);
                QVERIFY(file.open(QIODevice::WriteOnly));
            }
            HistoryItemData item;
            item.id = QStringLiteral("finished");
            item.thumbnailPath = retained;
            tab.addHistoryItem(item);
        }
        DownloadHistoryTab restarted;
        restarted.loadHistoryAsync(path);
        QTRY_VERIFY(!QFile::exists(orphan));
        QVERIFY(QFile::exists(retained));
    }

};

QTEST_MAIN(TestDownloadHistoryThumbnails)

#include "TestDownloadHistoryThumbnails.moc"

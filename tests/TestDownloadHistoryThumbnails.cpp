#include "BaseTest.h"
#include "core/ConfigManager.h"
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
#include <QMetaObject>
#include <QNetworkProxy>
#include <QSignalSpy>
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
        tab.loadHistory(historyPath);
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
};

QTEST_MAIN(TestDownloadHistoryThumbnails)

#include "TestDownloadHistoryThumbnails.moc"

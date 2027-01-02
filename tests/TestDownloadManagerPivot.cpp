#include "TestDownloadManager.h"

#include <QSignalSpy>

void TestDownloadManager::testWorkerFailurePivotsDownloadType()
{
    ExtractorJsonParser parser;
    QSignalSpy parserReady(&parser, &ExtractorJsonParser::extractorsReady);
    parser.startGeneration();
    QVERIFY(parserReady.wait(5000));
    QVERIFY(!parser.getGalleryDlExtractors().isEmpty());
    QVERIFY(!parser.getYtDlpExtractors().isEmpty());

    TestableDownloadManager manager(getConfigManager(), this, &parser);
    QSignalSpy progressSpy(&manager, &DownloadManager::downloadProgress);
    const QString url = QStringLiteral("https://www.instagram.com/p/auto-pivot-test/");

    DownloadItem videoItem;
    videoItem.id = QStringLiteral("video-to-gallery");
    videoItem.url = url;
    videoItem.options.insert(QStringLiteral("type"), QStringLiteral("video"));
    manager.m_activeItems.insert(videoItem.id, videoItem);
    manager.m_activeWorkers.insert(videoItem.id, new QObject(&manager));
    manager.m_activeDownloadsCount = 1;
    manager.callOnWorkerFinished(videoItem.id, false, QStringLiteral("There is no video in this post"),
                                 QString(), QString(), QVariantMap());

    QCOMPARE(manager.m_queueManager->queuedDownloadsCount(), 1);
    const DownloadItem galleryItem = manager.m_queueManager->takeNextQueuedDownload();
    QCOMPARE(galleryItem.id, videoItem.id);
    QCOMPARE(galleryItem.options.value(QStringLiteral("type")).toString(), QStringLiteral("gallery"));
    QVERIFY(galleryItem.options.value(QStringLiteral("has_pivoted")).toBool());
    QVERIFY(manager.m_activeItems.isEmpty());
    QCOMPARE(manager.m_errorDownloadsCount, 0);
    QCOMPARE(progressSpy.constLast().at(1).toMap().value(QStringLiteral("status")).toString(),
             QStringLiteral("Pivoting to Gallery Download..."));

    DownloadItem galleryItemInput;
    galleryItemInput.id = QStringLiteral("gallery-to-video");
    galleryItemInput.url = url;
    galleryItemInput.options.insert(QStringLiteral("type"), QStringLiteral("gallery"));
    manager.m_activeItems.insert(galleryItemInput.id, galleryItemInput);
    manager.m_activeWorkers.insert(galleryItemInput.id, new QObject(&manager));
    manager.m_activeDownloadsCount = 1;
    manager.callOnGalleryDlWorkerFinished(galleryItemInput.id, false,
                                          QStringLiteral("No suitable extractor"), QString(), QVariantMap());

    QCOMPARE(manager.m_queueManager->queuedDownloadsCount(), 1);
    const DownloadItem videoItemOutput = manager.m_queueManager->takeNextQueuedDownload();
    QCOMPARE(videoItemOutput.id, galleryItemInput.id);
    QCOMPARE(videoItemOutput.options.value(QStringLiteral("type")).toString(), QStringLiteral("video"));
    QVERIFY(videoItemOutput.options.value(QStringLiteral("has_pivoted")).toBool());
    QCOMPARE(manager.m_errorDownloadsCount, 0);
    QCOMPARE(progressSpy.constLast().at(1).toMap().value(QStringLiteral("status")).toString(),
             QStringLiteral("Pivoting to Video Download..."));

    DownloadItem noFormatsItem;
    noFormatsItem.id = QStringLiteral("no-formats-to-gallery");
    noFormatsItem.url = url;
    noFormatsItem.options.insert(QStringLiteral("type"), QStringLiteral("video"));
    manager.m_activeItems.insert(noFormatsItem.id, noFormatsItem);
    manager.m_activeWorkers.insert(noFormatsItem.id, new QObject(&manager));
    manager.m_activeDownloadsCount = 1;
    manager.callOnWorkerFinished(noFormatsItem.id, false, QStringLiteral("No video formats found!"),
                                 QString(), QString(), QVariantMap());
    QCOMPARE(manager.m_queueManager->queuedDownloadsCount(), 1);
    QCOMPARE(manager.m_queueManager->takeNextQueuedDownload().options.value(QStringLiteral("type")).toString(),
             QStringLiteral("gallery"));

    DownloadItem audioItem;
    audioItem.id = QStringLiteral("audio-to-gallery");
    audioItem.url = url;
    audioItem.options.insert(QStringLiteral("type"), QStringLiteral("audio"));
    manager.m_activeItems.insert(audioItem.id, audioItem);
    manager.m_activeWorkers.insert(audioItem.id, new QObject(&manager));
    manager.m_activeDownloadsCount = 1;
    manager.callOnWorkerFinished(audioItem.id, false, QStringLiteral("UNSUPPORTED URL"),
                                 QString(), QString(), QVariantMap());

    QCOMPARE(manager.m_queueManager->queuedDownloadsCount(), 1);
    const DownloadItem audioPivot = manager.m_queueManager->takeNextQueuedDownload();
    QCOMPARE(audioPivot.id, audioItem.id);
    QCOMPARE(audioPivot.options.value(QStringLiteral("type")).toString(), QStringLiteral("gallery"));
    QVERIFY(audioPivot.options.value(QStringLiteral("has_pivoted")).toBool());
}

void TestDownloadManager::testWorkerFailurePivotIsLimitedToOneAttempt()
{
    ExtractorJsonParser parser;
    QSignalSpy parserReady(&parser, &ExtractorJsonParser::extractorsReady);
    parser.startGeneration();
    QVERIFY(parserReady.wait(5000));

    TestableDownloadManager manager(getConfigManager(), this, &parser);
    QSignalSpy finishedSpy(&manager, &DownloadManager::downloadFinished);
    DownloadItem item;
    item.id = QStringLiteral("already-pivoted");
    item.url = QStringLiteral("https://www.instagram.com/p/auto-pivot-test/");
    item.options.insert(QStringLiteral("type"), QStringLiteral("video"));
    item.options.insert(QStringLiteral("has_pivoted"), true);
    manager.m_activeItems.insert(item.id, item);
    manager.m_activeWorkers.insert(item.id, new QObject(&manager));
    manager.m_activeDownloadsCount = 1;

    manager.callOnWorkerFinished(item.id, false, QStringLiteral("There is no video in this post"),
                                 QString(), QString(), QVariantMap());

    QCOMPARE(manager.m_queueManager->queuedDownloadsCount(), 0);
    QVERIFY(manager.m_activeItems.isEmpty());
    QCOMPARE(manager.m_queueManager->pausedDownloadsCount(), 1);
    QCOMPARE(manager.m_queueManager->getDuplicateStatus(item, {}),
             DownloadQueueManager::DuplicatePaused);
    QCOMPARE(manager.m_errorDownloadsCount, 1);
    QCOMPARE(finishedSpy.size(), 1);
    QCOMPARE(finishedSpy.constFirst().at(1).toBool(), false);
}

void TestDownloadManager::testNoVideoPopupIsSuppressedWhenGalleryFallbackIsAvailable()
{
    ExtractorJsonParser parser;
    QSignalSpy parserReady(&parser, &ExtractorJsonParser::extractorsReady);
    parser.startGeneration();
    QVERIFY(parserReady.wait(5000));

    TestableDownloadManager manager(getConfigManager(), this, &parser);
    QSignalSpy popupSpy(&manager, &DownloadManager::ytDlpErrorPopupRequested);

    DownloadItem gallerySupportedItem;
    gallerySupportedItem.id = QStringLiteral("gallery-supported-no-video");
    gallerySupportedItem.url = QStringLiteral("https://www.instagram.com/p/auto-pivot-test/");
    gallerySupportedItem.options.insert(QStringLiteral("type"), QStringLiteral("video"));
    manager.m_activeItems.insert(gallerySupportedItem.id, gallerySupportedItem);
    manager.onYtDlpErrorDetected(gallerySupportedItem.id, QStringLiteral("no_video_formats"),
                                 QStringLiteral("No video formats found for this URL."),
                                 QStringLiteral("No video formats found!"));
    QCoreApplication::processEvents();
    QCOMPARE(popupSpy.size(), 0);

    DownloadItem unsupportedItem;
    unsupportedItem.id = QStringLiteral("no-gallery-fallback");
    unsupportedItem.url = QStringLiteral("https://unsupported.example/item");
    unsupportedItem.options.insert(QStringLiteral("type"), QStringLiteral("video"));
    manager.m_activeItems.insert(unsupportedItem.id, unsupportedItem);
    manager.onYtDlpErrorDetected(unsupportedItem.id, QStringLiteral("no_video_formats"),
                                 QStringLiteral("No video formats found for this URL."),
                                 QStringLiteral("No video formats found!"));
    QTRY_COMPARE(popupSpy.size(), 1);
}

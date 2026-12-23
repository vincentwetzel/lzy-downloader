#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QIODevice>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QString>
#include <QThread>
#include <QUrl>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <functional>

namespace DownloadThumbnailCache {
inline bool copyImageFileAtomically(const QString &source, const QString &destination)
{
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly)) {
        return false;
    }

    QSaveFile output(destination);
    if (!output.open(QIODevice::WriteOnly)) {
        return false;
    }
    while (!input.atEnd()) {
        const QByteArray chunk = input.read(64 * 1024);
        if (chunk.isEmpty() || output.write(chunk) != chunk.size()) {
            output.cancelWriting();
            return false;
        }
    }
    if (input.error() != QFileDevice::NoError) {
        output.cancelWriting();
        return false;
    }
    return output.commit();
}

inline bool copyLocalWhenReady(const QString &source, const QString &destination,
                               const QString &cacheDirectory)
{
    qint64 previousSourceSize = -1;
    int stableSourceChecks = 0;
    for (int attempt = 0; attempt < 100; ++attempt) {
        const QFileInfo cachedInfo(destination);
        if (cachedInfo.isFile() && cachedInfo.size() > 0) {
            QImageReader cachedReader(destination);
            if (cachedReader.canRead() && !cachedReader.read().isNull()) {
                return true;
            }
            QFile::remove(destination);
        }
        const QFileInfo sourceInfo(source);
        if (sourceInfo.isFile() && sourceInfo.size() > 0) {
            if (sourceInfo.size() == previousSourceSize) {
                ++stableSourceChecks;
            } else {
                previousSourceSize = sourceInfo.size();
                stableSourceChecks = 0;
            }
            if (stableSourceChecks >= 2) {
                QImageReader reader(source);
                if (reader.canRead() && !reader.read().isNull() && QDir().mkpath(cacheDirectory)
                    && copyImageFileAtomically(source, destination)) {
                    return true;
                }
            }
        }
        QThread::msleep(100);
    }
    return false;
}

inline void fetchRemote(const QUrl &url, const QString &destination, QObject *context,
                        std::function<void(bool)> finished)
{
    QNetworkAccessManager *manager = qApp->findChild<QNetworkAccessManager *>(QStringLiteral("sharedThumbnailManager"));
    if (!manager) {
        manager = new QNetworkAccessManager(qApp);
        manager->setObjectName(QStringLiteral("sharedThumbnailManager"));
    }

    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("LzyDownloader"));
    request.setTransferTimeout(15000);
    QNetworkReply *reply = manager->get(request);
    QObject::connect(reply, &QNetworkReply::finished, context,
                     [reply, destination, context, finished = std::move(finished)]() mutable {
        const QByteArray imageData = reply->error() == QNetworkReply::NoError
            ? reply->readAll() : QByteArray();
        reply->deleteLater();
        if (imageData.isEmpty()) {
            finished(false);
            return;
        }

        auto *watcher = new QFutureWatcher<bool>(context);
        QObject::connect(watcher, &QFutureWatcher<bool>::finished, context,
                         [watcher, finished = std::move(finished)]() mutable {
            const bool saved = watcher->result();
            watcher->deleteLater();
            finished(saved);
        });
        watcher->setFuture(QtConcurrent::run([destination, imageData]() {
            if (QImage::fromData(imageData).isNull()) {
                return false;
            }
            const QFileInfo destinationInfo(destination);
            if (!QDir().mkpath(destinationInfo.absolutePath())) {
                return false;
            }
            QSaveFile file(destination);
            if (!file.open(QIODevice::WriteOnly) || file.write(imageData) != imageData.size()) {
                return false;
            }
            return file.commit();
        }));
    });
}
}

#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QIODevice>
#include <QSaveFile>
#include <QString>
#include <QUrl>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <functional>

namespace DownloadThumbnailCache {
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

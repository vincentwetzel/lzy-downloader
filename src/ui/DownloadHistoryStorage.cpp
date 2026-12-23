#include "DownloadHistoryStorage.h"

#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QUuid>
#include <QDirIterator>
#include <QSaveFile>
#include <utility>

LoadedHistory DownloadHistoryStorage::loadHistoryFromPath(const QString &path)
{
    LoadedHistory loaded;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        loaded.readable = !file.exists();
        return loaded;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        qWarning() << "Failed to parse download history JSON from" << path << "Error:" << parseError.errorString();
        return {};
    }

    if (!doc.isArray()) {
        return {};
    }

    loaded.readable = true;
    const QJsonArray arr = doc.array();
    loaded.items.reserve(qMin<qsizetype>(arr.size(), MAX_ITEMS));
    for (const QJsonValue &value : arr) {
        if (!value.isObject()) {
            continue;
        }

        if (loaded.items.size() == MAX_ITEMS) {
            loaded.trimmed = true;
            const QJsonObject trimmed = value.toObject();
            loaded.trimmedPaths.insert(trimmed.value(QStringLiteral("thumbnailPath")).toString());
            loaded.trimmedIds.insert(trimmed.value(QStringLiteral("id")).toString());
            continue;
        }
        const QJsonObject obj = value.toObject();
        HistoryItemData data;
        data.id = obj.value(QStringLiteral("id")).toString();
        data.title = obj.value(QStringLiteral("title")).toString();
        data.url = obj.value(QStringLiteral("url")).toString();
        data.filePath = obj.value(QStringLiteral("filePath")).toString();
        data.timestamp = obj.value(QStringLiteral("timestamp")).toString();
        data.thumbnailPath = obj.value(QStringLiteral("thumbnailPath")).toString();
        const QJsonValue totalBytes = obj.value(QStringLiteral("totalBytes"));
        if (totalBytes.isDouble() || totalBytes.isNull()) {
            data.totalBytes = totalBytes.toVariant().toLongLong();
        }
        data.galleryPreviewPath = obj.value(QStringLiteral("galleryPreviewPath")).toString();
        data.duration = obj.value(QStringLiteral("duration")).toString();
        loaded.items.append(std::move(data));
    }
    return loaded;
}

bool DownloadHistoryStorage::saveHistoryToPath(const QString &path, const QList<HistoryItemData> &items)
{
    if (path.isEmpty()) {
        return false;
    }

    QJsonArray arr;
    for (const HistoryItemData &data : items) {
        QJsonObject obj;
        obj[QStringLiteral("id")] = data.id;
        obj[QStringLiteral("title")] = data.title;
        obj[QStringLiteral("url")] = data.url;
        obj[QStringLiteral("filePath")] = data.filePath;
        obj[QStringLiteral("timestamp")] = data.timestamp;
        obj[QStringLiteral("thumbnailPath")] = data.thumbnailPath;
        obj[QStringLiteral("totalBytes")] = data.totalBytes;
        obj[QStringLiteral("duration")] = data.duration;
        if (!data.galleryPreviewPath.isEmpty()) obj[QStringLiteral("galleryPreviewPath")] = data.galleryPreviewPath;
        arr.append(obj);
    }

    QSaveFile file(path);
    const QByteArray json = QJsonDocument(arr).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit()) {
        qWarning() << "Failed to save download history:" << file.errorString();
        return false;
    }
    return true;
}

QSet<QString> DownloadHistoryStorage::legacyThumbnailPathsForIds(const QString &directory, const QSet<QString> &ids)
{
    static const QSet<QString> imageExtensions = {
        QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"),
        QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("avif"), QStringLiteral("image")
    };
    QSet<QString> normalizedIds;
    for (const QString &id : ids) {
        const QUuid uuid(id);
        if (!uuid.isNull()) normalizedIds.insert(uuid.toString(QUuid::WithoutBraces).toCaseFolded());
    }
    QSet<QString> paths;
    QDirIterator entries(directory, QDir::Files | QDir::NoSymLinks);
    while (entries.hasNext()) {
        const QString candidate = entries.next();
        const QString name = QFileInfo(candidate).fileName().toCaseFolded();
        if (name.size() < 38 || name.at(36) != QLatin1Char('_') || !normalizedIds.contains(name.left(36))
            || name.mid(36).startsWith(QStringLiteral("_history-"))) continue;
        if (imageExtensions.contains(QFileInfo(candidate).suffix().toCaseFolded())) paths.insert(candidate);
    }
    return paths;
}

QSet<QString> DownloadHistoryStorage::pruneCache(const QString &directory, QSet<QString> retiredPaths,
                                                const QSet<QString> &retainedPaths, QSet<QString> retiredIds,
                                                const QSet<QString> &retainedIds, const QString &currentSession)
{
    if (retiredPaths.isEmpty() && retiredIds.isEmpty() && currentSession.isEmpty()) return {};
    const QFileInfo root(directory);
    if (!root.isDir() || root.isSymLink() || root.isJunction()) return {};

    // Recover copies left between a cache write and its completion callback on an interrupted run.
    // Older releases did not mark their cache files. Only retire those by explicit reference.
    if (!currentSession.isEmpty()) {
        QDirIterator entries(directory, {QStringLiteral("*_history-*")}, QDir::Files | QDir::NoSymLinks);
        while (entries.hasNext()) {
            const QString path = entries.next();
            const QString stem = entries.fileInfo().completeBaseName();
            if (stem.size() == 81 && stem.mid(36, 9) == QStringLiteral("_history-")
                && !QUuid(stem.mid(45)).isNull() && stem.mid(45) != currentSession)
                retiredPaths.insert(path);
        }
    }
    QSet<QString> failed;
    QSet<QString> retainedNames;
    for (const QString &path : retainedPaths) {
        retainedNames.insert(QFileInfo(path).fileName().toCaseFolded());
    }
    QSet<QString> retainedIdSet;
    for (const QString &id : retainedIds) {
        const QUuid uuid(id);
        if (!uuid.isNull()) retainedIdSet.insert(uuid.toString(QUuid::WithoutBraces).toCaseFolded());
    }
    for (const QString &id : std::as_const(retiredIds))
        if (!retainedIdSet.contains(QUuid(id).toString(QUuid::WithoutBraces).toCaseFolded()))
            retiredPaths.unite(legacyThumbnailPathsForIds(directory, {id}));
    for (const QString &path : retiredPaths) {
        const QFileInfo candidate(path);
        const QString name = candidate.fileName();
        if (!candidate.isAbsolute() || name.size() < 38 || name.at(36) != QLatin1Char('_')
            || QUuid(name.left(36)).isNull() || retainedNames.contains(name.toCaseFolded())
            || QFileInfo(candidate.absolutePath()) != root || candidate.isSymLink()
            || !candidate.isFile()) continue;
        if (!QFile::remove(QDir(directory).filePath(name))) {
            failed.insert(path);
            qWarning() << "Unable to remove retired history thumbnail";
        }
    }
    return failed;
}

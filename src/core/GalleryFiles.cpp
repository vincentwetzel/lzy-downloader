#include "GalleryFiles.h"
#include "ProcessUtils.h"

#include <QDirIterator>
#include <QProcess>
#include <QMimeDatabase>
#include <QTemporaryFile>
#include <QImageReader>
#include <QDebug>

bool GalleryFiles::hasImageSuffix(const QString &path)
{
    static const QList<QByteArray> formats = QImageReader::supportedImageFormats();
    return formats.contains(QFileInfo(path).suffix().toLower().toLatin1());
}

namespace {
bool isVideo(const QString &path)
{
    return QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchExtension).name().startsWith(QStringLiteral("video/"));
}
}

QImage GalleryFiles::readPreview(const QString &path, const QString &ffmpeg)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    if (reader.canRead()) {
        const QSize size = reader.size();
        if (size.isValid()) reader.setScaledSize(size.scaled(120, 68, Qt::KeepAspectRatio));
        return reader.read();
    }
    if (!isVideo(path) || !QFileInfo(path).isAbsolute()) return {};
    const QString executable = ffmpeg.isEmpty()
        ? ProcessUtils::resolveBinary(QStringLiteral("ffmpeg"), nullptr).path : ffmpeg;
    if (executable.isEmpty()) return {};

    QTemporaryFile frame;
    if (!frame.open()) return {};
    frame.close();
    QProcess process;
    process.setStandardOutputFile(frame.fileName());
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(executable, {QStringLiteral("-nostdin"), QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-protocol_whitelist"), QStringLiteral("file,pipe"), QStringLiteral("-i"), path,
        QStringLiteral("-frames:v"), QStringLiteral("1"), QStringLiteral("-vf"),
        QStringLiteral("scale=120:68:force_original_aspect_ratio=decrease"), QStringLiteral("-f"),
        QStringLiteral("image2pipe"), QStringLiteral("-c:v"), QStringLiteral("png"), QStringLiteral("pipe:1")});
    if (!process.waitForFinished(5000)) {
        qDebug() << "FFmpeg gallery preview failed:" << process.error();
        if (process.state() != QProcess::NotRunning) ProcessUtils::terminateProcessTree(&process);
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) return {};
    return QImage(frame.fileName(), "PNG");
}

QString GalleryFiles::previewRelativePath(const QDir &download)
{
    QString video;
    QDirIterator files(download.absolutePath(), QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString path = files.next();
        if (hasImageSuffix(path) && QImageReader(path).canRead()) {
            return download.relativeFilePath(path);
        }
        if (video.isEmpty() && isVideo(path)) video = download.relativeFilePath(path);
    }
    return video;
}

bool GalleryFiles::copyDirectory(const QString &sourceDir, const QString &destDir) {
    const QDir source(sourceDir);
    if (!source.exists()) {
        qWarning() << "copyDirectoryRecursively: source does not exist:" << sourceDir;
        return false;
    }
    const QDir dest(destDir);
    if (!dest.exists()) {
        if (!dest.mkpath(QStringLiteral("."))) {
            qWarning() << "copyDirectoryRecursively: failed to create dest dir:" << destDir;
            return false;
        }
    }
    bool success = true;
    const QFileInfoList entries = source.entryInfoList(QDir::NoDotAndDotDot | QDir::Dirs | QDir::Files);
    for (const QFileInfo &entry : entries) {
        const QString srcPath = entry.absoluteFilePath();
        const QString dstPath = dest.absoluteFilePath(entry.fileName());
        if (entry.isDir()) {
            if (!copyDirectory(srcPath, dstPath)) {
                success = false;
            }
        } else {
            if (QFile::exists(dstPath)) {
                if (!QFile::remove(dstPath)) {
                    qWarning() << "copyDirectoryRecursively: failed to remove existing file:" << dstPath;
                }
            }
            if (!QFile::copy(srcPath, dstPath)) {
                qWarning() << "copyDirectoryRecursively: failed to copy" << srcPath << "to" << dstPath;
                success = false;
            }
        }
    }
    return success;
}

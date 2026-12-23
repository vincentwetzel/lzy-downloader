#pragma once

#include <QDir>
#include <QImage>

namespace GalleryFiles {
bool hasImageSuffix(const QString &path);
QImage readPreview(const QString &path, const QString &ffmpeg);
QString previewRelativePath(const QDir &download);
bool copyDirectory(const QString &sourceDir, const QString &destDir);
}

#include "TestUIWidgets.h"

#include <QImage>
#include <QLabel>
#include <QTemporaryDir>

void TestUIWidgets::testDownloadItemWidgetUpdatesMediaTypeAfterPivot()
{
    QVariantMap itemData{
        {QStringLiteral("id"), QStringLiteral("pivot-row")},
        {QStringLiteral("options"), QVariantMap{{QStringLiteral("type"), QStringLiteral("video")}}}
    };
    DownloadItemWidget widget(itemData);
    QLabel *typeIcon = widget.findChild<QLabel *>(QStringLiteral("downloadTypeIcon"));
    QVERIFY(typeIcon);
    QCOMPARE(typeIcon->toolTip(), QObject::tr("Download type: Video"));

    widget.updateProgress({
        {QStringLiteral("options"), QVariantMap{{QStringLiteral("type"), QStringLiteral("gallery")}}}
    });

    QTRY_COMPARE(typeIcon->toolTip(), QObject::tr("Download type: Gallery"));
    QCOMPARE(widget.getItemData().value(QStringLiteral("options")).toMap()
                 .value(QStringLiteral("type")).toString(), QStringLiteral("gallery"));
}

void TestUIWidgets::testDownloadItemWidgetLoadsGalleryPreviewAfterCompletion()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString previewPath = tempDir.filePath(QStringLiteral("gallery-preview.png"));
    QImage preview(40, 30, QImage::Format_RGB32);
    preview.fill(Qt::magenta);
    QVERIFY(preview.save(previewPath));

    DownloadItemWidget widget({{QStringLiteral("id"), QStringLiteral("gallery-preview")},
                               {QStringLiteral("options"), QVariantMap{{QStringLiteral("type"), QStringLiteral("gallery")}}}});
    QLabel *thumbnail = widget.findChild<QLabel *>(QStringLiteral("downloadThumbnail"));
    QVERIFY(thumbnail);
    widget.updateProgress({{QStringLiteral("thumbnail_path"), previewPath}});

    QTRY_VERIFY(!thumbnail->pixmap(Qt::ReturnByValue).isNull());
}

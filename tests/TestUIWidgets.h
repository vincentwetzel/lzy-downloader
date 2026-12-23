#ifndef TESTUIWIDGETS_H
#define TESTUIWIDGETS_H

#include <QtTest/QtTest>
#include "BaseTest.h"
#include "ui/DownloadItemWidget.h" // Includes ProgressLabelBar

class TestUIWidgets : public BaseTest {
    Q_OBJECT

private slots:
    void testProgressLabelBarFilling();
    void testStartTabCarriesPlaylistLogicIntoRequest();
    void testStartTabCookieWarningUsesSavedBrowserImmediately();
    void testDownloadItemWidgetFinishedState();
    void testDownloadItemWidgetUsesAggregateProgressAcrossStreams();
    void testDownloadItemWidgetCoalescesHighFrequencyProgress();
    void testDownloadItemWidgetKeepsActionsVisibleWhenNarrow();
    void testDownloadItemWidgetShowsMediaTypeIcon();
    void testDownloadItemWidgetUpdatesMediaTypeAfterPivot();
    void testDownloadItemWidgetLoadsGalleryPreviewAfterCompletion();
    void testDownloadItemWidgetLoadsRemoteThumbnail();
    void testAdvancedSettingsSectionsUseNaturalSpacing();
    void testBinariesPageUsesNaturalScrollDocument();
    void testDenoAppManagedInstallIsRecommended();
    void testRequiredToolsDialogDistinguishesExistingUpdates();
    void testDownloadHistoryUpdatesThumbnailAfterAsyncCacheCopy();
    void testHistoryThumbnailPathSurvivesPendingCacheCopy();
    void testApplicationUpdateBlocksConflictingClipboardAndDownloads();
    void testExtractorPatternsFilterClipboardAutopaste();

private slots:
    void init() {
        BaseTest::init();
    }

    void cleanup() {
        BaseTest::cleanup();
    }
};

#endif // TESTUIWIDGETS_H

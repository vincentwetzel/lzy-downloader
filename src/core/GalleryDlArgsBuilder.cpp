#include "GalleryDlArgsBuilder.h"
#include "core/ProcessUtils.h"
#include "core/DownloadTempCleanup.h"

#include <QDir>

GalleryDlArgsBuilder::GalleryDlArgsBuilder(ConfigManager *configManager)
    : m_configManager(configManager) {
}

QStringList GalleryDlArgsBuilder::build(const QString &url, const QVariantMap &options) {
    QStringList args;
    args << QStringLiteral("--verbose");

    // Output path - gallery-dl's --directory sets the base download directory
    const QString tempRoot = DownloadTempCleanup::resolveRoot(m_configManager);
    const QString tempPath = DownloadTempCleanup::pathForId(tempRoot, options.value(QStringLiteral("id")).toString());
    QDir().mkpath(tempPath);
    args << QStringLiteral("--directory") << tempPath;

    // Filename template - gallery-dl's -f supports full path templates with '/'
    // It creates subdirectories relative to --directory automatically
    QString filenameTemplate = m_configManager->get(QStringLiteral("General"), QStringLiteral("gallery_output_template"), QStringLiteral("{category}/{subcategory}/{id}_{filename}.{extension}")).toString();
    args << QStringLiteral("-f") << filenameTemplate;

    // Browser cookies are added by GalleryDlWorker only after an explicit
    // authentication diagnostic, matching the yt-dlp download flow.

    // Rate Limit
    QString rateLimit = options.value(QStringLiteral("rate_limit"), QStringLiteral("Unlimited")).toString();
    if (rateLimit == QStringLiteral("Unlimited")) {
        rateLimit = m_configManager->get(QStringLiteral("General"), QStringLiteral("rate_limit"), QStringLiteral("Unlimited")).toString();
    }

    const QString dynamicRateLimitProxy = options.value(QStringLiteral("rate_limit_proxy")).toString();
    if (!dynamicRateLimitProxy.isEmpty()) {
        args << QStringLiteral("--proxy") << dynamicRateLimitProxy;
    } else if (rateLimit != QStringLiteral("Unlimited")) {
        QString formattedRate = rateLimit;
        formattedRate.replace(QLatin1String(" MB/s"), QLatin1String("M")).replace(QLatin1String(" KB/s"), QLatin1String("K")).replace(QLatin1Char(' '), QString());
        args << QStringLiteral("--limit-rate") << formattedRate;
    }

    // Override duplicate download check
    if (options.value(QStringLiteral("override_archive"), false).toBool()) {
        args << QStringLiteral("--no-skip");
    }

    // Restrict filenames
    if (m_configManager->get(QStringLiteral("General"), QStringLiteral("restrict_filenames"), false).toBool()) {
        args << QStringLiteral("--restrict-filenames");
    }

    args << url;

    return args;
}

#pragma once

#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace YtDlpDiagnostics {

inline bool browserCookiesWereExtracted(const QString &output, const QString &browser)
{
    const QRegularExpression pattern(
        QStringLiteral("Extracted\\s+\\d+\\s+cookies\\s+from\\s+%1\\b")
            .arg(QRegularExpression::escape(browser)),
        QRegularExpression::CaseInsensitiveOption);
    return pattern.match(output).hasMatch();
}

inline bool challengeSolvingFailed(const QString &output)
{
    return output.contains(QStringLiteral("challenge solving failed"), Qt::CaseInsensitive);
}

inline bool ejsComponentsWereSkipped(const QString &output)
{
    const QStringList lines = output.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                           Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const bool identifiesSolver =
            line.contains(QStringLiteral("challenge solver"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("EJS"), Qt::CaseInsensitive);
        const bool identifiesRemoteComponent =
            line.contains(QStringLiteral("remote component"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("solver script"), Qt::CaseInsensitive);
        const bool unavailable =
            line.contains(QStringLiteral("skipped"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("unavailable"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("not found"), Qt::CaseInsensitive);
        if (identifiesSolver && identifiesRemoteComponent && unavailable) {
            return true;
        }
    }
    return false;
}

inline bool usesPipDistribution(const QString &output)
{
    const QStringList lines = output.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                           Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        if (line.contains(QStringLiteral("yt-dlp version"), Qt::CaseInsensitive) &&
            line.contains(QStringLiteral("(pip)"), Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

} // namespace YtDlpDiagnostics

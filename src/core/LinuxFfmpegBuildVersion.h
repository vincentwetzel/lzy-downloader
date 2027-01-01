#pragma once

#include "VersionParser.h"

#include <QRegularExpression>
#include <QString>
#include <QStringList>

class LinuxFfmpegBuildVersion {
public:
    static QString fromExecutableOutput(const QString &output)
    {
        static const QRegularExpression pattern(
            QStringLiteral("ffmpeg version n?([0-9]+\\.[0-9]+)(?:-([0-9]+)-g[0-9a-f]+)?"),
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch match = pattern.match(output);
        if (!match.hasMatch()) {
            return QString();
        }
        return match.captured(2).isEmpty()
            ? match.captured(1)
            : match.captured(1) + QLatin1Char('.') + match.captured(2);
    }

    static QString fromAssetName(const QString &assetName)
    {
        static const QRegularExpression pattern(
            QStringLiteral(R"(^ffmpeg-n([0-9]+\.[0-9]+)(?:-([0-9]+)-g[0-9a-f]+)?-linux64-lgpl-([0-9]+\.[0-9]+)\.tar\.xz$)"),
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch match = pattern.match(assetName);
        if (!match.hasMatch()) {
            return QString();
        }
        return match.captured(2).isEmpty()
            ? match.captured(1)
            : match.captured(1) + QLatin1Char('.') + match.captured(2);
    }

    static QString latestAssetName(const QStringList &assetNames)
    {
        QString latestName;
        Version latestVersion;
        for (const QString &assetName : assetNames) {
            const QString version = fromAssetName(assetName);
            if (version.isEmpty()) {
                continue;
            }
            const Version candidate = Version::parse(version);
            if (latestName.isEmpty() || candidate > latestVersion) {
                latestName = assetName;
                latestVersion = candidate;
            }
        }
        return latestName;
    }
};

#include "core/LinuxFfmpegBuildVersion.h"
#include "core/SystemPackageUpdateChecker.h"

#include <QtTest/QtTest>

class TestLinuxBinaryUpdates : public QObject {
    Q_OBJECT

private slots:
    void detectsNewerAptCandidate();
    void marksCurrentAptCandidateUpToDate();
    void detectsDnfCandidate();
    void parsesLatestLinuxFfmpegAssetAndBuildRevision();
};

void TestLinuxBinaryUpdates::detectsNewerAptCandidate()
{
    const auto runner = [](const QString &program, const QStringList &arguments, int) {
        if (program == QStringLiteral("dpkg-query") && arguments.value(0) == QStringLiteral("-S")) {
            return PackageCommandResult{true, 0, QStringLiteral("ffmpeg: /usr/bin/ffmpeg")};
        }
        if (program == QStringLiteral("dpkg-query")) {
            return PackageCommandResult{true, 0, QStringLiteral("6.1.1-3ubuntu5")};
        }
        if (program == QStringLiteral("apt-cache")) {
            return PackageCommandResult{true, 0, QStringLiteral("ffmpeg:\n  Installed: 6.1.1-3ubuntu5\n  Candidate: 6.1.2-1ubuntu1")};
        }
        if (program == QStringLiteral("dpkg")) {
            return PackageCommandResult{true, 0, QString()};
        }
        return PackageCommandResult{};
    };

    const SystemPackageUpdateState state = SystemPackageUpdateChecker::check(
        QStringLiteral("ffmpeg"), QStringLiteral("/usr/bin/ffmpeg"), runner);
    QVERIFY(state.known);
    QVERIFY(state.updateAvailable);
    QCOMPARE(state.manager, QStringLiteral("apt"));
    QCOMPARE(state.candidateVersion, QStringLiteral("6.1.2-1ubuntu1"));
}

void TestLinuxBinaryUpdates::marksCurrentAptCandidateUpToDate()
{
    const auto runner = [](const QString &program, const QStringList &arguments, int) {
        if (program == QStringLiteral("dpkg-query") && arguments.value(0) == QStringLiteral("-S")) {
            return PackageCommandResult{true, 0, QStringLiteral("ffmpeg: /usr/bin/ffmpeg")};
        }
        if (program == QStringLiteral("dpkg-query")) {
            return PackageCommandResult{true, 0, QStringLiteral("6.1.1-3ubuntu5")};
        }
        if (program == QStringLiteral("apt-cache")) {
            return PackageCommandResult{true, 0, QStringLiteral("Candidate: 6.1.1-3ubuntu5")};
        }
        if (program == QStringLiteral("dpkg")) {
            return PackageCommandResult{true, 1, QString()};
        }
        return PackageCommandResult{};
    };

    const SystemPackageUpdateState state = SystemPackageUpdateChecker::check(
        QStringLiteral("ffmpeg"), QStringLiteral("/usr/bin/ffmpeg"), runner);
    QVERIFY(state.known);
    QVERIFY(!state.updateAvailable);
    QCOMPARE(state.candidateVersion, QStringLiteral("6.1.1-3ubuntu5"));
}

void TestLinuxBinaryUpdates::detectsDnfCandidate()
{
    const auto runner = [](const QString &program, const QStringList &, int) {
        if (program == QStringLiteral("dpkg-query") || program == QStringLiteral("apt-cache")) {
            return PackageCommandResult{};
        }
        if (program == QStringLiteral("rpm")) {
            return PackageCommandResult{true, 0, QStringLiteral("ffmpeg-6.1.1-2.fc40.x86_64")};
        }
        if (program == QStringLiteral("dnf")) {
            return PackageCommandResult{true, 100, QStringLiteral("ffmpeg.x86_64 9.1.0-2 updates")};
        }
        return PackageCommandResult{};
    };

    const SystemPackageUpdateState state = SystemPackageUpdateChecker::check(
        QStringLiteral("ffmpeg"), QStringLiteral("/usr/bin/ffmpeg"), runner);
    QVERIFY(state.known);
    QVERIFY(state.updateAvailable);
    QCOMPARE(state.manager, QStringLiteral("dnf"));
    QCOMPARE(state.candidateVersion, QStringLiteral("9.1.0-2"));
}

void TestLinuxBinaryUpdates::parsesLatestLinuxFfmpegAssetAndBuildRevision()
{
    const QString older = QStringLiteral("ffmpeg-n9.1-62-gabcdef1234-linux64-lgpl-9.1.tar.xz");
    const QString newer = QStringLiteral("ffmpeg-n9.1-70-gfedcba4321-linux64-lgpl-9.1.tar.xz");
    const QString ignored = QStringLiteral("ffmpeg-n9.1-99-gfedcba4321-linux64-gpl-9.1.tar.xz");

    QCOMPARE(LinuxFfmpegBuildVersion::fromExecutableOutput(
                 QStringLiteral("ffmpeg version n9.1-70-gfedcba4321 Copyright (c) FFmpeg developers")),
             QStringLiteral("9.1.70"));
    QCOMPARE(LinuxFfmpegBuildVersion::fromAssetName(newer), QStringLiteral("9.1.70"));
    QCOMPARE(LinuxFfmpegBuildVersion::latestAssetName({older, ignored, newer}), newer);
    QVERIFY(LinuxFfmpegBuildVersion::fromAssetName(QStringLiteral("ffmpeg-n9.1-70-gfedcba4321-linuxarm64-lgpl-9.1.tar.xz")).isEmpty());
}

QTEST_GUILESS_MAIN(TestLinuxBinaryUpdates)

#include "TestLinuxBinaryUpdates.moc"

#include "SystemPackageUpdateChecker.h"

#include <QRegularExpression>

namespace {
PackageCommandResult run(const SystemPackageUpdateChecker::CommandRunner &runner,
                         const QString &program,
                         const QStringList &arguments,
                         int timeoutMs = 5000)
{
    return runner(program, arguments, timeoutMs);
}

bool succeeded(const PackageCommandResult &result)
{
    return result.started && result.exitCode == 0;
}
} // namespace

SystemPackageUpdateState SystemPackageUpdateChecker::check(
    const QString &packageName, const QString &binaryPath, const CommandRunner &runCommand)
{
    SystemPackageUpdateState state;

    const PackageCommandResult aptOwner = run(runCommand, QStringLiteral("dpkg-query"),
        {QStringLiteral("-S"), binaryPath});
    if (succeeded(aptOwner) && aptOwner.standardOutput.startsWith(packageName + QLatin1Char(':'))) {
        const PackageCommandResult installed = run(runCommand, QStringLiteral("dpkg-query"),
            {QStringLiteral("-W"), QStringLiteral("-f=${Version}"), packageName});
        const PackageCommandResult policy = run(runCommand, QStringLiteral("apt-cache"),
            {QStringLiteral("policy"), packageName});
        static const QRegularExpression candidatePattern(
            QStringLiteral(R"((?:^|\n)\s*Candidate:\s*(\S+))"));
        const QRegularExpressionMatch match = candidatePattern.match(policy.standardOutput);
        if (succeeded(installed) && succeeded(policy) && match.hasMatch() &&
            match.captured(1) != QStringLiteral("(none)")) {
            state.known = true;
            state.manager = QStringLiteral("apt");
            state.candidateVersion = match.captured(1);
            const PackageCommandResult compare = run(runCommand, QStringLiteral("dpkg"),
                {QStringLiteral("--compare-versions"), installed.standardOutput.trimmed(),
                 QStringLiteral("lt"), state.candidateVersion});
            state.updateAvailable = succeeded(compare);
            return state;
        }
    }

    const PackageCommandResult rpmOwner = run(runCommand, QStringLiteral("rpm"),
        {QStringLiteral("-qf"), binaryPath});
    if (succeeded(rpmOwner)) {
        state.known = true;
        state.manager = QStringLiteral("dnf");
        const PackageCommandResult checkUpdate = run(runCommand, QStringLiteral("dnf"),
            {QStringLiteral("check-update"), QStringLiteral("-q"), packageName}, 15000);
        state.updateAvailable = checkUpdate.started && checkUpdate.exitCode == 100;
        static const QRegularExpression candidatePattern(
            QStringLiteral(R"((?:^|\n)\s*\S+\s+(\S+)\s+\S+)"));
        const QRegularExpressionMatch match = candidatePattern.match(checkUpdate.standardOutput);
        if (match.hasMatch()) {
            state.candidateVersion = match.captured(1);
        }
        return state;
    }

    const PackageCommandResult pacmanOwner = run(runCommand, QStringLiteral("pacman"),
        {QStringLiteral("-Qo"), binaryPath});
    if (succeeded(pacmanOwner)) {
        state.known = true;
        state.manager = QStringLiteral("pacman");
        const PackageCommandResult outdated = run(runCommand, QStringLiteral("pacman"),
            {QStringLiteral("-Qu"), packageName});
        static const QRegularExpression candidatePattern(QStringLiteral(R"(->\s*(\S+))"));
        const QRegularExpressionMatch match = candidatePattern.match(outdated.standardOutput);
        if (match.hasMatch()) {
            state.updateAvailable = true;
            state.candidateVersion = match.captured(1);
        }
    }
    return state;
}

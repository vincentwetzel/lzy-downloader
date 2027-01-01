#pragma once

#include <QString>
#include <QStringList>
#include <functional>

struct PackageCommandResult {
    bool started = false;
    int exitCode = -1;
    QString standardOutput;
};

struct SystemPackageUpdateState {
    bool known = false;
    bool updateAvailable = false;
    QString candidateVersion;
    QString manager;
};

class SystemPackageUpdateChecker {
public:
    using CommandRunner = std::function<PackageCommandResult(
        const QString &program, const QStringList &arguments, int timeoutMs)>;

    static SystemPackageUpdateState check(const QString &packageName,
                                          const QString &binaryPath,
                                          const CommandRunner &runCommand);
};

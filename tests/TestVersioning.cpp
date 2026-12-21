#include "core/VersionParser.h"
#include "core/version.h"

#include <QtTest/QtTest>

class TestVersioning : public QObject {
    Q_OBJECT

private slots:
    void applicationVersionUsesThreePartReleaseVersion()
    {
        QString expected = QStringLiteral("%1.%2.%3")
                               .arg(APP_VERSION_MAJOR)
                               .arg(APP_VERSION_MINOR)
                               .arg(APP_VERSION_PATCH);
        QCOMPARE(QString::fromLatin1(APP_VERSION_STRING), expected);
    }

    void nextThreePartReleaseOutranksLegacyFourPartTag()
    {
        const Version legacyRelease = Version::parse(QStringLiteral("v1.2.70.85"));
        const Version nextRelease = Version::parse(QStringLiteral("v1.2.71"));

        QVERIFY(nextRelease > legacyRelease);
    }
};

QTEST_GUILESS_MAIN(TestVersioning)

#include "TestVersioning.moc"

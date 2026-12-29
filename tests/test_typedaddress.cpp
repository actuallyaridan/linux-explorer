#include "Locations.h"
#include "TypedAddress.h"

#include <QDir>
#include <QTest>

class TestTypedAddress : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void variables()
    {
        const QString home = QDir::homePath();
        QCOMPARE(TypedAddress::expandVariables("%userprofile%"), home);
        QCOMPARE(TypedAddress::expandVariables("%UserProfile%\\Music\\"),
                 home + "/Music");
        qputenv("EXPLORER_TEST", "/some/where");
        QCOMPARE(TypedAddress::expandVariables("%explorer_test%/x"),
                 QString("/some/where/x"));
    }

    // Percent signs and backslashes are ordinary letters in a Linux name
    void leavesTheRestAlone()
    {
        for (const char *text : {"/tmp/50% off/20% on", "%nosuchvariable%",
                                 "/a\\b", "~/x"}) {
            QCOMPARE(TypedAddress::expandVariables(text), QString(text));
        }
    }

    void shellFolders()
    {
        QCOMPARE(TypedAddress::shellFolder("shell:MyComputerFolder"),
                 Locations::computer());
        QCOMPARE(TypedAddress::shellFolder("shell:RecycleBinFolder"),
                 QUrl("trash:/"));
        QCOMPARE(TypedAddress::shellFolder("shell:my music"),
                 TypedAddress::shellFolder("Shell:MyMusic"));
        QVERIFY(TypedAddress::shellFolder("shell:downloads").isLocalFile());
        QVERIFY(TypedAddress::isShellFolder("shell:nonsense"));
        QVERIFY(!TypedAddress::shellFolder("shell:nonsense").isValid());
    }

    // A search's address has to give back exactly what was typed
    void searchKeepsWhatWasTyped()
    {
        const QUrl folder = QUrl::fromLocalFile("/tmp/R&D 50% #1+");
        for (const char *text : {"c++", "100%", "%20", "a&b=c", "#1",
                                 "kind:picture size:>1MB"}) {
            const QUrl url(Locations::search(folder, text).url());
            QCOMPARE(Locations::searchTerm(url), QString(text));
            QCOMPARE(Locations::searchFolder(url), folder);
        }
    }

    void contentSearchNeedsAWord()
    {
        const QUrl folder = QUrl::fromLocalFile("/tmp");
        QVERIFY(Locations::isContentSearch(
            Locations::search(folder, "word", true)));
        QVERIFY(!Locations::isContentSearch(
            Locations::search(folder, "kind:picture", true)));
    }
};

QTEST_GUILESS_MAIN(TestTypedAddress)
#include "test_typedaddress.moc"

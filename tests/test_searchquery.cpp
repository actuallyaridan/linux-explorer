#include "SearchQuery.h"

#include <KFileItem>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

class TestSearchQuery : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_folder;
    // A Wednesday
    const QDate m_today = QDate(2026, 7, 15);

    void makeFile(const QString &name, qint64 size, const QDate &modified)
    {
        QFile file(m_folder.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.resize(size));
        QVERIFY(file.setFileTime(modified.startOfDay().addSecs(3600),
                                 QFileDevice::FileModificationTime));
    }

    // The names a search finds, in order and with spaces between
    QString found(const QString &typed) const
    {
        const SearchQuery query(typed, m_today);
        QStringList names;
        const QStringList all = QDir(m_folder.path()).entryList(
            QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &name : all) {
            const KFileItem item(QUrl::fromLocalFile(m_folder.filePath(name)));
            if (query.matches(item))
                names << name;
        }
        return names.join(QLatin1Char(' '));
    }

private Q_SLOTS:
    void initTestCase()
    {
        makeFile("beach.png", 5 * 1024 * 1024 + 100, QDate(2026, 7, 15));
        makeFile("empty.txt", 0, QDate(2026, 7, 14));
        makeFile("report.pdf", 200 * 1024, QDate(2026, 7, 8));
        makeFile("song.mp3", 20 * 1024 * 1024, QDate(2026, 6, 30));
        makeFile("tool.sh", 100, QDate(2025, 2, 3));
        QVERIFY(QDir(m_folder.path()).mkdir("folder.png"));
    }

    void searches_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("names");

        const QString all =
            "beach.png empty.txt folder.png report.pdf song.mp3 tool.sh";
        QTest::newRow("nothing") << "" << all;
        QTest::newRow("part of a name") << "EPO" << "report.pdf";
        QTest::newRow("wildcard") << "*.p*" << "beach.png folder.png report.pdf";
        QTest::newRow("wildcard is the whole name") << "each*" << "";
        QTest::newRow("no pattern language") << ".*" << "";

        QTest::newRow("picture") << "kind:picture" << "beach.png";
        QTest::newRow("capitals") << "Kind:Pictures" << "beach.png";
        QTest::newRow("document") << "kind:document" << "empty.txt report.pdf";
        QTest::newRow("folder") << "kind:folder" << "folder.png";
        QTest::newRow("program") << "kind:program" << "tool.sh";
        QTest::newRow("either kind")
            << "kind:music kind:picture" << "beach.png song.mp3";

        QTest::newRow("larger") << "size:>10MB" << "song.mp3";
        QTest::newRow("smaller") << "size:<1kb" << "empty.txt tool.sh";
        QTest::newRow("exactly, and a bit") << "size:5MB" << "beach.png";
        QTest::newRow("decimals") << "size:>19,5MB" << "song.mp3";
        QTest::newRow("between") << "size:100KB..6MB" << "beach.png report.pdf";
        QTest::newRow("empty") << "size:empty" << "empty.txt";
        QTest::newRow("medium") << "size:medium" << "report.pdf";

        QTest::newRow("today") << "datemodified:today" << "beach.png";
        QTest::newRow("yesterday") << "date:yesterday" << "empty.txt";
        QTest::newRow("last week") << "datemodified:last week" << "report.pdf";
        QTest::newRow("last month") << "modified:last month" << "song.mp3";
        QTest::newRow("last month and a word") << "date:last month song" << "song.mp3";
        QTest::newRow("year") << "date:2025" << "tool.sh";
        QTest::newRow("before") << "date:<2026-07-01"
                                << "song.mp3 tool.sh";
        QTest::newRow("after") << "date:>2026-07-14" << "beach.png folder.png";
        QTest::newRow("dates between")
            << "date:2026-07-01..2026-07-14" << "empty.txt report.pdf";

        QTest::newRow("extension") << "ext:.pdf" << "report.pdf";
        QTest::newRow("filters together") << "kind:picture size:>10MB" << "";
        QTest::newRow("filter and word") << "ea kind:picture" << "beach.png";

        QTest::newRow("being typed") << "size:" << all;
        QTest::newRow("still being typed") << "size:>" << all;
        QTest::newRow("means nothing") << "kind:banana" << "";
        QTest::newRow("quoted") << "\"kind:picture\"" << "";
    }

    void searches()
    {
        QFETCH(QString, typed);
        QFETCH(QString, names);
        QCOMPARE(found(typed), names);
    }

    void splitsTheText()
    {
        const SearchQuery query("summer kind:picture trip size:>1MB");
        QCOMPARE(query.text(), QString("summer trip"));
        QVERIFY(query.hasFilters());
        QVERIFY(query.withoutText().text().isEmpty());
        QVERIFY(query.withoutText().hasFilters());
    }

    void workerPatterns()
    {
        // The worker finds nothing without a pattern, and refuses a bad one
        QCOMPARE(SearchQuery("kind:picture").workerPattern(), QString("."));
        for (const char *typed : {"c++", "*.txt", "a(b", "[x", "what?"}) {
            const QRegularExpression pattern(
                SearchQuery(QString(typed)).workerPattern());
            QVERIFY2(pattern.isValid(), typed);
        }
    }
};

QTEST_GUILESS_MAIN(TestSearchQuery)
#include "test_searchquery.moc"

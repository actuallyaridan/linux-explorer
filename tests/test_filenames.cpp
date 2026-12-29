#include "FileNames.h"

#include <QTest>

class TestFileNames : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void sizes_data()
    {
        QTest::addColumn<quint64>("bytes");
        QTest::addColumn<QString>("beginning");

        QTest::newRow("nothing") << quint64(0) << "0 bytes";
        QTest::newRow("below a kilobyte") << quint64(1023) << "1023 bytes";
        QTest::newRow("a kilobyte") << quint64(1024) << "1.00 KB";
        QTest::newRow("cut off, not rounded") << quint64(2047) << "1.99 KB";
        QTest::newRow("one decimal") << quint64(10629632) << "10.1 MB";
        QTest::newRow("no decimals") << quint64(200) * 1024 << "200 KB";
        QTest::newRow("gigabytes") << quint64(72787315291) << "67.7 GB";
    }

    void sizes()
    {
        QFETCH(quint64, bytes);
        QFETCH(QString, beginning);
        const QString text = FileNames::sizeText(bytes);
        QVERIFY2(text.startsWith(beginning), qPrintable(text));
    }

    // Past the last unit there is, which must not read beyond the list
    void enormousSize()
    {
        const quint64 petabyte = quint64(1) << 50;
        QVERIFY(FileNames::sizeText(petabyte).contains(QLatin1String("TB")));
    }

    void hiddenNames()
    {
        QCOMPARE(FileNames::hiddenName("notes.txt", true), QString(".notes.txt"));
        QCOMPARE(FileNames::hiddenName(".notes.txt", false), QString("notes.txt"));
    }

    void copyNames_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<int>("number");
        QTest::addColumn<QString>("copy");

        QTest::newRow("first") << "a.txt" << false << 1 << "a - Copy.txt";
        QTest::newRow("second") << "a.txt" << false << 2 << "a - Copy (2).txt";
        QTest::newRow("copy of a copy")
            << "a - Copy.txt" << false << 1 << "a - Copy - Copy.txt";
        QTest::newRow("two part ending")
            << "a.tar.gz" << false << 1 << "a - Copy.tar.gz";
        QTest::newRow("unknown ending") << "a.qqq" << false << 1 << "a - Copy.qqq";
        QTest::newRow("no ending") << "README" << false << 1 << "README - Copy";
        QTest::newRow("hidden") << ".bashrc" << false << 1 << ".bashrc - Copy";
        QTest::newRow("folder") << "my.folder" << true << 1 << "my.folder - Copy";
        QTest::newRow("percent") << "%2.txt" << false << 2 << "%2 - Copy (2).txt";
    }

    void copyNames()
    {
        QFETCH(QString, name);
        QFETCH(bool, isFolder);
        QFETCH(int, number);
        QFETCH(QString, copy);
        QCOMPARE(FileNames::copyName(name, isFolder, number), copy);
    }

    void numberedNames()
    {
        QCOMPARE(FileNames::numberedName("a.jpg", false, "Trip", 1),
                 QString("Trip (1).jpg"));
        QCOMPARE(FileNames::numberedName("a.b", true, "Trip", 2), QString("Trip (2)"));
        QCOMPARE(FileNames::numberedName(".a", false, "Trip", 3), QString("Trip (3)"));
        QCOMPARE(FileNames::numberedName("a.jpg", false, "100%1", 4),
                 QString("100%1 (4).jpg"));
    }
};

QTEST_GUILESS_MAIN(TestFileNames)
#include "test_filenames.moc"

#include "runner.h"

#include <QSignalSpy>
#include <QTest>

class TestRunner : public QObject {
    Q_OBJECT
private slots:
    // Each prompt is reported once, waits for its answer, and the answer never reaches the log
    void passwordPrompt_data()
    {
        QTest::addColumn<QString>("end");
        QTest::newRow("no newline") << QString();
        QTest::newRow("space") << QStringLiteral(" ");
        QTest::newRow("newline") << QStringLiteral("\\n");
        QTest::newRow("CRLF") << QStringLiteral("\\r\\n");
    }
    void passwordPrompt()
    {
        QFETCH(QString, end);
        Runner r;
        QSignalSpy prompts(&r, &Runner::passwordPrompt), lines(&r, &Runner::line), done(&r, &Runner::finished);
        const QString script = QStringLiteral("printf 'Enter password (1/10):%1'; read a; echo 'Wrong password!'; "
                                              "printf 'Enter password (2/10):%1'; read b; [ \"$a$b\" = badgood ]")
                                   .arg(end);
        QVERIFY(r.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), script}, QStringLiteral("/")));
        QTRY_COMPARE(prompts.size(), 1);
        QCOMPARE(prompts[0][0].toString(), QStringLiteral("Enter password (1/10):"));
        QTest::qWait(200); // unanswered, it keeps waiting: no EOF, no second try
        QCOMPARE(prompts.size(), 1);
        QCOMPARE(done.size(), 0);
        r.write("bad\n");
        QTRY_COMPARE(prompts.size(), 2);
        QCOMPARE(prompts[1][0].toString(), QStringLiteral("Enter password (2/10):"));
        r.write("good\n");
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done[0][0].toInt(), 0);
        for (const auto &l : std::as_const(lines))
            QVERIFY(!l[0].toString().contains(QLatin1String("good")));
    }
};

QTEST_GUILESS_MAIN(TestRunner)
#include "tst_runner.moc"

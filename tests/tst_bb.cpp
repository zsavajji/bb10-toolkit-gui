#include "bb.h"

#include <QTemporaryDir>
#include <QTest>

class TestBb : public QObject {
    Q_OBJECT
private slots:
    // A wrong hash costs a password attempt on the phone, so pin it to Sachesi's algorithm.
    // Vector from a line-for-line C mirror of InstallNet::HashPass (src/installer.cpp:1531).
    void hashPass()
    {
        QCOMPARE(bb::hashPass(QStringLiteral("hunter2"), "ABCDEF0123456789", QByteArray::fromHex("deadbeef01020304"), 1000).toHex().toUpper(),
                 QByteArray("CDB08C3197BA5BCA3BA0EF335194995A78FF564B7CF7FCC3C697BC483405B457B910DCAFEBABB593596DA67F2BBE5B8E02B332760AE84D67D5A3C2FF05E1EEC3"));
    }

    void barInfoRejectsNonZip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("junk.bar"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not a zip");
        f.close();
        const bb::BarInfo info = bb::barInfo(path);
        QCOMPARE(info.name, QStringLiteral("junk.bar"));
        QCOMPARE(info.error, QStringLiteral("not an installable .bar (not a zip file)"));
    }

    // Stored and deflated manifests, plus the OS/radio refusal
    void barInfoReadsManifest_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("version");
        QTest::addColumn<QString>("error");
        QTest::newRow("deflated") << "app-deflated.bar" << "com.example.app" << "1.2.3.4" << "";
        QTest::newRow("stored") << "app-stored.bar" << "com.example.app" << "1.2.3.4" << "";
        QTest::newRow("system") << "os.bar" << "qc8960.os" << "10.3.3.3216" << "OS/radio bar: use Sachesi";
    }

    void barInfoReadsManifest()
    {
        QFETCH(QString, fixture);
        const bb::BarInfo info = bb::barInfo(QFINDTESTDATA(QStringLiteral("data/") + fixture));
        QFETCH(QString, name);
        QFETCH(QString, version);
        QFETCH(QString, error);
        QCOMPARE(info.name, name);
        QCOMPARE(info.version, version);
        QCOMPARE(info.error, error);
    }

    // Rows may only say "Installed" once the phone has answered status=success: it is still working until then.
    void installReportsDoneAfterLastAnswer()
    {
        struct FakePhone : bb::Device {
            using bb::Device::Device;
            QStringList *log = nullptr;
            QByteArray call(const QString &, const QByteArray *body, const QString &file, const std::function<void(qint64)> &) override
            {
                if (!file.isEmpty()) return "<UpdateProgress><Status>Success</Status></UpdateProgress>";
                if (body && *body == "status=success") {
                    *log << QStringLiteral("UpdateEnd");
                    return "<UpdateEnd></UpdateEnd>";
                }
                return "<UpdateStart></UpdateStart>";
            }
        };
        QStringList log;
        bb::DeviceInfo info;
        info.ip = QStringLiteral("phone");
        FakePhone phone(info);
        phone.log = &log;
        const QString bar = QFINDTESTDATA("data/app-stored.bar");
        phone.install({bar, bar}, [&](const bb::Progress &p) {
            log << QString::number(p.index) + (p.phase == bb::Progress::Done ? " done" : p.phase == bb::Progress::Finish ? " finish" : " other");
        });
        QCOMPARE(log, QStringList({"0 finish", "1 finish", "UpdateEnd", "0 done", "1 done"}));
    }

    // The sidebar's free space must never answer a password challenge: wrong answers wipe the phone
    void freeSpaceOnlyWithoutPassword()
    {
        struct FakePhone : bb::Device {
            using bb::Device::Device;
            QByteArray login;
            QStringList pages;
            QByteArray call(const QString &page, const QByteArray *body, const QString &, const std::function<void(qint64)> &) override
            {
                pages << page + (body ? QStringLiteral("?") + QString::fromUtf8(*body) : QString());
                if (page.startsWith(QLatin1String("login.cgi"))) return login;
                return "<RimTabletResponse><DynamicProperties><Status>Success</Status><DeviceStatus>"
                       "<FreeApplicationSpace>5368709120</FreeApplicationSpace></DeviceStatus></DynamicProperties></RimTabletResponse>";
            }
        };
        bb::DeviceInfo info;
        info.protocol = 3;

        FakePhone locked(info);
        locked.login = "<RimTabletResponse><AuthChallenge><Challenge>abc</Challenge><Salt>00</Salt><ICount>1</ICount></AuthChallenge></RimTabletResponse>";
        QVERIFY(!locked.loginWithoutPassword());
        QCOMPARE(locked.pages, QStringList{QStringLiteral("login.cgi?request_version=3")});

        FakePhone open(info);
        open.login = "<RimTabletResponse><Auth><Status>Success</Status></Auth></RimTabletResponse>";
        QVERIFY(open.loginWithoutPassword());
        open.readFreeSpace();
        QCOMPARE(open.info().freeSpace, Q_INT64_C(5368709120));
        QCOMPARE(open.pages.last(), QStringLiteral("dynamicProperties.cgi?Get%20Dynamic%20Properties=Get%20Dynamic%20Properties"));
    }
};

QTEST_GUILESS_MAIN(TestBb)
#include "tst_bb.moc"

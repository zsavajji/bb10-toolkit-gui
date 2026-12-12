#include "devicepanel.h"

#include <QTest>

class TestDevicePanel : public QObject {
    Q_OBJECT
private slots:
    void modelNumbers()
    {
        QCOMPARE(QLatin1String(phoneModel(QStringLiteral("SQC100-1"))->name), QLatin1String("BlackBerry Classic"));
        QCOMPARE(QLatin1String(phoneModel(QStringLiteral("SQW100-1"))->picture), QLatin1String("passport.png"));
        QCOMPARE(QLatin1String(phoneModel(QStringLiteral("SQW100-4"))->picture), QLatin1String("passport-se.png"));
        QVERIFY(!phoneModel(QStringLiteral("BBB100-1")));
        QVERIFY(!phoneModel(QString()));
    }

    // Every picture the table names is in the resources and loads
    void pictures()
    {
        for (const PhoneModel &m : phoneModels) {
            if (m.picture)
                QVERIFY2(!QPixmap(QStringLiteral(":/devices/") + QLatin1String(m.picture)).isNull(), m.picture);
        }
    }
};

QTEST_MAIN(TestDevicePanel)
#include "tst_devicepanel.moc"

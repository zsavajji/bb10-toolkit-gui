#include "fusedaemon.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSignalSpy>
#include <QTest>

// call() needs a program to start: this binary, which as "-daemon" exits at once (see main). The answers
// are fed through handleLine() before the event loop delivers that exit.
static QString self()
{
    return QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
}

struct Answer {
    bool called = false;
    bool ok = false;
    QJsonObject data;
    QJsonObject error;
};

static FuseDaemon::Done into(Answer &a)
{
    return [&a](bool ok, const QJsonObject &data, const QJsonObject &error) { a = {true, ok, data, error}; };
}

class TstFuseDaemon : public QObject {
    Q_OBJECT
private slots:
    void hello();
    void eventsCarryTheId();
    void resultThenDone();
    void doneWithError();
    void doneWithoutResult();
    void malformedLines();
    void interleavedIds();
    void exitFailsPending();
    void missingTool();
    void replayListDevices();
};

void TstFuseDaemon::hello()
{
    FuseDaemon d(self());
    QSignalSpy ready(&d, &FuseDaemon::ready);
    d.handleLine(R"({"type":"hello","protocol":1,"tool":"bb-link","version":"1.2","methods":["connect"]})");
    QCOMPARE(ready.count(), 1);
    QCOMPARE(d.hello().value("tool").toString(), "bb-link");
    QCOMPARE(ready.at(0).at(0).toJsonObject().value("version").toString(), "1.2");
}

void TstFuseDaemon::eventsCarryTheId()
{
    FuseDaemon d(self());
    QSignalSpy log(&d, &FuseDaemon::log);
    QSignalSpy progress(&d, &FuseDaemon::progress);
    QSignalSpy event(&d, &FuseDaemon::daemonEvent);
    Answer a;
    QCOMPARE(d.call("listDevices", {}, into(a)), 1);
    d.handleLine(R"({"id":1,"type":"log","level":"info","message":"scanning"})");
    d.handleLine(R"({"id":1,"type":"progress","percent":50,"phase":"scan"})");
    d.handleLine(R"({"id":1,"type":"device","pin":"2A3B4C5D","connection":"USB","address":"169.254.0.1"})");
    QCOMPARE(log.count(), 1);
    QCOMPARE(log.at(0), (QVariantList{1, "info", "scanning"}));
    QCOMPARE(progress.count(), 1);
    QCOMPARE(progress.at(0).at(0).toInt(), 1);
    QCOMPARE(progress.at(0).at(1).toJsonObject().value("percent").toInt(), 50);
    QCOMPARE(event.count(), 1);
    QCOMPARE(event.at(0).at(0).toInt(), 1);
    QCOMPARE(event.at(0).at(1).toString(), "device");
    QCOMPARE(event.at(0).at(2).toJsonObject().value("pin").toString(), "2A3B4C5D");
    QVERIFY(!a.called);
}

void TstFuseDaemon::resultThenDone()
{
    FuseDaemon d(self());
    Answer a;
    const int id = d.call("connect", {{"host", "169.254.0.1"}}, into(a));
    QCOMPARE(id, 1);
    d.handleLine(R"({"id":1,"type":"result","command":"connect","data":{"session":"s1"},"raw":null})");
    QVERIFY(!a.called);
    d.handleLine(R"({"id":1,"type":"done","ok":true})" "\r\n");
    QVERIFY(a.called);
    QVERIFY(a.ok);
    QCOMPARE(a.data.value("session").toString(), "s1");
}

void TstFuseDaemon::doneWithError()
{
    FuseDaemon d(self());
    Answer a;
    d.call("pairDevice", {}, into(a));
    d.handleLine(R"({"id":1,"type":"done","ok":false,"error":{"code":"PAIRING_EXISTS","message":"already paired"}})");
    QVERIFY(a.called);
    QVERIFY(!a.ok);
    QCOMPARE(a.error.value("message").toString(), "already paired");
}

void TstFuseDaemon::doneWithoutResult()
{
    FuseDaemon d(self());
    Answer a;
    d.call("disconnect", {{"session", "s1"}}, into(a));
    d.handleLine(R"({"id":1,"type":"done","ok":true})");
    QVERIFY(a.called);
    QVERIFY(a.ok);
    QVERIFY(a.data.isEmpty());
}

void TstFuseDaemon::malformedLines()
{
    FuseDaemon d(self());
    QSignalSpy log(&d, &FuseDaemon::log);
    d.handleLine("{not json");
    d.handleLine("[1,2]");
    d.handleLine("");
    d.handleLine(R"({"id":7,"type":"done","ok":true})"); // nobody asked: ignored
    QCOMPARE(log.count(), 2);
    for (const QVariantList &args : std::as_const(log)) {
        QCOMPARE(args.at(0).toInt(), -1);
        QCOMPARE(args.at(1).toString(), "warn");
    }
}

void TstFuseDaemon::interleavedIds()
{
    FuseDaemon d(self());
    Answer a, b;
    QCOMPARE(d.call("listDevices", {}, into(a)), 1);
    QCOMPARE(d.call("getDeviceProperties", {}, into(b)), 2);
    d.handleLine(R"({"id":2,"type":"result","command":"getDeviceProperties","data":{"n":2}})");
    d.handleLine(R"({"id":1,"type":"result","command":"listDevices","data":{"n":1}})");
    d.handleLine(R"({"id":2,"type":"done","ok":true})");
    QVERIFY(b.called);
    QVERIFY(!a.called);
    d.handleLine(R"({"id":1,"type":"done","ok":false,"error":{"message":"x"}})");
    QCOMPARE(a.data.value("n").toInt(), 1);
    QVERIFY(!a.ok);
    QCOMPARE(b.data.value("n").toInt(), 2);
    QVERIFY(b.ok);
}

void TstFuseDaemon::exitFailsPending()
{
    FuseDaemon d(self());
    QSignalSpy exited(&d, &FuseDaemon::exited);
    Answer a, b;
    d.call("listDevices", {}, into(a));
    d.call("listDevices", {}, into(b));
    QVERIFY(exited.wait(10000));
    const QString reason = exited.at(0).at(0).toString();
    QVERIFY2(reason.contains("code 3"), qPrintable(reason));
    for (const Answer *x : {&a, &b}) {
        QVERIFY(x->called);
        QVERIFY(!x->ok);
        QCOMPARE(x->error.value("message").toString(), reason);
    }
}

void TstFuseDaemon::missingTool()
{
    FuseDaemon d("no-such-tool-tst-fusedaemon");
    Answer a;
    QCOMPARE(d.call("listDevices", {}, into(a)), -1);
    QVERIFY(a.called);
    QVERIFY(!a.ok);
    QVERIFY(!a.error.value("message").toString().isEmpty());
}

// Recorded from the real bb-link daemon: its hello and the answer to a listDevices with id 1
void TstFuseDaemon::replayListDevices()
{
    QFile f(TEST_DATA_DIR "/bb-link-listdevices.jsonl");
    if (!f.open(QIODevice::ReadOnly))
        QSKIP("tests/data/bb-link-listdevices.jsonl not recorded yet");
    FuseDaemon d(self());
    QSignalSpy log(&d, &FuseDaemon::log);
    Answer a;
    QCOMPARE(d.call("listDevices", {}, into(a)), 1);
    while (!f.atEnd())
        d.handleLine(f.readLine());
    const QJsonArray methods = d.hello().value("methods").toArray();
    for (const char *m : {"connect", "listDevices", "pairDevice", "removePairing"})
        QVERIFY2(methods.contains(QLatin1String(m)), m);
    QVERIFY(a.called);
    for (const QVariantList &args : std::as_const(log))
        QVERIFY2(args.at(0).toInt() != -1, qPrintable(args.at(2).toString())); // no unreadable lines
}

int main(int argc, char *argv[])
{
    if (argc > 1 && qstrcmp(argv[1], "-daemon") == 0)
        return 3;
    QCoreApplication app(argc, argv);
    TstFuseDaemon t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_fusedaemon.moc"

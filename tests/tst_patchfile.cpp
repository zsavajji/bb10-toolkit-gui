#include "patchfile.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace patch;

class TstPatchFile : public QObject {
    Q_OBJECT
private slots:
    void splitArgs_data();
    void splitArgs();
    void roundTrip_data();
    void roundTrip();
    void disabledDetection_data();
    void disabledDetection();
    void formatAfterEdit();
    void validate_data();
    void validate();
    void pushSource();
    void templatesParse();
    void templateSwitch();
    void moveLines();
    void authorizedKeys();
    void hostKeys();
};

// Only public keys go in, each once; a private key never reaches the file that is pushed to the phone
void TstPatchFile::authorizedKeys()
{
    QTemporaryDir dir;
    const QString path = QDir(dir.path()).filePath(QLatin1String(authorizedKeysFile));
    auto content = [&] {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };

    QVERIFY(!addAuthorizedKeys(dir.path(), "-----BEGIN OPENSSH PRIVATE KEY-----\nb3BlbnNzaC1rZXk=\n"
                                           "-----END OPENSSH PRIVATE KEY-----\n").isEmpty());
    QVERIFY(!addAuthorizedKeys(dir.path(), "ssh-rsa AAAAB3Nza\n-----BEGIN OPENSSH PRIVATE KEY-----\n").isEmpty());
    QVERIFY(!addAuthorizedKeys(dir.path(), "\n").isEmpty());
    // BB10's sshd predates ed25519
    QVERIFY(addAuthorizedKeys(dir.path(), "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIK0 me@mac\n").contains(u"ed25519"));
    QVERIFY(!QFile::exists(path));

    QCOMPARE(addAuthorizedKeys(dir.path(), "ssh-rsa AAAAB3NzaC1yc2EAAAADAQAB me@mac\n"), QString());
    QCOMPARE(addAuthorizedKeys(dir.path(), "ssh-rsa AAAAB3NzaC1yc2EAAAADAQAB me@other\n"), QString());
    QCOMPARE(content(), QByteArray("ssh-rsa AAAAB3NzaC1yc2EAAAADAQAB me@mac\n"));

    // A file edited by hand without a final newline, and a key saved on Windows
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("ssh-rsa AAAAB3NzaC1yc2EAAAADAQAB me@mac");
    f.close();
    QCOMPARE(addAuthorizedKeys(dir.path(), "ssh-rsa AAAAB3NzaC1yc2E= work\r\n"), QString());
    QCOMPARE(content(), QByteArray("ssh-rsa AAAAB3NzaC1yc2EAAAADAQAB me@mac\nssh-rsa AAAAB3NzaC1yc2E= work\n"));
}

// The host keys come out in PEM, which old sshd reads, and an existing pair is never replaced
void TstPatchFile::hostKeys()
{
    if (QStandardPaths::findExecutable(QStringLiteral("ssh-keygen")).isEmpty())
        QSKIP("ssh-keygen not installed");
    QTemporaryDir dir;
    const QString key = QDir(dir.path()).filePath(QLatin1String(hostKeyFile));
    QCOMPARE(createHostKeys(dir.path()), QString());
    QFile f(key);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray pem = f.readAll();
    QVERIFY(pem.startsWith("-----BEGIN RSA PRIVATE KEY-----"));
    QVERIFY(QFile::exists(key + QStringLiteral(".pub")));
    QVERIFY(!createHostKeys(dir.path()).isEmpty());
    f.seek(0);
    QCOMPARE(f.readAll(), pem);
}

void TstPatchFile::splitArgs_data()
{
    QTest::addColumn<QString>("line");
    QTest::addColumn<QStringList>("args");
    QTest::newRow("plain") << "touch /x" << QStringList{"touch", "/x"};
    QTest::newRow("quotes") << R"(push "a b" "/c d")" << QStringList{"push", "a b", "/c d"};
    QTest::newRow("quote mid-word") << R"(a"b c"d)" << QStringList{"ab cd"};
    QTest::newRow("hash in quotes cuts") << R"(push "a#b" /c)" << QStringList{"push", "a"};
    QTest::newRow("hash comment") << "touch /x # note" << QStringList{"touch", "/x"};
    QTest::newRow("tab not separator") << "touch\t/x y" << QStringList{"touch\t/x", "y"};
    QTest::newRow("repeated spaces") << "  rm   -r    /x  " << QStringList{"rm", "-r", "/x"};
    QTest::newRow("empty quotes") << R"("")" << QStringList{};
    QTest::newRow("empty quotes between") << R"(a "" b)" << QStringList{"a", "b"};
}

void TstPatchFile::splitArgs()
{
    QFETCH(QString, line);
    QFETCH(QStringList, args);
    QCOMPARE(patch::splitArgs(line), args);
}

void TstPatchFile::roundTrip_data()
{
    QTest::addColumn<QByteArray>("data");
    QTest::newRow("default") << defaultFile();
    QTest::newRow("crlf") << QByteArray("# c\r\ntouch /x\r\n\r\n#touch /y\r\n");
    QTest::newRow("no trailing newline") << QByteArray("touch /x\n#touch /y");
    QTest::newRow("trailing note") << QByteArray("touch  \"/a b\"   # note\n");
    QTest::newRow("empty") << QByteArray();
    QTest::newRow("only newline") << QByteArray("\n");
    QTest::newRow("whitespace blank") << QByteArray("  \t\ntouch /x\n");
}

void TstPatchFile::roundTrip()
{
    QFETCH(QByteArray, data);
    QCOMPARE(serialize(parse(data)), data);
}

void TstPatchFile::disabledDetection_data()
{
    QTest::addColumn<QString>("line");
    QTest::addColumn<int>("kind");
    QTest::addColumn<bool>("enabled");
    QTest::newRow("disabled") << "#touch /x" << int(Kind::Command) << false;
    QTest::newRow("disabled upper") << "#TOUCH /x" << int(Kind::Command) << false;
    QTest::newRow("space after hash") << "# touch /x" << int(Kind::Comment) << true;
    QTest::newRow("prose") << "# Enable base root helpers" << int(Kind::Comment) << true;
    QTest::newRow("unknown word") << "#hello world" << int(Kind::Comment) << true;
    QTest::newRow("bare hash") << "#" << int(Kind::Comment) << true;
    QTest::newRow("enabled") << "touch /x" << int(Kind::Command) << true;
    QTest::newRow("blank") << "   " << int(Kind::Blank) << true;
}

void TstPatchFile::disabledDetection()
{
    QFETCH(QString, line);
    QFETCH(int, kind);
    QFETCH(bool, enabled);
    const Line l = parseLine(line);
    QCOMPARE(int(l.kind), kind);
    QCOMPARE(l.enabled, enabled);
    if (l.kind == Kind::Command)
        QCOMPARE(l.command, QStringLiteral("touch"));
}

void TstPatchFile::formatAfterEdit()
{
    Line l = parseLine(QStringLiteral("push  a   /b # keep"));
    QCOMPARE(formatLine(l), QStringLiteral("push  a   /b # keep"));
    l.args = {QStringLiteral("my file"), QStringLiteral("/b"), QString()};
    l.raw.clear();
    QCOMPARE(formatLine(l), QStringLiteral(R"(push "my file" /b "")"));
    l.enabled = false;
    QCOMPARE(formatLine(l), QStringLiteral(R"(#push "my file" /b "")"));

    Line d = parseLine(QStringLiteral("#touch /x"));
    d.enabled = true;
    d.raw.clear();
    QCOMPARE(formatLine(d), QStringLiteral("touch /x"));

    Line c = parseLine(QStringLiteral("# hi"));
    QCOMPARE(c.text, QStringLiteral(" hi"));
    c.raw.clear();
    QCOMPARE(formatLine(c), QStringLiteral("# hi"));
}

void TstPatchFile::validate_data()
{
    QTest::addColumn<QString>("line");
    QTest::addColumn<QString>("error"); // substring of the message, "" = valid
    QTest::newRow("touch") << "touch /x" << "";
    QTest::newRow("mkdir") << "mkdir /x" << "";
    QTest::newRow("mkdir -p") << "mkdir -p /x" << "";
    QTest::newRow("mkdir 3 args") << "mkdir -p /x /y" << "wrong number";
    QTest::newRow("mkdir -p alone") << "mkdir -p" << "wrong number";
    QTest::newRow("chmod") << "chmod 755 /x" << "";
    QTest::newRow("chmod -R") << "chmod -R 0644 /x" << "";
    QTest::newRow("chmod 75a") << "chmod 75a /x" << "octal";
    QTest::newRow("chown") << "chown 0:0 /x" << "";
    QTest::newRow("chown dot") << "chown -R 1000. /x" << "";
    QTest::newRow("chown a:b") << "chown a:b /x" << "numeric";
    QTest::newRow("chown :gid") << "chown :0 /x" << "";
    QTest::newRow("chown colon only") << "chown : /x" << "numeric";
    QTest::newRow("replace") << "replace /f old new" << "";
    QTest::newRow("removeapp") << "removeapp com.foo" << "";
    QTest::newRow("removeapp appworld") << "removeapp appworld" << "sys.appworld";
    QTest::newRow("removeapp sys.appworld") << "removeapp com.foo sys.appworld" << "sys.appworld";
    QTest::newRow("rm") << "rm -rf /x /y" << "";
    QTest::newRow("rm no target") << "rm -r" << "missing path";
    QTest::newRow("rm bad flag") << "rm -x /y" << "unsupported flag";
    QTest::newRow("addstring") << R"(addstring /f "a line")" << "";
    QTest::newRow("unknown") << "frobnicate /x" << "unknown command";
    QTest::newRow("empty") << R"("")" << "empty command";
    QTest::newRow("tab") << "touch /x\ty" << "tab";
    QTest::newRow("comment") << "# whatever" << "";
}

void TstPatchFile::validate()
{
    QFETCH(QString, line);
    QFETCH(QString, error);
    const QString msg = patch::validate(parseLine(line), {});
    if (error.isEmpty()) {
        QCOMPARE(msg, QString());
    } else {
        QVERIFY2(msg.contains(error), qPrintable(msg));
        if (msg != QLatin1String("unknown command") && msg != QLatin1String("empty command"))
            QVERIFY2(msg.endsWith(usage(parseLine(line).command)), qPrintable(msg));
    }
}

void TstPatchFile::pushSource()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("patchdata/etc")));
    QFile f(dir.filePath(QStringLiteral("patchdata/etc/file")));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.close();

    QCOMPARE(patch::validate(parseLine(QStringLiteral("push patchdata/etc/file /x")), dir.path()), QString());
    QCOMPARE(patch::validate(parseLine(QStringLiteral("push patchdata /x/")), dir.path()), QString());
    QCOMPARE(patch::validate(parseLine(QStringLiteral("push \"%1\" /x").arg(f.fileName())), dir.path()), QString());
    QVERIFY(patch::validate(parseLine(QStringLiteral("push missing /x")), dir.path()).contains("not found"));
    QVERIFY(patch::validate(parseLine(QStringLiteral("push a b c")), dir.path()).contains("wrong number"));
    // Untitled file: no folder to resolve against, so the source isn't checked
    QCOMPARE(patch::validate(parseLine(QStringLiteral("push missing /x")), QString()), QString());

    Line hash;
    hash.kind = Kind::Command;
    hash.command = QStringLiteral("push");
    hash.args = {QStringLiteral("a#b"), QStringLiteral("/x")};
    QVERIFY(patch::validate(hash, {}).contains(QLatin1String("'#'")));
}

void TstPatchFile::templatesParse()
{
    for (const Template &t : templates()) {
        QCOMPARE(t.lines.first(), QStringLiteral("# ") + t.name);
        QCOMPARE(int(parseLine(t.lines.first()).kind), int(Kind::Comment));
        for (const QString &s : t.lines.mid(1)) {
            const Line l = parseLine(s);
            QCOMPARE(int(l.kind), int(Kind::Command));
            QCOMPARE(patch::validate(l, {}), QString());
        }
    }
    const Document d = parse(defaultFile());
    QCOMPARE(d.lines.size(), 8);
    QVERIFY(!d.lines.last().enabled);
}

static Template byName(const QString &name)
{
    for (const Template &t : templates())
        if (t.name == name)
            return t;
    return {};
}

static QStringList touched(const Document &d)
{
    QStringList out;
    for (const Line &l : d.lines)
        out << l.args.value(0);
    return out;
}

void TstPatchFile::templateSwitch()
{
    Document d = parse(defaultFile());
    QCOMPARE(templateState(d, byName("Root helpers")), State::On);
    QCOMPARE(templateState(d, byName("SSH daemon at boot")), State::On);
    QCOMPARE(templateState(d, byName("BerryCore apps as root")), State::Off);
    QCOMPARE(templateState(d, byName("SSH authorized key")), State::Off);

    // Only the disabled line changes
    const Template berry = byName("BerryCore apps as root");
    setTemplate(d, berry, true);
    QCOMPARE(templateState(d, berry), State::On);
    QCOMPARE(d.lines.size(), 8);
    QByteArray expected = defaultFile();
    expected.replace("#touch /var/rootdata/use.berrycore", "touch /var/rootdata/use.berrycore");
    QCOMPARE(serialize(d), expected);

    // Missing lines are appended under a blank and the "# name" comment, once
    d = parse(defaultFile());
    const Template key = byName("SSH authorized key");
    setTemplate(d, key, true);
    QCOMPARE(d.lines.size(), 13);
    QCOMPARE(templateState(d, key), State::On);
    d.lines[12].enabled = false;
    d.lines[12].raw.clear();
    QCOMPARE(templateState(d, key), State::Partial);
    setTemplate(d, key, false);
    QCOMPARE(templateState(d, key), State::Off);
    QCOMPARE(d.lines.size(), 13);
    setTemplate(d, key, true);
    QCOMPARE(templateState(d, key), State::On);
    QCOMPARE(d.lines.size(), 13);

    // One of three commands present: the others go right after it, no new comment
    d = parse(QByteArray("touch x\n") + key.lines[1].toUtf8() + "\ntouch y\n");
    setTemplate(d, key, true);
    QCOMPARE(d.lines.size(), 5);
    QCOMPARE(formatLine(d.lines[1]), key.lines[1]);
    QCOMPARE(formatLine(d.lines[2]), key.lines[2]);
    QCOMPARE(formatLine(d.lines[3]), key.lines[3]);
    QCOMPARE(formatLine(d.lines[4]), QStringLiteral("touch y"));
}

void TstPatchFile::moveLines()
{
    Document d = parse("touch a\ntouch b\ntouch c\ntouch d\n");
    QList<int> rows{1, 2};
    QVERIFY(patch::moveLines(d, rows, -1));
    QCOMPARE(touched(d), (QStringList{"b", "c", "a", "d"}));
    QCOMPARE(rows, (QList<int>{0, 1}));
    QVERIFY(!patch::moveLines(d, rows, -1));
    QCOMPARE(touched(d), (QStringList{"b", "c", "a", "d"}));
    QCOMPARE(rows, (QList<int>{0, 1}));

    d = parse("touch a\ntouch b\ntouch c\ntouch d\n");
    rows = {0, 2};
    QVERIFY(patch::moveLines(d, rows, 1));
    QCOMPARE(touched(d), (QStringList{"b", "a", "d", "c"}));
    QCOMPARE(rows, (QList<int>{1, 3}));
    rows = {3};
    QVERIFY(!patch::moveLines(d, rows, 1));
    rows = {};
    QVERIFY(!patch::moveLines(d, rows, 1));
}

QTEST_APPLESS_MAIN(TstPatchFile)
#include "tst_patchfile.moc"

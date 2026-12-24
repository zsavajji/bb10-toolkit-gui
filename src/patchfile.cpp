#include "patchfile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>

namespace patch {

QStringList splitArgs(const QString &s)
{
    QStringList out;
    QString cur;
    bool inQuote = false;
    for (QChar c : s.left(s.indexOf(u'#'))) {
        if (c == u'"') {
            inQuote = !inQuote;
        } else if (c == u' ' && !inQuote) {
            if (!cur.isEmpty())
                out << cur;
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.isEmpty())
        out << cur;
    return out;
}

Line parseLine(const QString &raw)
{
    Line l;
    l.raw = raw;
    if (l.raw.endsWith(u'\r'))
        l.raw.chop(1);
    if (l.raw.trimmed().isEmpty())
        return l;

    qsizetype i = 0;
    while (l.raw[i] == u' ')
        ++i;
    QStringList tokens;
    if (l.raw[i] == u'#') {
        const QString body = l.raw.mid(i + 1);
        if (!body.isEmpty() && body[0] != u' ')
            tokens = splitArgs(body);
        if (tokens.isEmpty() || !commands().contains(tokens[0].toLower())) {
            l.kind = Kind::Comment;
            l.text = body;
            return l;
        }
        l.enabled = false;
    } else {
        // Untrimmed on purpose: bb10mt splits on spaces only, so a leading tab is part of the command
        tokens = splitArgs(l.raw);
    }
    l.kind = Kind::Command;
    l.command = tokens.value(0).toLower();
    l.args = tokens.mid(1);
    return l;
}

QString formatLine(const Line &l)
{
    if (!l.raw.isEmpty())
        return l.raw;
    switch (l.kind) {
    case Kind::Blank:
        return {};
    case Kind::Comment:
        return u'#' + l.text;
    case Kind::Command:
        break;
    }
    QStringList parts{l.command};
    for (const QString &a : l.args)
        parts << (a.isEmpty() || a.contains(u' ') ? u'"' + a + u'"' : a);
    const QString s = parts.join(u' ');
    return l.enabled ? s : u'#' + s;
}

Document parse(const QByteArray &utf8)
{
    Document d;
    const QString text = QString::fromUtf8(utf8);
    d.crlf = text.contains(QLatin1String("\r\n"));
    d.trailingNewline = text.endsWith(u'\n');
    QStringList rows = text.split(u'\n');
    if (d.trailingNewline)
        rows.removeLast();
    for (const QString &r : rows)
        d.lines << parseLine(r);
    return d;
}

QByteArray serialize(const Document &d)
{
    QStringList rows;
    for (const Line &l : d.lines)
        rows << formatLine(l);
    const QString eol = d.crlf ? QStringLiteral("\r\n") : QStringLiteral("\n");
    QString text = rows.join(eol);
    if (d.trailingNewline && !d.lines.isEmpty())
        text += eol;
    return text.toUtf8();
}

QStringList commands()
{
    return {QStringLiteral("mkdir"), QStringLiteral("push"), QStringLiteral("touch"),
            QStringLiteral("chmod"), QStringLiteral("chown"), QStringLiteral("replace"),
            QStringLiteral("removeapp"), QStringLiteral("rm"), QStringLiteral("addstring")};
}

QString usage(const QString &command)
{
    static const QHash<QString, QString> u{
        {QStringLiteral("mkdir"), QStringLiteral("mkdir [-p] <path>")},
        {QStringLiteral("push"), QStringLiteral("push <local_src> <qnx_dst>")},
        {QStringLiteral("touch"), QStringLiteral("touch <file>")},
        {QStringLiteral("chmod"), QStringLiteral("chmod [-R] <octal mode> <path>")},
        {QStringLiteral("chown"), QStringLiteral("chown [-R] <uid>[:<gid>] <path>")},
        {QStringLiteral("replace"), QStringLiteral("replace <file> <old> <new>")},
        {QStringLiteral("removeapp"), QStringLiteral("removeapp <appid> [<appid> ...]")},
        {QStringLiteral("rm"), QStringLiteral("rm [-r|-R|-rf|-fr] <path> [...]")},
        {QStringLiteral("addstring"), QStringLiteral("addstring <file> <string>")},
    };
    return u.value(command);
}

QString about(const QString &command)
{
    static const QHash<QString, QString> a{
        {QStringLiteral("mkdir"), QStringLiteral("Make a folder on the phone")},
        {QStringLiteral("push"), QStringLiteral("Copy a file or folder to the phone")},
        {QStringLiteral("touch"), QStringLiteral("Make an empty file on the phone")},
        {QStringLiteral("chmod"), QStringLiteral("Set a file's permissions")},
        {QStringLiteral("chown"), QStringLiteral("Set a file's owner")},
        {QStringLiteral("replace"), QStringLiteral("Replace text in a file")},
        {QStringLiteral("removeapp"), QStringLiteral("Remove apps by part of their name")},
        {QStringLiteral("rm"), QStringLiteral("Delete files or folders on the phone")},
        {QStringLiteral("addstring"), QStringLiteral("Add a line to a file, if missing")},
    };
    return a.value(command);
}

static QString checkArgs(const QString &cmd, const QStringList &a, const QString &baseDir)
{
    const qsizetype n = a.size();
    const QString count = QStringLiteral("wrong number of arguments");
    // chmod/chown: <mode|owner> <path>, optionally preceded by -R
    const bool optR = n == 2 || (n == 3 && a[0] == QLatin1String("-R"));

    if (cmd == QLatin1String("mkdir"))
        return (n == 1 && a[0] != QLatin1String("-p")) || (n == 2 && a[0] == QLatin1String("-p")) ? QString() : count;
    if (cmd == QLatin1String("push")) {
        if (n != 2)
            return count;
        if (!baseDir.isEmpty() && !QFileInfo::exists(QDir(baseDir).filePath(a[0])))
            return QStringLiteral("source not found: %1").arg(a[0]);
        return {};
    }
    if (cmd == QLatin1String("touch"))
        return n == 1 ? QString() : count;
    if (cmd == QLatin1String("chmod")) {
        if (!optR)
            return count;
        static const QRegularExpression mode(QStringLiteral("^[0-7]{1,4}$"));
        return mode.match(a[n - 2]).hasMatch() ? QString() : QStringLiteral("mode must be octal, e.g. 644");
    }
    if (cmd == QLatin1String("chown")) {
        if (!optR)
            return count;
        // uid, uid:gid, :gid or uid: ('.' works as ':'), with at least one number
        static const QRegularExpression owner(QStringLiteral("^(?=.*[0-9])[0-9]*([:.][0-9]*)?$"));
        return owner.match(a[n - 2]).hasMatch() ? QString()
                                                         : QStringLiteral("owner must be a numeric uid[:gid]");
    }
    if (cmd == QLatin1String("replace"))
        return n == 3 ? QString() : count;
    if (cmd == QLatin1String("removeapp")) {
        if (n < 1)
            return count;
        for (const QString &id : a) {
            // bb10mt matches app names by substring; case-insensitive here to stay on the safe side
            if (QStringLiteral("sys.appworld").contains(id, Qt::CaseInsensitive))
                return QStringLiteral("would remove sys.appworld, which autoroot v4 needs");
        }
        return {};
    }
    if (cmd == QLatin1String("rm")) {
        static const QStringList flags{QStringLiteral("-r"), QStringLiteral("-R"), QStringLiteral("-rf"),
                                       QStringLiteral("-fr")};
        int targets = 0;
        for (const QString &x : a) {
            if (flags.contains(x))
                continue;
            if (x.startsWith(u'-'))
                return QStringLiteral("unsupported flag %1").arg(x);
            ++targets;
        }
        return targets ? QString() : QStringLiteral("missing path");
    }
    if (cmd == QLatin1String("addstring"))
        return n == 2 ? QString() : count;
    return {};
}

QString validate(const Line &l, const QString &baseDir)
{
    if (l.kind != Kind::Command)
        return {};
    if (l.command.isEmpty())
        return QStringLiteral("empty command");
    const QString use = usage(l.command);
    if (use.isEmpty())
        return QStringLiteral("unknown command");

    QString msg;
    for (const QString &a : l.args) {
        if (a.contains(u'"'))
            msg = QStringLiteral("an argument contains '\"', which bb10mt cannot represent");
        else if (a.contains(u'#'))
            msg = QStringLiteral("an argument contains '#', which bb10mt cannot represent");
        else if (a.contains(u'\t'))
            msg = QStringLiteral("an argument contains a tab, which bb10mt cannot represent");
        if (!msg.isEmpty())
            break;
    }
    if (msg.isEmpty())
        msg = checkArgs(l.command, l.args, baseDir);
    return msg.isEmpty() ? msg : msg + QStringLiteral(". Usage: ") + use;
}

QList<Template> templates()
{
    auto sshFile = [](const QString &name, const QString &mode) {
        const QString dst = QStringLiteral("/var/etc/ssh/") + name;
        return QStringList{QStringLiteral("push \"patchdata%1\" \"%1\"").arg(dst),
                           QStringLiteral("chmod %1 \"%2\"").arg(mode, dst),
                           QStringLiteral("chown 0:0 \"%1\"").arg(dst)};
    };
    QList<Template> t{
        {QStringLiteral("Root helpers"), QStringLiteral("The base for root access (__root, u_root)"),
         {QStringLiteral("touch /var/rootdata/use.root")}},
        {QStringLiteral("SSH daemon at boot"), QStringLiteral("Starts the phone's SSH server at every boot"),
         {QStringLiteral("touch /var/rootdata/use.sshd")}},
        {QStringLiteral("BerryCore apps as root"), QStringLiteral("Lets BerryCore's apps run as root"),
         {QStringLiteral("touch /var/rootdata/use.berrycore")}},
        {QStringLiteral("SSH authorized key"), QStringLiteral("Lets you log in over SSH with your own key"),
         sshFile(QStringLiteral("authorized_keys2"), QStringLiteral("644"))},
        {QStringLiteral("Persistent SSH host keys"), QStringLiteral("Same SSH identity after every flash"),
         sshFile(QStringLiteral("ssh_host_rsa_key"), QStringLiteral("600"))
             + sshFile(QStringLiteral("ssh_host_rsa_key.pub"), QStringLiteral("644"))},
    };
    for (Template &x : t)
        x.lines.prepend(QStringLiteral("# ") + x.name);
    return t;
}

static bool sameCommand(const Line &a, const Line &b)
{
    return a.kind == Kind::Command && b.kind == Kind::Command && a.command == b.command && a.args == b.args;
}

// The template's commands, parsed (its first line is the "# name" comment)
static QList<Line> templateCommands(const Template &t)
{
    QList<Line> out;
    for (const QString &s : t.lines.mid(1))
        out << parseLine(s);
    return out;
}

State templateState(const Document &d, const Template &t)
{
    const QList<Line> cmds = templateCommands(t);
    qsizetype on = 0;
    for (const Line &c : cmds)
        on += std::any_of(d.lines.cbegin(), d.lines.cend(),
                          [&](const Line &l) { return l.enabled && sameCommand(l, c); });
    return on == 0 ? State::Off : on == cmds.size() ? State::On : State::Partial;
}

void setTemplate(Document &d, const Template &t, bool on)
{
    QList<Line> missing;
    qsizetype last = -1; // the template's last line in the document
    for (const Line &c : templateCommands(t)) {
        bool found = false;
        for (qsizetype i = 0; i < d.lines.size(); ++i) {
            Line &l = d.lines[i];
            if (!sameCommand(l, c))
                continue;
            found = true;
            last = qMax(last, i);
            if (l.enabled != on) {
                l.enabled = on;
                l.raw.clear(); // rebuilt by formatLine
            }
        }
        if (!found)
            missing << c;
    }
    if (!on || missing.isEmpty())
        return;
    qsizetype at = last + 1;
    if (last < 0) {
        at = d.lines.size();
        if (at > 0 && d.lines.last().kind != Kind::Blank)
            d.lines.insert(at++, Line());
        d.lines.insert(at++, parseLine(t.lines.first()));
    }
    for (const Line &c : missing)
        d.lines.insert(at++, c);
}

QString addAuthorizedKeys(const QString &baseDir, const QByteArray &pub)
{
    // "<type> <base64> [comment]", as ssh-keygen writes it; a private key never looks like this
    static const QRegularExpression keyLine(
        QStringLiteral("^(ssh-[a-z0-9-]+|ecdsa-sha2-[a-z0-9-]+|sk-[a-z0-9@.-]+)\\s+([A-Za-z0-9+/]+=*)(\\s.*)?$"));
    QList<QRegularExpressionMatch> keys;
    for (const QString &raw : QString::fromUtf8(pub).split(u'\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        const QRegularExpressionMatch m = keyLine.match(line);
        if (!m.hasMatch())
            return QStringLiteral("not an SSH public key: a .pub file holds lines like \"ssh-rsa AAAA… you@host\"");
        if (m.captured(1).contains(QLatin1String("ed25519")))
            return QStringLiteral("BB10's SSH server is too old for ed25519 keys. Make an RSA key and add that one:\n"
                                  "ssh-keygen -t rsa -b 4096");
        keys << m;
    }
    if (keys.isEmpty())
        return QStringLiteral("the file is empty");

    QFile f(QDir(baseDir).filePath(QLatin1String(authorizedKeysFile)));
    QByteArray have;
    if (f.exists()) {
        if (!f.open(QIODevice::ReadOnly))
            return f.errorString();
        have = f.readAll();
        f.close();
    }
    QByteArray add;
    for (const QRegularExpressionMatch &m : std::as_const(keys)) {
        const QByteArray blob = m.captured(2).toLatin1();
        if (!have.contains(blob) && !add.contains(blob))
            add += m.captured(0).toUtf8() + '\n';
    }
    if (add.isEmpty())
        return {};
    if (!have.isEmpty() && !have.endsWith('\n'))
        add.prepend('\n');
    if (!QDir().mkpath(QFileInfo(f).path()) || !f.open(QIODevice::Append) || f.write(add) != add.size())
        return f.errorString();
    return {};
}

QString createHostKeys(const QString &baseDir)
{
    const QString key = QDir(baseDir).filePath(QLatin1String(hostKeyFile));
    if (QFile::exists(key) || QFile::exists(key + QStringLiteral(".pub")))
        return QStringLiteral("there is a host key already; delete %1 and its .pub to make a new one")
            .arg(QDir::toNativeSeparators(key));
    const QString keygen = QStandardPaths::findExecutable(QStringLiteral("ssh-keygen"));
    if (keygen.isEmpty())
        return QStringLiteral("ssh-keygen not found: it comes with OpenSSH");
    if (!QDir().mkpath(QFileInfo(key).path()))
        return QStringLiteral("cannot create %1").arg(QDir::toNativeSeparators(QFileInfo(key).path()));
    QProcess p;
    p.setStandardInputFile(QProcess::nullDevice());
    p.start(keygen, {QStringLiteral("-q"), QStringLiteral("-t"), QStringLiteral("rsa"), QStringLiteral("-m"),
                     QStringLiteral("PEM"), QStringLiteral("-N"), QString(), QStringLiteral("-C"),
                     QStringLiteral("bb10"), QStringLiteral("-f"), key});
    if (!p.waitForFinished(60000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
        return QStringLiteral("ssh-keygen failed: %1")
            .arg(p.error() == QProcess::UnknownError ? QString::fromLocal8Bit(p.readAllStandardError()).trimmed()
                                                     : p.errorString());
    return {};
}

bool moveLines(Document &d, QList<int> &rows, int delta)
{
    if (rows.isEmpty() || rows.first() + delta < 0 || rows.last() + delta >= d.lines.size())
        return false;
    // Start from the side the rows move to, so a row never swaps with another moving one
    if (delta > 0)
        std::reverse(rows.begin(), rows.end());
    for (int &r : rows) {
        d.lines.swapItemsAt(r, r + delta);
        r += delta;
    }
    if (delta > 0)
        std::reverse(rows.begin(), rows.end());
    return true;
}

QByteArray defaultFile()
{
    return QByteArrayLiteral("# Enable base root helpers (__root, u_root)\n"
                             "touch /var/rootdata/use.root\n"
                             "\n"
                             "# Auto-start SSH daemon as root\n"
                             "touch /var/rootdata/use.sshd\n"
                             "\n"
                             "# BerryCore application execution (disabled by default)\n"
                             "#touch /var/rootdata/use.berrycore\n");
}

} // namespace patch

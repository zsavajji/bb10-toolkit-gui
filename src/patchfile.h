// patch.txt as bb10mt reads it: one command per line, everything after the first '#' dropped.
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace patch {

enum class Kind { Blank, Comment, Command };

struct Line {
    Kind kind = Kind::Blank;
    bool enabled = true;   // Command only; false = written as "#cmd args"
    QString command;       // Command only, lowercased
    QStringList args;      // Command only
    QString text;          // Comment only: everything after the '#'
    QString raw;           // original text; cleared when edited so formatLine rebuilds it
};

struct Document {
    QList<Line> lines;
    bool crlf = false;
    bool trailingNewline = true;
};

QStringList splitArgs(const QString &s);
Line parseLine(const QString &raw);
QString formatLine(const Line &l);
Document parse(const QByteArray &utf8);
QByteArray serialize(const Document &d);
QStringList commands();
QString usage(const QString &command);
QString about(const QString &command); // what it does, in plain words
QString validate(const Line &l, const QString &baseDir);

struct Template {
    QString name;
    QString about; // what it gives the user
    QStringList lines;
};
QList<Template> templates();
// A template as a switch. On: each of its commands has an enabled line; Off: none has; Partial: some have.
enum class State { Off, Partial, On };
State templateState(const Document &d, const Template &t);
// On: enables the template's lines and adds the missing ones (after its last line, or at the end under
// its "# name" comment). Off: disables its lines, never removes them.
void setTemplate(Document &d, const Template &t, bool on);
// The file the "SSH authorized key" template pushes, relative to patch.txt's folder
inline constexpr char authorizedKeysFile[] = "patchdata/var/etc/ssh/authorized_keys2";
// Appends the keys of an OpenSSH public key file (.pub) to authorizedKeysFile under baseDir, skipping those
// already there. Anything that isn't a public key, a private key above all, is refused, and so are ed25519 keys:
// BB10's sshd predates them. Returns the error, or "".
QString addAuthorizedKeys(const QString &baseDir, const QByteArray &pub);
// The private host key the "Persistent SSH host keys" template pushes, with its .pub, relative to patch.txt's folder
inline constexpr char hostKeyFile[] = "patchdata/var/etc/ssh/ssh_host_rsa_key";
// Makes that key pair with ssh-keygen, in the PEM format old OpenSSH servers read. Never replaces a key: the
// phone's identity would change. Returns the error, or "".
QString createHostKeys(const QString &baseDir);
// Moves the rows (sorted line indexes) one place up (delta -1) or down (+1) and updates them. False at an edge.
bool moveLines(Document &d, QList<int> &rows, int delta);
QByteArray defaultFile();

} // namespace patch

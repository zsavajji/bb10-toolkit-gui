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
QString validate(const Line &l, const QString &baseDir);

struct Template {
    QString name;
    QStringList lines;
};
QList<Template> templates();
// A template as a switch. On: each of its commands has an enabled line; Off: none has; Partial: some have.
enum class State { Off, Partial, On };
State templateState(const Document &d, const Template &t);
// On: enables the template's lines and adds the missing ones (after its last line, or at the end under
// its "# name" comment). Off: disables its lines, never removes them.
void setTemplate(Document &d, const Template &t, bool on);
// Moves the rows (sorted line indexes) one place up (delta -1) or down (+1) and updates them. False at an edge.
bool moveLines(Document &d, QList<int> &rows, int delta);
QByteArray defaultFile();

} // namespace patch

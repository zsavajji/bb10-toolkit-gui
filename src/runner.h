// Runs bb10mt or an autoloader and turns its output into log lines, one process at a time.
#pragma once

#include <QObject>
#include <QStringDecoder>

class QProcess;

class Runner : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~Runner() override;

    static QString bb10mt();
    bool start(const QString &program, const QStringList &args, const QString &workDir, bool ownConsole = false);
    bool isRunning() const;
    void kill();

signals:
    void line(const QString &text, bool replaceLast);
    void started(const QString &commandLine);
    void finished(int exitCode, bool crashed);

private:
    void read();
    void emitLine(const QString &text);
    void note(const QString &text);
    void done(int exitCode, bool crashed);

    QProcess *m_proc = nullptr;
    QStringDecoder m_decoder;
    QString m_pending;    // text of the current, not yet ended line
    bool m_open = false;  // the last emitted line is still the current one, so the next emit replaces it
    bool m_afterCr = false;
};

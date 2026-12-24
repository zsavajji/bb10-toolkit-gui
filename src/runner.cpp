#include "runner.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

Runner::~Runner()
{
    if (m_proc) {
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished();
    }
}

QString Runner::tool(const QString &name, bool useSettings)
{
    if (useSettings) {
        const QString set = QSettings().value(QStringLiteral("toolPath/") + name).toString();
        if (!set.isEmpty() && QFileInfo::exists(set))
            return set;
    }
#ifdef Q_OS_WIN
    const QString bundled = QCoreApplication::applicationDirPath() + u'/' + name + QStringLiteral(".exe");
#else
    const QString bundled = QCoreApplication::applicationDirPath() + u'/' + name;
#endif
    if (QFileInfo::exists(bundled))
        return bundled;
    return QStandardPaths::findExecutable(name);
}

bool Runner::start(const QString &program, const QStringList &args, const QString &workDir, bool ownConsole)
{
    if (isRunning()) {
        note(tr("Another process is still running."));
        return false;
    }
    if (program.isEmpty() || !QFileInfo::exists(program)) {
        note(tr("Program not found: %1").arg(program));
        return false;
    }

    m_decoder = QStringDecoder(QStringDecoder::Utf8);
    m_pending.clear();
    m_asked.clear();
    m_open = m_afterCr = false;

    m_proc = new QProcess(this);
    m_proc->setProgram(program);
    m_proc->setArguments(args);
    m_proc->setWorkingDirectory(workDir);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);
    // stdin stays an open pipe, not the null device: at a password prompt EOF could count as an empty
    // password, and too many wrong ones wipe the phone. A prompt waits for write() or kill().
#ifndef Q_OS_WIN
    // bb10mt loads libusb and LZO by name: have the loader look in the program's own folder first, where the
    // bundled copies are (Windows looks there by itself)
#ifdef Q_OS_MACOS
    const QString var = QStringLiteral("DYLD_LIBRARY_PATH");
#else
    const QString var = QStringLiteral("LD_LIBRARY_PATH");
#endif
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString dirs = env.value(var);
    env.insert(var, QFileInfo(program).absolutePath() + (dirs.isEmpty() ? QString() : u':' + dirs));
    m_proc->setProcessEnvironment(env);
#endif
#ifdef Q_OS_WIN
    if (ownConsole) {
        m_proc->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) {
            a->flags |= CREATE_NEW_CONSOLE;
            a->startupInfo->dwFlags &= ~STARTF_USESTDHANDLES;
        });
    }
#else
    Q_UNUSED(ownConsole)
#endif
    connect(m_proc, &QProcess::readyRead, this, &Runner::read);
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        note(tr("Failed to start: %1").arg(m_proc->errorString()));
        done(-1, true); // QProcess emits no finished() in this case
    });
    connect(m_proc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        read();
        done(code, status == QProcess::CrashExit);
    });

    QStringList shown{program};
    shown += args;
    for (QString &s : shown) {
        if (s.isEmpty() || s.contains(u' '))
            s = u'"' + s + u'"';
    }
    emit started(shown.join(u' '));
    m_proc->start();
    if (ownConsole)
        note(tr("Its output is in its own console window."));
    return true;
}

bool Runner::isRunning() const
{
    return m_proc != nullptr;
}

void Runner::kill()
{
    if (m_proc)
        m_proc->kill();
}

void Runner::write(const QByteArray &input)
{
    if (m_proc)
        m_proc->write(input);
}

void Runner::read()
{
    if (!m_proc)
        return;
    const QString text = m_decoder.decode(m_proc->readAll());
    for (QChar c : text) {
        if (m_afterCr) {
            m_afterCr = false;
            if (c == u'\n') { // CRLF: the line just emitted is final
                m_open = false;
                continue;
            }
        }
        if (c == u'\n') {
            emitLine(m_pending);
            checkPrompt();
            m_asked.clear();
            m_open = false;
            m_pending.clear();
        } else if (c == u'\r') {
            // Progress output rewrites the line in place: the next text replaces it
            emitLine(m_pending);
            checkPrompt();
            m_asked.clear();
            m_open = true;
            m_afterCr = true;
            m_pending.clear();
        } else {
            m_pending += c;
        }
    }
    // Show a line that hasn't ended yet (a prompt, a progress bar), replaced once it grows
    if (!text.isEmpty() && !m_pending.isEmpty()) {
        emitLine(m_pending);
        checkPrompt();
        m_open = true;
    }
}

void Runner::checkPrompt()
{
    static const QRegularExpression prompt(QStringLiteral("Enter password \\([^)]*\\):\\s*$"));
    const QRegularExpressionMatch m = prompt.match(m_pending);
    const QString line = m_pending.trimmed();
    if (!m.hasMatch() || line == m_asked) // the same prompt again, with more of its line read
        return;
    m_asked = line;
    emit passwordPrompt(m.captured().trimmed());
}

void Runner::emitLine(const QString &text)
{
    static const QRegularExpression csi(QStringLiteral("\x1b\\[[0-?]*[ -/]*[@-~]"));
    emit line(QString(text).remove(csi), m_open);
}

void Runner::note(const QString &text)
{
    emit line(text, false);
    m_open = false;
}

void Runner::done(int exitCode, bool crashed)
{
    m_proc->deleteLater();
    m_proc = nullptr;
    m_open = false;
    emit finished(exitCode, crashed);
}

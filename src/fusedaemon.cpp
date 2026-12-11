#include "fusedaemon.h"

#include "runner.h"

#include <QJsonDocument>
#include <QProcess>
#include <utility>

// Removes the complete lines from buffer + more and returns them; a partial last line stays buffered
static QList<QByteArray> takeLines(QByteArray &buffer, const QByteArray &more)
{
    buffer += more;
    const qsizetype end = buffer.lastIndexOf('\n') + 1;
    QList<QByteArray> lines = buffer.left(end).split('\n');
    lines.removeLast();
    buffer.remove(0, end);
    return lines;
}

static QString str(const QJsonObject &o, const char *key)
{
    return o.value(QLatin1String(key)).toString();
}

FuseDaemon::FuseDaemon(const QString &tool, QObject *parent) : QObject(parent), m_tool(tool) {}

FuseDaemon::~FuseDaemon()
{
    // Whoever the callbacks and signals would reach may already be half destroyed
    m_pending.clear();
    if (m_proc)
        m_proc->disconnect(this);
    stop();
}

void FuseDaemon::setEnvironment(const QProcessEnvironment &env)
{
    m_env = env;
}

int FuseDaemon::call(const QString &method, const QJsonObject &params, Done done)
{
    if (!m_proc) {
        const QString program = Runner::tool(m_tool);
        if (program.isEmpty()) {
            done(false, {}, {{QStringLiteral("message"), tr("%1 not found: set it in File → Settings.").arg(m_tool)}});
            return -1;
        }
        m_proc = new QProcess(this);
        m_proc->setProgram(program);
        m_proc->setArguments({QStringLiteral("-daemon")});
        m_proc->setProcessEnvironment(m_env);
        connect(m_proc, &QProcess::readyReadStandardOutput, this, [this] {
            for (const QByteArray &line : takeLines(m_out, m_proc->readAllStandardOutput()))
                handleLine(line);
        });
        connect(m_proc, &QProcess::readyReadStandardError, this, [this] {
            for (const QByteArray &line : takeLines(m_err, m_proc->readAllStandardError()))
                emit stderrLine(QString::fromUtf8(line).trimmed());
        });
        connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) // no finished() follows
                handleExit(tr("%1 failed to start: %2").arg(m_tool, m_proc->errorString()));
        });
        connect(m_proc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            for (const QByteArray &line : takeLines(m_out, m_proc->readAllStandardOutput()))
                handleLine(line);
            handleExit(status == QProcess::CrashExit ? tr("%1 crashed.").arg(m_tool)
                                                     : tr("%1 exited with code %2.").arg(m_tool).arg(code));
        });
        m_proc->start();
    }
    const int id = m_nextId++;
    m_pending.insert(id, {std::move(done), {}});
    const QByteArray line = QJsonDocument(QJsonObject{{QStringLiteral("id"), id},
                                                      {QStringLiteral("method"), method},
                                                      {QStringLiteral("params"), params}})
                                .toJson(QJsonDocument::Compact)
                            + '\n';
    if (m_hello.isEmpty())
        m_queue << line;
    else
        m_proc->write(line);
    return id;
}

void FuseDaemon::stop()
{
    QProcess *p = m_proc; // finished() may clear m_proc while we wait
    if (!p)
        return;
    const QJsonObject shutdown{{QStringLiteral("id"), m_nextId++}, {QStringLiteral("method"), QStringLiteral("shutdown")}};
    p->write(QJsonDocument(shutdown).toJson(QJsonDocument::Compact) + '\n');
    p->closeWriteChannel();
    if (!p->waitForFinished(3000)) {
        p->kill();
        p->waitForFinished(1000);
    }
}

void FuseDaemon::handleLine(const QByteArray &line)
{
    const QByteArray text = line.trimmed();
    if (text.isEmpty())
        return;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(text, &err);
    if (!doc.isObject()) {
        emit log(-1, QStringLiteral("warn"),
                 tr("%1 sent a line that isn't a JSON object (%2): %3")
                     .arg(m_tool, err.error == QJsonParseError::NoError ? tr("not an object") : err.errorString(),
                          QString::fromUtf8(text.left(200))));
        return;
    }
    const QJsonObject o = doc.object();
    const QString type = str(o, "type");
    const int id = o.value(QLatin1String("id")).toInt(-1);

    if (type == QLatin1String("hello")) {
        m_hello = o;
        for (const QByteArray &queued : std::exchange(m_queue, {})) {
            if (m_proc)
                m_proc->write(queued);
        }
        if (o.value(QLatin1String("protocol")).toInt() != 1)
            emit log(-1, QStringLiteral("warn"),
                     tr("%1 speaks protocol %2; this app knows protocol 1.")
                         .arg(m_tool, o.value(QLatin1String("protocol")).toVariant().toString()));
        emit ready(o);
    } else if (type == QLatin1String("log")) {
        emit log(id, str(o, "level"), str(o, "message"));
    } else if (type == QLatin1String("progress")) {
        emit progress(id, o);
    } else if (type == QLatin1String("result")) {
        auto it = m_pending.find(id);
        if (it != m_pending.end())
            it->data = o.value(QLatin1String("data")).toObject();
    } else if (type == QLatin1String("done")) {
        const bool ok = o.value(QLatin1String("ok")).toBool();
        const QJsonObject error = o.value(QLatin1String("error")).toObject();
        if (!m_pending.contains(id)) {
            // e.g. the answer to a request the daemon couldn't read, which carries no id
            if (!ok)
                emit log(-1, QStringLiteral("warn"), tr("%1: %2").arg(m_tool, str(error, "message")));
            return;
        }
        const Pending p = m_pending.take(id);
        p.done(ok, p.data, error);
    } else {
        emit daemonEvent(id, type, o);
    }
}

void FuseDaemon::handleExit(const QString &reason)
{
    if (m_proc) {
        m_proc->deleteLater();
        m_proc = nullptr;
    }
    m_out.clear();
    m_err.clear();
    m_queue.clear();
    m_hello = {};
    emit exited(reason);
    for (const Pending &p : std::exchange(m_pending, {}))
        p.done(false, {}, {{QStringLiteral("message"), reason}});
}

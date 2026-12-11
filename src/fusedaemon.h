// A bb-fuse tool run as "<tool> -daemon": line-delimited JSON requests on stdin, answers per id on stdout.
// QtCore only. Request params may hold passwords, so they never reach a log.
#pragma once

#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QProcessEnvironment>
#include <functional>

class QProcess;

class FuseDaemon : public QObject {
    Q_OBJECT
public:
    using Done = std::function<void(bool ok, const QJsonObject &data, const QJsonObject &error)>;

    explicit FuseDaemon(const QString &tool, QObject *parent = nullptr);
    ~FuseDaemon() override;

    void setEnvironment(const QProcessEnvironment &env);
    // Starts the daemon if needed; requests wait for its hello. Returns the request id, or -1 after
    // calling done(false) if the tool isn't found.
    int call(const QString &method, const QJsonObject &params, Done done);
    void stop(); // "shutdown", then close stdin; killed if still running after 3 s
    QJsonObject hello() const { return m_hello; }

    // Public so tests can drive them without a process
    void handleLine(const QByteArray &line);
    void handleExit(const QString &reason);

signals:
    void ready(const QJsonObject &hello);
    void log(int id, const QString &level, const QString &message);
    void progress(int id, const QJsonObject &event);
    void daemonEvent(int id, const QString &type, const QJsonObject &event); // any other type, e.g. "device"
    void stderrLine(const QString &line);
    void exited(const QString &reason); // every pending call has failed with the reason

private:
    struct Pending {
        Done done;
        QJsonObject data;
    };

    QString m_tool;
    QProcessEnvironment m_env = QProcessEnvironment::systemEnvironment();
    QProcess *m_proc = nullptr;
    QByteArray m_out;
    QByteArray m_err;
    QJsonObject m_hello;
    QList<QByteArray> m_queue; // written once the hello has arrived
    QMap<int, Pending> m_pending;
    int m_nextId = 1;
};

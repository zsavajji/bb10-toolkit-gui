// The Blend tab: bb-fuse's device pairing (bb-link), on macOS its tunnel service, and a place for bb-blend.
#pragma once

#include <QWidget>
#include <functional>

class FuseDaemon;
class QJsonObject;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;
class Runner;

class BlendTab : public QWidget {
    Q_OBJECT
public:
    BlendTab(Runner &runner, std::function<void(const QString &)> log, QWidget *parent = nullptr);
    void refresh(); // tools, pairings on disk, tunnel status
    bool isBusy() const { return m_busy; } // a scan or a connect/pair/forget sequence is running

protected:
    void showEvent(QShowEvent *e) override;

private:
    enum class Action { Pair, Renew, Info };

    void scan();
    void addDevice(const QJsonObject &device);
    void onDevice(Action action);
    void forget();
    void showInfo(const QJsonObject &device);
    bool paired(const QString &pin) const;
    bool makeDevicesDir();
    void setBusy(bool busy);
    void updateButtons();
#ifdef Q_OS_MACOS
    void runTunnelScript(bool install);
    void updateTunnel();
#endif

    Runner &m_runner;
    std::function<void(const QString &)> m_log;
    FuseDaemon *m_daemon;
    QString m_devicesDir;
    bool m_busy = false;

    QList<std::pair<QString, QLabel *>> m_tools;
    QTreeWidget *m_tree;
    QPushButton *m_scan;
    QPushButton *m_pair;
    QPushButton *m_renew;
    QPushButton *m_forget;
    QPushButton *m_info;
    QLabel *m_blend;
#ifdef Q_OS_MACOS
    QLabel *m_tunnelStatus;
    QPushButton *m_install;
    QPushButton *m_remove;
#endif
};

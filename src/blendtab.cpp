#include "blendtab.h"

#include "card.h"
#include "fusedaemon.h"
#include "runner.h"

#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <utility>

namespace {
enum Column { ColPin, ColName, ColModel, ColOs, ColConnection, ColAddress, ColPaired };
}

// bb-core's ConnectionKind wire name for USB networking
static const char usbWire[] = "USB";

static QString str(const QJsonObject &o, const char *key)
{
    return o.value(QLatin1String(key)).toString();
}

// Asks for the device password and, when askPin, the PIN the phone must confirm. False = cancelled.
static bool askLogin(QWidget *parent, const QString &title, bool askPin, QString &password, QString &pin)
{
    QDialog d(parent);
    d.setWindowTitle(title);
    auto *form = new QFormLayout(&d);
    auto *pass = new QLineEdit;
    pass->setEchoMode(QLineEdit::Password);
    pass->setPlaceholderText(BlendTab::tr("empty if the phone has none"));
    form->addRow(BlendTab::tr("Device password:"), pass);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QLineEdit *pinEdit = nullptr;
    if (askPin) {
        pinEdit = new QLineEdit(pin);
        form->addRow(BlendTab::tr("PIN to confirm:"), pinEdit);
        auto syncOk = [pinEdit, buttons] {
            buttons->button(QDialogButtonBox::Ok)->setEnabled(!pinEdit->text().trimmed().isEmpty());
        };
        QObject::connect(pinEdit, &QLineEdit::textChanged, &d, syncOk);
        syncOk();
    }
    auto *warning = new QLabel(BlendTab::tr("Too many wrong passwords wipe the phone. A failed login is never retried."));
    warning->setWordWrap(true);
    form->addRow(warning);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    d.resize(420, 0);
    if (d.exec() != QDialog::Accepted)
        return false;
    password = pass->text();
    if (pinEdit)
        pin = pinEdit->text().trimmed();
    return true;
}

BlendTab::BlendTab(Runner &runner, std::function<void(const QString &)> log, QWidget *parent)
    : QWidget(parent), m_runner(runner), m_log(std::move(log)),
      m_devicesDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/devices"))
{
    m_daemon = new FuseDaemon(QStringLiteral("bb-link"), this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("BB_LINK_DEVICES"), m_devicesDir);
    m_daemon->setEnvironment(env);
    connect(m_daemon, &FuseDaemon::log, this, [this](int, const QString &level, const QString &message) {
        m_log(QStringLiteral("bb-link [%1] %2").arg(level, message));
    });
    connect(m_daemon, &FuseDaemon::stderrLine, this, [this](const QString &line) {
        if (!line.isEmpty())
            m_log(QStringLiteral("bb-link: ") + line);
    });
    connect(m_daemon, &FuseDaemon::exited, this, [this](const QString &reason) { m_log(reason); });
    connect(m_daemon, &FuseDaemon::daemonEvent, this, [this](int, const QString &type, const QJsonObject &e) {
        if (type == QLatin1String("device"))
            addDevice(e);
    });

    auto *layout = new QVBoxLayout(this);

    auto *tools = new QHBoxLayout;
    m_tools << std::pair{QStringLiteral("bb-link"), new QLabel};
#ifdef Q_OS_MACOS
    m_tools << std::pair{QStringLiteral("bb-tunnel"), new QLabel};
#endif
    m_tools << std::pair{QStringLiteral("bb-blend"), new QLabel};
    for (const auto &tool : std::as_const(m_tools))
        tools->addWidget(tool.second);
    tools->addStretch();
    layout->addLayout(tools);

    // Section titles above rounded cards, in the System Settings manner
    auto section = [layout](const QString &title, QLayout *content, int stretch = 0) {
        auto *label = new QLabel(title);
        QFont bold = label->font();
        bold.setBold(true);
        label->setFont(bold);
        auto *card = new Card;
        card->setLayout(content);
        layout->addWidget(label);
        layout->addWidget(card, stretch);
    };

    auto *devLayout = new QVBoxLayout;
    m_tree = new QTreeWidget;
    m_tree->setRootIsDecorated(false);
    m_tree->setUniformRowHeights(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->setAttribute(Qt::WA_MacShowFocusRect, false);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->viewport()->setAutoFillBackground(false); // on the card
    m_tree->setHeaderLabels({tr("PIN"), tr("Name"), tr("Model"), tr("OS"), tr("Connection"), tr("Address"), tr("Paired")});
    m_tree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &BlendTab::updateButtons);
    devLayout->addWidget(m_tree);
    section(tr("Devices"), devLayout, 1);
    auto *devButtons = new QHBoxLayout;
    devButtons->addStretch();
    auto button = [this, devButtons](const QString &text, const std::function<void()> &onClick) {
        auto *b = new QPushButton(text);
        connect(b, &QPushButton::clicked, this, onClick);
        devButtons->addWidget(b);
        return b;
    };
    m_pair = button(tr("Pair…"), [this] { onDevice(Action::Pair); });
    m_renew = button(tr("Renew pairing…"), [this] { onDevice(Action::Renew); });
    m_forget = button(tr("Forget pairing"), [this] { forget(); });
    m_info = button(tr("Device info…"), [this] { onDevice(Action::Info); });
    m_scan = button(tr("Scan"), [this] { scan(); });
    m_scan->setDefault(true);
    layout->addLayout(devButtons);

#ifdef Q_OS_MACOS
    auto *tunnelLayout = new QHBoxLayout;
    m_tunnelStatus = new QLabel;
    m_install = new QPushButton(tr("Install…"));
    connect(m_install, &QPushButton::clicked, this, [this] { runTunnelScript(true); });
    m_remove = new QPushButton(tr("Remove…"));
    connect(m_remove, &QPushButton::clicked, this, [this] { runTunnelScript(false); });
    tunnelLayout->addWidget(new QLabel(tr("Status:")));
    tunnelLayout->addWidget(m_tunnelStatus);
    tunnelLayout->addStretch();
    tunnelLayout->addWidget(m_install);
    tunnelLayout->addWidget(m_remove);
    section(tr("Tunnel service (bb-tunnel, for Wi-Fi)"), tunnelLayout);
    // The scripts run through the shared Runner: their buttons follow its busy state
    connect(&m_runner, &Runner::started, this, &BlendTab::updateTunnel);
    connect(&m_runner, &Runner::finished, this, &BlendTab::updateTunnel);
#endif

    auto *blendLayout = new QVBoxLayout;
    m_blend = new QLabel;
    m_blend->setWordWrap(true);
    blendLayout->addWidget(m_blend);
    section(tr("Blend"), blendLayout);

    refresh();
}

void BlendTab::showEvent(QShowEvent *e)
{
    refresh();
    QWidget::showEvent(e);
}

void BlendTab::refresh()
{
    for (const auto &[name, label] : std::as_const(m_tools)) {
        const QString path = Runner::tool(name);
        label->setText(tr("%1: %2").arg(name, path.isEmpty() ? tr("not found") : tr("found")));
        label->setToolTip(QDir::toNativeSeparators(path));
    }
    const QString blend = Runner::tool(QStringLiteral("bb-blend"));
    m_blend->setText(blend.isEmpty()
                         ? tr("Blend features arrive with bb-fuse's bb-blend, which isn't released yet.")
                         : tr("bb-blend found at %1; its features aren't wired in yet.").arg(QDir::toNativeSeparators(blend)));

    // Pairings on disk are listed even when a scan doesn't find the phone; such rows go with their pairing
    QStringList onDisk;
    const QStringList dirs = QDir(m_devicesDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &pin : dirs) {
        if (paired(pin))
            onDisk << pin;
    }
    for (int i = m_tree->topLevelItemCount() - 1; i >= 0; --i) {
        QTreeWidgetItem *it = m_tree->topLevelItem(i);
        const QString pin = it->text(ColPin);
        const bool isPaired = onDisk.removeAll(pin) > 0;
        if (!isPaired && it->text(ColAddress).isEmpty()) {
            delete it;
            continue;
        }
        it->setText(ColPaired, pin.isEmpty() ? QString() : isPaired ? tr("yes") : tr("no"));
    }
    for (const QString &pin : std::as_const(onDisk)) {
        auto *it = new QTreeWidgetItem(m_tree);
        it->setText(ColPin, pin);
        it->setText(ColPaired, tr("yes"));
    }
#ifdef Q_OS_MACOS
    updateTunnel();
#endif
    updateButtons();
}

void BlendTab::scan()
{
    m_tree->clear();
    refresh();
    setBusy(true);
    m_log(tr("Scanning for devices…"));
    m_daemon->call(QStringLiteral("listDevices"), {}, [this](bool ok, const QJsonObject &data, const QJsonObject &error) {
        // The result repeats the devices the "device" events announced; merge both, addDevice dedupes
        for (const QJsonValue &d : data.value(QLatin1String("devices")).toArray())
            addDevice(d.toObject());
        m_log(ok ? tr("Scan finished.") : tr("Scan failed: %1").arg(str(error, "message")));
        setBusy(false);
    });
}

void BlendTab::addDevice(const QJsonObject &device)
{
    // bb-link names pairing folders by the PIN in capitals
    const QString pin = str(device, "pin").toUpper();
    const QString address = str(device, "address");
    QTreeWidgetItem *it = nullptr;
    for (int i = 0; i < m_tree->topLevelItemCount() && !it; ++i) {
        QTreeWidgetItem *row = m_tree->topLevelItem(i);
        if ((!pin.isEmpty() && row->text(ColPin) == pin) || (!address.isEmpty() && row->text(ColAddress) == address))
            it = row;
    }
    if (!it)
        it = new QTreeWidgetItem(m_tree);
    auto set = [it](int col, const QString &value) {
        if (!value.isEmpty())
            it->setText(col, value);
    };
    set(ColPin, pin);
    set(ColName, str(device, "name"));
    set(ColModel, str(device, "model"));
    set(ColOs, str(device, "version"));
    // The same phone may show up over USB and Wi-Fi: keep USB, pairing needs it
    if (it->text(ColConnection) != QLatin1String(usbWire) || str(device, "connection") == QLatin1String(usbWire)) {
        set(ColConnection, str(device, "connection"));
        set(ColAddress, address);
    }
    if (!pin.isEmpty())
        it->setText(ColPaired, paired(pin) ? tr("yes") : tr("no"));
    updateButtons();
}

void BlendTab::onDevice(Action action)
{
    QTreeWidgetItem *it = m_tree->currentItem();
    if (!it)
        return;
    const QString host = it->text(ColAddress);
    const QString title = action == Action::Pair    ? tr("Pair")
                          : action == Action::Renew ? tr("Renew pairing")
                                                    : tr("Device info");
    QString password;
    QString pin = it->text(ColPin);
    if (!askLogin(this, title, action != Action::Info, password, pin))
        return;
    if (action != Action::Info && !makeDevicesDir())
        return;

    QJsonObject auth{{QStringLiteral("type"), QStringLiteral("none")}};
    if (!password.isEmpty())
        auth = {{QStringLiteral("type"), QStringLiteral("password")}, {QStringLiteral("password"), password}};
    setBusy(true);
    m_log(tr("%1: connecting to %2…").arg(title, host));
    m_daemon->call(QStringLiteral("connect"), {{QStringLiteral("host"), host}, {QStringLiteral("authentication"), auth}},
                   [this, action, title, pin](bool ok, const QJsonObject &data, const QJsonObject &error) {
        if (!ok) {
            // Never retried: wrong passwords count towards the phone's wipe limit
            m_log(tr("%1 failed: %2").arg(title, str(error, "message")));
            setBusy(false);
            return;
        }
        const QString session = str(data, "session");
        auto endSession = [this, session] {
            m_daemon->call(QStringLiteral("disconnect"), {{QStringLiteral("session"), session}},
                           [this](bool, const QJsonObject &, const QJsonObject &) { setBusy(false); });
        };
        if (action == Action::Info) {
            endSession();
            showInfo(data.value(QLatin1String("device")).toObject());
            return;
        }
        const QJsonObject params{{QStringLiteral("session"), session},
                                 {QStringLiteral("devicesDirectory"), m_devicesDir},
                                 {QStringLiteral("confirmPin"), pin}};
        m_daemon->call(action == Action::Pair ? QStringLiteral("pairDevice") : QStringLiteral("renewPairing"), params,
                       [this, title, pin, endSession](bool ok, const QJsonObject &, const QJsonObject &error) {
            m_log(ok ? tr("%1: done for %2.").arg(title, pin) : tr("%1 failed: %2").arg(title, str(error, "message")));
            endSession();
            refresh();
        });
    });
}

void BlendTab::forget()
{
    QTreeWidgetItem *it = m_tree->currentItem();
    if (!it)
        return;
    const QString pin = it->text(ColPin);
    if (QMessageBox::warning(this, tr("Forget pairing"),
                             tr("Deletes this computer's keys for %1. The phone keeps the pairing until you remove "
                                "it in its Device Connections settings.")
                                 .arg(pin),
                             QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel)
        != QMessageBox::Ok)
        return;
    setBusy(true);
    m_daemon->call(QStringLiteral("removePairing"),
                   {{QStringLiteral("devicesDirectory"), m_devicesDir}, {QStringLiteral("pin"), pin}},
                   [this, pin](bool ok, const QJsonObject &, const QJsonObject &error) {
        m_log(ok ? tr("Forgot the pairing with %1.").arg(pin) : tr("Forget pairing failed: %1").arg(str(error, "message")));
        setBusy(false);
        refresh();
    });
}

void BlendTab::showInfo(const QJsonObject &device)
{
    const auto field = [&device](const char *key) {
        const QJsonValue v = device.value(QLatin1String(key));
        return v.isNull() || v.isUndefined() ? tr("unknown") : v.toVariant().toString();
    };
    // blendPolicy's values aren't documented by bb-fuse: shown as is
    QMessageBox::information(this, tr("Device info"),
                             tr("Name: %1\nModel: %2\nPIN: %3\nOS: %4\nRadio: %5\nDeveloper mode: %6\n"
                                "bp2p tunnel: %7\nBlend policy (raw): %8")
                                 .arg(field("name"), field("modelName"), field("pin"), field("osVersion"),
                                      field("radioVersion"), field("developerMode"), field("deviceBp2pTunnel"),
                                      field("blendPolicy")));
}

bool BlendTab::paired(const QString &pin) const
{
    return !pin.isEmpty() && QFileInfo::exists(m_devicesDir + u'/' + pin + QStringLiteral("/tunnel_cert.pem"));
}

bool BlendTab::makeDevicesDir()
{
    // It holds the pairings' private keys: owner only
    if (QDir().mkpath(m_devicesDir)
        && QFile::setPermissions(m_devicesDir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return true;
    QMessageBox::warning(this, tr("Devices folder"), tr("Cannot create %1.").arg(QDir::toNativeSeparators(m_devicesDir)));
    return false;
}

void BlendTab::setBusy(bool busy)
{
    m_busy = busy;
    updateButtons();
}

void BlendTab::updateButtons()
{
    const QTreeWidgetItem *it = m_tree->currentItem();
    const bool usb = it && it->text(ColConnection) == QLatin1String(usbWire);
    const bool isPaired = it && paired(it->text(ColPin));
    m_scan->setEnabled(!m_busy);
    m_pair->setEnabled(!m_busy && usb && !isPaired);
    m_renew->setEnabled(!m_busy && usb && isPaired);
    m_forget->setEnabled(!m_busy && isPaired);
    m_info->setEnabled(!m_busy && it && !it->text(ColAddress).isEmpty());
    const QString tip = it && !usb ? tr("Pairing needs the phone on USB") : QString();
    m_pair->setToolTip(tip);
    m_renew->setToolTip(tip);
}

#ifdef Q_OS_MACOS
void BlendTab::updateTunnel()
{
    const bool installed = QFileInfo::exists(QStringLiteral("/Library/LaunchDaemons/com.jbraddockm.bb-tunneld.plist"));
    m_tunnelStatus->setText(!installed ? tr("Not installed")
                            : QFileInfo::exists(QStringLiteral("/tmp/bb-tunneld.sock")) ? tr("Running")
                                                                                        : tr("Installed, not running"));
    const bool idle = !m_runner.isRunning();
    m_install->setEnabled(idle && !Runner::tool(QStringLiteral("bb-tunnel")).isEmpty());
    m_remove->setEnabled(idle && installed);
}

void BlendTab::runTunnelScript(bool install)
{
    const QString script = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/")
                                           + (install ? QStringLiteral("install-tunneld.sh")
                                                      : QStringLiteral("uninstall-tunneld.sh")));
    if (!QFileInfo::exists(script)) {
        QMessageBox::warning(this, tr("Tunnel service"), tr("%1 is missing from the app bundle.").arg(script));
        return;
    }
    const QString question =
        install ? tr("Install bb-tunnel as a system service? It runs as root (a LaunchDaemon) and brings up the "
                     "Wi-Fi tunnel to paired phones. macOS asks for an administrator password.")
                : tr("Remove the bb-tunnel system service? macOS asks for an administrator password.");
    if (QMessageBox::question(this, tr("Tunnel service"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes)
        return;

    // The script gives the socket to $SUDO_USER, which osascript's root shell doesn't set: without it the
    // socket would be root's and bb-link couldn't use it
    QString shell = QStringLiteral(R"("SUDO_USER=" & quoted form of item 1 of argv & " " & quoted form of item 2 of argv)");
    QStringList argv{qEnvironmentVariable("USER"), script};
    if (install) {
        shell += QStringLiteral(R"( & " " & quoted form of item 3 of argv)");
        argv << Runner::tool(QStringLiteral("bb-tunnel")); // the button is enabled only when it's found
    }
    const QStringList args{QStringLiteral("-e"), QStringLiteral("on run argv"),
                           QStringLiteral("-e"), QStringLiteral("do shell script (%1) with administrator privileges").arg(shell),
                           QStringLiteral("-e"), QStringLiteral("end run")};
    m_runner.start(QStringLiteral("/usr/bin/osascript"), args + argv, QDir::homePath());
}
#endif

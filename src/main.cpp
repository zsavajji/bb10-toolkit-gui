#include "hubwindow.h"

#include <QApplication>
#include <QSslSocket>
#include <QStyleFactory>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("BB10 Toolkit"));
    QApplication::setOrganizationName(QStringLiteral("bb10-toolkit"));
    QApplication::setApplicationVersion(QStringLiteral(BB10TOOLKIT_VERSION));
#ifdef BB10TOOLKIT_FUSION
    // The AppImage carries its own Qt, which can't load the desktop's style plugins (Breeze etc.)
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
#endif

    // bbinstaller's phone link needs TLS 1.0, which only the OpenSSL backend can still be talked into
    // (Schannel on current Windows refuses it). Must be picked before the first TLS socket.
    if (QSslSocket::availableBackends().contains(QStringLiteral("openssl")))
        QSslSocket::setActiveBackend(QStringLiteral("openssl"));

    HubWindow w;
    w.show();
    return app.exec();
}

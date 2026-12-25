/*
 * Copyright 2026 UBports Foundation
 *
 * This file is part of morph-browser.
 *
 * morph-browser is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * morph-browser is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "browserapplication.h"
#include "browser-utils.h"
#include "tabhost-ipc.h"
#include "tabhost-server.h"
#include "webgl-utils.h"
#include "widevine-plugin-helper.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QtWebEngineQuick>

#include <arpa/inet.h>
#include <csignal>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <unistd.h>

static int pickLoopbackPort()
{
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return 0;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    int port = 0;
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0) {
        socklen_t len = sizeof(addr);
        if (::getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &len) == 0) {
            port = ntohs(addr.sin_port);
        }
    }
    ::close(fd);
    return port;
}

static TabHostServer *s_server = nullptr;

static void handleSignal(int)
{
    if (s_server) {
        QMetaObject::invokeMethod(s_server, &TabHostServer::initiateShutdown, Qt::QueuedConnection);
    }
}

static QString findQtWebEngineProcessPath(const QString &exeDir)
{
    const QStringList candidates = {
        exeDir + QStringLiteral("/QtWebEngineProcess"),
        exeDir + QStringLiteral("/../lib/x86_64-linux-gnu/qt6/libexec/QtWebEngineProcess"),
        exeDir + QStringLiteral("/../libexec/QtWebEngineProcess"),
    };
    for (const QString &cand : candidates) {
        if (QFileInfo::exists(cand) && QFileInfo(cand).isExecutable()) {
            return QFileInfo(cand).absoluteFilePath();
        }
    }
    return QString();
}

int main(int argc, char *argv[])
{
    if (argc >= 3 && std::strcmp(argv[1], "--clipboard-holder") == 0) {
        return Morph::runClipboardHolderProcess(argc, argv);
    }

    qputenv("QSG_RENDER_LOOP", "basic");
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }

    const QString exeDir = QFileInfo(QString::fromLocal8Bit(argv[0])).absolutePath();
    if (qEnvironmentVariableIsEmpty("QTWEBENGINEPROCESS_PATH")) {
        const QString webEngineProc = findQtWebEngineProcessPath(exeDir);
        if (!webEngineProc.isEmpty()) {
            qputenv("QTWEBENGINEPROCESS_PATH", webEngineProc.toUtf8());
        }
    }

    // Must match morph-browser's application identity so profiles/settings align.
    QCoreApplication::setOrganizationName(QStringLiteral("morph-browser"));
    QCoreApplication::setApplicationName(QStringLiteral("morph-browser"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("morph-browser"));
    WidevinePluginHelper::configureChromiumWidevineFlag();
    Morph::configureWebGLForProcess();
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);

    const QString lockPath = Morph::TabHostIpc::lockFilePath();
    const int lockFd = ::open(lockPath.toUtf8().constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lockFd < 0) {
        return 1;
    }
    bool locked = (::flock(lockFd, LOCK_EX | LOCK_NB) == 0);
    for (int attempt = 0; !locked && attempt < 25; ++attempt) {
        ::usleep(10000);
        locked = (::flock(lockFd, LOCK_EX | LOCK_NB) == 0);
    }
    if (!locked) {
        ::close(lockFd);
        return 0;
    }

    if (qEnvironmentVariable("MORPH_TABHOST_CDP_REQUESTED") == QLatin1String("1")) {
        qunsetenv("MORPH_TABHOST_CDP_REQUESTED");
        const int internalCdpPort = pickLoopbackPort();
        if (internalCdpPort > 0) {
            qputenv("QTWEBENGINE_REMOTE_DEBUGGING", QByteArray::number(internalCdpPort));
        }
    }

    QtWebEngineQuick::initialize();
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);

    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        qputenv("QT_QUICK_CONTROLS_STYLE", "Fusion");
    }
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor") || QIcon::themeName() == QLatin1String("suru")) {
        QIcon::setThemeName(QStringLiteral("Adwaita"));
    }

    BrowserApplication::registerCommonQmlTypes();

    TabHostServer server(lockFd);
    s_server = &server;
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);
    std::signal(SIGHUP, SIG_IGN);

    if (!server.start()) {
        return 1;
    }

    const int rc = app.exec();
    s_server = nullptr;
    return rc;
}

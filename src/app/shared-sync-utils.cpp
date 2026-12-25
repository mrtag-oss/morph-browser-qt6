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

#include "shared-sync-utils.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>

#include <atomic>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace Morph
{

namespace
{

QString runtimeSubdirForBase(const QString &baseDataDir, const QString &dirPrefix)
{
    const QString canon = QFileInfo(baseDataDir).canonicalFilePath();
    const QString seed = canon.isEmpty() ? QDir::cleanPath(baseDataDir) : canon;
    const QByteArray digest =
        QCryptographicHash::hash(seed.toUtf8(), QCryptographicHash::Sha256).toHex().left(16);

    QString runtimeBase = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtimeBase.isEmpty() || !QFileInfo(runtimeBase).isWritable()) {
        runtimeBase = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    }
    if (runtimeBase.isEmpty() || !QFileInfo(runtimeBase).isWritable()) {
        runtimeBase = QStringLiteral("/tmp");
    }
    return QDir::cleanPath(runtimeBase) + QLatin1Char('/') + dirPrefix + QString::fromLatin1(digest);
}

bool isFlockHeldByOtherProcess(const QString &lockPath)
{
    if (!QFileInfo::exists(lockPath)) {
        return false;
    }
    const QByteArray encoded = QFile::encodeName(lockPath);
    const int fd = ::open(encoded.constData(), O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) {
        return errno == EACCES;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) == 0) {
        ::flock(fd, LOCK_UN);
        ::close(fd);
        return false;
    }
    const int err = errno;
    ::close(fd);
    return err == EWOULDBLOCK || err == EAGAIN;
}

bool hasAnyLiveParticipantLock(const QString &locksDirPath)
{
    const QDir locksDir(locksDirPath);
    if (!locksDir.exists()) {
        return false;
    }
    const QStringList entries = locksDir.entryList({ QStringLiteral("p-*.lock") }, QDir::Files);
    for (const QString &name : entries) {
        if (isFlockHeldByOtherProcess(locksDir.absoluteFilePath(name))) {
            return true;
        }
    }
    return false;
}

} // namespace

QString sharedProfilesDir(const QString &baseDataDir)
{
    return QDir::cleanPath(baseDataDir) + QStringLiteral("/window-profiles");
}

QString sharedRuntimeSocketDir(const QString &baseDataDir)
{
    return runtimeSubdirForBase(baseDataDir, QStringLiteral("morph-ck-"));
}

QString sharedIncognitoRuntimeDir(const QString &baseDataDir)
{
    return runtimeSubdirForBase(baseDataDir, QStringLiteral("morph-inc-"));
}

QString sharedIncognitoCtlLockPath(const QString &baseDataDir)
{
    return sharedIncognitoRuntimeDir(baseDataDir) + QStringLiteral(".ctl.lock");
}

IncognitoSessionGuard::~IncognitoSessionGuard()
{
    release();
}

bool IncognitoSessionGuard::acquire(const QString &baseDataDir)
{
    if (baseDataDir.isEmpty()) {
        return false;
    }
    const QString targetDir = sharedIncognitoRuntimeDir(baseDataDir);
    if (m_participantFd >= 0 && m_sessionDir == targetDir) {
        return true;
    }
    if (m_participantFd >= 0) {
        release();
    }

    const QString ctlPath = sharedIncognitoCtlLockPath(baseDataDir);
    FileLockGuard ctlLock(ctlPath);

    const QString locksDir = targetDir + QStringLiteral("/locks");
    if (!hasAnyLiveParticipantLock(locksDir) && QFileInfo::exists(targetDir)) {
        QDir(targetDir).removeRecursively();
    }

    QDir().mkpath(locksDir);
    QFile::setPermissions(
        targetDir,
        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QFile::setPermissions(
        locksDir,
        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    const QString lockFile = locksDir
        + QStringLiteral("/p-%1.lock").arg(static_cast<qint64>(::getpid()));
    const QByteArray encoded = QFile::encodeName(lockFile);
    const int fd = ::open(encoded.constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }
    while (::flock(fd, LOCK_EX) != 0 && errno == EINTR) {
    }
    if (::ftruncate(fd, 0) == 0) {
        const QByteArray pidLine = QByteArray::number(static_cast<qint64>(::getpid())) + '\n';
        const ssize_t ignored = ::write(fd, pidLine.constData(), static_cast<size_t>(pidLine.size()));
        Q_UNUSED(ignored);
    }

    m_participantFd = fd;
    m_sessionDir = targetDir;
    m_ctlLockPath = ctlPath;
    m_participantLockPath = lockFile;
    return true;
}

bool IncognitoSessionGuard::release()
{
    if (m_participantFd < 0) {
        return false;
    }

    const QString sessionDir = m_sessionDir;
    const QString ctlPath = m_ctlLockPath;
    const QString lockFile = m_participantLockPath;

    FileLockGuard ctlLock(ctlPath);

    ::flock(m_participantFd, LOCK_UN);
    ::close(m_participantFd);
    m_participantFd = -1;
    m_participantLockPath.clear();
    m_sessionDir.clear();
    m_ctlLockPath.clear();

    if (!lockFile.isEmpty()) {
        QFile::remove(lockFile);
    }

    const QString locksDir = sessionDir + QStringLiteral("/locks");
    if (!hasAnyLiveParticipantLock(locksDir)) {
        if (!sessionDir.isEmpty() && QFileInfo::exists(sessionDir)) {
            QDir(sessionDir).removeRecursively();
        }
        return true;
    }
    return false;
}

FileLockGuard::FileLockGuard(const QString &lockPath)
{
    const QFileInfo fi(lockPath);
    QDir().mkpath(fi.absolutePath());
    const QByteArray encoded = QFile::encodeName(lockPath);
    m_fd = ::open(encoded.constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (m_fd >= 0) {
        while (::flock(m_fd, LOCK_EX) != 0 && errno == EINTR) {
        }
    }
}

FileLockGuard::~FileLockGuard()
{
    if (m_fd >= 0) {
        ::flock(m_fd, LOCK_UN);
        ::close(m_fd);
        m_fd = -1;
    }
}

PeerNotifyChannel::PeerNotifyChannel(QObject *parent)
    : QObject(parent)
{
}

PeerNotifyChannel::~PeerNotifyChannel()
{
    stop();
}

bool PeerNotifyChannel::start(const QString &socketDir,
                              const QString &prefix,
                              int slot,
                              const QByteArray &token)
{
    return startWithTag(socketDir, prefix, QString::number(qMax(1, slot)), token);
}

bool PeerNotifyChannel::startWithTag(const QString &socketDir,
                                     const QString &prefix,
                                     const QString &instanceTag,
                                     const QByteArray &token)
{
    stop();
    if (socketDir.isEmpty() || instanceTag.isEmpty()) {
        return false;
    }
    m_socketDir = socketDir;
    m_prefix = prefix;
    m_token = token;

    QDir().mkpath(m_socketDir);
    QFile::setPermissions(
        m_socketDir,
        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    m_socketPath = m_socketDir + QStringLiteral("/%1%2.sock").arg(prefix, instanceTag);
    QLocalServer::removeServer(m_socketPath);
    QFile::remove(m_socketPath);

    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    connect(m_server, &QLocalServer::newConnection, this, [this]() {
        while (m_server && m_server->hasPendingConnections()) {
            QLocalSocket *sock = m_server->nextPendingConnection();
            if (!sock) {
                continue;
            }
            connect(sock, &QLocalSocket::readyRead, this, [this, sock]() {
                if (sock->readAll().contains(m_token)) {
                    Q_EMIT notificationReceived();
                }
            });
            connect(sock, &QLocalSocket::disconnected, sock, &QObject::deleteLater);
            QTimer::singleShot(500, sock, &QObject::deleteLater);
        }
    });

    if (!m_server->listen(m_socketPath)) {
        delete m_server;
        m_server = nullptr;
        m_socketPath.clear();
        return false;
    }
    return true;
}

void PeerNotifyChannel::broadcast()
{
    if (m_socketDir.isEmpty() || m_token.isEmpty()) {
        return;
    }
    const QDir dir(m_socketDir);
    const QStringList entries = dir.entryList({m_prefix + QStringLiteral("*.sock")},
                                              QDir::System | QDir::Files);
    const QString selfName =
        m_socketPath.isEmpty() ? QString() : QFileInfo(m_socketPath).fileName();
    const QByteArray payload = m_token + '\n';

    for (const QString &name : entries) {
        if (!selfName.isEmpty() && name == selfName) {
            continue;
        }
        const QString targetPath = dir.absoluteFilePath(name);
        auto *sock = new QLocalSocket(this);
        connect(sock, &QLocalSocket::connected, sock, [sock, payload]() {
            sock->write(payload);
            sock->flush();
            sock->disconnectFromServer();
        });
        connect(sock, &QLocalSocket::disconnected, sock, &QObject::deleteLater);
        connect(sock, &QLocalSocket::errorOccurred, sock,
                [sock, targetPath](QLocalSocket::LocalSocketError err) {
                    if (err == QLocalSocket::ConnectionRefusedError
                        || err == QLocalSocket::ServerNotFoundError) {
                        QFile::remove(targetPath);
                    }
                    sock->deleteLater();
                });
        QTimer::singleShot(300, sock, &QObject::deleteLater);
        sock->connectToServer(targetPath);
    }
}

void PeerNotifyChannel::stop()
{
    if (m_server) {
        m_server->close();
        delete m_server;
        m_server = nullptr;
    }
    if (!m_socketPath.isEmpty()) {
        QFile::remove(m_socketPath);
        m_socketPath.clear();
    }
}

bool startDatabasePeerChannel(PeerNotifyChannel &channel,
                              const QString &dbPath,
                              const QString &prefix,
                              QString *lockPathOut)
{
    channel.stop();
    if (lockPathOut) {
        lockPathOut->clear();
    }
    if (dbPath.isEmpty() || dbPath == QLatin1String(":memory:")) {
        return false;
    }

    const QFileInfo fi(dbPath);
    const QString absPath = fi.absoluteFilePath();
    if (absPath.isEmpty()) {
        return false;
    }
    if (lockPathOut) {
        *lockPathOut = absPath + QStringLiteral(".sync.lock");
    }

    static std::atomic<quint64> s_seq{0};
    const quint64 seq = ++s_seq;
    const QString tag = QStringLiteral("%1-%2")
                            .arg(QCoreApplication::applicationPid())
                            .arg(seq);
    return channel.startWithTag(sharedRuntimeSocketDir(fi.absolutePath()),
                                prefix,
                                tag,
                                QByteArrayLiteral("SYNC"));
}

} // namespace Morph

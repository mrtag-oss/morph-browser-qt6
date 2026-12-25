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

#ifndef __SHARED_SYNC_UTILS_H__
#define __SHARED_SYNC_UTILS_H__

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>

class QLocalServer;

namespace Morph
{

QString sharedProfilesDir(const QString &baseDataDir);
QString sharedRuntimeSocketDir(const QString &baseDataDir);
QString sharedIncognitoRuntimeDir(const QString &baseDataDir);
QString sharedIncognitoCtlLockPath(const QString &baseDataDir);

/**
 * Coordinates the lifetime of the transient tmpfs incognito session directory
 * across multiple incognito processes via POSIX flock participant locks.
 * When the first live participant joins after all previous ones exited or
 * crashed, stale session files are wiped automatically; when the last live
 * participant releases, the session directory is removed immediately.
 */
class IncognitoSessionGuard
{
public:
    IncognitoSessionGuard() = default;
    ~IncognitoSessionGuard();

    bool acquire(const QString &baseDataDir);
    bool release();

    bool isActive() const { return m_participantFd >= 0; }
    QString sessionDir() const { return m_sessionDir; }

private:
    IncognitoSessionGuard(const IncognitoSessionGuard &) = delete;
    IncognitoSessionGuard &operator=(const IncognitoSessionGuard &) = delete;

    int m_participantFd = -1;
    QString m_sessionDir;
    QString m_ctlLockPath;
    QString m_participantLockPath;
};

/**
 * Advisory POSIX flock wrapper scoped to a lock file descriptor.
 */
class FileLockGuard
{
public:
    explicit FileLockGuard(const QString &lockPath);
    ~FileLockGuard();

    bool isValid() const { return m_fd >= 0; }

private:
    FileLockGuard(const FileLockGuard &) = delete;
    FileLockGuard &operator=(const FileLockGuard &) = delete;

    int m_fd = -1;
};

/**
 * Lightweight Unix-socket peer notifier so running window processes push/pull
 * shared storage updates without inotify file-watch limits or polling.
 */
class PeerNotifyChannel : public QObject
{
    Q_OBJECT

public:
    explicit PeerNotifyChannel(QObject *parent = nullptr);
    ~PeerNotifyChannel() override;

    bool start(const QString &socketDir, const QString &prefix, int slot, const QByteArray &token);
    bool startWithTag(const QString &socketDir, const QString &prefix, const QString &instanceTag, const QByteArray &token);
    void broadcast();
    void stop();

Q_SIGNALS:
    void notificationReceived();

private:
    QLocalServer *m_server = nullptr;
    QString m_socketDir;
    QString m_prefix;
    QString m_socketPath;
    QByteArray m_token;
};

/**
 * Configures a PeerNotifyChannel and optional companion flock path for a
 * file-backed database. Returns false for in-memory or empty paths.
 */
bool startDatabasePeerChannel(PeerNotifyChannel &channel,
                              const QString &dbPath,
                              const QString &prefix,
                              QString *lockPathOut = nullptr);

} // namespace Morph

#endif // __SHARED_SYNC_UTILS_H__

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

#ifndef __SHARED_COOKIE_SYNC_H__
#define __SHARED_COOKIE_SYNC_H__

#include "shared-sync-utils.h"

#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPair>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkCookie>

class QQuickWebEngineProfile;
class QWebEngineCookieStore;

namespace Morph
{

/**
 * Serializable representation of a browser cookie shared across window slots.
 */
struct SharedCookieRecord
{
    QByteArray name;
    QByteArray value;
    QString domain;
    QString path;
    bool secure = false;
    bool httpOnly = false;
    bool session = false;
    int sameSite = 0;
    qint64 expiresSecs = 0;
    qint64 revision = 0;

    QString identityKey() const;
    bool sameContent(const SharedCookieRecord &other) const;
    QNetworkCookie toNetworkCookie() const;
    static SharedCookieRecord fromNetworkCookie(const QNetworkCookie &cookie, qint64 rev = 0);
};

/**
 * Normalizes a cookie and constructs the origin URL required by
 * QWebEngineCookieStore::setCookie / deleteCookie so host-only and domain
 * cookies (including __Host- and Secure cookies) preserve exact scoping.
 */
QPair<QNetworkCookie, QUrl> prepareCookieForStore(const SharedCookieRecord &record);
QPair<QNetworkCookie, QUrl> prepareCookieForStore(const QNetworkCookie &cookie);

/**
 * Reads non-partitioned, non-expired plaintext cookies from a Chromium SQLite
 * Cookies database to seed initial migration cleanly.
 */
QList<SharedCookieRecord> readSeedCookiesFromChromiumDb(const QString &dbPath,
                                                        qint64 nowEpochSecs = -1);

QString sharedCookieDir(const QString &baseDataDir);
QString sharedCookieSocketDir(const QString &baseDataDir);

/**
 * Keeps cookies synchronized in real time and across restarts between separate
 * non-incognito browser window slot processes sharing one logical profile.
 */
class SharedCookieSync : public QObject
{
    Q_OBJECT

public:
    explicit SharedCookieSync(QObject *parent = nullptr);
    ~SharedCookieSync() override;

    bool attachProfile(QQuickWebEngineProfile *profile, const QString &baseDataDir, int windowSlot);
    void detachProfile();
    QQuickWebEngineProfile *attachedProfile() const;

    void flushPendingNow();
    void clearAllSharedCookies();
    void pullFromSharedStore();

private Q_SLOTS:
    void onCookieAdded(const QNetworkCookie &cookie);
    void onCookieRemoved(const QNetworkCookie &cookie);
    void onFlushTimeout();
    void onAboutToQuit();

private:
    void reconcileFromSharedStore(bool isStartup);
    void seedAndLoadInitialState(bool isStartup);
    void applyRemoteUpsert(const SharedCookieRecord &rec);
    void applyRemoteDelete(const QString &key, const SharedCookieRecord &target);
    void saveLocalSlotState(qint64 generation, qint64 revision) const;

    QPointer<QQuickWebEngineProfile> m_profile;
    QPointer<QWebEngineCookieStore> m_cookieStore;
    PeerNotifyChannel m_peerChannel;
    QTimer m_flushTimer;

    QString m_baseDataDir;
    QString m_sharedDir;
    QString m_ledgerPath;
    QString m_lockPath;
    QString m_statePath;
    QString m_socketDir;
    int m_windowSlot = 1;

    qint64 m_lastGeneration = 0;
    qint64 m_lastRevision = 0;
    qint64 m_suppressDeletesUntilMs = 0;
    bool m_attached = false;
    bool m_incognitoMode = false;
    bool m_shuttingDown = false;
    bool m_reconciling = false;

    QHash<QString, SharedCookieRecord> m_mirror;
    QHash<QString, SharedCookieRecord> m_pendingUpserts;
    QHash<QString, SharedCookieRecord> m_pendingDeletes;
    QHash<QString, SharedCookieRecord> m_pendingRemoteAdds;
    QHash<QString, int> m_pendingRemoteDeletes;
};

} // namespace Morph

#endif // __SHARED_COOKIE_SYNC_H__

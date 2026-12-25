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

#ifndef __SHARED_LOCALSTORAGE_SYNC_H__
#define __SHARED_LOCALSTORAGE_SYNC_H__

#include "shared-sync-utils.h"

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtCore/QUrl>

class QQuickWebEngineProfile;

namespace Morph
{

QString normalizedHttpOrigin(const QUrl &url);

QHash<QString, QHash<QString, QString>> readSeedLocalStorageFromLevelDb(const QString &levelDbDir);

/**
 * Synchronizes web localStorage across separate non-incognito browser window
 * slot processes using an atomic flock-guarded JSON ledger and per-origin
 * DocumentCreation preload + live WebChannel updates.
 */
class SharedLocalStorageSync : public QObject
{
    Q_OBJECT

public:
    explicit SharedLocalStorageSync(QObject *parent = nullptr);
    ~SharedLocalStorageSync() override;

    bool attachProfile(QQuickWebEngineProfile *profile, const QString &baseDataDir, int windowSlot);
    void detachProfile();
    QQuickWebEngineProfile *attachedProfile() const;

    void flushPendingNow();
    void clearAllSharedLocalStorage();
    void pullFromSharedStore();

    QString buildPreloadScriptForUrl(const QUrl &url);
    QString syncOriginSnapshot(const QString &origin, const QString &snapshotJson, bool wasPreloaded);
    void commitOriginDelta(const QString &origin, const QString &upsertsJson, const QString &deletedKeysJson);

    static QString mainWorldHookScriptSource();
    static QString appWorldBridgeScriptSource();

Q_SIGNALS:
    void originChanged(const QString &origin,
                       const QString &upsertsJson,
                       const QString &deletedKeysJson,
                       bool fullClear);

private Q_SLOTS:
    void onFlushTimeout();
    void onAboutToQuit();

private:
    struct LsEntry
    {
        QString value;
        qint64 revision = 0;
    };

    struct LsTombstone
    {
        QString origin;
        QString key;
        qint64 revision = 0;
    };

    struct LsLedger
    {
        qint64 generation = 1;
        qint64 revision = 0;
        qint64 minRetainedRev = 0;
        QHash<QString, QHash<QString, LsEntry>> origins;
        QHash<QString, LsTombstone> deleted;
    };

    void seedAndLoadInitialState();
    void ensureLedgerLoaded();
    void saveLocalSlotState(qint64 generation, qint64 revision) const;
    static QString tombstoneKey(const QString &origin, const QString &key);
    static bool loadLedgerFromFile(const QString &path, LsLedger &out, bool &existed);
    static bool saveLedgerToFile(const QString &path, LsLedger &ledger);

    QPointer<QQuickWebEngineProfile> m_profile;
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
    bool m_attached = false;
    bool m_incognitoMode = false;
    bool m_isIncognitoFounder = false;
    bool m_needInProcessOriginReset = false;
    bool m_shuttingDown = false;
    QSet<QString> m_resetClearedOrigins;

    LsLedger m_cachedLedger;
    QHash<QString, QHash<QString, QString>> m_pendingUpserts;
    QHash<QString, QHash<QString, bool>> m_pendingDeletes;
};

} // namespace Morph

#endif // __SHARED_LOCALSTORAGE_SYNC_H__

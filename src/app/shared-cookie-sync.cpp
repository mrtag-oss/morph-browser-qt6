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

#include "shared-cookie-sync.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <QtCore/QTimeZone>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <QtWebEngineCore/QWebEngineCookieStore>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

#include <algorithm>
#include <atomic>
#include <unistd.h>
#include <vector>

namespace Morph
{

namespace
{

constexpr int kLedgerVersion = 1;
constexpr qint64 kWindowsToUnixEpochSecs = 11644473600LL;
constexpr int kMaxRetainedTombstones = 500;
constexpr int kFlushUpsertDelayMs = 20;
constexpr int kFlushDeleteDelayMs = 35;

QString normalizeCookieDomain(const QString &domain)
{
    return domain.trimmed().toLower();
}

QString normalizeCookiePath(const QString &path)
{
    return path.isEmpty() ? QStringLiteral("/") : path;
}

bool isFirstPartyPartition(const QString &cookieDomain, const QString &topFrameSiteKey)
{
    const QString trimmedTop = topFrameSiteKey.trimmed();
    if (trimmedTop.isEmpty()) {
        return true;
    }
    const QUrl topUrl(trimmedTop);
    const QString topHost = topUrl.host().trimmed().toLower();
    if (!topUrl.isValid() || topHost.isEmpty()) {
        return false;
    }
    const QString cookieHost =
        cookieDomain.startsWith(QLatin1Char('.')) ? cookieDomain.mid(1) : cookieDomain;
    return topHost == cookieHost
        || topHost.endsWith(QLatin1Char('.') + cookieHost)
        || cookieHost.endsWith(QLatin1Char('.') + topHost);
}

struct TombstoneEntry
{
    QString domain;
    QByteArray name;
    QString path;
    bool secure = false;
    qint64 revision = 0;

    SharedCookieRecord toTargetRecord() const
    {
        SharedCookieRecord rec;
        rec.domain = domain;
        rec.name = name;
        rec.path = normalizeCookiePath(path);
        rec.secure = secure;
        rec.revision = revision;
        return rec;
    }
};

struct SharedLedger
{
    qint64 generation = 1;
    qint64 revision = 0;
    qint64 minRetainedRev = 0;
    QHash<QString, SharedCookieRecord> cookies;
    QHash<QString, TombstoneEntry> deleted;
};

QJsonObject cookieRecordToJson(const SharedCookieRecord &rec)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("n"), QString::fromLatin1(rec.name.toBase64()));
    obj.insert(QStringLiteral("v"), QString::fromLatin1(rec.value.toBase64()));
    obj.insert(QStringLiteral("d"), rec.domain);
    obj.insert(QStringLiteral("p"), normalizeCookiePath(rec.path));
    obj.insert(QStringLiteral("s"), rec.secure);
    obj.insert(QStringLiteral("h"), rec.httpOnly);
    obj.insert(QStringLiteral("sess"), rec.session);
    obj.insert(QStringLiteral("ss"), rec.sameSite);
    obj.insert(QStringLiteral("exp"), static_cast<double>(rec.expiresSecs));
    obj.insert(QStringLiteral("rev"), static_cast<double>(rec.revision));
    return obj;
}

SharedCookieRecord cookieRecordFromJson(const QJsonObject &obj)
{
    SharedCookieRecord rec;
    rec.name = QByteArray::fromBase64(obj.value(QStringLiteral("n")).toString().toLatin1());
    rec.value = QByteArray::fromBase64(obj.value(QStringLiteral("v")).toString().toLatin1());
    rec.domain = normalizeCookieDomain(obj.value(QStringLiteral("d")).toString());
    rec.path = normalizeCookiePath(obj.value(QStringLiteral("p")).toString());
    rec.secure = obj.value(QStringLiteral("s")).toBool(false);
    rec.httpOnly = obj.value(QStringLiteral("h")).toBool(false);
    rec.session = obj.value(QStringLiteral("sess")).toBool(false);
    rec.sameSite = obj.value(QStringLiteral("ss")).toInt(0);
    rec.expiresSecs = static_cast<qint64>(obj.value(QStringLiteral("exp")).toDouble(0.0));
    rec.revision = static_cast<qint64>(obj.value(QStringLiteral("rev")).toDouble(0.0));
    return rec;
}

QJsonObject tombstoneToJson(const TombstoneEntry &t)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("d"), t.domain);
    obj.insert(QStringLiteral("n"), QString::fromLatin1(t.name.toBase64()));
    obj.insert(QStringLiteral("p"), normalizeCookiePath(t.path));
    obj.insert(QStringLiteral("s"), t.secure);
    obj.insert(QStringLiteral("rev"), static_cast<double>(t.revision));
    return obj;
}

TombstoneEntry tombstoneFromJson(const QJsonObject &obj)
{
    TombstoneEntry t;
    t.domain = normalizeCookieDomain(obj.value(QStringLiteral("d")).toString());
    t.name = QByteArray::fromBase64(obj.value(QStringLiteral("n")).toString().toLatin1());
    t.path = normalizeCookiePath(obj.value(QStringLiteral("p")).toString());
    t.secure = obj.value(QStringLiteral("s")).toBool(false);
    t.revision = static_cast<qint64>(obj.value(QStringLiteral("rev")).toDouble(0.0));
    return t;
}

bool loadLedger(const QString &path, SharedLedger &out, bool &existed)
{
    existed = QFileInfo::exists(path);
    if (!existed) {
        out = SharedLedger{};
        return true;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        out = SharedLedger{};
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        out = SharedLedger{};
        return false;
    }
    const QJsonObject root = doc.object();
    out.generation = qMax<qint64>(1, static_cast<qint64>(root.value(QStringLiteral("generation")).toDouble(1.0)));
    out.revision = qMax<qint64>(0, static_cast<qint64>(root.value(QStringLiteral("revision")).toDouble(0.0)));
    out.minRetainedRev = qMax<qint64>(0, static_cast<qint64>(root.value(QStringLiteral("minRetainedRev")).toDouble(0.0)));

    out.cookies.clear();
    const QJsonObject cookiesObj = root.value(QStringLiteral("cookies")).toObject();
    const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();
    for (auto it = cookiesObj.constBegin(); it != cookiesObj.constEnd(); ++it) {
        if (!it.value().isObject()) {
            continue;
        }
        SharedCookieRecord rec = cookieRecordFromJson(it.value().toObject());
        if (rec.domain.isEmpty() || rec.name.isEmpty()) {
            continue;
        }
        if (!rec.session && rec.expiresSecs <= nowSecs) {
            continue;
        }
        out.cookies.insert(rec.identityKey(), rec);
    }

    out.deleted.clear();
    const QJsonObject deletedObj = root.value(QStringLiteral("deleted")).toObject();
    for (auto it = deletedObj.constBegin(); it != deletedObj.constEnd(); ++it) {
        if (!it.value().isObject()) {
            continue;
        }
        TombstoneEntry t = tombstoneFromJson(it.value().toObject());
        if (!t.domain.isEmpty() && !t.name.isEmpty()) {
            out.deleted.insert(it.key(), t);
        }
    }
    return true;
}

bool saveLedger(const QString &path, SharedLedger &ledger)
{
    const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();
    for (auto it = ledger.cookies.begin(); it != ledger.cookies.end();) {
        if (!it->session && it->expiresSecs <= nowSecs) {
            it = ledger.cookies.erase(it);
        } else {
            ++it;
        }
    }

    if (ledger.deleted.size() > kMaxRetainedTombstones) {
        std::vector<QPair<qint64, QString>> ordered;
        ordered.reserve(static_cast<size_t>(ledger.deleted.size()));
        for (auto it = ledger.deleted.constBegin(); it != ledger.deleted.constEnd(); ++it) {
            ordered.emplace_back(it.value().revision, it.key());
        }
        std::sort(ordered.begin(), ordered.end(),
                  [](const QPair<qint64, QString> &a, const QPair<qint64, QString> &b) {
                      return a.first < b.first;
                  });
        const size_t toRemove = ordered.size() - static_cast<size_t>(kMaxRetainedTombstones / 2);
        for (size_t i = 0; i < toRemove; ++i) {
            ledger.minRetainedRev = qMax(ledger.minRetainedRev, ordered[i].first);
            ledger.deleted.remove(ordered[i].second);
        }
    }

    QJsonObject cookiesObj;
    for (auto it = ledger.cookies.constBegin(); it != ledger.cookies.constEnd(); ++it) {
        cookiesObj.insert(it.key(), cookieRecordToJson(it.value()));
    }

    QJsonObject deletedObj;
    for (auto it = ledger.deleted.constBegin(); it != ledger.deleted.constEnd(); ++it) {
        deletedObj.insert(it.key(), tombstoneToJson(it.value()));
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kLedgerVersion);
    root.insert(QStringLiteral("generation"), static_cast<double>(ledger.generation));
    root.insert(QStringLiteral("revision"), static_cast<double>(ledger.revision));
    root.insert(QStringLiteral("minRetainedRev"), static_cast<double>(ledger.minRetainedRev));
    root.insert(QStringLiteral("cookies"), cookiesObj);
    root.insert(QStringLiteral("deleted"), deletedObj);

    const QFileInfo fi(path);
    QDir().mkpath(fi.absolutePath());
    QSaveFile save(path);
    if (!save.open(QIODevice::WriteOnly)) {
        return false;
    }
    save.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return save.commit();
}

void loadLocalSlotState(const QString &statePath, qint64 &generationOut, qint64 &revisionOut, bool &existedOut)
{
    existedOut = QFileInfo::exists(statePath);
    generationOut = 0;
    revisionOut = 0;
    if (!existedOut) {
        return;
    }
    QFile f(statePath);
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        return;
    }
    const QJsonObject obj = doc.object();
    generationOut = static_cast<qint64>(obj.value(QStringLiteral("generation")).toDouble(0.0));
    revisionOut = static_cast<qint64>(obj.value(QStringLiteral("revision")).toDouble(0.0));
}

QNetworkCookie::SameSite mapChromiumSameSite(int chromiumValue, bool secure)
{
    switch (chromiumValue) {
    case 0:
        return secure ? QNetworkCookie::SameSite::None : QNetworkCookie::SameSite::Default;
    case 1:
        return QNetworkCookie::SameSite::Lax;
    case 2:
        return QNetworkCookie::SameSite::Strict;
    default:
        return QNetworkCookie::SameSite::Default;
    }
}

QString resolveSeedCookiesDbPath(const QString &baseDataDir)
{
    const QString direct = baseDataDir + QStringLiteral("/Cookies");
    if (QFileInfo::exists(direct)) {
        return direct;
    }
    const QString subDefault = baseDataDir + QStringLiteral("/Default/Cookies");
    if (QFileInfo::exists(subDefault)) {
        return subDefault;
    }
    return QString();
}

} // namespace

QString SharedCookieRecord::identityKey() const
{
    return normalizeCookieDomain(domain)
        + QLatin1Char('\n')
        + QString::fromLatin1(name.toBase64())
        + QLatin1Char('\n')
        + normalizeCookiePath(path);
}

bool SharedCookieRecord::sameContent(const SharedCookieRecord &other) const
{
    // QtWebEngine's QWebEngineCookieStore::cookieAdded normalizes SameSite to Default
    // and expiration timestamps to whole seconds, so ignore SameSite downgrade/subseconds.
    return name == other.name
        && value == other.value
        && normalizeCookieDomain(domain) == normalizeCookieDomain(other.domain)
        && normalizeCookiePath(path) == normalizeCookiePath(other.path)
        && secure == other.secure
        && httpOnly == other.httpOnly
        && session == other.session
        && (session || expiresSecs == other.expiresSecs);
}

QNetworkCookie SharedCookieRecord::toNetworkCookie() const
{
    QNetworkCookie c(name, value);
    c.setDomain(normalizeCookieDomain(domain));
    c.setPath(normalizeCookiePath(path));
    c.setSecure(secure);
    c.setHttpOnly(httpOnly);
    if (!session && expiresSecs > 0) {
        c.setExpirationDate(QDateTime::fromSecsSinceEpoch(expiresSecs, QTimeZone::UTC));
    }
    QNetworkCookie::SameSite ss = static_cast<QNetworkCookie::SameSite>(sameSite);
    if (!secure && ss == QNetworkCookie::SameSite::None) {
        ss = QNetworkCookie::SameSite::Default;
    }
    c.setSameSitePolicy(ss);
    return c;
}

SharedCookieRecord SharedCookieRecord::fromNetworkCookie(const QNetworkCookie &cookie, qint64 rev)
{
    SharedCookieRecord rec;
    rec.name = cookie.name();
    rec.value = cookie.value();
    rec.domain = normalizeCookieDomain(cookie.domain());
    rec.path = normalizeCookiePath(cookie.path());
    rec.secure = cookie.isSecure();
    rec.httpOnly = cookie.isHttpOnly();
    rec.session = cookie.isSessionCookie() || !cookie.expirationDate().isValid();
    rec.expiresSecs = rec.session ? 0 : cookie.expirationDate().toSecsSinceEpoch();
    rec.sameSite = static_cast<int>(cookie.sameSitePolicy());
    rec.revision = rev;
    return rec;
}

QPair<QNetworkCookie, QUrl> prepareCookieForStore(const SharedCookieRecord &record)
{
    QNetworkCookie cookie = record.toNetworkCookie();
    const QString rawDomain = normalizeCookieDomain(record.domain);
    if (rawDomain.isEmpty()) {
        return {cookie, QUrl()};
    }

    const bool isDomainCookie = rawDomain.startsWith(QLatin1Char('.'));
    QString host = isDomainCookie ? rawDomain.mid(1) : rawDomain;
    if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']')) && host.size() > 2) {
        host = host.mid(1, host.size() - 2);
    }

    if (isDomainCookie) {
        cookie.setDomain(rawDomain);
    } else {
        // Leaving domain empty alongside origin tells Chromium to create a host-only cookie.
        cookie.setDomain(QString());
    }

    QUrl origin;
    origin.setScheme(cookie.isSecure() ? QStringLiteral("https") : QStringLiteral("http"));
    origin.setHost(host);
    origin.setPath(QStringLiteral("/"));
    return {cookie, origin};
}

QPair<QNetworkCookie, QUrl> prepareCookieForStore(const QNetworkCookie &cookie)
{
    return prepareCookieForStore(SharedCookieRecord::fromNetworkCookie(cookie));
}

QList<SharedCookieRecord> readSeedCookiesFromChromiumDb(const QString &dbPath, qint64 nowEpochSecs)
{
    QList<SharedCookieRecord> results;
    if (dbPath.isEmpty() || !QFileInfo::exists(dbPath)) {
        return results;
    }

    static std::atomic<quint64> s_connSeq{0};
    const QString connName = QStringLiteral("morph_ck_seed_%1_%2")
                                 .arg(static_cast<qint64>(::getpid()))
                                 .arg(++s_connSeq);
    const qint64 nowSecs = (nowEpochSecs >= 0) ? nowEpochSecs : QDateTime::currentSecsSinceEpoch();
    QSet<QString> seenKeys;

    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
        db.setDatabaseName(dbPath);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000"));
        if (db.open()) {
            QSqlQuery query(db);
            const QString sql = QStringLiteral(
                "SELECT host_key, name, value, path, expires_utc, "
                "is_secure, is_httponly, has_expires, samesite, top_frame_site_key "
                "FROM cookies "
                "WHERE (encrypted_value IS NULL OR length(encrypted_value) = 0) "
                "ORDER BY (CASE WHEN top_frame_site_key IS NULL OR top_frame_site_key = '' THEN 0 ELSE 1 END) ASC");
            if (query.exec(sql)) {
                while (query.next()) {
                    const QString domain = normalizeCookieDomain(query.value(0).toString());
                    const QByteArray name = query.value(1).toByteArray();
                    const QString topFrameSite = query.value(9).toString();
                    if (domain.isEmpty() || name.isEmpty()) {
                        continue;
                    }
                    if (!isFirstPartyPartition(domain, topFrameSite)) {
                        continue;
                    }
                    const qint64 expiresUtc = query.value(4).toLongLong();
                    const bool secure = query.value(5).toInt() != 0;
                    const bool httpOnly = query.value(6).toInt() != 0;
                    const bool hasExpires = query.value(7).toInt() != 0 && expiresUtc > 0;
                    qint64 unixSecs = 0;
                    if (hasExpires) {
                        unixSecs = (expiresUtc / 1000000LL) - kWindowsToUnixEpochSecs;
                        if (unixSecs <= nowSecs) {
                            continue;
                        }
                    }

                    SharedCookieRecord rec;
                    rec.domain = domain;
                    rec.name = name;
                    rec.value = query.value(2).toByteArray();
                    rec.path = normalizeCookiePath(query.value(3).toString());
                    rec.secure = secure;
                    rec.httpOnly = httpOnly;
                    rec.session = !hasExpires;
                    rec.expiresSecs = hasExpires ? unixSecs : 0;
                    rec.sameSite = static_cast<int>(mapChromiumSameSite(query.value(8).toInt(), secure));
                    const QString key = rec.identityKey();
                    if (seenKeys.contains(key)) {
                        continue;
                    }
                    seenKeys.insert(key);
                    results.append(rec);
                }
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connName);
    return results;
}

QString sharedCookieDir(const QString &baseDataDir)
{
    return sharedProfilesDir(baseDataDir);
}

QString sharedCookieSocketDir(const QString &baseDataDir)
{
    return sharedRuntimeSocketDir(baseDataDir);
}

SharedCookieSync::SharedCookieSync(QObject *parent)
    : QObject(parent)
{
    m_flushTimer.setSingleShot(true);
    connect(&m_flushTimer, &QTimer::timeout, this, &SharedCookieSync::onFlushTimeout);
    connect(&m_peerChannel, &PeerNotifyChannel::notificationReceived,
            this, &SharedCookieSync::pullFromSharedStore);
    if (QCoreApplication::instance()) {
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                this, &SharedCookieSync::onAboutToQuit);
    }
}

SharedCookieSync::~SharedCookieSync()
{
    onAboutToQuit();
}

QQuickWebEngineProfile *SharedCookieSync::attachedProfile() const
{
    return m_profile.data();
}

bool SharedCookieSync::attachProfile(QQuickWebEngineProfile *profile,
                                     const QString &baseDataDir,
                                     int windowSlot)
{
    if (!profile || baseDataDir.isEmpty()) {
        return false;
    }

    QWebEngineCookieStore *store = profile->cookieStore();
    if (!store) {
        return false;
    }

    if (m_attached && m_profile == profile) {
        pullFromSharedStore();
        return true;
    }

    if (m_cookieStore) {
        disconnect(m_cookieStore, nullptr, this, nullptr);
    }
    m_flushTimer.stop();
    m_peerChannel.stop();

    m_profile = profile;
    m_cookieStore = store;
    m_baseDataDir = QDir::cleanPath(baseDataDir);
    m_windowSlot = qMax(1, windowSlot);
    m_incognitoMode = profile->isOffTheRecord();
    if (m_incognitoMode) {
        m_sharedDir = sharedIncognitoRuntimeDir(m_baseDataDir);
        m_statePath.clear();
        m_socketDir = m_sharedDir;
    } else {
        m_sharedDir = sharedCookieDir(m_baseDataDir);
        m_statePath = m_sharedDir + QStringLiteral("/cookie-state-win-%1.json").arg(m_windowSlot);
        m_socketDir = sharedCookieSocketDir(m_baseDataDir);
    }
    m_ledgerPath = m_sharedDir + QStringLiteral("/shared-cookies.json");
    m_lockPath = m_sharedDir + QStringLiteral("/shared-cookies.lock");

    m_lastGeneration = 0;
    m_lastRevision = 0;
    m_suppressDeletesUntilMs = 0;
    m_mirror.clear();
    m_pendingUpserts.clear();
    m_pendingDeletes.clear();
    m_pendingRemoteAdds.clear();
    m_pendingRemoteDeletes.clear();
    m_shuttingDown = false;

    seedAndLoadInitialState(true);
    if (m_incognitoMode) {
        static std::atomic<quint64> s_incCookieSeq{0};
        const QString tag = QStringLiteral("%1-%2")
                                .arg(QCoreApplication::applicationPid())
                                .arg(++s_incCookieSeq);
        m_peerChannel.startWithTag(
            m_socketDir,
            QStringLiteral("is"),
            tag,
            QByteArrayLiteral("PULL"));
    } else {
        m_peerChannel.start(m_socketDir, QStringLiteral("s"), m_windowSlot, QByteArrayLiteral("PULL"));
    }

    connect(m_cookieStore, &QWebEngineCookieStore::cookieAdded,
            this, &SharedCookieSync::onCookieAdded);
    connect(m_cookieStore, &QWebEngineCookieStore::cookieRemoved,
            this, &SharedCookieSync::onCookieRemoved);

    m_attached = true;
    reconcileFromSharedStore(false);
    return true;
}

void SharedCookieSync::detachProfile()
{
    m_flushTimer.stop();
    m_peerChannel.stop();
    if (m_cookieStore) {
        disconnect(m_cookieStore, nullptr, this, nullptr);
        if (m_incognitoMode) {
            m_cookieStore->deleteAllCookies();
        }
    }
    m_attached = false;
    m_incognitoMode = false;
    m_shuttingDown = false;
    m_lastGeneration = 0;
    m_lastRevision = 0;
    m_suppressDeletesUntilMs = 0;
    m_mirror.clear();
    m_pendingUpserts.clear();
    m_pendingDeletes.clear();
    m_pendingRemoteAdds.clear();
    m_pendingRemoteDeletes.clear();
    m_profile = nullptr;
    m_cookieStore = nullptr;
    m_sharedDir.clear();
    m_ledgerPath.clear();
    m_lockPath.clear();
    m_statePath.clear();
    m_socketDir.clear();
}

void SharedCookieSync::seedAndLoadInitialState(bool isStartup)
{
    QDir().mkpath(m_sharedDir);
    if (m_incognitoMode) {
        QFile::setPermissions(
            m_sharedDir,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
    {
        FileLockGuard lock(m_lockPath);

        bool sharedExisted = false;
        SharedLedger ledger;
        loadLedger(m_ledgerPath, ledger, sharedExisted);

        if (!sharedExisted) {
            const QList<SharedCookieRecord> seedCookies = m_incognitoMode
                ? QList<SharedCookieRecord>{}
                : readSeedCookiesFromChromiumDb(resolveSeedCookiesDbPath(m_baseDataDir));
            ledger.generation = 1;
            ledger.revision = seedCookies.isEmpty() ? 0 : 1;
            ledger.minRetainedRev = 0;
            ledger.cookies.clear();
            ledger.deleted.clear();
            for (SharedCookieRecord rec : seedCookies) {
                rec.revision = ledger.revision;
                ledger.cookies.insert(rec.identityKey(), rec);
            }
            saveLedger(m_ledgerPath, ledger);
        }
    }

    reconcileFromSharedStore(isStartup);
}

void SharedCookieSync::reconcileFromSharedStore(bool isStartup)
{
    if (!m_cookieStore || m_shuttingDown || m_reconciling) {
        return;
    }
    m_reconciling = true;

    FileLockGuard lock(m_lockPath);
    bool sharedExisted = false;
    SharedLedger ledger;
    if (!loadLedger(m_ledgerPath, ledger, sharedExisted)) {
        m_reconciling = false;
        return;
    }

    qint64 stateGen = m_lastGeneration;
    qint64 stateRev = m_lastRevision;
    bool stateExisted = !m_incognitoMode;
    if (isStartup && !m_incognitoMode) {
        loadLocalSlotState(m_statePath, stateGen, stateRev, stateExisted);
        m_lastGeneration = stateGen;
        m_lastRevision = stateRev;
    } else if (isStartup && m_incognitoMode) {
        stateGen = 0;
        stateRev = 0;
        stateExisted = false;
    }

    const bool needFullReset = isStartup
        ? (!m_incognitoMode
           && ((!stateExisted && m_windowSlot >= 2)
               || (stateGen != 0 && stateGen != ledger.generation)
               || (stateRev > 0 && stateRev < ledger.minRetainedRev)))
        : ((m_lastGeneration != 0 && m_lastGeneration != ledger.generation)
           || (m_lastRevision > 0 && m_lastRevision < ledger.minRetainedRev));

    if (needFullReset) {
        m_suppressDeletesUntilMs = QDateTime::currentMSecsSinceEpoch() + 1500;
        m_mirror.clear();
        m_pendingUpserts.clear();
        m_pendingDeletes.clear();
        m_pendingRemoteAdds.clear();
        m_pendingRemoteDeletes.clear();
        m_cookieStore->deleteAllCookies();

        for (auto it = ledger.cookies.constBegin(); it != ledger.cookies.constEnd(); ++it) {
            applyRemoteUpsert(it.value());
        }
    } else {
        QHash<QString, SharedCookieRecord> diskByKey;
        bool hasSlotDb = false;
        if (!m_incognitoMode && isStartup && m_profile) {
            const QString slotDb = resolveSeedCookiesDbPath(m_profile->persistentStoragePath());
            if (!slotDb.isEmpty()) {
                hasSlotDb = true;
                for (const SharedCookieRecord &diskRec : readSeedCookiesFromChromiumDb(slotDb)) {
                    diskByKey.insert(diskRec.identityKey(), diskRec);
                }
            }
        }

        if (m_lastGeneration != ledger.generation || m_lastRevision != ledger.revision || isStartup) {
            const qint64 baselineRev = (!m_incognitoMode && (stateExisted || m_windowSlot == 1))
                ? m_lastRevision
                : (isStartup ? 0 : m_lastRevision);

            for (auto it = ledger.deleted.constBegin(); it != ledger.deleted.constEnd(); ++it) {
                const QString &key = it.key();
                const TombstoneEntry &tomb = it.value();
                if (tomb.revision <= baselineRev) {
                    continue;
                }
                auto activeIt = ledger.cookies.constFind(key);
                if (activeIt != ledger.cookies.constEnd() && activeIt.value().revision > tomb.revision) {
                    continue;
                }
                applyRemoteDelete(key, tomb.toTargetRecord());
            }

            if (!m_incognitoMode && isStartup && m_windowSlot >= 2 && hasSlotDb) {
                for (auto it = diskByKey.constBegin(); it != diskByKey.constEnd(); ++it) {
                    if (!ledger.cookies.contains(it.key())) {
                        applyRemoteDelete(it.key(), it.value());
                    }
                }
            }

            const bool seedAllStartup = isStartup && (baselineRev == 0);
            for (auto it = ledger.cookies.constBegin(); it != ledger.cookies.constEnd(); ++it) {
                const SharedCookieRecord &rec = it.value();
                if (isStartup) {
                    m_mirror.insert(it.key(), rec);
                }
                const bool newer = rec.revision > baselineRev;
                const bool hydrateSession = isStartup && rec.session && (m_incognitoMode || m_windowSlot >= 2 || m_lastGeneration != ledger.generation);
                const bool missingOrMismatchOnDisk =
                    !m_incognitoMode && isStartup && m_windowSlot >= 2 && hasSlotDb
                    && (!diskByKey.contains(it.key()) || !diskByKey.value(it.key()).sameContent(rec));
                if (seedAllStartup || newer || hydrateSession || missingOrMismatchOnDisk) {
                    if (m_incognitoMode || m_windowSlot >= 2 || newer || !sharedExisted) {
                        applyRemoteUpsert(rec);
                    }
                }
            }

            if (!m_incognitoMode && isStartup && m_windowSlot == 1 && hasSlotDb) {
                for (auto it = diskByKey.constBegin(); it != diskByKey.constEnd(); ++it) {
                    if (!ledger.cookies.contains(it.key()) && !ledger.deleted.contains(it.key())) {
                        m_mirror.insert(it.key(), it.value());
                        m_pendingUpserts.insert(it.key(), it.value());
                    }
                }
                if (!m_pendingUpserts.isEmpty() && !m_flushTimer.isActive()) {
                    m_flushTimer.start(kFlushUpsertDelayMs);
                }
            }
        }
    }

    m_lastGeneration = ledger.generation;
    m_lastRevision = ledger.revision;
    saveLocalSlotState(m_lastGeneration, m_lastRevision);
    m_reconciling = false;
}

void SharedCookieSync::applyRemoteUpsert(const SharedCookieRecord &rec)
{
    if (!m_cookieStore) {
        return;
    }
    const auto prepared = prepareCookieForStore(rec);
    if (!prepared.second.isValid() || prepared.second.host().isEmpty()) {
        return;
    }
    const QString key = rec.identityKey();
    m_mirror.insert(key, rec);
    m_pendingUpserts.remove(key);
    m_pendingDeletes.remove(key);
    m_pendingRemoteAdds.insert(key, rec);
    m_cookieStore->setCookie(prepared.first, prepared.second);
}

void SharedCookieSync::applyRemoteDelete(const QString &key, const SharedCookieRecord &target)
{
    if (!m_cookieStore) {
        return;
    }
    const SharedCookieRecord effective = m_mirror.contains(key) ? m_mirror.value(key) : target;
    const auto prepared = prepareCookieForStore(effective);
    m_mirror.remove(key);
    m_pendingUpserts.remove(key);
    m_pendingDeletes.remove(key);
    m_pendingRemoteAdds.remove(key);
    if (!prepared.second.isValid() || prepared.second.host().isEmpty()) {
        return;
    }
    m_pendingRemoteDeletes[key] = m_pendingRemoteDeletes.value(key, 0) + 1;
    m_cookieStore->deleteCookie(prepared.first, prepared.second);
}

void SharedCookieSync::onCookieAdded(const QNetworkCookie &cookie)
{
    if (m_shuttingDown || m_reconciling) {
        return;
    }

    const SharedCookieRecord rec = SharedCookieRecord::fromNetworkCookie(cookie);
    if (rec.domain.isEmpty() || rec.name.isEmpty()) {
        return;
    }
    if (!rec.session && rec.expiresSecs <= QDateTime::currentSecsSinceEpoch()) {
        return;
    }

    const QString key = rec.identityKey();
    // Cookie overwrite emits cookieRemoved(old) immediately before cookieAdded(new).
    m_pendingDeletes.remove(key);

    auto remoteIt = m_pendingRemoteAdds.find(key);
    if (remoteIt != m_pendingRemoteAdds.end()) {
        if (remoteIt.value().sameContent(rec)) {
            m_pendingRemoteAdds.erase(remoteIt);
            m_mirror.insert(key, rec);
            return;
        }
        m_pendingRemoteAdds.erase(remoteIt);
    }

    auto mirrorIt = m_mirror.constFind(key);
    if (mirrorIt != m_mirror.constEnd() && mirrorIt.value().sameContent(rec)) {
        return;
    }

    m_mirror.insert(key, rec);
    m_pendingUpserts.insert(key, rec);
    if (!m_flushTimer.isActive()) {
        m_flushTimer.start(kFlushUpsertDelayMs);
    }
}

void SharedCookieSync::onCookieRemoved(const QNetworkCookie &cookie)
{
    if (m_shuttingDown || m_reconciling) {
        return;
    }

    const SharedCookieRecord rec = SharedCookieRecord::fromNetworkCookie(cookie);
    if (rec.domain.isEmpty() || rec.name.isEmpty()) {
        return;
    }

    const QString key = rec.identityKey();
    auto delIt = m_pendingRemoteDeletes.find(key);
    if (delIt != m_pendingRemoteDeletes.end()) {
        if (delIt.value() <= 1) {
            m_pendingRemoteDeletes.erase(delIt);
        } else {
            --(delIt.value());
        }
        return;
    }

    if (QDateTime::currentMSecsSinceEpoch() < m_suppressDeletesUntilMs) {
        m_mirror.remove(key);
        return;
    }

    if (m_pendingRemoteAdds.contains(key)) {
        // Ignore transient removal emitted during remote overwrite.
        return;
    }

    m_pendingUpserts.remove(key);
    m_mirror.remove(key);
    m_pendingDeletes.insert(key, rec);
    m_flushTimer.start(kFlushDeleteDelayMs);
}

void SharedCookieSync::onFlushTimeout()
{
    flushPendingNow();
}

void SharedCookieSync::flushPendingNow()
{
    if (!m_attached || (m_pendingUpserts.isEmpty() && m_pendingDeletes.isEmpty())) {
        return;
    }
    m_flushTimer.stop();

    const QHash<QString, SharedCookieRecord> upserts = m_pendingUpserts;
    const QHash<QString, SharedCookieRecord> deletes = m_pendingDeletes;
    m_pendingUpserts.clear();
    m_pendingDeletes.clear();

    FileLockGuard lock(m_lockPath);
    bool sharedExisted = false;
    SharedLedger ledger;
    loadLedger(m_ledgerPath, ledger, sharedExisted);
    if (!sharedExisted) {
        ledger.generation = qMax<qint64>(1, m_lastGeneration);
    }

    ++ledger.revision;
    const qint64 newRev = ledger.revision;

    for (auto it = deletes.constBegin(); it != deletes.constEnd(); ++it) {
        ledger.cookies.remove(it.key());
        TombstoneEntry tomb;
        tomb.domain = it.value().domain;
        tomb.name = it.value().name;
        tomb.path = it.value().path;
        tomb.secure = it.value().secure;
        tomb.revision = newRev;
        ledger.deleted.insert(it.key(), tomb);
    }

    for (auto it = upserts.constBegin(); it != upserts.constEnd(); ++it) {
        SharedCookieRecord rec = it.value();
        rec.revision = newRev;
        ledger.cookies.insert(it.key(), rec);
        ledger.deleted.remove(it.key());
    }

    saveLedger(m_ledgerPath, ledger);
    m_lastGeneration = ledger.generation;
    m_lastRevision = ledger.revision;
    saveLocalSlotState(m_lastGeneration, m_lastRevision);

    m_peerChannel.broadcast();
}

void SharedCookieSync::clearAllSharedCookies()
{
    m_flushTimer.stop();
    m_pendingUpserts.clear();
    m_pendingDeletes.clear();
    m_pendingRemoteAdds.clear();
    m_pendingRemoteDeletes.clear();
    m_mirror.clear();
    m_suppressDeletesUntilMs = QDateTime::currentMSecsSinceEpoch() + 1500;

    if (m_attached) {
        FileLockGuard lock(m_lockPath);
        bool sharedExisted = false;
        SharedLedger ledger;
        loadLedger(m_ledgerPath, ledger, sharedExisted);
        ledger.generation = qMax<qint64>(ledger.generation + 1, m_lastGeneration + 1);
        ledger.revision = 0;
        ledger.minRetainedRev = 0;
        ledger.cookies.clear();
        ledger.deleted.clear();
        saveLedger(m_ledgerPath, ledger);
        m_lastGeneration = ledger.generation;
        m_lastRevision = 0;
        saveLocalSlotState(m_lastGeneration, m_lastRevision);
        m_peerChannel.broadcast();
    }

    if (m_cookieStore) {
        m_cookieStore->deleteAllCookies();
    }
}

void SharedCookieSync::pullFromSharedStore()
{
    if (!m_attached || m_shuttingDown) {
        return;
    }
    reconcileFromSharedStore(false);
}

void SharedCookieSync::saveLocalSlotState(qint64 generation, qint64 revision) const
{
    if (m_statePath.isEmpty()) {
        return;
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("generation"), static_cast<double>(generation));
    obj.insert(QStringLiteral("revision"), static_cast<double>(revision));
    QSaveFile save(m_statePath);
    if (save.open(QIODevice::WriteOnly)) {
        save.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        save.commit();
    }
}

void SharedCookieSync::onAboutToQuit()
{
    if (m_shuttingDown) {
        return;
    }
    flushPendingNow();
    m_shuttingDown = true;
    m_flushTimer.stop();
    m_peerChannel.stop();
}

} // namespace Morph

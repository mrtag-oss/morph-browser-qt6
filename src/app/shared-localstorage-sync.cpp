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

#include "shared-localstorage-sync.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QVector>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

#include <algorithm>
#include <cstring>
#include <dlfcn.h>
#include <vector>

namespace Morph
{

namespace
{

constexpr int kLsLedgerVersion = 1;
constexpr int kMaxRetainedLsTombstones = 500;
constexpr int kMaxLsValueChars = 512 * 1024;
constexpr int kFlushDelayMs = 25;

QString decodeChromiumStorageBytes(const char *data, size_t len)
{
    if (!data || len == 0) {
        return QString();
    }
    const unsigned char type = static_cast<unsigned char>(data[0]);
    const char *payload = data + 1;
    const size_t payloadLen = len - 1;
    if (type == 0x01) {
        return QString::fromLatin1(payload, static_cast<int>(payloadLen));
    }
    if (type == 0x00) {
        const size_t units = payloadLen / 2;
        if (units == 0) {
            return QString();
        }
        QVector<char16_t> buf(static_cast<qsizetype>(units));
        std::memcpy(buf.data(), payload, units * sizeof(char16_t));
        return QString::fromUtf16(buf.constData(), static_cast<int>(units));
    }
    return QString::fromUtf8(data, static_cast<int>(len));
}

bool copyDirectorySkippingLock(const QString &srcDir, const QString &dstDir)
{
    if (!QDir().mkpath(dstDir)) {
        return false;
    }
    QDirIterator it(srcDir, QDir::Files | QDir::NoDotAndDotDot);
    while (it.hasNext()) {
        it.next();
        const QString name = it.fileName();
        if (name == QLatin1String("LOCK")) {
            continue;
        }
        const QString dstPath = dstDir + QLatin1Char('/') + name;
        QFile::remove(dstPath);
        if (!QFile::copy(it.filePath(), dstPath)) {
            return false;
        }
    }
    return true;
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

QString normalizeOriginString(const QString &raw)
{
    const QUrl url(raw.trimmed());
    return normalizedHttpOrigin(url);
}

QString serializeJsonCompact(const QJsonValue &val)
{
    if (val.isObject()) {
        return QString::fromUtf8(QJsonDocument(val.toObject()).toJson(QJsonDocument::Compact));
    }
    if (val.isArray()) {
        return QString::fromUtf8(QJsonDocument(val.toArray()).toJson(QJsonDocument::Compact));
    }
    return QStringLiteral("{}");
}

} // namespace

QString normalizedHttpOrigin(const QUrl &url)
{
    if (!url.isValid()) {
        return QString();
    }
    const QString scheme = url.scheme().trimmed().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
        return QString();
    }
    QString host = url.host().trimmed().toLower();
    if (host.isEmpty()) {
        return QString();
    }
    if (host.contains(QLatin1Char(':')) && !host.startsWith(QLatin1Char('['))) {
        host = QLatin1Char('[') + host + QLatin1Char(']');
    }
    const int port = url.port(-1);
    const bool hasCustomPort =
        port > 0
        && !((scheme == QLatin1String("http") && port == 80)
             || (scheme == QLatin1String("https") && port == 443));

    QString origin = scheme + QStringLiteral("://") + host;
    if (hasCustomPort) {
        origin += QLatin1Char(':') + QString::number(port);
    }
    return origin;
}

QHash<QString, QHash<QString, QString>> readSeedLocalStorageFromLevelDb(const QString &levelDbDir)
{
    QHash<QString, QHash<QString, QString>> results;
    if (levelDbDir.isEmpty() || !QFileInfo::exists(levelDbDir + QStringLiteral("/CURRENT"))) {
        return results;
    }

    void *lib = dlopen("libleveldb.so.1d", RTLD_LAZY | RTLD_LOCAL);
    if (!lib) {
        lib = dlopen("libleveldb.so.1", RTLD_LAZY | RTLD_LOCAL);
    }
    if (!lib) {
        return results;
    }

    using fn_opts_create = void *(*)();
    using fn_opts_destroy = void (*)(void *);
    using fn_opts_set_create = void (*)(void *, unsigned char);
    using fn_open = void *(*)(const void *, const char *, char **);
    using fn_close = void (*)(void *);
    using fn_ropts_create = void *(*)();
    using fn_ropts_destroy = void (*)(void *);
    using fn_iter_create = void *(*)(void *, const void *);
    using fn_iter_destroy = void (*)(void *);
    using fn_iter_seek_first = void (*)(void *);
    using fn_iter_next = void (*)(void *);
    using fn_iter_valid = unsigned char (*)(const void *);
    using fn_iter_key = const char *(*)(const void *, size_t *);
    using fn_iter_val = const char *(*)(const void *, size_t *);
    using fn_free = void (*)(void *);

    auto optsCreate = reinterpret_cast<fn_opts_create>(dlsym(lib, "leveldb_options_create"));
    auto optsDestroy = reinterpret_cast<fn_opts_destroy>(dlsym(lib, "leveldb_options_destroy"));
    auto optsSetCreate = reinterpret_cast<fn_opts_set_create>(dlsym(lib, "leveldb_options_set_create_if_missing"));
    auto openDb = reinterpret_cast<fn_open>(dlsym(lib, "leveldb_open"));
    auto closeDb = reinterpret_cast<fn_close>(dlsym(lib, "leveldb_close"));
    auto roptsCreate = reinterpret_cast<fn_ropts_create>(dlsym(lib, "leveldb_readoptions_create"));
    auto roptsDestroy = reinterpret_cast<fn_ropts_destroy>(dlsym(lib, "leveldb_readoptions_destroy"));
    auto iterCreate = reinterpret_cast<fn_iter_create>(dlsym(lib, "leveldb_create_iterator"));
    auto iterDestroy = reinterpret_cast<fn_iter_destroy>(dlsym(lib, "leveldb_iter_destroy"));
    auto iterSeekFirst = reinterpret_cast<fn_iter_seek_first>(dlsym(lib, "leveldb_iter_seek_to_first"));
    auto iterNext = reinterpret_cast<fn_iter_next>(dlsym(lib, "leveldb_iter_next"));
    auto iterValid = reinterpret_cast<fn_iter_valid>(dlsym(lib, "leveldb_iter_valid"));
    auto iterKey = reinterpret_cast<fn_iter_key>(dlsym(lib, "leveldb_iter_key"));
    auto iterVal = reinterpret_cast<fn_iter_val>(dlsym(lib, "leveldb_iter_value"));
    auto ldbFree = reinterpret_cast<fn_free>(dlsym(lib, "leveldb_free"));

    if (!optsCreate || !optsDestroy || !optsSetCreate || !openDb || !closeDb
        || !roptsCreate || !roptsDestroy || !iterCreate || !iterDestroy
        || !iterSeekFirst || !iterNext || !iterValid || !iterKey || !iterVal || !ldbFree) {
        return results;
    }

    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) {
        return results;
    }
    const QString snapshotDir = tmpDir.path() + QStringLiteral("/ldb");
    if (!copyDirectorySkippingLock(levelDbDir, snapshotDir)) {
        return results;
    }

    void *opts = optsCreate();
    optsSetCreate(opts, 0);
    char *err = nullptr;
    const QByteArray encodedDir = QFile::encodeName(snapshotDir);
    void *db = openDb(opts, encodedDir.constData(), &err);
    if (err) {
        ldbFree(err);
        err = nullptr;
    }
    if (db) {
        void *ropts = roptsCreate();
        void *it = iterCreate(db, ropts);
        for (iterSeekFirst(it); iterValid(it); iterNext(it)) {
            size_t klen = 0;
            size_t vlen = 0;
            const char *kp = iterKey(it, &klen);
            const char *vp = iterVal(it, &vlen);
            if (!kp || klen < 3 || kp[0] != '_' || !vp) {
                continue;
            }
            const char *sep = static_cast<const char *>(std::memchr(kp + 1, '\0', klen - 1));
            if (!sep) {
                continue;
            }
            const QByteArray originBytes(kp + 1, static_cast<int>(sep - (kp + 1)));
            if (originBytes.contains('^')) {
                // Skip third-party partitioned storage keys.
                continue;
            }
            const QString origin = normalizedHttpOrigin(QUrl(QString::fromUtf8(originBytes)));
            if (origin.isEmpty()) {
                continue;
            }
            const size_t itemKeyOffset = static_cast<size_t>((sep + 1) - kp);
            if (itemKeyOffset >= klen) {
                continue;
            }
            const QString itemKey = decodeChromiumStorageBytes(kp + itemKeyOffset, klen - itemKeyOffset);
            if (itemKey.isEmpty()) {
                continue;
            }
            const QString itemVal = decodeChromiumStorageBytes(vp, vlen);
            if (itemVal.size() > kMaxLsValueChars) {
                continue;
            }
            results[origin].insert(itemKey, itemVal);
        }
        iterDestroy(it);
        roptsDestroy(ropts);
        closeDb(db);
    }
    optsDestroy(opts);
    return results;
}

SharedLocalStorageSync::SharedLocalStorageSync(QObject *parent)
    : QObject(parent)
{
    m_flushTimer.setSingleShot(true);
    connect(&m_flushTimer, &QTimer::timeout, this, &SharedLocalStorageSync::onFlushTimeout);
    connect(&m_peerChannel, &PeerNotifyChannel::notificationReceived,
            this, &SharedLocalStorageSync::pullFromSharedStore);
    if (QCoreApplication::instance()) {
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                this, &SharedLocalStorageSync::onAboutToQuit);
    }
}

SharedLocalStorageSync::~SharedLocalStorageSync()
{
    onAboutToQuit();
}

QQuickWebEngineProfile *SharedLocalStorageSync::attachedProfile() const
{
    return m_profile.data();
}

QString SharedLocalStorageSync::tombstoneKey(const QString &origin, const QString &key)
{
    return origin + QLatin1Char('\n') + QString::fromLatin1(key.toUtf8().toBase64());
}

bool SharedLocalStorageSync::loadLedgerFromFile(const QString &path, LsLedger &out, bool &existed)
{
    existed = QFileInfo::exists(path);
    if (!existed) {
        out = LsLedger{};
        return true;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        out = LsLedger{};
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        out = LsLedger{};
        return false;
    }

    const QJsonObject root = doc.object();
    out.generation = qMax<qint64>(1, static_cast<qint64>(root.value(QStringLiteral("generation")).toDouble(1.0)));
    out.revision = qMax<qint64>(0, static_cast<qint64>(root.value(QStringLiteral("revision")).toDouble(0.0)));
    out.minRetainedRev = qMax<qint64>(0, static_cast<qint64>(root.value(QStringLiteral("minRetainedRev")).toDouble(0.0)));

    out.origins.clear();
    const QJsonObject originsObj = root.value(QStringLiteral("origins")).toObject();
    for (auto oit = originsObj.constBegin(); oit != originsObj.constEnd(); ++oit) {
        const QString origin = normalizeOriginString(oit.key());
        if (origin.isEmpty() || !oit.value().isObject()) {
            continue;
        }
        const QJsonObject entriesObj = oit.value().toObject();
        QHash<QString, LsEntry> map;
        for (auto kit = entriesObj.constBegin(); kit != entriesObj.constEnd(); ++kit) {
            if (!kit.value().isObject()) {
                continue;
            }
            const QJsonObject entryObj = kit.value().toObject();
            LsEntry entry;
            entry.value = entryObj.value(QStringLiteral("v")).toString();
            entry.revision = static_cast<qint64>(entryObj.value(QStringLiteral("rev")).toDouble(0.0));
            map.insert(kit.key(), entry);
        }
        if (!map.isEmpty()) {
            out.origins.insert(origin, map);
        }
    }

    out.deleted.clear();
    const QJsonObject delObj = root.value(QStringLiteral("deleted")).toObject();
    for (auto dit = delObj.constBegin(); dit != delObj.constEnd(); ++dit) {
        if (!dit.value().isObject()) {
            continue;
        }
        const QJsonObject obj = dit.value().toObject();
        LsTombstone tomb;
        tomb.origin = normalizeOriginString(obj.value(QStringLiteral("o")).toString());
        tomb.key = obj.value(QStringLiteral("k")).toString();
        tomb.revision = static_cast<qint64>(obj.value(QStringLiteral("rev")).toDouble(0.0));
        if (!tomb.origin.isEmpty() && !tomb.key.isEmpty()) {
            out.deleted.insert(tombstoneKey(tomb.origin, tomb.key), tomb);
        }
    }
    return true;
}

bool SharedLocalStorageSync::saveLedgerToFile(const QString &path, LsLedger &ledger)
{
    if (ledger.deleted.size() > kMaxRetainedLsTombstones) {
        std::vector<QPair<qint64, QString>> ordered;
        ordered.reserve(static_cast<size_t>(ledger.deleted.size()));
        for (auto it = ledger.deleted.constBegin(); it != ledger.deleted.constEnd(); ++it) {
            ordered.emplace_back(it.value().revision, it.key());
        }
        std::sort(ordered.begin(), ordered.end(),
                  [](const QPair<qint64, QString> &a, const QPair<qint64, QString> &b) {
                      return a.first < b.first;
                  });
        const size_t toRemove = ordered.size() - static_cast<size_t>(kMaxRetainedLsTombstones / 2);
        for (size_t i = 0; i < toRemove; ++i) {
            ledger.minRetainedRev = qMax(ledger.minRetainedRev, ordered[i].first);
            ledger.deleted.remove(ordered[i].second);
        }
    }

    QJsonObject originsObj;
    for (auto oit = ledger.origins.constBegin(); oit != ledger.origins.constEnd(); ++oit) {
        if (oit.value().isEmpty()) {
            continue;
        }
        QJsonObject mapObj;
        for (auto kit = oit.value().constBegin(); kit != oit.value().constEnd(); ++kit) {
            QJsonObject entryObj;
            entryObj.insert(QStringLiteral("v"), kit.value().value);
            entryObj.insert(QStringLiteral("rev"), static_cast<double>(kit.value().revision));
            mapObj.insert(kit.key(), entryObj);
        }
        originsObj.insert(oit.key(), mapObj);
    }

    QJsonObject deletedObj;
    for (auto dit = ledger.deleted.constBegin(); dit != ledger.deleted.constEnd(); ++dit) {
        QJsonObject obj;
        obj.insert(QStringLiteral("o"), dit.value().origin);
        obj.insert(QStringLiteral("k"), dit.value().key);
        obj.insert(QStringLiteral("rev"), static_cast<double>(dit.value().revision));
        deletedObj.insert(dit.key(), obj);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kLsLedgerVersion);
    root.insert(QStringLiteral("generation"), static_cast<double>(ledger.generation));
    root.insert(QStringLiteral("revision"), static_cast<double>(ledger.revision));
    root.insert(QStringLiteral("minRetainedRev"), static_cast<double>(ledger.minRetainedRev));
    root.insert(QStringLiteral("origins"), originsObj);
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

void SharedLocalStorageSync::saveLocalSlotState(qint64 generation, qint64 revision) const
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

bool SharedLocalStorageSync::attachProfile(QQuickWebEngineProfile *profile,
                                           const QString &baseDataDir,
                                           int windowSlot)
{
    if (!profile || baseDataDir.isEmpty()) {
        return false;
    }
    if (m_attached && m_profile == profile) {
        pullFromSharedStore();
        return true;
    }

    m_flushTimer.stop();
    m_peerChannel.stop();

    m_profile = profile;
    m_baseDataDir = QDir::cleanPath(baseDataDir);
    m_windowSlot = qMax(1, windowSlot);
    m_incognitoMode = profile->isOffTheRecord();
    m_isIncognitoFounder = false;
    m_resetClearedOrigins.clear();
    if (m_incognitoMode) {
        m_sharedDir = sharedIncognitoRuntimeDir(m_baseDataDir);
        m_statePath.clear();
        m_socketDir = m_sharedDir;
    } else {
        m_sharedDir = sharedProfilesDir(m_baseDataDir);
        m_statePath = m_sharedDir + QStringLiteral("/localstorage-state-win-%1.json").arg(m_windowSlot);
        m_socketDir = sharedRuntimeSocketDir(m_baseDataDir);
    }
    m_ledgerPath = m_sharedDir + QStringLiteral("/shared-localstorage.json");
    m_lockPath = m_sharedDir + QStringLiteral("/shared-localstorage.lock");

    m_pendingUpserts.clear();
    m_pendingDeletes.clear();
    m_shuttingDown = false;

    seedAndLoadInitialState();
    if (m_incognitoMode) {
        static std::atomic<quint64> s_incLsSeq{0};
        const QString tag = QStringLiteral("%1-%2")
                                .arg(QCoreApplication::applicationPid())
                                .arg(++s_incLsSeq);
        m_peerChannel.startWithTag(
            m_socketDir,
            QStringLiteral("ils"),
            tag,
            QByteArrayLiteral("LS_PULL"));
    } else {
        m_peerChannel.start(m_socketDir, QStringLiteral("ls"), m_windowSlot, QByteArrayLiteral("LS_PULL"));
    }
    m_attached = true;
    return true;
}

void SharedLocalStorageSync::detachProfile()
{
    const bool wasIncognito = m_incognitoMode;
    m_flushTimer.stop();
    m_peerChannel.stop();
    if (wasIncognito) {
        m_needInProcessOriginReset = true;
        Q_EMIT originChanged(QStringLiteral("*"), QStringLiteral("{}"), QStringLiteral("[]"), true);
    }
    m_attached = false;
    m_incognitoMode = false;
    m_isIncognitoFounder = false;
    m_shuttingDown = false;
    m_lastGeneration = 0;
    m_lastRevision = 0;
    m_cachedLedger = LsLedger{};
    m_pendingUpserts.clear();
    m_pendingDeletes.clear();
    m_resetClearedOrigins.clear();
    m_profile = nullptr;
    m_sharedDir.clear();
    m_ledgerPath.clear();
    m_lockPath.clear();
    m_statePath.clear();
    m_socketDir.clear();
}

void SharedLocalStorageSync::seedAndLoadInitialState()
{
    QDir().mkpath(m_sharedDir);
    if (m_incognitoMode) {
        QFile::setPermissions(
            m_sharedDir,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
    FileLockGuard lock(m_lockPath);

    bool sharedExisted = false;
    LsLedger ledger;
    loadLedgerFromFile(m_ledgerPath, ledger, sharedExisted);
    m_isIncognitoFounder = m_incognitoMode && !sharedExisted;

    if (!sharedExisted) {
        if (m_incognitoMode) {
            ledger.generation = 1;
            ledger.revision = 0;
            ledger.minRetainedRev = 0;
            ledger.origins.clear();
            ledger.deleted.clear();
        } else {
            const QString seedLevelDb = m_baseDataDir + QStringLiteral("/Local Storage/leveldb");
            const auto seeded = readSeedLocalStorageFromLevelDb(seedLevelDb);
            ledger.generation = 1;
            ledger.revision = seeded.isEmpty() ? 0 : 1;
            ledger.minRetainedRev = 0;
            ledger.origins.clear();
            ledger.deleted.clear();
            for (auto oit = seeded.constBegin(); oit != seeded.constEnd(); ++oit) {
                QHash<QString, LsEntry> entries;
                for (auto kit = oit.value().constBegin(); kit != oit.value().constEnd(); ++kit) {
                    entries.insert(kit.key(), LsEntry{kit.value(), ledger.revision});
                }
                if (!entries.isEmpty()) {
                    ledger.origins.insert(oit.key(), entries);
                }
            }
        }
        saveLedgerToFile(m_ledgerPath, ledger);
    }

    qint64 stateGen = 0;
    qint64 stateRev = 0;
    bool stateExisted = false;
    if (!m_incognitoMode) {
        loadLocalSlotState(m_statePath, stateGen, stateRev, stateExisted);
    }

    // If generation bumped (e.g., Clear Cache) while this slot was offline, purge
    // this slot's Chromium Local Storage folder cleanly before WebEngine opens it.
    if (!m_incognitoMode && m_profile && stateExisted && stateGen != 0 && stateGen != ledger.generation) {
        const QString slotLsDir =
            m_profile->persistentStoragePath() + QStringLiteral("/Local Storage");
        if (QFileInfo::exists(slotLsDir)) {
            QDir(slotLsDir).removeRecursively();
        }
    }

    m_lastGeneration = ledger.generation;
    m_lastRevision = ledger.revision;
    m_cachedLedger = std::move(ledger);
    saveLocalSlotState(m_lastGeneration, m_lastRevision);
}

void SharedLocalStorageSync::ensureLedgerLoaded()
{
    if (!m_attached) {
        return;
    }
    FileLockGuard lock(m_lockPath);
    bool existed = false;
    LsLedger latest;
    if (loadLedgerFromFile(m_ledgerPath, latest, existed)) {
        m_lastGeneration = latest.generation;
        m_lastRevision = latest.revision;
        m_cachedLedger = std::move(latest);
        saveLocalSlotState(m_lastGeneration, m_lastRevision);
    }
}

void SharedLocalStorageSync::pullFromSharedStore()
{
    if (!m_attached || m_shuttingDown) {
        return;
    }

    LsLedger latest;
    {
        FileLockGuard lock(m_lockPath);
        bool existed = false;
        if (!loadLedgerFromFile(m_ledgerPath, latest, existed)) {
            return;
        }
    }

    const bool fullClear =
        (m_lastGeneration != 0 && m_lastGeneration != latest.generation)
        || (m_lastRevision > 0 && m_lastRevision < latest.minRetainedRev);

    if (!fullClear && m_lastGeneration == latest.generation && m_lastRevision == latest.revision) {
        return;
    }

    const qint64 oldRev = m_lastRevision;
    m_lastGeneration = latest.generation;
    m_lastRevision = latest.revision;
    saveLocalSlotState(m_lastGeneration, m_lastRevision);

    if (fullClear) {
        m_cachedLedger = std::move(latest);
        if (m_cachedLedger.origins.isEmpty()) {
            Q_EMIT originChanged(QStringLiteral("*"), QStringLiteral("{}"), QStringLiteral("[]"), true);
        } else {
            for (auto oit = m_cachedLedger.origins.constBegin(); oit != m_cachedLedger.origins.constEnd(); ++oit) {
                QJsonObject upserts;
                for (auto kit = oit.value().constBegin(); kit != oit.value().constEnd(); ++kit) {
                    upserts.insert(kit.key(), kit.value().value);
                }
                Q_EMIT originChanged(oit.key(), serializeJsonCompact(upserts), QStringLiteral("[]"), true);
            }
            Q_EMIT originChanged(QStringLiteral("*"), QStringLiteral("{}"), QStringLiteral("[]"), true);
        }
        return;
    }

    QHash<QString, QJsonObject> upsertsByOrigin;
    QHash<QString, QJsonArray> deletesByOrigin;

    for (auto oit = latest.origins.constBegin(); oit != latest.origins.constEnd(); ++oit) {
        for (auto kit = oit.value().constBegin(); kit != oit.value().constEnd(); ++kit) {
            if (kit.value().revision > oldRev) {
                upsertsByOrigin[oit.key()].insert(kit.key(), kit.value().value);
            }
        }
    }
    for (auto dit = latest.deleted.constBegin(); dit != latest.deleted.constEnd(); ++dit) {
        if (dit.value().revision > oldRev) {
            const auto oit = latest.origins.constFind(dit.value().origin);
            const bool readded = (oit != latest.origins.constEnd())
                && oit.value().contains(dit.value().key)
                && oit.value().value(dit.value().key).revision > dit.value().revision;
            if (!readded) {
                deletesByOrigin[dit.value().origin].append(dit.value().key);
            }
        }
    }

    m_cachedLedger = std::move(latest);

    QSet<QString> touchedOrigins;
    for (auto it = upsertsByOrigin.constBegin(); it != upsertsByOrigin.constEnd(); ++it) {
        touchedOrigins.insert(it.key());
    }
    for (auto it = deletesByOrigin.constBegin(); it != deletesByOrigin.constEnd(); ++it) {
        touchedOrigins.insert(it.key());
    }
    for (const QString &origin : touchedOrigins) {
        Q_EMIT originChanged(
            origin,
            serializeJsonCompact(upsertsByOrigin.value(origin)),
            serializeJsonCompact(deletesByOrigin.value(origin)),
            false);
    }
}

QString SharedLocalStorageSync::buildPreloadScriptForUrl(const QUrl &url)
{
    if (!m_attached) {
        return QString();
    }
    const QString origin = normalizedHttpOrigin(url);
    if (origin.isEmpty()) {
        return QString();
    }
    ensureLedgerLoaded();

    QJsonObject itemsObj;
    const auto originMap = m_cachedLedger.origins.value(origin);
    for (auto it = originMap.constBegin(); it != originMap.constEnd(); ++it) {
        itemsObj.insert(it.key(), it.value().value);
    }

    QJsonArray deletedArr;
    for (auto dit = m_cachedLedger.deleted.constBegin(); dit != m_cachedLedger.deleted.constEnd(); ++dit) {
        if (dit.value().origin == origin && !itemsObj.contains(dit.value().key)) {
            deletedArr.append(dit.value().key);
        }
    }

    const QByteArray originJson = QJsonDocument(QJsonArray{origin}).toJson(QJsonDocument::Compact);
    const QString originLiteral = QString::fromUtf8(originJson.mid(1, originJson.size() - 2));
    const QString itemsJson = serializeJsonCompact(itemsObj);
    const QString deletedJson = serializeJsonCompact(deletedArr);

    const bool forceClearFirst = m_incognitoMode
        && m_needInProcessOriginReset
        && !m_resetClearedOrigins.contains(origin);
    if (forceClearFirst) {
        m_resetClearedOrigins.insert(origin);
    }

    return QStringLiteral(
        "(function(){\n"
        "try{\n"
        "  var targetOrigin=%1;\n"
        "  if(location.origin!==targetOrigin)return;\n"
        "  if(window.__morphLsPreloadedOrigin===targetOrigin)return;\n"
        "  window.__morphLsPreloadedOrigin=targetOrigin;\n"
        "  var gen=%2;\n"
        "  var items=%3;\n"
        "  var deleted=%4;\n"
        "  var forceClearFirst=%5;\n"
        "  if(forceClearFirst){localStorage.clear();}\n"
        "  try{\n"
        "    var pg=parseInt(sessionStorage.getItem('__morphLsAppliedGen')||'0',10);\n"
        "    if(pg>0&&pg!==gen)localStorage.clear();\n"
        "    sessionStorage.setItem('__morphLsAppliedGen',String(gen));\n"
        "  }catch(e){}\n"
        "  for(var i=0;i<deleted.length;++i){\n"
        "    if(!Object.prototype.hasOwnProperty.call(items,deleted[i])){\n"
        "      localStorage.removeItem(deleted[i]);\n"
        "    }\n"
        "  }\n"
        "  var keys=Object.keys(items);\n"
        "  for(var j=0;j<keys.length;++j){\n"
        "    var k=keys[j];\n"
        "    if(localStorage.getItem(k)!==items[k]){\n"
        "      localStorage.setItem(k,items[k]);\n"
        "    }\n"
        "  }\n"
        "  var snap={};\n"
        "  for(var r=0;r<localStorage.length;++r){\n"
        "    var lk=localStorage.key(r);\n"
        "    if(lk!==null)snap[lk]=localStorage.getItem(lk);\n"
        "  }\n"
        "  window.__morphLsSnapshot=snap;\n"
        "  window.__morphLsGeneration=gen;\n"
        "}catch(e){}\n"
        "})();")
        .arg(originLiteral,
             QString::number(m_cachedLedger.generation),
             itemsJson,
             deletedJson,
             forceClearFirst ? QStringLiteral("true") : QStringLiteral("false"));
}

QString SharedLocalStorageSync::syncOriginSnapshot(const QString &origin,
                                                     const QString &snapshotJson,
                                                     bool wasPreloaded)
{
    if (!m_attached || m_shuttingDown) {
        return QStringLiteral("{}");
    }
    const QString normOrigin = normalizeOriginString(origin);
    if (normOrigin.isEmpty()) {
        return QStringLiteral("{}");
    }

    const QJsonDocument snapDoc = QJsonDocument::fromJson(snapshotJson.toUtf8());
    const QJsonObject snapObj = snapDoc.isObject() ? snapDoc.object() : QJsonObject{};

    QJsonObject remoteItems;
    QJsonArray remoteDeletes;
    bool didSeedNewKeys = false;
    qint64 genOut = 1;

    {
        FileLockGuard lock(m_lockPath);
        bool existed = false;
        LsLedger ledger;
        loadLedgerFromFile(m_ledgerPath, ledger, existed);

        const auto sharedMap = ledger.origins.value(normOrigin);
        QHash<QString, LsEntry> newSharedEntries;

        // Apply anything from shared ledger to page if not matching
        for (auto it = sharedMap.constBegin(); it != sharedMap.constEnd(); ++it) {
            if (!snapObj.contains(it.key()) || snapObj.value(it.key()).toString() != it.value().value) {
                remoteItems.insert(it.key(), it.value().value);
            }
        }

        // Remove keys that are explicitly deleted in shared ledger
        for (auto dit = ledger.deleted.constBegin(); dit != ledger.deleted.constEnd(); ++dit) {
            if (dit.value().origin == normOrigin && snapObj.contains(dit.value().key)) {
                if (!sharedMap.contains(dit.value().key)) {
                    remoteDeletes.append(dit.value().key);
                }
            }
        }

        // Seed any un-tracked local keys (e.g., if LevelDB pre-seed wasn't available or page
        // wrote before channel handshake completed). Exclude keys slated for remote delete.
        QSet<QString> deleteSet;
        for (const QJsonValue &dv : remoteDeletes) {
            deleteSet.insert(dv.toString());
        }
        for (auto it = snapObj.constBegin(); it != snapObj.constEnd(); ++it) {
            const QString key = it.key();
            if (deleteSet.contains(key)) {
                continue;
            }
            const QString val = it.value().toString();
            if (val.size() > kMaxLsValueChars) {
                continue;
            }
            if (!sharedMap.contains(key)) {
                const bool staleInProcessReset =
                    m_incognitoMode && m_needInProcessOriginReset && !m_resetClearedOrigins.contains(normOrigin);
                if (!staleInProcessReset
                    && ((!m_incognitoMode && m_windowSlot == 1) || m_isIncognitoFounder || wasPreloaded)) {
                    newSharedEntries.insert(key, LsEntry{val, ledger.revision + 1});
                } else {
                    // On first un-preloaded hit on secondary slot (or after an in-process incognito reset),
                    // avoid importing stale artifacts over authoritative shared state.
                    remoteDeletes.append(key);
                }
            }
        }
        if (m_incognitoMode && m_needInProcessOriginReset) {
            m_resetClearedOrigins.insert(normOrigin);
        }

        if (!newSharedEntries.isEmpty()) {
            ++ledger.revision;
            for (auto it = newSharedEntries.constBegin(); it != newSharedEntries.constEnd(); ++it) {
                LsEntry entry = it.value();
                entry.revision = ledger.revision;
                ledger.origins[normOrigin].insert(it.key(), entry);
                ledger.deleted.remove(tombstoneKey(normOrigin, it.key()));
            }
            saveLedgerToFile(m_ledgerPath, ledger);
            didSeedNewKeys = true;
        }

        genOut = ledger.generation;
        m_lastGeneration = ledger.generation;
        m_lastRevision = ledger.revision;
        m_cachedLedger = std::move(ledger);
    }

    if (didSeedNewKeys) {
        m_peerChannel.broadcast();
    }

    QJsonObject response;
    response.insert(QStringLiteral("gen"), static_cast<double>(genOut));
    response.insert(QStringLiteral("items"), remoteItems);
    response.insert(QStringLiteral("deleted"), remoteDeletes);
    return serializeJsonCompact(response);
}

void SharedLocalStorageSync::commitOriginDelta(const QString &origin,
                                               const QString &upsertsJson,
                                               const QString &deletedKeysJson)
{
    if (!m_attached || m_shuttingDown) {
        return;
    }
    const QString normOrigin = normalizeOriginString(origin);
    if (normOrigin.isEmpty()) {
        return;
    }

    const QJsonDocument upDoc = QJsonDocument::fromJson(upsertsJson.toUtf8());
    const QJsonObject upObj = upDoc.isObject() ? upDoc.object() : QJsonObject{};
    for (auto it = upObj.constBegin(); it != upObj.constEnd(); ++it) {
        const QString val = it.value().toString();
        if (val.size() > kMaxLsValueChars) {
            continue;
        }
        m_pendingDeletes[normOrigin].remove(it.key());
        m_pendingUpserts[normOrigin].insert(it.key(), val);
    }

    const QJsonDocument delDoc = QJsonDocument::fromJson(deletedKeysJson.toUtf8());
    const QJsonArray delArr = delDoc.isArray() ? delDoc.array() : QJsonArray{};
    for (const QJsonValue &val : delArr) {
        const QString key = val.toString();
        if (key.isEmpty()) {
            continue;
        }
        m_pendingUpserts[normOrigin].remove(key);
        m_pendingDeletes[normOrigin].insert(key, true);
    }

    if ((!m_pendingUpserts.isEmpty() || !m_pendingDeletes.isEmpty()) && !m_flushTimer.isActive()) {
        m_flushTimer.start(kFlushDelayMs);
    }
}

void SharedLocalStorageSync::onFlushTimeout()
{
    flushPendingNow();
}

void SharedLocalStorageSync::flushPendingNow()
{
    if (!m_attached || (m_pendingUpserts.isEmpty() && m_pendingDeletes.isEmpty())) {
        return;
    }
    m_flushTimer.stop();

    const auto upserts = m_pendingUpserts;
    const auto deletes = m_pendingDeletes;
    m_pendingUpserts.clear();
    m_pendingDeletes.clear();

    {
        FileLockGuard lock(m_lockPath);
        bool existed = false;
        LsLedger ledger;
        loadLedgerFromFile(m_ledgerPath, ledger, existed);

        ++ledger.revision;
        const qint64 newRev = ledger.revision;

        for (auto oit = deletes.constBegin(); oit != deletes.constEnd(); ++oit) {
            const QString &origin = oit.key();
            for (auto kit = oit.value().constBegin(); kit != oit.value().constEnd(); ++kit) {
                ledger.origins[origin].remove(kit.key());
                if (ledger.origins.value(origin).isEmpty()) {
                    ledger.origins.remove(origin);
                }
                LsTombstone tomb{origin, kit.key(), newRev};
                ledger.deleted.insert(tombstoneKey(origin, kit.key()), tomb);
            }
        }

        for (auto oit = upserts.constBegin(); oit != upserts.constEnd(); ++oit) {
            const QString &origin = oit.key();
            for (auto kit = oit.value().constBegin(); kit != oit.value().constEnd(); ++kit) {
                ledger.origins[origin].insert(kit.key(), LsEntry{kit.value(), newRev});
                ledger.deleted.remove(tombstoneKey(origin, kit.key()));
            }
        }

        saveLedgerToFile(m_ledgerPath, ledger);
        m_lastGeneration = ledger.generation;
        m_lastRevision = ledger.revision;
        saveLocalSlotState(m_lastGeneration, m_lastRevision);
        m_cachedLedger = std::move(ledger);
    }

    m_peerChannel.broadcast();
}

void SharedLocalStorageSync::clearAllSharedLocalStorage()
{
    m_flushTimer.stop();
    m_pendingUpserts.clear();
    m_pendingDeletes.clear();

    if (m_attached) {
        {
            FileLockGuard lock(m_lockPath);
            bool existed = false;
            LsLedger ledger;
            loadLedgerFromFile(m_ledgerPath, ledger, existed);
            ledger.generation = qMax<qint64>(ledger.generation + 1, m_lastGeneration + 1);
            ledger.revision = 0;
            ledger.minRetainedRev = 0;
            ledger.origins.clear();
            ledger.deleted.clear();
            saveLedgerToFile(m_ledgerPath, ledger);
            m_lastGeneration = ledger.generation;
            m_lastRevision = 0;
            saveLocalSlotState(m_lastGeneration, m_lastRevision);
            m_cachedLedger = std::move(ledger);
        }
        m_peerChannel.broadcast();
    }

    Q_EMIT originChanged(QStringLiteral("*"), QStringLiteral("{}"), QStringLiteral("[]"), true);
}

QString SharedLocalStorageSync::mainWorldHookScriptSource()
{
    return QStringLiteral(
        "(function(){\n"
        "if(window.__morphLsHookInstalled)return;\n"
        "window.__morphLsHookInstalled=true;\n"
        "try{\n"
        "  if(!window.Storage||!Storage.prototype)return;\n"
        "  var emitMut=function(){\n"
        "    try{window.dispatchEvent(new Event('__morphLsMut'));}catch(e){}\n"
        "  };\n"
        "  var emitSsMut=function(){\n"
        "    try{window.dispatchEvent(new Event('__morphSsMut'));}catch(e){}\n"
        "  };\n"
        "  var origSet=Storage.prototype.setItem;\n"
        "  var origRemove=Storage.prototype.removeItem;\n"
        "  var origClear=Storage.prototype.clear;\n"
        "  Storage.prototype.setItem=function(){\n"
        "    var res=origSet.apply(this,arguments);\n"
        "    try{if(this===window.localStorage)emitMut();else if(this===window.sessionStorage)emitSsMut();}catch(e){}\n"
        "    return res;\n"
        "  };\n"
        "  Storage.prototype.removeItem=function(){\n"
        "    var res=origRemove.apply(this,arguments);\n"
        "    try{if(this===window.localStorage)emitMut();else if(this===window.sessionStorage)emitSsMut();}catch(e){}\n"
        "    return res;\n"
        "  };\n"
        "  Storage.prototype.clear=function(){\n"
        "    var res=origClear.apply(this,arguments);\n"
        "    try{if(this===window.localStorage)emitMut();else if(this===window.sessionStorage)emitSsMut();}catch(e){}\n"
        "    return res;\n"
        "  };\n"
        "}catch(e){}\n"
        "})();");
}

QString SharedLocalStorageSync::appWorldBridgeScriptSource()
{
    return QStringLiteral(
        "(function(){\n"
        "if(window.__morphLsBridgeInstalled)return;\n"
        "window.__morphLsBridgeInstalled=true;\n"
        "var isHttp=(location.protocol==='http:'||location.protocol==='https:');\n"
        "if(!isHttp)return;\n"
        "var readSnap=function(){\n"
        "  var s={};\n"
        "  try{\n"
        "    for(var i=0;i<localStorage.length;++i){\n"
        "      var k=localStorage.key(i);\n"
        "      if(k!==null)s[k]=localStorage.getItem(k);\n"
        "    }\n"
        "  }catch(e){}\n"
        "  return s;\n"
        "};\n"
        "if(!window.__morphLsSnapshot)window.__morphLsSnapshot=readSnap();\n"
        "var nextId=1,cbs={},ready=false,dirtyBeforeReady=false,queue=[],timer=null;\n"
        "var sendRaw=function(msg){\n"
        "  if(typeof qt==='undefined'||!qt.webChannelTransport)return;\n"
        "  qt.webChannelTransport.send(JSON.stringify(msg));\n"
        "};\n"
        "var invoke=function(method,args,cb){\n"
        "  if(!ready){queue.push([method,args,cb]);return;}\n"
        "  var id=nextId++;\n"
        "  if(cb)cbs[id]=cb;\n"
        "  sendRaw({type:6,id:id,object:'morphLs',method:method,args:args});\n"
        "};\n"
        "var emitStorageEvt=function(k,ov,nv){\n"
        "  try{window.dispatchEvent(new StorageEvent('storage',{key:k,oldValue:ov,newValue:nv,url:location.href}));}catch(e){}\n"
        "};\n"
        "var applyRemote=function(items,deleted,fullClear,gen){\n"
        "  try{\n"
        "    var snap=window.__morphLsSnapshot||readSnap();\n"
        "    if(fullClear){\n"
        "      localStorage.clear();\n"
        "      snap={};\n"
        "      emitStorageEvt(null,null,null);\n"
        "    }else if(Array.isArray(deleted)){\n"
        "      for(var i=0;i<deleted.length;++i){\n"
        "        var dk=deleted[i],dov=localStorage.getItem(dk);\n"
        "        localStorage.removeItem(dk);\n"
        "        delete snap[dk];\n"
        "        if(dov!==null)emitStorageEvt(dk,dov,null);\n"
        "      }\n"
        "    }\n"
        "    if(items&&typeof items==='object'){\n"
        "      var keys=Object.keys(items);\n"
        "      for(var j=0;j<keys.length;++j){\n"
        "        var k=keys[j],v=items[k],ov=localStorage.getItem(k);\n"
        "        if(ov!==v){localStorage.setItem(k,v);emitStorageEvt(k,ov,v);}\n"
        "        snap[k]=v;\n"
        "      }\n"
        "    }\n"
        "    window.__morphLsSnapshot=snap;\n"
        "    if(gen){try{sessionStorage.setItem('__morphLsAppliedGen',String(gen));}catch(e){}}\n"
        "  }catch(e){}\n"
        "};\n"
        "window.__morphLsApplyRemote=function(itemsJson,deletedJson,fullClear){\n"
        "  try{\n"
        "    applyRemote(JSON.parse(itemsJson||'{}'),JSON.parse(deletedJson||'[]'),!!fullClear,0);\n"
        "  }catch(e){}\n"
        "};\n"
        "var flushDiff=function(){\n"
        "  if(timer){clearTimeout(timer);timer=null;}\n"
        "  var cur=readSnap();\n"
        "  var prev=window.__morphLsSnapshot||{};\n"
        "  var upserts={},deletes=[],changed=false;\n"
        "  var curKeys=Object.keys(cur);\n"
        "  for(var i=0;i<curKeys.length;++i){\n"
        "    var k=curKeys[i];\n"
        "    if(!Object.prototype.hasOwnProperty.call(prev,k)||prev[k]!==cur[k]){\n"
        "      upserts[k]=cur[k];changed=true;\n"
        "    }\n"
        "  }\n"
        "  var prevKeys=Object.keys(prev);\n"
        "  for(var j=0;j<prevKeys.length;++j){\n"
        "    var pk=prevKeys[j];\n"
        "    if(!Object.prototype.hasOwnProperty.call(cur,pk)){\n"
        "      deletes.push(pk);changed=true;\n"
        "    }\n"
        "  }\n"
        "  if(!changed)return;\n"
        "  window.__morphLsSnapshot=cur;\n"
        "  invoke('commitOriginDelta',[location.origin,JSON.stringify(upserts),JSON.stringify(deletes)]);\n"
        "};\n"
        "var readSsSnap=function(){\n"
        "  var s={};\n"
        "  try{\n"
        "    for(var i=0;i<sessionStorage.length;++i){\n"
        "      var k=sessionStorage.key(i);\n"
        "      if(k!==null&&k!=='__morphLsAppliedGen')s[k]=sessionStorage.getItem(k);\n"
        "    }\n"
        "  }catch(e){}\n"
        "  return s;\n"
        "};\n"
        "var lastSsJson='';\n"
        "var ssTimer=null;\n"
        "var flushSs=function(){\n"
        "  if(ssTimer){clearTimeout(ssTimer);ssTimer=null;}\n"
        "  var json=JSON.stringify(readSsSnap());\n"
        "  if(json===lastSsJson&&!window.__morphSsRestoredApplied)return;\n"
        "  lastSsJson=json;\n"
        "  var wasApplied=!!window.__morphSsRestoredApplied;\n"
        "  window.__morphSsRestoredApplied=false;\n"
        "  invoke('syncSessionStorageSnapshot',[location.origin,json,wasApplied]);\n"
        "};\n"
        "var scheduleSs=function(){\n"
        "  if(ssTimer)clearTimeout(ssTimer);\n"
        "  ssTimer=setTimeout(flushSs,0);\n"
        "};\n"
        "var scheduleDiff=function(){\n"
        "  if(!ready)dirtyBeforeReady=true;\n"
        "  if(timer)clearTimeout(timer);\n"
        "  timer=setTimeout(flushDiff,0);\n"
        "};\n"
        "var initTransport=function(){\n"
        "  if(typeof qt==='undefined'||!qt.webChannelTransport)return false;\n"
        "  var prevOnMsg=qt.webChannelTransport.onmessage;\n"
        "  qt.webChannelTransport.onmessage=function(ev){\n"
        "    if(prevOnMsg){try{prevOnMsg(ev);}catch(e){}}\n"
        "    try{\n"
        "      var msg=JSON.parse(ev.data);\n"
        "      if(msg.type===10&&msg.hasOwnProperty('id')&&cbs[msg.id]){\n"
        "        var cb=cbs[msg.id];delete cbs[msg.id];cb(msg.data);\n"
        "      }\n"
        "    }catch(e){}\n"
        "  };\n"
        "  var id=nextId++;\n"
        "  cbs[id]=function(){\n"
        "    sendRaw({type:4});\n"
        "    ready=true;\n"
        "    if(dirtyBeforeReady&&window.__morphLsPreloadedOrigin===location.origin){\n"
        "      flushDiff();\n"
        "    }\n"
        "    while(queue.length){var q=queue.shift();invoke(q[0],q[1],q[2]);}\n"
        "    var cur=readSnap();\n"
        "    invoke('syncOriginSnapshot',[location.origin,JSON.stringify(cur),window.__morphLsPreloadedOrigin===location.origin],function(respStr){\n"
        "      try{\n"
        "        var r=JSON.parse(respStr||'{}');\n"
        "        if(r&&(r.items||r.deleted))applyRemote(r.items,r.deleted,false,r.gen||0);\n"
        "        window.__morphLsPreloadedOrigin=location.origin;\n"
        "      }catch(e){}\n"
        "    });\n"
        "    flushSs();\n"
        "  };\n"
        "  sendRaw({type:3,id:id});\n"
        "  return true;\n"
        "};\n"
        "window.addEventListener('__morphLsMut',scheduleDiff);\n"
        "window.addEventListener('__morphSsMut',scheduleSs);\n"
        "window.addEventListener('DOMContentLoaded',function(){flushDiff();flushSs();});\n"
        "window.addEventListener('pagehide',function(){flushDiff();flushSs();});\n"
        "window.addEventListener('beforeunload',function(){flushDiff();flushSs();});\n"
        "document.addEventListener('visibilitychange',function(){if(document.hidden){flushDiff();flushSs();}});\n"
        "setInterval(function(){flushDiff();flushSs();},1200);\n"
        "if(!initTransport()){\n"
        "  var tries=0,t=setInterval(function(){if(initTransport()||++tries>40)clearInterval(t);},25);\n"
        "}\n"
        "})();");
}

void SharedLocalStorageSync::onAboutToQuit()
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

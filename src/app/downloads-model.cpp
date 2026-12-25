/*
 * Copyright 2015-2016 Canonical Ltd.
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

#include "downloads-model.h"
#include "sqlite-sync-utils.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QMimeDatabase>
#include <QtCore/QMimeType>
#include <QtCore/QRandomGenerator>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimeZone>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include <cerrno>
#include <memory>
#include <utility>
#ifdef Q_OS_UNIX
#include <signal.h>
#endif

namespace {

bool isProcessAlive(qint64 pid)
{
    if (pid <= 0) {
        return false;
    }
#ifdef Q_OS_LINUX
    QFile statFile(QStringLiteral("/proc/%1/stat").arg(pid));
    if (statFile.open(QIODevice::ReadOnly)) {
        const QByteArray data = statFile.readAll();
        const int rparen = data.lastIndexOf(')');
        if (rparen >= 0) {
            int pos = rparen + 1;
            while (pos < data.size() && data.at(pos) == ' ') {
                ++pos;
            }
            if (pos < data.size()) {
                const char state = data.at(pos);
                return state != 'Z' && state != 'X';
            }
        }
    }
#endif
#ifdef Q_OS_UNIX
    return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#else
    return true;
#endif
}

} // namespace

/*!
    \class DownloadsModel
    \brief List model that stores information about downloaded files.

    DownloadsModel is a list model that stores information about files that
    have been downloaded by the browser and stored permanently
    (e.g. in ~/Downloads), as opposed to those that were sent directly to
    another application after download. For each download the original URL, the
    path to the downloaded file, the file mimetype and the download time are
    stored. The model is sorted chronologically to display the most recent
    download first.

    The information is persistently stored on disk in a SQLite database and
    synchronized live across concurrent browser window processes via flock +
    Unix-socket peer notifications. Removing a download from the model also
    deletes it from the disk.
*/
DownloadsModel::DownloadsModel(QObject* parent)
    : QAbstractListModel(parent)
    , m_canFetchMore(false)
{
    const quint32 token = QRandomGenerator::global()->generate();
    m_normalBacking.connectionName = QStringLiteral("morph-browser-downloads-%1").arg(token);
    m_normalBacking.isIncognito = false;
    m_normalBacking.db = QSqlDatabase::addDatabase(QLatin1String("QSQLITE"), m_normalBacking.connectionName);
    connect(&m_normalBacking.peerChannel, &Morph::PeerNotifyChannel::notificationReceived,
            this, &DownloadsModel::syncFromDatabase);

    m_incognitoBacking.connectionName = QStringLiteral("morph-browser-downloads-incognito-%1").arg(token);
    m_incognitoBacking.isIncognito = true;
    m_incognitoBacking.db = QSqlDatabase::addDatabase(QLatin1String("QSQLITE"), m_incognitoBacking.connectionName);
    connect(&m_incognitoBacking.peerChannel, &Morph::PeerNotifyChannel::notificationReceived,
            this, &DownloadsModel::syncIncognitoFromDatabase);
}

DownloadsModel::~DownloadsModel()
{
    auto teardown = [](BackingDb& backing) {
        backing.peerChannel.stop();
        backing.db.close();
        backing.db = QSqlDatabase();
        QSqlDatabase::removeDatabase(backing.connectionName);
    };
    teardown(m_normalBacking);
    teardown(m_incognitoBacking);
}

DownloadsModel::BackingDb* DownloadsModel::backingForEntry(bool incognito)
{
    if (!incognito) {
        return &m_normalBacking;
    }
    return m_incognitoBacking.isFileBacked() ? &m_incognitoBacking : nullptr;
}

void DownloadsModel::scheduleDeferredSyncIfNeeded(BackingDb& backing, bool remoteChanged)
{
    if (remoteChanged) {
        backing.forceSync = true;
        if (backing.isIncognito) {
            QMetaObject::invokeMethod(this, &DownloadsModel::syncIncognitoFromDatabase, Qt::QueuedConnection);
        } else {
            QMetaObject::invokeMethod(this, &DownloadsModel::syncFromDatabase, Qt::QueuedConnection);
        }
    }
}

template <typename WriteFn>
void DownloadsModel::commitDatabaseMutation(BackingDb& backing, WriteFn&& fn)
{
    if (!backing.db.isOpen()) {
        return;
    }

    bool didWrite = false;
    bool remoteChanged = false;
    {
        std::unique_ptr<Morph::FileLockGuard> lock;
        if (backing.isFileBacked()) {
            lock = std::make_unique<Morph::FileLockGuard>(backing.lockPath);
            const qint64 diskVer = Morph::readSqliteUserVersion(backing.db);
            remoteChanged = (backing.knownVersion >= 0 && diskVer != backing.knownVersion);
        }

        backing.db.transaction();
        didWrite = fn(backing.db);
        if (didWrite && backing.isFileBacked()) {
            backing.knownVersion = Morph::bumpSqliteUserVersion(backing.db);
        }
        backing.db.commit();
    }
    if (didWrite && backing.isFileBacked()) {
        backing.peerChannel.broadcast();
        scheduleDeferredSyncIfNeeded(backing, remoteChanged);
    }
}

void DownloadsModel::resetDatabase(const QString& databaseName)
{
    m_normalBacking.peerChannel.stop();
    m_normalBacking.lockPath.clear();
    m_normalBacking.knownVersion = -1;
    m_normalBacking.forceSync = false;
    m_normalBacking.path = databaseName;

    // Start listening before reading initial state so no concurrent write is missed.
    Morph::startDatabasePeerChannel(
        m_normalBacking.peerChannel, databaseName, QStringLiteral("dl-"), &m_normalBacking.lockPath);

    beginResetModel();
    QList<DownloadEntry> currentIncognito;
    for (const DownloadEntry& entry : std::as_const(m_orderedEntries)) {
        if (entry.incognito) {
            currentIncognito.append(entry);
        }
    }
    m_orderedEntries.clear();
    m_normalBacking.db.close();
    m_normalBacking.db.setDatabaseName(databaseName);
    m_normalBacking.db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    m_normalBacking.db.open();
    QList<DownloadEntry> normalSnapshot;
    {
        std::unique_ptr<Morph::FileLockGuard> lock;
        if (m_normalBacking.isFileBacked()) {
            lock = std::make_unique<Morph::FileLockGuard>(m_normalBacking.lockPath);
        }
        createOrAlterDatabaseSchema(m_normalBacking.db);
        readDatabaseSnapshot(m_normalBacking.db, false, normalSnapshot);
        if (m_normalBacking.isFileBacked()) {
            m_normalBacking.knownVersion = Morph::readSqliteUserVersion(m_normalBacking.db);
        }
    }
    m_orderedEntries = mergeDownloadLists(currentIncognito, normalSnapshot);
    m_canFetchMore = false;
    endResetModel();
    Q_EMIT rowCountChanged();
}

void DownloadsModel::createOrAlterDatabaseSchema(QSqlDatabase& db) const
{
    QSqlQuery createQuery(db);
    QString query = QLatin1String("CREATE TABLE IF NOT EXISTS downloads "
                                  "(downloadId VARCHAR, url VARCHAR, path VARCHAR, "
                                  "mimetype VARCHAR, complete BOOL, paused BOOL, "
                                  "error VARCHAR, created DATETIME DEFAULT "
                                  "CURRENT_TIMESTAMP, ownerPid INTEGER DEFAULT 0);");
    createQuery.prepare(query);
    createQuery.exec();

    bool hasOwnerPid = false;
    {
        QSqlQuery pragmaQuery(db);
        if (pragmaQuery.exec(QStringLiteral("PRAGMA table_info(downloads);"))) {
            while (pragmaQuery.next()) {
                if (pragmaQuery.value(1).toString() == QLatin1String("ownerPid")) {
                    hasOwnerPid = true;
                    break;
                }
            }
        }
    }
    if (!hasOwnerPid) {
        QSqlQuery alterQuery(db);
        if (!alterQuery.exec(QStringLiteral("ALTER TABLE downloads ADD COLUMN ownerPid INTEGER DEFAULT 0;"))) {
            qWarning() << "Failed to add ownerPid column to downloads table:" << alterQuery.lastError().text();
        }
    }
}

void DownloadsModel::readDatabaseSnapshot(QSqlDatabase& db,
                                          bool incognitoFlag,
                                          QList<DownloadEntry>& entriesOut) const
{
    entriesOut.clear();
    if (!db.isOpen()) {
        return;
    }

    QSqlQuery populateQuery(db);
    QString query = QLatin1String("SELECT downloadId, url, path, mimetype, "
                                  "complete, error, created, paused, ownerPid "
                                  "FROM downloads ORDER BY created DESC, rowid DESC;");
    populateQuery.prepare(query);
    if (!populateQuery.exec()) {
        return;
    }

    while (populateQuery.next()) {
        DownloadEntry entry;
        entry.incognito = incognitoFlag;
        entry.downloadId = populateQuery.value(0).toString();
        entry.url = populateQuery.value(1).toUrl();
        entry.path = populateQuery.value(2).toString();
        entry.mimetype = populateQuery.value(3).toString();
        entry.complete = populateQuery.value(4).toBool();
        entry.error = populateQuery.value(5).toString();

        const QVariant createdVal = populateQuery.value(6);
        bool okEpoch = false;
        const qint64 secs = createdVal.toLongLong(&okEpoch);
        if (okEpoch) {
            entry.created = QDateTime::fromSecsSinceEpoch(secs);
        } else {
            QDateTime parsed = QDateTime::fromString(createdVal.toString(), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
            if (parsed.isValid()) {
                parsed.setTimeZone(QTimeZone::utc());
                entry.created = parsed;
            } else {
                entry.created = createdVal.toDateTime();
            }
        }
        entry.paused = populateQuery.value(7).toBool();
        entry.ownerPid = populateQuery.value(8).toLongLong();

        const QFileInfo fileInfo(entry.path);
        if (!entry.path.isEmpty() && fileInfo.exists()) {
            entry.filename = fileInfo.fileName();
        }

        // Only list a completed entry if its file exists, however we don't
        // remove the entry if the file is missing as it may be stored on a
        // removable medium like an SD card in the future, so could reappear.
        if (!entry.complete || (!entry.path.isEmpty() && fileInfo.exists())) {
            entriesOut.append(entry);
        }
    }
}

void DownloadsModel::fetchMore(const QModelIndex &parent)
{
    Q_UNUSED(parent)
    if (!m_canFetchMore) {
        return;
    }
    syncFromDatabase();
    m_canFetchMore = false;
}

QHash<int, QByteArray> DownloadsModel::roleNames() const
{
    static QHash<int, QByteArray> roles;
    if (roles.isEmpty()) {
        roles[DownloadId] = "downloadId";
        roles[Url] = "url";
        roles[Path] = "path";
        roles[Filename] = "filename";
        roles[Mimetype] = "mimetype";
        roles[Complete] = "complete";
        roles[Paused] = "paused";
        roles[Error] = "error";
        roles[Created] = "created";
        roles[Incognito] = "incognito";
        roles[ActiveRemotely] = "activeRemotely";
    }
    return roles;
}

int DownloadsModel::rowCount(const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    return m_orderedEntries.count();
}

QVariant DownloadsModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_orderedEntries.count()) {
        return QVariant();
    }
    const DownloadEntry& entry = m_orderedEntries.at(index.row());
    switch (role) {
    case DownloadId:
        return entry.downloadId;
    case Url:
        return entry.url;
    case Path:
        return entry.path;
    case Filename:
        return entry.filename;
    case Mimetype:
        return entry.mimetype;
    case Complete:
        return entry.complete;
    case Paused:
        return entry.paused;
    case Error:
        return entry.error;
    case Created:
        return entry.created;
    case Incognito:
        return entry.incognito;
    case ActiveRemotely:
        return isEntryActiveRemotely(entry);
    default:
        return QVariant();
    }
}

bool DownloadsModel::isEntryActiveRemotely(const DownloadEntry& entry) const
{
    return !entry.complete
        && entry.error.isEmpty()
        && entry.ownerPid > 0
        && entry.ownerPid != QCoreApplication::applicationPid()
        && isProcessAlive(entry.ownerPid);
}

const QString DownloadsModel::databasePath() const
{
    return m_normalBacking.db.databaseName();
}

void DownloadsModel::setDatabasePath(const QString& path)
{
    if (path != databasePath()) {
        if (path.isEmpty()) {
            resetDatabase(":memory:");
        } else {
            resetDatabase(path);
        }
        Q_EMIT databasePathChanged();
    }
}

const QString DownloadsModel::incognitoDatabasePath() const
{
    return m_incognitoBacking.path;
}

void DownloadsModel::setIncognitoDatabasePath(const QString& path)
{
    const QString normalized = (path == QLatin1String(":memory:")) ? QString() : path;
    if (normalized == m_incognitoBacking.path) {
        return;
    }

    m_incognitoBacking.peerChannel.stop();
    m_incognitoBacking.lockPath.clear();
    m_incognitoBacking.knownVersion = -1;
    m_incognitoBacking.forceSync = false;
    m_incognitoBacking.path = normalized;
    m_incognitoBacking.db.close();

    QList<DownloadEntry> normalEntries;
    for (const DownloadEntry& entry : std::as_const(m_orderedEntries)) {
        if (!entry.incognito) {
            normalEntries.append(entry);
        }
    }

    QList<DownloadEntry> incognitoEntries;
    if (!normalized.isEmpty()) {
        Morph::startDatabasePeerChannel(
            m_incognitoBacking.peerChannel,
            normalized,
            QStringLiteral("idl-"),
            &m_incognitoBacking.lockPath);
        m_incognitoBacking.db.setDatabaseName(normalized);
        m_incognitoBacking.db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
        if (m_incognitoBacking.db.open() && m_incognitoBacking.isFileBacked()) {
            Morph::FileLockGuard lock(m_incognitoBacking.lockPath);
            createOrAlterDatabaseSchema(m_incognitoBacking.db);
            readDatabaseSnapshot(m_incognitoBacking.db, true, incognitoEntries);
            m_incognitoBacking.knownVersion = Morph::readSqliteUserVersion(m_incognitoBacking.db);
        }
    }

    applyMergedEntries(mergeDownloadLists(incognitoEntries, normalEntries));
    Q_EMIT incognitoDatabasePathChanged();
}

bool DownloadsModel::contains(const QString& downloadId) const
{
    Q_FOREACH(const DownloadEntry& entry, m_orderedEntries) {
        if (entry.downloadId == downloadId) {
            return true;
        }
    }
    return false;
}

/*!
    Add a download to the database. This should happen as soon as the download
    is started.
*/
void DownloadsModel::add(const QString& downloadId, const QUrl& url, const QString& path, const QString& mimetype, bool incognito)
{
    BackingDb* backing = backingForEntry(incognito);
    beginInsertRows(QModelIndex(), 0, 0);
    DownloadEntry entry;
    entry.downloadId = downloadId;
    entry.complete = false;
    entry.paused = false;
    entry.url = url;
    entry.mimetype = mimetype;
    entry.path = path;
    entry.incognito = incognito;
    entry.created = QDateTime::currentDateTimeUtc();
    entry.ownerPid = backing ? QCoreApplication::applicationPid() : 0;
    m_orderedEntries.prepend(entry);
    endInsertRows();
    Q_EMIT rowCountChanged();
    if (backing) {
        insertNewEntryInDatabase(entry);
    }
}

void DownloadsModel::setComplete(const QString& downloadId, const bool complete)
{
    int index = getIndexForDownloadId(downloadId);
    if (index != -1) {
        DownloadEntry& entry = m_orderedEntries[index];
        if (entry.complete == complete) {
            return;
        }
        BackingDb* backing = backingForEntry(entry.incognito);
        QVector<int> updatedRoles;
        const bool wasActiveRemotely = isEntryActiveRemotely(entry);

        entry.complete = complete;
        updatedRoles.append(Complete);
        entry.ownerPid = (complete || !backing) ? 0 : QCoreApplication::applicationPid();
        if (wasActiveRemotely != isEntryActiveRemotely(entry)) {
            updatedRoles.append(ActiveRemotely);
        }

        // Override reported mimetype from server with detected mimetype from file once downloaded
        if (complete && !entry.path.isEmpty() && QFile::exists(entry.path))
        {
            const QFileInfo fi(entry.path);
            if (entry.filename != fi.fileName()) {
                entry.filename = fi.fileName();
                updatedRoles.append(Filename);
            }
            QMimeDatabase mimeDatabase;
            QString mimetype = mimeDatabase.mimeTypeForFile(fi).name();
            if (mimetype != entry.mimetype) {
                entry.mimetype = mimetype;
                updatedRoles.append(Mimetype);
            }
        }

        Q_EMIT dataChanged(this->index(index, 0), this->index(index, 0), updatedRoles);
        if (backing) {
            const bool newComplete = entry.complete;
            const QString newMimetype = entry.mimetype;
            const qint64 dbOwnerPid = entry.ownerPid;
            commitDatabaseMutation(*backing, [&](QSqlDatabase& db) {
                QSqlQuery query(db);
                query.prepare(QStringLiteral("UPDATE downloads SET complete=?, mimetype=?, ownerPid=? WHERE downloadId=?;"));
                query.addBindValue(newComplete);
                query.addBindValue(newMimetype);
                query.addBindValue(dbOwnerPid);
                query.addBindValue(downloadId);
                return query.exec() && query.numRowsAffected() > 0;
            });
        }
    }
}

void DownloadsModel::setError(const QString& downloadId, const QString& error)
{
    int index = getIndexForDownloadId(downloadId);
    if (index != -1) {
        DownloadEntry& entry = m_orderedEntries[index];
        if (entry.error == error) {
            return;
        }
        BackingDb* backing = backingForEntry(entry.incognito);
        QVector<int> updatedRoles;
        const bool wasActiveRemotely = isEntryActiveRemotely(entry);
        entry.error = error;
        updatedRoles.append(Error);
        entry.ownerPid = (!error.isEmpty() || entry.complete || !backing) ? 0 : QCoreApplication::applicationPid();
        if (wasActiveRemotely != isEntryActiveRemotely(entry)) {
            updatedRoles.append(ActiveRemotely);
        }
        Q_EMIT dataChanged(this->index(index, 0), this->index(index, 0), updatedRoles);
        if (backing) {
            const qint64 dbOwnerPid = entry.ownerPid;
            commitDatabaseMutation(*backing, [&](QSqlDatabase& db) {
                QSqlQuery query(db);
                query.prepare(QStringLiteral("UPDATE downloads SET error=?, ownerPid=? WHERE downloadId=?;"));
                query.addBindValue(error);
                query.addBindValue(dbOwnerPid);
                query.addBindValue(downloadId);
                return query.exec() && query.numRowsAffected() > 0;
            });
        }
    }
}

void DownloadsModel::insertNewEntryInDatabase(const DownloadEntry& entry)
{
    BackingDb* backing = backingForEntry(entry.incognito);
    if (!backing) {
        return;
    }
    commitDatabaseMutation(*backing, [&](QSqlDatabase& db) {
        QSqlQuery query(db);
        query.prepare(QStringLiteral("INSERT INTO downloads (downloadId, url, path, mimetype, ownerPid) VALUES (?, ?, ?, ?, ?);"));
        query.addBindValue(entry.downloadId);
        query.addBindValue(entry.url);
        query.addBindValue(entry.path);
        query.addBindValue(entry.mimetype);
        query.addBindValue(entry.ownerPid);
        return query.exec();
    });
}

/*!
    Remove a downloaded file from the list of downloads and
    delete the file.
*/
void DownloadsModel::deleteDownload(const QString& path)
{
    int index = 0;
    Q_FOREACH(DownloadEntry entry, m_orderedEntries) {
        if (entry.path == path) {
            bool incognito = entry.incognito;
            beginRemoveRows(QModelIndex(), index, index);
            m_orderedEntries.removeAt(index);
            endRemoveRows();
            Q_EMIT rowCountChanged();
            QFile::remove(path);
            removeExistingEntryFromDatabase(path, incognito);
            return;
        } else {
            index++;
        }
    }
}

/*!
    Remove a cancelled download from the model and the database.
*/
void DownloadsModel::cancelDownload(const QString& downloadId)
{
    int index = getIndexForDownloadId(downloadId);
    if (index != -1) {
        const DownloadEntry& entry = m_orderedEntries.at(index);
        BackingDb* backing = backingForEntry(entry.incognito);
        const bool removePartial = !entry.complete && !entry.path.isEmpty();
        const QString partialPath = entry.path;
        beginRemoveRows(QModelIndex(), index, index);
        m_orderedEntries.removeAt(index);
        endRemoveRows();
        Q_EMIT rowCountChanged();
        if (removePartial) {
            QFile::remove(partialPath);
            QFile::remove(partialPath + QStringLiteral(".crdownload"));
        }
        if (backing) {
            commitDatabaseMutation(*backing, [&](QSqlDatabase& db) {
                QSqlQuery query(db);
                query.prepare(QStringLiteral("DELETE FROM downloads WHERE downloadId=?;"));
                query.addBindValue(downloadId);
                return query.exec() && query.numRowsAffected() > 0;
            });
        }
    }
}

void DownloadsModel::setPaused(const QString& downloadId, bool paused)
{
    int index = getIndexForDownloadId(downloadId);
    if (index != -1) {
        DownloadEntry& entry = m_orderedEntries[index];
        if (entry.paused == paused) {
            return;
        }
        BackingDb* backing = backingForEntry(entry.incognito);
        entry.paused = paused;
        Q_EMIT dataChanged(this->index(index, 0), this->index(index, 0), QVector<int>() << Paused);
        if (backing) {
            commitDatabaseMutation(*backing, [&](QSqlDatabase& db) {
                QSqlQuery query(db);
                query.prepare(QStringLiteral("UPDATE downloads SET paused=? WHERE downloadId=?;"));
                query.addBindValue(paused);
                query.addBindValue(downloadId);
                return query.exec() && query.numRowsAffected() > 0;
            });
        }
    }
}

void DownloadsModel::pauseDownload(const QString& downloadId)
{
    setPaused(downloadId, true);
}

void DownloadsModel::resumeDownload(const QString& downloadId)
{
    setPaused(downloadId, false);
}

void DownloadsModel::pruneIncognitoDownloads()
{
    for (int i = m_orderedEntries.size() - 1; i >= 0; --i) {
        const DownloadEntry& entry = m_orderedEntries.at(i);
        if (entry.incognito) {
            beginRemoveRows(QModelIndex(), i, i);
            m_orderedEntries.removeAt(i);
            endRemoveRows();
            Q_EMIT rowCountChanged();
        }
    }
}

void DownloadsModel::removeExistingEntryFromDatabase(const QString& path, bool incognito)
{
    BackingDb* backing = backingForEntry(incognito);
    if (!backing) {
        return;
    }
    commitDatabaseMutation(*backing, [&](QSqlDatabase& db) {
        QSqlQuery query(db);
        query.prepare(QStringLiteral("DELETE FROM downloads WHERE path=?;"));
        query.addBindValue(path);
        return query.exec() && query.numRowsAffected() > 0;
    });
}

void DownloadsModel::syncNow()
{
    m_normalBacking.forceSync = true;
    syncBacking(m_normalBacking);
    if (m_incognitoBacking.isFileBacked()) {
        m_incognitoBacking.forceSync = true;
        syncBacking(m_incognitoBacking);
    }
}

QList<DownloadsModel::DownloadEntry> DownloadsModel::mergeDownloadLists(
    const QList<DownloadEntry>& first,
    const QList<DownloadEntry>& second)
{
    if (first.isEmpty()) {
        return second;
    }
    if (second.isEmpty()) {
        return first;
    }

    QList<DownloadEntry> merged;
    merged.reserve(first.size() + second.size());
    int i = 0;
    int j = 0;
    while (i < first.size() && j < second.size()) {
        const QDateTime& t1 = first.at(i).created;
        const QDateTime& t2 = second.at(j).created;
        if (t1.isValid() && t2.isValid()) {
            if (t1 >= t2) {
                merged.append(first.at(i++));
            } else {
                merged.append(second.at(j++));
            }
        } else {
            merged.append(first.at(i++));
        }
    }
    while (i < first.size()) {
        merged.append(first.at(i++));
    }
    while (j < second.size()) {
        merged.append(second.at(j++));
    }
    return merged;
}

void DownloadsModel::syncFromDatabase()
{
    syncBacking(m_normalBacking);
}

void DownloadsModel::syncIncognitoFromDatabase()
{
    syncBacking(m_incognitoBacking);
}

void DownloadsModel::syncBacking(BackingDb& backing)
{
    if (!backing.isFileBacked()) {
        return;
    }

    QList<DownloadEntry> diskEntries;
    {
        Morph::FileLockGuard lock(backing.lockPath);
        const qint64 diskVer = Morph::readSqliteUserVersion(backing.db);
        const bool force = backing.forceSync;
        backing.forceSync = false;
        if (!force && backing.knownVersion >= 0 && diskVer == backing.knownVersion) {
            return;
        }
        readDatabaseSnapshot(backing.db, backing.isIncognito, diskEntries);
        backing.knownVersion = diskVer;
    }

    const qint64 selfPid = QCoreApplication::applicationPid();
    QSet<QString> diskIds;
    diskIds.reserve(diskEntries.size());
    for (const DownloadEntry& diskEntry : std::as_const(diskEntries)) {
        diskIds.insert(diskEntry.downloadId);
    }
    QStringList cancelledLocalIds;
    for (const DownloadEntry& cur : std::as_const(m_orderedEntries)) {
        if (cur.incognito == backing.isIncognito
            && !cur.complete
            && cur.error.isEmpty()
            && cur.ownerPid == selfPid
            && !diskIds.contains(cur.downloadId)) {
            cancelledLocalIds.append(cur.downloadId);
        }
    }

    QList<DownloadEntry> otherEntries;
    for (const DownloadEntry& entry : std::as_const(m_orderedEntries)) {
        if (entry.incognito != backing.isIncognito) {
            otherEntries.append(entry);
        }
    }

    QList<DownloadEntry> merged = backing.isIncognito
        ? mergeDownloadLists(diskEntries, otherEntries)
        : mergeDownloadLists(otherEntries, diskEntries);
    applyMergedEntries(std::move(merged));

    for (const QString& cancelledId : std::as_const(cancelledLocalIds)) {
        Q_EMIT downloadCancellationRequested(cancelledId);
    }
}

void DownloadsModel::applyMergedEntries(QList<DownloadEntry> merged)
{
    auto sameList = [](const QList<DownloadEntry>& a, const QList<DownloadEntry>& b) {
        if (a.size() != b.size()) {
            return false;
        }
        for (int i = 0; i < a.size(); ++i) {
            if (!a.at(i).sameState(b.at(i))) {
                return false;
            }
        }
        return true;
    };

    if (sameList(merged, m_orderedEntries)) {
        const qint64 selfPid = QCoreApplication::applicationPid();
        for (int i = 0; i < m_orderedEntries.size(); ++i) {
            DownloadEntry& entry = m_orderedEntries[i];
            if (!entry.complete && entry.error.isEmpty()
                && entry.ownerPid > 0 && entry.ownerPid != selfPid
                && !isProcessAlive(entry.ownerPid)) {
                entry.ownerPid = 0;
                Q_EMIT dataChanged(index(i, 0), index(i, 0), QVector<int>() << ActiveRemotely);
            }
        }
        return;
    }

    // Fast path 1: single new entry prepended at index 0.
    if (merged.size() == m_orderedEntries.size() + 1) {
        bool tailMatches = true;
        for (int i = 0; i < m_orderedEntries.size(); ++i) {
            if (!merged.at(i + 1).sameState(m_orderedEntries.at(i))) {
                tailMatches = false;
                break;
            }
        }
        if (tailMatches) {
            beginInsertRows(QModelIndex(), 0, 0);
            m_orderedEntries.prepend(merged.first());
            endInsertRows();
            Q_EMIT rowCountChanged();
            return;
        }
    }

    // Fast path 2: single entry removed cleanly.
    if (merged.size() + 1 == m_orderedEntries.size()) {
        int diffIdx = 0;
        while (diffIdx < merged.size() && merged.at(diffIdx).sameState(m_orderedEntries.at(diffIdx))) {
            ++diffIdx;
        }
        bool tailMatches = true;
        for (int i = diffIdx; i < merged.size(); ++i) {
            if (!merged.at(i).sameState(m_orderedEntries.at(i + 1))) {
                tailMatches = false;
                break;
            }
        }
        if (tailMatches) {
            beginRemoveRows(QModelIndex(), diffIdx, diffIdx);
            m_orderedEntries.removeAt(diffIdx);
            endRemoveRows();
            Q_EMIT rowCountChanged();
            return;
        }
    }

    // Fast path 3: in-place field updates while preserving downloadId sequence.
    if (merged.size() == m_orderedEntries.size()) {
        bool sameIds = true;
        for (int i = 0; i < merged.size(); ++i) {
            if (merged.at(i).downloadId != m_orderedEntries.at(i).downloadId
                || merged.at(i).incognito != m_orderedEntries.at(i).incognito) {
                sameIds = false;
                break;
            }
        }
        if (sameIds) {
            for (int i = 0; i < merged.size(); ++i) {
                const DownloadEntry& next = merged.at(i);
                DownloadEntry& cur = m_orderedEntries[i];
                if (cur.sameState(next)) {
                    continue;
                }
                QVector<int> roles;
                if (cur.url != next.url) roles << Url;
                if (cur.path != next.path) roles << Path;
                if (cur.filename != next.filename) roles << Filename;
                if (cur.mimetype != next.mimetype) roles << Mimetype;
                if (cur.complete != next.complete) roles << Complete;
                if (cur.paused != next.paused) roles << Paused;
                if (cur.error != next.error) roles << Error;
                if (isEntryActiveRemotely(cur) != isEntryActiveRemotely(next)) roles << ActiveRemotely;
                cur = next;
                if (!roles.isEmpty()) {
                    Q_EMIT dataChanged(index(i, 0), index(i, 0), roles);
                }
            }
            return;
        }
    }

    // Fallback: bulk or reordered external changes.
    beginResetModel();
    m_orderedEntries = std::move(merged);
    endResetModel();
    Q_EMIT rowCountChanged();
}

bool DownloadsModel::canFetchMore(const QModelIndex &parent) const
{
    Q_UNUSED(parent)

    return m_canFetchMore;
}

int DownloadsModel::getIndexForDownloadId(const QString& downloadId) const
{
    int index = 0;
    Q_FOREACH(const DownloadEntry& entry, m_orderedEntries) {
        if (entry.downloadId == downloadId) {
            return index;
        } else {
            ++index;
        }
    }
    return -1;
}

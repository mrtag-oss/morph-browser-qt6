/*
 * Copyright 2013-2016 Canonical Ltd.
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

#include "../domain-utils.h"
#include "history-model.h"
#include "sqlite-sync-utils.h"

// Qt
#include <QtCore/QCoreApplication>
#include <QtCore/QMetaObject>
#include <QtCore/QRandomGenerator>
#include <QtCore/QTimer>
#include <QtCore/QWriteLocker>
#include <QtSql/QSqlQuery>

#include <memory>

#define SQL_DRIVER QStringLiteral("QSQLITE")
#define CONNECTION_NAME QStringLiteral("morph-browser-history-%1")

namespace {
constexpr int kHistoryFlushDelayMs = 40;
}

/*!
    \class HistoryModel
    \brief List model that stores information about navigation history.

    HistoryModel is a list model that stores history entries that contain
    metadata about navigation history. For a given URL, the following
    information is stored: domain name, page title, URL to the favorite icon if
    any, total number of visits, and timestamp of the most recent visit (UTC).
    The model is sorted chronologically at all times (most recent visit first).

    The information is persistently stored on disk in a SQLite database and
    synchronized live across concurrent browser window processes via flock +
    Unix-socket peer notifications. All database operations are performed on a
    separate thread in order not to block the UI thread.
*/
HistoryModel::HistoryModel(QObject* parent)
    : QAbstractListModel(parent)
{
    qRegisterMetaType<QSet<QUrl>>();
    qRegisterMetaType<HistoryModel::HistoryEntry>();
    qRegisterMetaType<QList<HistoryModel::HistoryEntry>>();

    m_dbWorker = new DbWorker;
    m_dbWorker->moveToThread(&m_dbWorkerThread);
    connect(m_dbWorker, SIGNAL(hiddenEntryFetched(const QUrl&)),
            SLOT(onHiddenEntryFetched(const QUrl&)), Qt::QueuedConnection);
    connect(m_dbWorker,
            SIGNAL(entryFetched(const QUrl&, const QString&, const QString&,
                                const QUrl&, int, const QDateTime&)),
            SLOT(onEntryFetched(const QUrl&, const QString&, const QString&,
                                const QUrl&, int, const QDateTime&)),
            Qt::QueuedConnection);
    connect(m_dbWorker, SIGNAL(loaded()), SIGNAL(loaded()), Qt::QueuedConnection);
    connect(m_dbWorker, &DbWorker::localCommitted, this,
            [this]() {
                if (!m_shuttingDown) {
                    m_peerChannel.broadcast();
                }
            },
            Qt::QueuedConnection);
    connect(m_dbWorker, &DbWorker::snapshotSynced,
            this, &HistoryModel::onSnapshotSynced, Qt::QueuedConnection);
    connect(&m_peerChannel, &Morph::PeerNotifyChannel::notificationReceived,
            this, &HistoryModel::syncNow);
    if (QCoreApplication::instance()) {
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                this, &HistoryModel::flushAndStopSync);
    }
    m_dbWorkerThread.start(QThread::LowPriority);
}

HistoryModel::~HistoryModel()
{
    flushAndStopSync();
    m_dbWorker->deleteLater();
    m_dbWorkerThread.quit();
    m_dbWorkerThread.wait();
}

void HistoryModel::flushAndStopSync()
{
    if (m_shuttingDown) {
        return;
    }
    m_shuttingDown = true;
    if (m_dbWorker && m_dbWorkerThread.isRunning()
        && QThread::currentThread() != &m_dbWorkerThread) {
        QMetaObject::invokeMethod(m_dbWorker, "doFlush", Qt::BlockingQueuedConnection);
    }
    m_peerChannel.stop();
}

void HistoryModel::syncNow()
{
    if (!m_shuttingDown && !m_databasePath.isEmpty() && m_databasePath != QLatin1String(":memory:")) {
        Q_EMIT m_dbWorker->syncFromDatabase();
    }
}

void HistoryModel::resetDatabase(const QString& databaseName)
{
    m_peerChannel.stop();
    QString lockPath;
    if (!m_shuttingDown) {
        Morph::startDatabasePeerChannel(m_peerChannel, databaseName, QStringLiteral("hi-"), &lockPath);
    }

    beginResetModel();
    m_hiddenEntries.clear();
    m_entries.clear();
    Q_EMIT m_dbWorker->resetDatabase(databaseName, lockPath);
    endResetModel();
    Q_EMIT m_dbWorker->fetchEntries();
}

void HistoryModel::onHiddenEntryFetched(const QUrl& url)
{
    m_hiddenEntries.insert(url);
}

void HistoryModel::onEntryFetched(const QUrl& url, const QString& domain, const QString& title,
                                  const QUrl& icon, int visits, const QDateTime& lastVisit)
{
    HistoryEntry entry;
    entry.url = url;
    if (domain.isEmpty()) {
        entry.domain = DomainUtils::extractTopLevelDomainName(url);
    } else {
        entry.domain = domain;
    }
    entry.title = title;
    entry.icon = icon;
    entry.visits = visits;
    entry.lastVisit = lastVisit;
    entry.hidden = m_hiddenEntries.contains(url);
    int index = m_entries.count();
    beginInsertRows(QModelIndex(), index, index);
    m_entries.append(entry);
    endInsertRows();
}

QHash<int, QByteArray> HistoryModel::roleNames() const
{
    static QHash<int, QByteArray> roles;
    if (roles.isEmpty()) {
        roles[Url] = "url";
        roles[Domain] = "domain";
        roles[Title] = "title";
        roles[Icon] = "icon";
        roles[Visits] = "visits";
        roles[LastVisit] = "lastVisit";
        roles[LastVisitDate] = "lastVisitDate";
        roles[LastVisitDateString] = "lastVisitDateString";
        roles[Hidden] = "hidden";
    }
    return roles;
}

int HistoryModel::rowCount(const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    return m_entries.count();
}

QVariant HistoryModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) {
        return QVariant();
    }
    const HistoryEntry& entry = m_entries.at(index.row());
    switch (role) {
    case Url:
        return entry.url;
    case Domain:
        return entry.domain;
    case Title:
        return entry.title;
    case Icon:
        return entry.icon;
    case Visits:
        return entry.visits;
    case LastVisit:
        return entry.lastVisit;
    case LastVisitDate:
        return entry.lastVisit.toLocalTime().date();
    case LastVisitDateString:
        return entry.lastVisit.toLocalTime().date().toString(Qt::ISODate);
    case Hidden:
        return entry.hidden;
    default:
        return QVariant();
    }
}

const QString HistoryModel::databasePath() const
{
    return m_databasePath;
}

void HistoryModel::setDatabasePath(const QString& path)
{
    if (path != m_databasePath) {
        m_databasePath = path;
        if (path.isEmpty()) {
            resetDatabase(":memory:");
        } else {
            resetDatabase(path);
        }
        Q_EMIT databasePathChanged();
    }
}

int HistoryModel::getEntryIndex(const QUrl& url) const
{
    for (int i = 0; i < m_entries.count(); ++i) {
        if (m_entries.at(i).url == url) {
            return i;
        }
    }
    return -1;
}

/*!
    Add an entry to the model.

    If an entry with the same URL already exists, it is updated.
    Otherwise a new entry is created and added to the model.

    Return the total number of visits for the URL.
*/
int HistoryModel::add(const QUrl& url, const QString& title, const QUrl& icon)
{
    if (url.isEmpty()) {
        return 0;
    }
    int count = 1;
    QDateTime now = QDateTime::currentDateTimeUtc();
    int index = getEntryIndex(url);
    if (index == -1) {
        HistoryEntry entry;
        entry.url = url;
        entry.domain = DomainUtils::extractTopLevelDomainName(url);
        entry.title = title;
        entry.icon = icon;
        entry.visits = 1;
        entry.lastVisit = now;
        entry.hidden = m_hiddenEntries.contains(entry.url);
        beginInsertRows(QModelIndex(), 0, 0);
        m_entries.prepend(entry);
        endInsertRows();
        insertNewEntryInDatabase(entry);
        Q_EMIT rowCountChanged();
    } else {
        QVector<int> roles;
        roles << Visits;
        if (index == 0) {
            HistoryEntry& entry = m_entries.first();
            if (title != entry.title) {
                entry.title = title;
                roles << Title;
            }
            if (icon != entry.icon) {
                entry.icon = icon;
                roles << Icon;
            }
            count = ++entry.visits;
            if (now != entry.lastVisit) {
                if (now.date() != entry.lastVisit.date()) {
                    roles << LastVisitDate;
                    roles << LastVisitDateString;
                }
                entry.lastVisit = now;
                roles << LastVisit;
            }
        } else {
            beginMoveRows(QModelIndex(), index, index, QModelIndex(), 0);
            HistoryEntry entry = m_entries.takeAt(index);
            if (title != entry.title) {
                entry.title = title;
                roles << Title;
            }
            if (icon != entry.icon) {
                entry.icon = icon;
                roles << Icon;
            }
            count = ++entry.visits;
            if (now != entry.lastVisit) {
                if (now.date() != entry.lastVisit.date()) {
                    roles << LastVisitDate;
                    roles << LastVisitDateString;
                }
                entry.lastVisit = now;
                roles << LastVisit;
            }
            m_entries.prepend(entry);
            endMoveRows();
        }
        Q_EMIT dataChanged(this->index(0, 0), this->index(0, 0), roles);
        updateExistingEntryInDatabase(m_entries.first());
    }
    return count;
}

/*!
    Update an existing entry in the model.

    If no entry with the same URL exists yet, do nothing (and return false).
    Otherwise the title and icon of the existing entry are updated (the number
    of visits remains unchanged).

    Return true if an update actually happened, false otherwise.
*/
bool HistoryModel::update(const QUrl& url, const QString& title, const QUrl& icon)
{
    if (url.isEmpty()) {
        return false;
    }
    int index = getEntryIndex(url);
    if (index == -1) {
        return false;
    }
    QVector<int> roles;
    const HistoryEntry& entry = m_entries.at(index);
    if (title != entry.title) {
        m_entries[index].title = title;
        roles << Title;
    }
    if (icon != entry.icon) {
        m_entries[index].icon = icon;
        roles << Icon;
    }
    if (roles.isEmpty()) {
        return false;
    }
    Q_EMIT dataChanged(this->index(index, 0), this->index(index, 0), roles);
    updateExistingEntryInDatabase(entry);
    return true;
}

/*!
    Remove a given URL from the history model.

    If the URL was not previously visited, do nothing.
*/
void HistoryModel::removeEntryByUrl(const QUrl& url)
{
    if (url.isEmpty()) {
        return;
    }

    removeByIndex(getEntryIndex(url));
    removeEntryFromDatabaseByUrl(url);
    Q_EMIT rowCountChanged();
}

/*!
    Remove all urls last visited in a given DATE from the history model.
*/
void HistoryModel::removeEntriesByDate(const QDate& date)
{
    if (!date.isValid()) {
        return;
    }

    for (int i = m_entries.count() - 1; i >= 0; --i) {
        if (m_entries.at(i).lastVisit.toLocalTime().date() == date) {
            removeByIndex(i);
        }
    }
    removeEntriesFromDatabaseByDate(date);
    Q_EMIT rowCountChanged();
}

/*!
    Remove all urls from a given DOMAIN from the history model.
*/
void HistoryModel::removeEntriesByDomain(const QString& domain)
{
    if (domain.isEmpty()) {
        return;
    }

    for (int i = m_entries.count() - 1; i >= 0; --i) {
        if (m_entries.at(i).domain == domain) {
            removeByIndex(i);
        }
    }
    removeEntriesFromDatabaseByDomain(domain);
    Q_EMIT rowCountChanged();
}

void HistoryModel::removeByIndex(int index)
{
    if (index >= 0) {
        beginRemoveRows(QModelIndex(), index, index);
        m_entries.removeAt(index);
        endRemoveRows();
    }
}

void HistoryModel::insertNewEntryInDatabase(const HistoryEntry& entry)
{
    QVariantList values;
    values << entry.url.toString();
    values << entry.domain;
    values << entry.title;
    values << entry.icon.toString();
    values << entry.lastVisit.toSecsSinceEpoch();
    Q_EMIT m_dbWorker->enqueue(DbWorker::InsertNewEntry, values, ++m_localOpSeq);
}

void HistoryModel::insertNewEntryInHiddenDatabase(const QUrl& url)
{
    Q_EMIT m_dbWorker->enqueue(DbWorker::InsertNewHiddenEntry,
                               QVariantList() << url.toString(),
                               ++m_localOpSeq);
}

void HistoryModel::updateExistingEntryInDatabase(const HistoryEntry& entry)
{
    QVariantList values;
    values << entry.domain;
    values << entry.title;
    values << entry.icon.toString();
    values << entry.visits;
    values << entry.lastVisit.toSecsSinceEpoch();
    values << entry.url.toString();
    Q_EMIT m_dbWorker->enqueue(DbWorker::UpdateExistingEntry, values, ++m_localOpSeq);
}

void HistoryModel::removeEntryFromDatabaseByUrl(const QUrl& url)
{
    Q_EMIT m_dbWorker->enqueue(DbWorker::RemoveEntryByUrl,
                               QVariantList() << url.toString(),
                               ++m_localOpSeq);
}

void HistoryModel::removeEntryFromHiddenDatabaseByUrl(const QUrl& url)
{
    Q_EMIT m_dbWorker->enqueue(DbWorker::RemoveHiddenEntryByUrl,
                               QVariantList() << url.toString(),
                               ++m_localOpSeq);
}

void HistoryModel::removeEntriesFromDatabaseByDate(const QDate& date)
{
    QVariantList values;
    QDateTime dateTime = QDateTime(date.startOfDay());
    values << dateTime.currentSecsSinceEpoch();
    dateTime.setTime(QTime(23, 59, 59, 999));
    values << dateTime.currentSecsSinceEpoch();
    Q_EMIT m_dbWorker->enqueue(DbWorker::RemoveEntriesByDate, values, ++m_localOpSeq);
}

void HistoryModel::removeEntriesFromDatabaseByDomain(const QString& domain)
{
    Q_EMIT m_dbWorker->enqueue(DbWorker::RemoveEntriesByDomain,
                               QVariantList() << domain,
                               ++m_localOpSeq);
}

void HistoryModel::clearAll()
{
    if (!m_entries.isEmpty()) {
        beginResetModel();
        m_hiddenEntries.clear();
        m_entries.clear();
        endResetModel();
        clearDatabase();
        Q_EMIT rowCountChanged();
    }
}

void HistoryModel::clearDatabase()
{
    Q_EMIT m_dbWorker->enqueue(DbWorker::Clear,
                               QVariantList() << QStringLiteral("history"),
                               ++m_localOpSeq);
    Q_EMIT m_dbWorker->enqueue(DbWorker::Clear,
                               QVariantList() << QStringLiteral("history_hidden"),
                               ++m_localOpSeq);
}

/*!
    Mark an entry in the model as hidden.

    Add a new entry to the hidden list.
    If an entry with the URL exists, it is updated.
*/
void HistoryModel::hide(const QUrl& url)
{
    if (url.isEmpty() || m_hiddenEntries.contains(url)) {
        return;
    }

    m_hiddenEntries.insert(url);

    QVector<int> roles;
    roles << Hidden;

    for (int i = 0; i < m_entries.count(); ++i) {
        HistoryEntry& entry = m_entries[i];
        if (entry.url == url) {
            entry.hidden = true;
            Q_EMIT dataChanged(this->index(i, 0), this->index(i, 0), roles);
        }
    }

    insertNewEntryInHiddenDatabase(url);
}

/*!
    Mark an entry in the model as not hidden.

    If an entry with the URL exists on the hidden entries, it is removed.
    If an entry with the URL exists, it is updated.
*/
void HistoryModel::unHide(const QUrl& url)
{
    if (url.isEmpty() || !m_hiddenEntries.contains(url)) {
        return;
    }

    m_hiddenEntries.remove(url);

    QVector<int> roles;
    roles << Hidden;

    for (int i = 0; i < m_entries.count(); ++i) {
        HistoryEntry& entry = m_entries[i];
        if (entry.url == url) {
            entry.hidden = false;
            Q_EMIT dataChanged(this->index(i, 0), this->index(i, 0), roles);
        }
    }

    removeEntryFromHiddenDatabaseByUrl(url);
}

QVariantMap HistoryModel::get(int i) const
{
    QVariantMap item;
    QHash<int, QByteArray> roles = roleNames();

    QModelIndex modelIndex = index(i, 0);
    if (modelIndex.isValid()) {
        Q_FOREACH(int role, roles.keys()) {
            QString roleName = QString::fromUtf8(roles.value(role));
            item.insert(roleName, data(modelIndex, role));
        }
    }
    return item;
}

void HistoryModel::onSnapshotSynced(const QSet<QUrl>& hiddenUrls,
                                    const QList<HistoryModel::HistoryEntry>& entries,
                                    quint64 syncedAtSeq)
{
    if (syncedAtSeq < m_localOpSeq) {
        // Newer local UI mutations have not yet finished flushing on the worker;
        // request another sync pass once they flush instead of reverting UI state.
        syncNow();
        return;
    }

    if (hiddenUrls == m_hiddenEntries && entries == m_entries) {
        return;
    }

    // Fast path 1: single new history item prepended at index 0.
    if (hiddenUrls == m_hiddenEntries
        && entries.size() == m_entries.size() + 1
        && entries.mid(1) == m_entries) {
        beginInsertRows(QModelIndex(), 0, 0);
        m_entries.prepend(entries.first());
        endInsertRows();
        Q_EMIT rowCountChanged();
        return;
    }

    // Fast path 2: existing URLs stayed in the same order and only metadata changed.
    if (entries.size() == m_entries.size()) {
        bool sameUrlOrder = true;
        for (int i = 0; i < entries.size(); ++i) {
            if (entries.at(i).url != m_entries.at(i).url) {
                sameUrlOrder = false;
                break;
            }
        }
        if (sameUrlOrder) {
            m_hiddenEntries = hiddenUrls;
            for (int i = 0; i < entries.size(); ++i) {
                const HistoryEntry& next = entries.at(i);
                HistoryEntry& cur = m_entries[i];
                if (cur == next) {
                    continue;
                }
                QVector<int> roles;
                if (cur.domain != next.domain) roles << Domain;
                if (cur.title != next.title) roles << Title;
                if (cur.icon != next.icon) roles << Icon;
                if (cur.visits != next.visits) roles << Visits;
                if (cur.lastVisit != next.lastVisit) {
                    if (cur.lastVisit.date() != next.lastVisit.date()) {
                        roles << LastVisitDate << LastVisitDateString;
                    }
                    roles << LastVisit;
                }
                if (cur.hidden != next.hidden) roles << Hidden;
                cur = next;
                if (!roles.isEmpty()) {
                    Q_EMIT dataChanged(index(i, 0), index(i, 0), roles);
                }
            }
            return;
        }
    }

    beginResetModel();
    m_hiddenEntries = hiddenUrls;
    m_entries = entries;
    endResetModel();
    Q_EMIT rowCountChanged();
}

DbWorker::DbWorker()
    : QObject()
    , m_dbName(CONNECTION_NAME.arg(QRandomGenerator::global()->generate()))
    , m_flush(nullptr)
{
    // Ensure all database operations are performed on the same thread
    connect(this, &DbWorker::resetDatabase,
            this, &DbWorker::doResetDatabase, Qt::QueuedConnection);
    connect(this, &DbWorker::fetchEntries,
            this, &DbWorker::doFetchEntries, Qt::QueuedConnection);
    connect(this, &DbWorker::syncFromDatabase,
            this, &DbWorker::doSyncFromDatabase, Qt::QueuedConnection);
    qRegisterMetaType<Operation>("Operation");
    connect(this, &DbWorker::enqueue,
            this, &DbWorker::doEnqueue, Qt::QueuedConnection);
}

DbWorker::~DbWorker()
{
    if (m_flush) {
        m_flush->stop();
        delete m_flush;
        m_flush = nullptr;
    }
    flushInternal(false);
    if (m_database.isOpen()) {
        m_database.close();
    }
    m_database = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_dbName);
}

void DbWorker::doResetDatabase(const QString& databaseName, const QString& lockPath)
{
    if (m_flush) {
        m_flush->stop();
        delete m_flush;
        m_flush = nullptr;
    }
    flushInternal(false);
    m_lockPath = lockPath;
    m_lastKnownVersion = -1;
    if (m_database.isOpen()) {
        m_database.close();
    }
    if (!m_database.isValid()) {
        m_database = QSqlDatabase::addDatabase(SQL_DRIVER, m_dbName);
    }
    m_database.setDatabaseName(databaseName);
    m_database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    m_database.open();
    {
        std::unique_ptr<Morph::FileLockGuard> lock;
        if (!m_lockPath.isEmpty()) {
            lock = std::make_unique<Morph::FileLockGuard>(m_lockPath);
        }
        doCreateOrAlterDatabaseSchema();
    }
}

void DbWorker::doCreateOrAlterDatabaseSchema()
{
    QSqlQuery createQuery(m_database);
    QString query = QStringLiteral("CREATE TABLE IF NOT EXISTS history "
                                   "(url VARCHAR, domain VARCHAR, title VARCHAR,"
                                   " icon VARCHAR, visits INTEGER, lastVisit DATETIME);");
    createQuery.prepare(query);
    createQuery.exec();

    // The first version of the database schema didn't have a 'domain' column
    QSqlQuery tableInfoQuery(m_database);
    query = QStringLiteral("PRAGMA TABLE_INFO(history);");
    tableInfoQuery.prepare(query);
    tableInfoQuery.exec();
    while (tableInfoQuery.next()) {
        if (tableInfoQuery.value(QStringLiteral("name")).toString() == QStringLiteral("domain")) {
            break;
        }
    }
    if (!tableInfoQuery.isValid()) {
        QSqlQuery addDomainColumnQuery(m_database);
        query = QStringLiteral("ALTER TABLE history ADD COLUMN domain VARCHAR;");
        addDomainColumnQuery.prepare(query);
        addDomainColumnQuery.exec();
    }

    QSqlQuery createHiddenQuery(m_database);
    query = QStringLiteral("CREATE TABLE IF NOT EXISTS history_hidden (url VARCHAR);");
    createHiddenQuery.prepare(query);
    createHiddenQuery.exec();
}

void DbWorker::readSnapshotFromOpenDb(QSet<QUrl>& hiddenOut,
                                      QList<HistoryModel::HistoryEntry>& entriesOut)
{
    hiddenOut.clear();
    entriesOut.clear();

    QSqlQuery populateHiddenQuery(m_database);
    populateHiddenQuery.prepare(QStringLiteral("SELECT url FROM history_hidden;"));
    if (populateHiddenQuery.exec()) {
        while (populateHiddenQuery.next()) {
            hiddenOut.insert(populateHiddenQuery.value(0).toUrl());
        }
    }

    QSqlQuery populateQuery(m_database);
    populateQuery.prepare(QStringLiteral("SELECT url, domain, title, icon, visits, lastVisit "
                                         "FROM history ORDER BY lastVisit DESC, rowid DESC;"));
    if (populateQuery.exec()) {
        while (populateQuery.next()) {
            HistoryModel::HistoryEntry entry;
            entry.url = populateQuery.value(0).toUrl();
            const QString rawDomain = populateQuery.value(1).toString();
            entry.domain = rawDomain.isEmpty()
                ? DomainUtils::extractTopLevelDomainName(entry.url)
                : rawDomain;
            entry.title = populateQuery.value(2).toString();
            entry.icon = populateQuery.value(3).toUrl();
            entry.visits = static_cast<uint>(qMax(0, populateQuery.value(4).toInt()));
            entry.lastVisit = QDateTime::fromSecsSinceEpoch(populateQuery.value(5).toLongLong());
            entry.hidden = hiddenOut.contains(entry.url);
            entriesOut.append(entry);
        }
    }
}

void DbWorker::doFetchEntries()
{
    QSet<QUrl> hidden;
    QList<HistoryModel::HistoryEntry> entries;
    {
        std::unique_ptr<Morph::FileLockGuard> lock;
        if (!m_lockPath.isEmpty()) {
            lock = std::make_unique<Morph::FileLockGuard>(m_lockPath);
            m_lastKnownVersion = Morph::readSqliteUserVersion(m_database);
        }
        readSnapshotFromOpenDb(hidden, entries);
    }

    for (const QUrl& hiddenUrl : hidden) {
        Q_EMIT hiddenEntryFetched(hiddenUrl);
    }
    for (const HistoryModel::HistoryEntry& entry : entries) {
        Q_EMIT entryFetched(entry.url,
                            entry.domain,
                            entry.title,
                            entry.icon,
                            static_cast<int>(entry.visits),
                            entry.lastVisit);
    }
    Q_EMIT loaded();
}

void DbWorker::emitSyncedSnapshotLocked(bool forceRead)
{
    if (m_lockPath.isEmpty() || !m_database.isOpen()) {
        return;
    }
    const qint64 diskVer = Morph::readSqliteUserVersion(m_database);
    if (!forceRead && m_lastKnownVersion >= 0 && diskVer == m_lastKnownVersion) {
        return;
    }
    QSet<QUrl> hidden;
    QList<HistoryModel::HistoryEntry> entries;
    readSnapshotFromOpenDb(hidden, entries);
    m_lastKnownVersion = diskVer;
    Q_EMIT snapshotSynced(hidden, entries, m_latestOpSeq);
}

void DbWorker::doSyncFromDatabase()
{
    if (m_lockPath.isEmpty() || !m_database.isOpen()) {
        return;
    }
    if (m_flush) {
        m_flush->stop();
    }
    const bool didFlush = flushInternal(true);
    Q_UNUSED(didFlush);

    Morph::FileLockGuard lock(m_lockPath);
    emitSyncedSnapshotLocked(false);
}

void DbWorker::doEnqueue(DbWorker::Operation operation, QVariantList values, quint64 opSeq)
{
    if (!m_flush) {
        m_flush = new QTimer;
        m_flush->setInterval(kHistoryFlushDelayMs);
        m_flush->setSingleShot(true);
        connect(m_flush, SIGNAL(timeout()), SLOT(doFlush()));
    }
    {
        QWriteLocker locker(&m_lock);
        m_pending.enqueue(qMakePair(operation, values));
        if (opSeq > m_latestOpSeq) {
            m_latestOpSeq = opSeq;
        }
    }
    m_flush->start();
}

void DbWorker::doFlush()
{
    flushInternal(true);
}

bool DbWorker::flushInternal(bool emitSignalOnCommit)
{
    QQueue<QPair<Operation, QVariantList>> batch;
    {
        QWriteLocker locker(&m_lock);
        if (m_pending.isEmpty()) {
            return false;
        }
        batch.swap(m_pending);
    }

    if (!m_database.isOpen()) {
        return false;
    }

    bool committed = false;
    bool remoteChangedMeanwhile = false;
    {
        std::unique_ptr<Morph::FileLockGuard> lock;
        if (!m_lockPath.isEmpty()) {
            lock = std::make_unique<Morph::FileLockGuard>(m_lockPath);
            const qint64 preDiskVer = Morph::readSqliteUserVersion(m_database);
            remoteChangedMeanwhile = (m_lastKnownVersion >= 0 && preDiskVer != m_lastKnownVersion);
        }

        m_database.transaction();
        while (!batch.isEmpty()) {
            QPair<Operation, QVariantList> args = batch.dequeue();
            const Operation op = args.first;
            QVariantList values = args.second;

            if (op == InsertNewEntry && values.size() >= 5) {
                const QString urlStr = values.at(0).toString();
                QSqlQuery existsQuery(m_database);
                existsQuery.prepare(QStringLiteral("SELECT visits, lastVisit FROM history WHERE url=? LIMIT 1;"));
                existsQuery.addBindValue(urlStr);
                if (existsQuery.exec() && existsQuery.next()) {
                    const int nextVisits = existsQuery.value(0).toInt() + 1;
                    const qint64 nextLastVisit = qMax(existsQuery.value(1).toLongLong(), values.at(4).toLongLong());
                    QSqlQuery updQuery(m_database);
                    updQuery.prepare(QStringLiteral(
                        "UPDATE history SET domain=?, title=?, icon=?, visits=?, lastVisit=? WHERE url=?;"));
                    updQuery.addBindValue(values.at(1));
                    updQuery.addBindValue(values.at(2));
                    updQuery.addBindValue(values.at(3));
                    updQuery.addBindValue(nextVisits);
                    updQuery.addBindValue(nextLastVisit);
                    updQuery.addBindValue(urlStr);
                    updQuery.exec();
                    continue;
                }
            } else if (op == InsertNewHiddenEntry && values.size() >= 1) {
                QSqlQuery existsHidden(m_database);
                existsHidden.prepare(QStringLiteral("SELECT 1 FROM history_hidden WHERE url=? LIMIT 1;"));
                existsHidden.addBindValue(values.at(0));
                if (existsHidden.exec() && existsHidden.next()) {
                    continue;
                }
            }

            QString statement;
            switch (op) {
            case InsertNewEntry:
                statement = QStringLiteral("INSERT INTO history (url, domain, title, icon, "
                                           "visits, lastVisit) VALUES (?, ?, ?, ?, 1, ?);");
                break;
            case InsertNewHiddenEntry:
                statement = QStringLiteral("INSERT INTO history_hidden (url) VALUES (?);");
                break;
            case UpdateExistingEntry:
                statement = QStringLiteral("UPDATE history SET domain=?, title=?, icon=?, "
                                           "visits=MAX(COALESCE(visits,0), ?), lastVisit=MAX(COALESCE(lastVisit,0), ?) WHERE url=?;");
                break;
            case RemoveEntryByUrl:
                statement = QStringLiteral("DELETE FROM history WHERE url=?;");
                break;
            case RemoveHiddenEntryByUrl:
                statement = QStringLiteral("DELETE FROM history_hidden WHERE url=?;");
                break;
            case RemoveEntriesByDate:
                statement = QStringLiteral("DELETE FROM history WHERE lastVisit BETWEEN ? AND ?;");
                break;
            case RemoveEntriesByDomain:
                statement = QStringLiteral("DELETE FROM history WHERE domain=?;");
                break;
            case Clear:
                statement = QStringLiteral("DELETE FROM %1;").arg(values.takeFirst().toString());
                break;
            default:
                Q_UNREACHABLE();
            }
            if (statement.isEmpty()) {
                continue;
            }
            QSqlQuery query(m_database);
            if (!query.prepare(statement)) {
                continue;
            }
            Q_FOREACH(const QVariant& value, values) {
                query.addBindValue(value);
            }
            query.exec();
        }

        if (!m_lockPath.isEmpty()) {
            m_lastKnownVersion = Morph::bumpSqliteUserVersion(m_database);
        }
        committed = m_database.commit();

        if (committed && emitSignalOnCommit && remoteChangedMeanwhile) {
            emitSyncedSnapshotLocked(true);
        }
    }

    if (committed && emitSignalOnCommit && !m_lockPath.isEmpty()) {
        Q_EMIT localCommitted();
    }
    return committed;
}

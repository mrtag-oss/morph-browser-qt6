/*
 * Copyright 2013-2015 Canonical Ltd.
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

#include "bookmarks-model.h"
#include "sqlite-sync-utils.h"

// Qt
#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtCore/QRandomGenerator>
#include <QtSql/QSqlQuery>

#include <memory>

/*!
    \class BookmarksModel
    \brief List model that stores information about bookmarked websites.

    BookmarksModel is a list model that stores bookmark entries for quick access
    to favourite websites. For a given URL, the following information is stored:
    page title and URL to the favorite icon if any.
    The model is sorted chronologically at all times (by created DESC).

    The information is persistently stored on disk in a SQLite database and
    synchronized live across concurrent browser window processes via flock +
    Unix-socket peer notifications.
*/
BookmarksModel::BookmarksModel(QObject* parent)
    : QAbstractListModel(parent)
    , m_connectionName(QStringLiteral("morph-browser-bookmarks-%1").arg(QRandomGenerator::global()->generate()))
{
    m_database = QSqlDatabase::addDatabase(QLatin1String("QSQLITE"), m_connectionName);
    connect(&m_peerChannel, &Morph::PeerNotifyChannel::notificationReceived,
            this, &BookmarksModel::syncFromDatabase);
}

BookmarksModel::~BookmarksModel()
{
    m_peerChannel.stop();
    m_database.close();
    m_database = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
}

bool BookmarksModel::isFileBacked() const
{
    return !m_lockPath.isEmpty();
}

void BookmarksModel::scheduleDeferredSyncIfNeeded(bool remoteChanged)
{
    if (remoteChanged) {
        m_forceSync = true;
        QMetaObject::invokeMethod(this, &BookmarksModel::syncFromDatabase, Qt::QueuedConnection);
    }
}

void BookmarksModel::resetDatabase(const QString& databaseName)
{
    m_peerChannel.stop();
    m_lockPath.clear();
    m_knownVersion = -1;
    m_forceSync = false;

    // Start listening before reading initial state so no concurrent write is missed.
    Morph::startDatabasePeerChannel(m_peerChannel, databaseName, QStringLiteral("bk-"), &m_lockPath);

    beginResetModel();
    m_folders.clear();
    m_urls.clear();
    m_orderedEntries.clear();
    m_database.close();
    m_database.setDatabaseName(databaseName);
    m_database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    m_database.open();
    {
        std::unique_ptr<Morph::FileLockGuard> lock;
        if (!m_lockPath.isEmpty()) {
            lock = std::make_unique<Morph::FileLockGuard>(m_lockPath);
        }
        createOrAlterDatabaseSchema();
    }
    endResetModel();
    populateFromDatabase();
    Q_EMIT rowCountChanged();
}

void BookmarksModel::createOrAlterDatabaseSchema()
{
    QSqlQuery createQuery(m_database);
    QString query = QLatin1String("CREATE TABLE IF NOT EXISTS bookmarks "
                                  "(url VARCHAR, title VARCHAR, icon VARCHAR, "
                                  "created INTEGER, folderId INTEGER);");
    createQuery.prepare(query);
    createQuery.exec();

    QSqlQuery createFolderQuery(m_database);
    query = QLatin1String("CREATE TABLE IF NOT EXISTS folders "
                          "(folderId INTEGER PRIMARY KEY, folder VARCHAR);");
    createFolderQuery.prepare(query);
    createFolderQuery.exec();

    // Older version of the database schema didn’t have 'created' and/or
    // 'folderId' columns
    QSqlQuery tableInfoQuery(m_database);
    query = QLatin1String("PRAGMA TABLE_INFO(bookmarks);");
    tableInfoQuery.prepare(query);
    tableInfoQuery.exec();

    bool missingCreatedColumn = true;
    bool missingFolderIdColumn = true;

    while (tableInfoQuery.next()) {
        if (tableInfoQuery.value("name").toString() == "created") {
            missingCreatedColumn = false;
        }
        if (tableInfoQuery.value("name").toString() == "folderId") {
            missingFolderIdColumn = false;
        }
        if (!missingCreatedColumn && !missingFolderIdColumn) {
            break;
        }
    }
    if (missingCreatedColumn) {
        QSqlQuery addCreatedColumnQuery(m_database);
        query = QLatin1String("ALTER TABLE bookmarks ADD COLUMN created INTEGER;");
        addCreatedColumnQuery.prepare(query);
        addCreatedColumnQuery.exec();
        // the default for the column is an empty value, which is interpreted as zero
        // when converted to a number. Zero represents a date far in the past, so
        // any newly created bookmark will correctly be represented as more recent than any other
    }
    if (missingFolderIdColumn) {
        QSqlQuery addFolderColumnQuery(m_database);
        query = QLatin1String("ALTER TABLE bookmarks ADD COLUMN folderId INTEGER;");
        addFolderColumnQuery.prepare(query);
        addFolderColumnQuery.exec();
    }
}

void BookmarksModel::readDatabaseSnapshot(QHash<int, QString>& foldersOut,
                                          QList<BookmarkEntry>& entriesOut,
                                          QList<BookmarkEntry>* orphanEntriesOut)
{
    foldersOut.clear();
    foldersOut.insert(0, QStringLiteral(""));
    entriesOut.clear();
    if (orphanEntriesOut) {
        orphanEntriesOut->clear();
    }

    QSqlQuery populateFolderQuery(m_database);
    populateFolderQuery.prepare(QLatin1String("SELECT folderId, folder FROM folders;"));
    if (populateFolderQuery.exec()) {
        while (populateFolderQuery.next()) {
            foldersOut.insert(populateFolderQuery.value(0).toInt(),
                              populateFolderQuery.value(1).toString());
        }
    }

    QSqlQuery populateQuery(m_database);
    populateQuery.prepare(QLatin1String("SELECT url, title, icon, created, folderId "
                                        "FROM bookmarks ORDER BY created DESC, rowid DESC;"));
    if (populateQuery.exec()) {
        while (populateQuery.next()) {
            BookmarkEntry entry;
            entry.url = populateQuery.value(0).toUrl();
            entry.title = populateQuery.value(1).toString();
            entry.icon = populateQuery.value(2).toUrl();
            entry.created = QDateTime::fromMSecsSinceEpoch(populateQuery.value(3).toULongLong());
            entry.folderId = populateQuery.value(4).toInt();

            if (foldersOut.contains(entry.folderId)) {
                entry.folder = foldersOut.value(entry.folderId);
            } else {
                entry.folderId = 0;
                entry.folder = QStringLiteral("");
                if (orphanEntriesOut) {
                    orphanEntriesOut->append(entry);
                }
            }
            entriesOut.append(entry);
        }
    }
}

void BookmarksModel::populateFromDatabase()
{
    QHash<int, QString> loadedFolders;
    QList<BookmarkEntry> loadedEntries;
    QList<BookmarkEntry> fixedEntries;

    {
        std::unique_ptr<Morph::FileLockGuard> lock;
        if (!m_lockPath.isEmpty()) {
            lock = std::make_unique<Morph::FileLockGuard>(m_lockPath);
        }

        readDatabaseSnapshot(loadedFolders, loadedEntries, &fixedEntries);

        if (!fixedEntries.isEmpty()) {
            m_database.transaction();
            for (const BookmarkEntry& fix : fixedEntries) {
                QSqlQuery upd(m_database);
                upd.prepare(QLatin1String("UPDATE bookmarks SET folderId=NULL WHERE url=?;"));
                upd.addBindValue(fix.url.toString());
                upd.exec();
            }
            if (isFileBacked()) {
                m_knownVersion = Morph::bumpSqliteUserVersion(m_database);
            }
            m_database.commit();
        } else if (isFileBacked()) {
            m_knownVersion = Morph::readSqliteUserVersion(m_database);
        }
    }

    for (auto it = loadedFolders.constBegin(); it != loadedFolders.constEnd(); ++it) {
        m_folders.insert(it.key(), it.value());
        Q_EMIT folderAdded(it.value());
    }

    int count = 0;
    for (const BookmarkEntry& entry : loadedEntries) {
        beginInsertRows(QModelIndex(), count, count);
        m_urls.insert(entry.url);
        m_orderedEntries.append(entry);
        endInsertRows();
        ++count;
    }
}

QHash<int, QByteArray> BookmarksModel::roleNames() const
{
    static QHash<int, QByteArray> roles;
    if (roles.isEmpty()) {
        roles[Url] = "url";
        roles[Title] = "title";
        roles[Icon] = "icon";
        roles[Created] = "created";
        roles[Folder] = "folder";
    }
    return roles;
}

int BookmarksModel::rowCount(const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    return m_orderedEntries.count();
}

QVariant BookmarksModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) {
        return QVariant();
    }
    const BookmarkEntry& entry = m_orderedEntries.at(index.row());
    switch (role) {
    case Url:
        return entry.url;
    case Title:
        return entry.title;
    case Icon:
        return entry.icon;
    case Created:
        return entry.created;
    case Folder:
        return entry.folder;
    default:
        return QVariant();
    }
}

const QString BookmarksModel::databasePath() const
{
    return m_database.databaseName();
}

void BookmarksModel::setDatabasePath(const QString& path)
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

QStringList BookmarksModel::folders() const
{
    return m_folders.values();
}

int BookmarksModel::addFolder(const QString& folder)
{
    bool insertedNew = false;
    int newFolderId = insertNewFolderInDatabase(folder, &insertedNew);
    if (newFolderId != 0) {
        const bool alreadyKnown = m_folders.contains(newFolderId);
        m_folders.insert(newFolderId, folder);
        if (!alreadyKnown) {
            Q_EMIT folderAdded(folder);
        }
        if (insertedNew && isFileBacked()) {
            m_peerChannel.broadcast();
        }
    }
    return newFolderId;
}

/*!
    Test if a given URL is already bookmarked.

    Return true if the model contains an entry with the same URL,
           false otherwise.
*/
bool BookmarksModel::contains(const QUrl& url) const
{
    return m_urls.contains(url);
}

/*!
    Add a given URL to the list of bookmarks.

    If the URL was previously bookmarked, do nothing.
*/
void BookmarksModel::add(const QUrl& url, const QString& title, const QUrl& icon, const QString& folder)
{
    if (m_urls.contains(url)) {
        qWarning() << "URL already bookmarked:" << url;
    } else {
        beginInsertRows(QModelIndex(), 0, 0);
        BookmarkEntry entry;
        entry.url = url;
        entry.title = title;
        entry.icon = icon;
        entry.created = QDateTime::currentDateTime();
        entry.folder = folder;
        entry.folderId = getFolderId(entry.folder);
        m_urls.insert(url);
        m_orderedEntries.prepend(entry);
        endInsertRows();
        Q_EMIT added(url);
        insertNewEntryInDatabase(entry);
        Q_EMIT rowCountChanged();
    }
}

void BookmarksModel::insertNewEntryInDatabase(const BookmarkEntry& entry)
{
    bool didWrite = false;
    bool remoteChanged = false;
    {
        std::unique_ptr<Morph::FileLockGuard> lock;
        if (!m_lockPath.isEmpty()) {
            lock = std::make_unique<Morph::FileLockGuard>(m_lockPath);
            const qint64 diskVer = Morph::readSqliteUserVersion(m_database);
            remoteChanged = (m_knownVersion >= 0 && diskVer != m_knownVersion);
        }

        m_database.transaction();
        QSqlQuery checkQuery(m_database);
        checkQuery.prepare(QLatin1String("SELECT COUNT(*) FROM bookmarks WHERE url=?;"));
        checkQuery.addBindValue(entry.url.toString());
        const bool existsOnDisk = checkQuery.exec() && checkQuery.next() && checkQuery.value(0).toInt() > 0;

        QSqlQuery query(m_database);
        if (existsOnDisk) {
            query.prepare(QLatin1String("UPDATE bookmarks SET title=?, icon=?, created=?, folderId=? WHERE url=?;"));
            query.addBindValue(entry.title);
            query.addBindValue(entry.icon.toString());
            query.addBindValue(entry.created.toMSecsSinceEpoch());
            query.addBindValue(entry.folderId == 0 ? QVariant() : QVariant(entry.folderId));
            query.addBindValue(entry.url.toString());
        } else {
            query.prepare(QLatin1String("INSERT INTO bookmarks (url, title, icon, created, folderId) "
                                        "VALUES (?, ?, ?, ?, ?);"));
            query.addBindValue(entry.url.toString());
            query.addBindValue(entry.title);
            query.addBindValue(entry.icon.toString());
            query.addBindValue(entry.created.toMSecsSinceEpoch());
            query.addBindValue(!entry.folderId ? QVariant() : QVariant(entry.folderId));
        }
        didWrite = query.exec();
        if (didWrite && isFileBacked()) {
            m_knownVersion = Morph::bumpSqliteUserVersion(m_database);
        }
        m_database.commit();
    }
    if (didWrite && isFileBacked()) {
        m_peerChannel.broadcast();
        scheduleDeferredSyncIfNeeded(remoteChanged);
    }
}

/*!
    Remove a given URL from the list of bookmarks.

    If the URL was not previously bookmarked, do nothing.
*/
void BookmarksModel::remove(const QUrl& url)
{
    if (m_urls.contains(url)) {
        int index = 0;
        Q_FOREACH(BookmarkEntry entry, m_orderedEntries) {
            if (entry.url == url) {
                beginRemoveRows(QModelIndex(), index, index);
                m_orderedEntries.removeAt(index);
                m_urls.remove(url);
                endRemoveRows();
                Q_EMIT removed(url);
                removeExistingEntryFromDatabase(url);
                Q_EMIT rowCountChanged();
                return;
            } else {
                index++;
            }
        };
    } else {
        qWarning() << "Invalid bookmark:" << url;
    }
}

void BookmarksModel::removeExistingEntryFromDatabase(const QUrl& url)
{
    bool didWrite = false;
    bool remoteChanged = false;
    {
        std::unique_ptr<Morph::FileLockGuard> lock;
        if (!m_lockPath.isEmpty()) {
            lock = std::make_unique<Morph::FileLockGuard>(m_lockPath);
            const qint64 diskVer = Morph::readSqliteUserVersion(m_database);
            remoteChanged = (m_knownVersion >= 0 && diskVer != m_knownVersion);
        }

        m_database.transaction();
        QSqlQuery query(m_database);
        static QString deleteStatement = QLatin1String("DELETE FROM bookmarks WHERE url=?;");
        query.prepare(deleteStatement);
        query.addBindValue(url.toString());
        didWrite = query.exec();
        if (didWrite && isFileBacked()) {
            m_knownVersion = Morph::bumpSqliteUserVersion(m_database);
        }
        m_database.commit();
    }
    if (didWrite && isFileBacked()) {
        m_peerChannel.broadcast();
        scheduleDeferredSyncIfNeeded(remoteChanged);
    }
}

void BookmarksModel::update(const QUrl& url, const QString& title, const QString& folder)
{
    if (m_urls.contains(url)) {
        int index = 0;
        Q_FOREACH(BookmarkEntry entry, m_orderedEntries) {
            if (entry.url == url) {
                BookmarkEntry& updatedEntry = m_orderedEntries[index];
                QVector<int> roles;
                if (title != updatedEntry.title) {
                    updatedEntry.title = title;
                    roles << Title;
                }
                if (folder != updatedEntry.folder) {
                    updatedEntry.folder = folder;
                    updatedEntry.folderId = getFolderId(updatedEntry.folder);
                    roles << Folder;
                }
                if (!roles.isEmpty()) {
                    Q_EMIT dataChanged(this->index(index, 0), this->index(index, 0), roles);
                    updateExistingEntryInDatabase(updatedEntry);
                }
                return;
            } else {
                index++;
            }
        };
    } else {
        qWarning() << "Invalid bookmark:" << url;
    }
}

void BookmarksModel::updateExistingEntryInDatabase(const BookmarkEntry& entry)
{
    bool didWrite = false;
    bool remoteChanged = false;
    {
        std::unique_ptr<Morph::FileLockGuard> lock;
        if (!m_lockPath.isEmpty()) {
            lock = std::make_unique<Morph::FileLockGuard>(m_lockPath);
            const qint64 diskVer = Morph::readSqliteUserVersion(m_database);
            remoteChanged = (m_knownVersion >= 0 && diskVer != m_knownVersion);
        }

        m_database.transaction();
        QSqlQuery query(m_database);
        static QString updateStatement = QLatin1String("UPDATE bookmarks SET title=?, "
                                                       "icon=?, created=?, folderId=? "
                                                       "WHERE url=?;");
        query.prepare(updateStatement);
        query.addBindValue(entry.title);
        query.addBindValue(entry.icon.toString());
        query.addBindValue(entry.created.toMSecsSinceEpoch());
        if (entry.folderId == 0) {
            query.addBindValue(QVariant());
        } else {
            query.addBindValue(entry.folderId);
        }
        query.addBindValue(entry.url.toString());
        didWrite = query.exec();
        if (didWrite && isFileBacked()) {
            m_knownVersion = Morph::bumpSqliteUserVersion(m_database);
        }
        m_database.commit();
    }
    if (didWrite && isFileBacked()) {
        m_peerChannel.broadcast();
        scheduleDeferredSyncIfNeeded(remoteChanged);
    }
}

int BookmarksModel::getFolderId(const QString& folder) {
    QHashIterator<int, QString> i(m_folders);
    while (i.hasNext()) {
        i.next();
        if (i.value() == folder) {
            return i.key();
        }
    }

    return addFolder(folder);
}

int BookmarksModel::insertNewFolderInDatabase(const QString& folder, bool *insertedNewOut)
{
    if (insertedNewOut) {
        *insertedNewOut = false;
    }
    std::unique_ptr<Morph::FileLockGuard> lock;
    if (!m_lockPath.isEmpty()) {
        lock = std::make_unique<Morph::FileLockGuard>(m_lockPath);
    }

    QSqlQuery selectQuery(m_database);
    selectQuery.prepare(QLatin1String("SELECT folderId FROM folders WHERE folder=?;"));
    selectQuery.addBindValue(folder);
    if (selectQuery.exec() && selectQuery.next()) {
        return selectQuery.value(0).toInt();
    }

    m_database.transaction();
    QSqlQuery insertQuery(m_database);
    insertQuery.prepare(QLatin1String("INSERT INTO folders (folder) VALUES (?);"));
    insertQuery.addBindValue(folder);
    const bool inserted = insertQuery.exec();
    if (inserted && isFileBacked()) {
        m_knownVersion = Morph::bumpSqliteUserVersion(m_database);
    }
    m_database.commit();

    if (insertedNewOut) {
        *insertedNewOut = inserted;
    }

    QSqlQuery selectAfter(m_database);
    selectAfter.prepare(QLatin1String("SELECT folderId FROM folders WHERE folder=?;"));
    selectAfter.addBindValue(folder);
    if (selectAfter.exec() && selectAfter.next()) {
        return selectAfter.value(0).toInt();
    }

    return 0;
}

void BookmarksModel::syncNow()
{
    syncFromDatabase();
}

void BookmarksModel::syncFromDatabase()
{
    if (!isFileBacked() || !m_database.isOpen()) {
        return;
    }

    QHash<int, QString> diskFolders;
    QList<BookmarkEntry> diskEntries;
    {
        Morph::FileLockGuard lock(m_lockPath);
        const qint64 diskVer = Morph::readSqliteUserVersion(m_database);
        const bool force = m_forceSync;
        m_forceSync = false;
        if (!force && m_knownVersion >= 0 && diskVer == m_knownVersion) {
            return;
        }
        readDatabaseSnapshot(diskFolders, diskEntries, nullptr);
        m_knownVersion = diskVer;
    }

    if (diskEntries == m_orderedEntries && diskFolders == m_folders) {
        return;
    }

    // Notify newly discovered folders before inserting/updating entries so folder models exist.
    QSet<QString> existingFolderNames;
    for (auto it = m_folders.constBegin(); it != m_folders.constEnd(); ++it) {
        existingFolderNames.insert(it.value());
    }
    m_folders = diskFolders;
    for (auto it = m_folders.constBegin(); it != m_folders.constEnd(); ++it) {
        if (!existingFolderNames.contains(it.value())) {
            existingFolderNames.insert(it.value());
            Q_EMIT folderAdded(it.value());
        }
    }

    // Fast path 1: single new bookmark prepended at index 0.
    if (diskEntries.size() == m_orderedEntries.size() + 1 && diskEntries.mid(1) == m_orderedEntries) {
        const BookmarkEntry& addedEntry = diskEntries.first();
        beginInsertRows(QModelIndex(), 0, 0);
        m_urls.insert(addedEntry.url);
        m_orderedEntries.prepend(addedEntry);
        endInsertRows();
        Q_EMIT added(addedEntry.url);
        Q_EMIT rowCountChanged();
        return;
    }

    // Fast path 2: single bookmark removed cleanly.
    if (diskEntries.size() + 1 == m_orderedEntries.size()) {
        int diffIdx = 0;
        while (diffIdx < diskEntries.size() && diskEntries.at(diffIdx) == m_orderedEntries.at(diffIdx)) {
            ++diffIdx;
        }
        if (diskEntries.mid(diffIdx) == m_orderedEntries.mid(diffIdx + 1)) {
            const QUrl removedUrl = m_orderedEntries.at(diffIdx).url;
            beginRemoveRows(QModelIndex(), diffIdx, diffIdx);
            m_orderedEntries.removeAt(diffIdx);
            m_urls.remove(removedUrl);
            endRemoveRows();
            Q_EMIT removed(removedUrl);
            Q_EMIT rowCountChanged();
            return;
        }
    }

    // Fast path 3: in-place field updates while preserving URL order.
    if (diskEntries.size() == m_orderedEntries.size()) {
        bool sameUrls = true;
        for (int i = 0; i < diskEntries.size(); ++i) {
            if (diskEntries.at(i).url != m_orderedEntries.at(i).url) {
                sameUrls = false;
                break;
            }
        }
        if (sameUrls) {
            for (int i = 0; i < diskEntries.size(); ++i) {
                const BookmarkEntry& next = diskEntries.at(i);
                BookmarkEntry& cur = m_orderedEntries[i];
                if (cur == next) {
                    continue;
                }
                QVector<int> roles;
                if (cur.title != next.title) roles << Title;
                if (cur.icon != next.icon) roles << Icon;
                if (cur.created != next.created) roles << Created;
                if (cur.folder != next.folder) roles << Folder;
                cur = next;
                if (!roles.isEmpty()) {
                    Q_EMIT dataChanged(index(i, 0), index(i, 0), roles);
                }
            }
            return;
        }
    }

    // Fallback: full reset for bulk or reordered external changes.
    const QSet<QUrl> oldUrls = m_urls;
    QSet<QUrl> newUrls;
    newUrls.reserve(diskEntries.size());
    for (const BookmarkEntry& entry : diskEntries) {
        newUrls.insert(entry.url);
    }

    beginResetModel();
    m_orderedEntries = std::move(diskEntries);
    m_urls = newUrls;
    endResetModel();

    for (const QUrl& oldUrl : oldUrls) {
        if (!newUrls.contains(oldUrl)) {
            Q_EMIT removed(oldUrl);
        }
    }
    for (const QUrl& newUrl : newUrls) {
        if (!oldUrls.contains(newUrl)) {
            Q_EMIT added(newUrl);
        }
    }
    Q_EMIT rowCountChanged();
}

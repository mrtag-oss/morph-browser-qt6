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

#ifndef __SQLITE_SYNC_UTILS_H__
#define __SQLITE_SYNC_UTILS_H__

#include <QtCore/QtGlobal>
#include <QtCore/QString>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

namespace Morph
{

inline qint64 readSqliteUserVersion(QSqlDatabase &db)
{
    QSqlQuery query(db);
    if (query.exec(QStringLiteral("PRAGMA user_version;")) && query.next()) {
        return query.value(0).toLongLong();
    }
    return 0;
}

inline qint64 bumpSqliteUserVersion(QSqlDatabase &db)
{
    const qint64 nextVersion = qMax<qint64>(1, readSqliteUserVersion(db) + 1);
    QSqlQuery query(db);
    query.exec(QStringLiteral("PRAGMA user_version = %1;").arg(nextVersion));
    return nextVersion;
}

} // namespace Morph

#endif // __SQLITE_SYNC_UTILS_H__

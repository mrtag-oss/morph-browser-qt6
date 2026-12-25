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

#ifndef __SITE_SHORTCUTS_MODEL_H__
#define __SITE_SHORTCUTS_MODEL_H__

#include <QtCore/QAbstractListModel>
#include <QtCore/QDateTime>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>

#include "shared-sync-utils.h"

class SiteShortcutsModel : public QAbstractListModel
{
    Q_OBJECT

    Q_PROPERTY(QString storagePath READ storagePath WRITE setStoragePath NOTIFY storagePathChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY rowCountChanged)

    Q_ENUMS(Roles)

public:
    explicit SiteShortcutsModel(QObject *parent = nullptr);
    ~SiteShortcutsModel() override;

    enum Roles {
        Id = Qt::UserRole + 1,
        Url,
        Title,
        Icon,
        Created
    };

    QHash<int, QByteArray> roleNames() const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;

    QString storagePath() const;
    void setStoragePath(const QString &path);

    Q_INVOKABLE bool containsUrl(const QUrl &url) const;
    Q_INVOKABLE QString idForUrl(const QUrl &url) const;
    Q_INVOKABLE QString add(const QUrl &url,
                            const QString &title,
                            const QUrl &icon = QUrl());
    Q_INVOKABLE bool update(const QString &id,
                            const QUrl &url,
                            const QString &title,
                            const QUrl &icon = QUrl());
    Q_INVOKABLE bool remove(const QString &id);
    Q_INVOKABLE bool removeByUrl(const QUrl &url);
    Q_INVOKABLE bool move(int from, int to);
    Q_INVOKABLE QVariantMap get(int index) const;
    Q_INVOKABLE void syncNow();

Q_SIGNALS:
    void storagePathChanged();
    void rowCountChanged();
    void added(const QString &id, const QUrl &url);
    void updated(const QString &id, const QUrl &url);
    void removed(const QString &id);

private Q_SLOTS:
    void syncFromStorage();

private:
    struct ShortcutEntry {
        QString id;
        QUrl url;
        QString title;
        QUrl icon;
        QDateTime created;

        bool operator==(const ShortcutEntry &other) const {
            return id == other.id
                && url == other.url
                && title == other.title
                && icon == other.icon
                && created == other.created;
        }
    };

    static QUrl normalizeUrl(const QUrl &rawUrl);
    static QUrl normalizeIconUrl(const QUrl &rawIcon, const QUrl &pageUrl);
    static QString sanitizeTitle(const QString &title, const QUrl &pageUrl);

    bool isFileBacked() const;
    QList<ShortcutEntry> readEntriesLocked() const;
    bool writeEntriesLocked(const QList<ShortcutEntry> &entries) const;
    void applyEntries(const QList<ShortcutEntry> &entries);

    QString m_storagePath;
    QString m_lockPath;
    Morph::PeerNotifyChannel m_peerChannel;
    QList<ShortcutEntry> m_entries;
};

#endif // __SITE_SHORTCUTS_MODEL_H__

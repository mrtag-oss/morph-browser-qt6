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

#include "site-shortcuts-model.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QUuid>

namespace {

constexpr int kMaxSiteShortcuts = 64;

QString normalizedCompareKey(const QUrl &url)
{
    if (!url.isValid() || url.isEmpty()) {
        return QString();
    }
    QUrl copy = url;
    copy.setFragment(QString());
    QString s = copy.toString(QUrl::FullyEncoded);
    if (copy.path() == QLatin1String("/") && copy.query().isEmpty()) {
        s.chop(1);
    }
    return s;
}

} // namespace

SiteShortcutsModel::SiteShortcutsModel(QObject *parent)
    : QAbstractListModel(parent)
{
    connect(&m_peerChannel, &Morph::PeerNotifyChannel::notificationReceived,
            this, &SiteShortcutsModel::syncFromStorage);
}

SiteShortcutsModel::~SiteShortcutsModel() = default;

QHash<int, QByteArray> SiteShortcutsModel::roleNames() const
{
    static const QHash<int, QByteArray> roles = {
        { Id, "id" },
        { Url, "url" },
        { Title, "title" },
        { Icon, "icon" },
        { Created, "created" }
    };
    return roles;
}

int SiteShortcutsModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return m_entries.size();
}

QVariant SiteShortcutsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size()) {
        return QVariant();
    }
    const ShortcutEntry &entry = m_entries.at(index.row());
    switch (role) {
    case Id:
        return entry.id;
    case Url:
        return entry.url;
    case Title:
        return entry.title;
    case Icon:
        return entry.icon;
    case Created:
        return entry.created;
    default:
        return QVariant();
    }
}

QString SiteShortcutsModel::storagePath() const
{
    return m_storagePath;
}

void SiteShortcutsModel::setStoragePath(const QString &path)
{
    if (path == m_storagePath) {
        return;
    }
    m_storagePath = path;
    m_peerChannel.stop();
    m_lockPath.clear();

    if (isFileBacked()) {
        const QFileInfo fi(m_storagePath);
        QDir().mkpath(fi.absolutePath());
        Morph::startDatabasePeerChannel(m_peerChannel,
                                        m_storagePath,
                                        QStringLiteral("siteshortcuts"),
                                        &m_lockPath);
        syncFromStorage();
    } else {
        applyEntries({});
    }

    Q_EMIT storagePathChanged();
}

bool SiteShortcutsModel::isFileBacked() const
{
    return !m_storagePath.isEmpty() && m_storagePath != QLatin1String(":memory:");
}

QUrl SiteShortcutsModel::normalizeUrl(const QUrl &rawUrl)
{
    QString raw = rawUrl.toString().trimmed();
    raw.remove(QChar::Null);
    raw.replace(QLatin1Char('\r'), QString());
    raw.replace(QLatin1Char('\n'), QString());
    if (raw.isEmpty()) {
        return QUrl();
    }

    static const QRegularExpression explicitSchemeRe(
        QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*:"));
    static const QRegularExpression hostPortRe(
        QStringLiteral("^[A-Za-z0-9._-]+:[0-9]+([/?#].*)?$"));
    const bool hasExplicitScheme =
        explicitSchemeRe.match(raw).hasMatch()
        && !hostPortRe.match(raw).hasMatch();

    QUrl url;
    if (hasExplicitScheme || raw.startsWith(QLatin1Char('/'))) {
        url = QUrl::fromUserInput(raw);
    } else {
        const QString lower = raw.toLower();
        const bool looksLocal =
            lower == QLatin1String("localhost")
            || lower.startsWith(QLatin1String("localhost:"))
            || lower.startsWith(QLatin1String("localhost/"))
            || lower.startsWith(QLatin1String("127.0.0.1"))
            || lower.startsWith(QLatin1String("[::1]"));
        url = QUrl::fromUserInput(
            (looksLocal ? QStringLiteral("http://") : QStringLiteral("https://")) + raw);
    }

    if (!url.isValid() || url.isEmpty()) {
        return QUrl();
    }
    const QString scheme = url.scheme().toLower();
    if (scheme != QLatin1String("http")
        && scheme != QLatin1String("https")
        && scheme != QLatin1String("file")) {
        return QUrl();
    }
    if ((scheme == QLatin1String("http") || scheme == QLatin1String("https"))
        && url.host().trimmed().isEmpty()) {
        return QUrl();
    }
    return url;
}

QUrl SiteShortcutsModel::normalizeIconUrl(const QUrl &rawIcon, const QUrl &pageUrl)
{
    QString raw = rawIcon.toString().trimmed();
    const QString favPrefix = QStringLiteral("image://favicon/");
    if (raw.startsWith(favPrefix)) {
        raw = raw.mid(favPrefix.size());
    }
    if (!raw.isEmpty()) {
        const QUrl parsed(raw);
        if (parsed.isValid() && !parsed.isEmpty()) {
            const QString scheme = parsed.scheme().toLower();
            if (scheme == QLatin1String("file")
                || scheme == QLatin1String("http")
                || scheme == QLatin1String("https")) {
                return parsed;
            }
        } else if (QFileInfo(raw).isAbsolute() && QFileInfo::exists(raw)) {
            return QUrl::fromLocalFile(raw);
        }
    }

    if ((pageUrl.scheme() == QLatin1String("http")
         || pageUrl.scheme() == QLatin1String("https"))
        && !pageUrl.host().isEmpty()) {
        QUrl rootFavicon;
        rootFavicon.setScheme(pageUrl.scheme());
        rootFavicon.setHost(pageUrl.host());
        if (pageUrl.port() != -1) {
            rootFavicon.setPort(pageUrl.port());
        }
        rootFavicon.setPath(QStringLiteral("/favicon.ico"));
        return rootFavicon;
    }
    return QUrl();
}

QString SiteShortcutsModel::sanitizeTitle(const QString &title, const QUrl &pageUrl)
{
    QString clean = title;
    clean.remove(QChar::Null);
    clean.replace(QLatin1Char('\r'), QLatin1Char(' '));
    clean.replace(QLatin1Char('\n'), QLatin1Char(' '));
    clean = clean.trimmed();
    if (!clean.isEmpty()) {
        return clean;
    }
    QString host = pageUrl.host().trimmed();
    if (host.startsWith(QLatin1String("www."), Qt::CaseInsensitive)) {
        host = host.mid(4);
    }
    if (!host.isEmpty()) {
        return host;
    }
    const QString fname = pageUrl.fileName();
    return fname.isEmpty() ? pageUrl.toString() : fname;
}

QList<SiteShortcutsModel::ShortcutEntry> SiteShortcutsModel::readEntriesLocked() const
{
    QList<ShortcutEntry> list;
    if (!isFileBacked()) {
        return list;
    }
    QFile file(m_storagePath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return list;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray()) {
        return list;
    }

    const QJsonArray arr = doc.array();
    for (const QJsonValue &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QUrl url = normalizeUrl(QUrl(obj.value(QStringLiteral("url")).toString()));
        if (!url.isValid() || url.isEmpty()) {
            continue;
        }
        ShortcutEntry entry;
        entry.id = obj.value(QStringLiteral("id")).toString().trimmed();
        if (entry.id.isEmpty()) {
            entry.id = QStringLiteral("sc-") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
        }
        entry.url = url;
        entry.title = sanitizeTitle(obj.value(QStringLiteral("title")).toString(), url);
        entry.icon = normalizeIconUrl(QUrl(obj.value(QStringLiteral("icon")).toString()), url);
        const QString createdStr = obj.value(QStringLiteral("created")).toString();
        entry.created = QDateTime::fromString(createdStr, Qt::ISODate);
        if (!entry.created.isValid()) {
            entry.created = QDateTime::currentDateTimeUtc();
        }
        list.append(entry);
        if (list.size() >= kMaxSiteShortcuts) {
            break;
        }
    }
    return list;
}

bool SiteShortcutsModel::writeEntriesLocked(const QList<ShortcutEntry> &entries) const
{
    if (!isFileBacked()) {
        return true;
    }
    const QFileInfo fi(m_storagePath);
    QDir().mkpath(fi.absolutePath());

    QJsonArray arr;
    for (const ShortcutEntry &entry : entries) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), entry.id);
        obj.insert(QStringLiteral("url"), entry.url.toString(QUrl::FullyEncoded));
        obj.insert(QStringLiteral("title"), entry.title);
        obj.insert(QStringLiteral("icon"), entry.icon.toString());
        obj.insert(QStringLiteral("created"), entry.created.toUTC().toString(Qt::ISODate));
        arr.append(obj);
    }

    QSaveFile out(m_storagePath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    out.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    return out.commit();
}

void SiteShortcutsModel::applyEntries(const QList<ShortcutEntry> &entries)
{
    if (m_entries == entries) {
        return;
    }
    const int oldCount = m_entries.size();
    beginResetModel();
    m_entries = entries;
    endResetModel();
    if (oldCount != m_entries.size()) {
        Q_EMIT rowCountChanged();
    }
}

void SiteShortcutsModel::syncFromStorage()
{
    if (!isFileBacked()) {
        return;
    }
    Morph::FileLockGuard guard(m_lockPath);
    const QList<ShortcutEntry> loaded = readEntriesLocked();
    applyEntries(loaded);
}

void SiteShortcutsModel::syncNow()
{
    syncFromStorage();
}

bool SiteShortcutsModel::containsUrl(const QUrl &url) const
{
    return !idForUrl(url).isEmpty();
}

QString SiteShortcutsModel::idForUrl(const QUrl &url) const
{
    const QUrl normalized = normalizeUrl(url);
    const QString key = normalizedCompareKey(normalized);
    if (key.isEmpty()) {
        return QString();
    }
    for (const ShortcutEntry &entry : m_entries) {
        if (normalizedCompareKey(entry.url) == key) {
            return entry.id;
        }
    }
    return QString();
}

QString SiteShortcutsModel::add(const QUrl &url, const QString &title, const QUrl &icon)
{
    const QUrl normalized = normalizeUrl(url);
    if (!normalized.isValid() || normalized.isEmpty()) {
        return QString();
    }

    const QString cleanTitle = sanitizeTitle(title, normalized);
    const QUrl cleanIcon = normalizeIconUrl(icon, normalized);
    const QString targetKey = normalizedCompareKey(normalized);

    QString resultId;
    bool wasUpdate = false;
    {
        Morph::FileLockGuard guard(m_lockPath);
        QList<ShortcutEntry> entries = isFileBacked() ? readEntriesLocked() : m_entries;

        for (ShortcutEntry &existing : entries) {
            if (normalizedCompareKey(existing.url) == targetKey) {
                existing.url = normalized;
                existing.title = cleanTitle;
                if (!icon.isEmpty() || existing.icon.isEmpty()) {
                    existing.icon = cleanIcon;
                }
                resultId = existing.id;
                wasUpdate = true;
                break;
            }
        }

        if (!wasUpdate) {
            if (entries.size() >= kMaxSiteShortcuts) {
                return QString();
            }
            ShortcutEntry entry;
            entry.id = QStringLiteral("sc-") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
            entry.url = normalized;
            entry.title = cleanTitle;
            entry.icon = cleanIcon;
            entry.created = QDateTime::currentDateTimeUtc();
            resultId = entry.id;
            entries.append(entry);
        }

        if (!writeEntriesLocked(entries)) {
            return QString();
        }
        applyEntries(entries);
    }

    if (isFileBacked()) {
        m_peerChannel.broadcast();
    }
    if (wasUpdate) {
        Q_EMIT updated(resultId, normalized);
    } else {
        Q_EMIT added(resultId, normalized);
    }
    return resultId;
}

bool SiteShortcutsModel::update(const QString &id,
                                const QUrl &url,
                                const QString &title,
                                const QUrl &icon)
{
    const QString cleanId = id.trimmed();
    const QUrl normalized = normalizeUrl(url);
    if (cleanId.isEmpty() || !normalized.isValid() || normalized.isEmpty()) {
        return false;
    }

    const QString cleanTitle = sanitizeTitle(title, normalized);
    bool found = false;
    {
        Morph::FileLockGuard guard(m_lockPath);
        QList<ShortcutEntry> entries = isFileBacked() ? readEntriesLocked() : m_entries;
        for (ShortcutEntry &entry : entries) {
            if (entry.id == cleanId) {
                const bool hostChanged = (entry.url.host() != normalized.host());
                entry.url = normalized;
                entry.title = cleanTitle;
                if (!icon.isEmpty()) {
                    entry.icon = normalizeIconUrl(icon, normalized);
                } else if (hostChanged || entry.icon.isEmpty()) {
                    entry.icon = normalizeIconUrl(QUrl(), normalized);
                }
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
        if (!writeEntriesLocked(entries)) {
            return false;
        }
        applyEntries(entries);
    }

    if (isFileBacked()) {
        m_peerChannel.broadcast();
    }
    Q_EMIT updated(cleanId, normalized);
    return true;
}

bool SiteShortcutsModel::remove(const QString &id)
{
    const QString cleanId = id.trimmed();
    if (cleanId.isEmpty()) {
        return false;
    }

    bool removedItem = false;
    {
        Morph::FileLockGuard guard(m_lockPath);
        QList<ShortcutEntry> entries = isFileBacked() ? readEntriesLocked() : m_entries;
        for (int i = 0; i < entries.size(); ++i) {
            if (entries.at(i).id == cleanId) {
                entries.removeAt(i);
                removedItem = true;
                break;
            }
        }
        if (!removedItem) {
            return false;
        }
        if (!writeEntriesLocked(entries)) {
            return false;
        }
        applyEntries(entries);
    }

    if (isFileBacked()) {
        m_peerChannel.broadcast();
    }
    Q_EMIT removed(cleanId);
    return true;
}

bool SiteShortcutsModel::removeByUrl(const QUrl &url)
{
    const QString id = idForUrl(url);
    return id.isEmpty() ? false : remove(id);
}

bool SiteShortcutsModel::move(int from, int to)
{
    bool moved = false;
    {
        Morph::FileLockGuard guard(m_lockPath);
        QList<ShortcutEntry> entries = isFileBacked() ? readEntriesLocked() : m_entries;
        if (from < 0 || from >= entries.size() || to < 0 || to >= entries.size() || from == to) {
            return false;
        }
        entries.move(from, to);
        if (!writeEntriesLocked(entries)) {
            return false;
        }
        applyEntries(entries);
        moved = true;
    }
    if (moved && isFileBacked()) {
        m_peerChannel.broadcast();
    }
    return moved;
}

QVariantMap SiteShortcutsModel::get(int index) const
{
    QVariantMap map;
    if (index < 0 || index >= m_entries.size()) {
        return map;
    }
    const ShortcutEntry &entry = m_entries.at(index);
    map.insert(QStringLiteral("id"), entry.id);
    map.insert(QStringLiteral("url"), entry.url);
    map.insert(QStringLiteral("title"), entry.title);
    map.insert(QStringLiteral("icon"), entry.icon);
    map.insert(QStringLiteral("created"), entry.created);
    return map;
}

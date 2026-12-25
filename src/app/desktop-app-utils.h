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

#ifndef __DESKTOP_APP_UTILS_H__
#define __DESKTOP_APP_UTILS_H__

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QTextStream>
#include <QUrl>

namespace Morph
{

struct DesktopAppEntry
{
    QString id;          // completeBaseName (e.g. "org.kde.kmail2")
    QString desktopId;   // fileName (e.g. "org.kde.kmail2.desktop")
    QString desktopFile; // full filesystem path
    QString name;        // localized display Name
    QString iconName;    // Icon= key
    QString execLine;    // Exec= key
    QStringList mimeTypes;
    bool noDisplay = false;
};

/**
 * Returns XDG desktop application directories ordered by decreasing priority.
 */
inline QStringList desktopSearchDirs()
{
    QStringList candidates;

    const QString xdgDataHome = qEnvironmentVariable("XDG_DATA_HOME");
    const QString dataHome = xdgDataHome.isEmpty()
        ? QDir::homePath() + QStringLiteral("/.local/share")
        : xdgDataHome;
    candidates.append(dataHome + QStringLiteral("/applications"));

    const QString xdgDataDirs = qEnvironmentVariable("XDG_DATA_DIRS");
    const QStringList dataDirs = xdgDataDirs.isEmpty()
        ? QStringList{ QStringLiteral("/usr/local/share"), QStringLiteral("/usr/share") }
        : xdgDataDirs.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &dir : dataDirs) {
        candidates.append(QDir::cleanPath(dir + QStringLiteral("/applications")));
    }

    candidates.append(QStringLiteral("/usr/local/share/applications"));
    candidates.append(QStringLiteral("/usr/share/applications"));
    candidates.append(QStringLiteral("/var/lib/snapd/desktop/applications"));
    candidates.append(QStringLiteral("/var/lib/flatpak/exports/share/applications"));

    QStringList unique;
    QSet<QString> seen;
    for (const QString &dir : candidates) {
        const QString clean = QDir::cleanPath(dir);
        if (!clean.isEmpty() && !seen.contains(clean)) {
            seen.insert(clean);
            unique.append(clean);
        }
    }
    return unique;
}

inline bool parseDesktopBool(const QString &value)
{
    return value.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0
        || value == QLatin1String("1");
}

inline bool showInCurrentDesktop(const QString &onlyShowIn, const QString &notShowIn)
{
    const QString env = qEnvironmentVariable("XDG_CURRENT_DESKTOP");
    const QStringList desktops = env.isEmpty()
        ? QStringList{ QStringLiteral("Lomiri") }
        : env.split(QLatin1Char(':'), Qt::SkipEmptyParts);

    if (!onlyShowIn.isEmpty()) {
        const QStringList allowed = onlyShowIn.split(QLatin1Char(';'), Qt::SkipEmptyParts);
        bool match = false;
        for (const QString &d : desktops) {
            if (allowed.contains(d, Qt::CaseInsensitive)) {
                match = true;
                break;
            }
        }
        if (!match) {
            return false;
        }
    }
    if (!notShowIn.isEmpty()) {
        const QStringList blocked = notShowIn.split(QLatin1Char(';'), Qt::SkipEmptyParts);
        for (const QString &d : desktops) {
            if (blocked.contains(d, Qt::CaseInsensitive)) {
                return false;
            }
        }
    }
    return true;
}

inline bool isExecutableAvailable(const QString &exe)
{
    if (exe.isEmpty()) {
        return false;
    }
    if (exe.contains(QLatin1Char('/'))) {
        const QFileInfo info(exe);
        return info.exists() && info.isExecutable();
    }
    return !QStandardPaths::findExecutable(exe).isEmpty();
}

/**
 * Splits a freedesktop Exec= command string honoring quotes and escapes.
 */
inline QStringList splitExecLine(const QString &execLine)
{
    QStringList tokens;
    QString current;
    bool inSingleQuote = false;
    bool inDoubleQuote = false;
    bool escaped = false;

    for (const QChar ch : execLine) {
        if (escaped) {
            current.append(ch);
            escaped = false;
            continue;
        }
        if (ch == QLatin1Char('\\') && !inSingleQuote) {
            escaped = true;
            continue;
        }
        if (ch == QLatin1Char('\'') && !inDoubleQuote) {
            inSingleQuote = !inSingleQuote;
            continue;
        }
        if (ch == QLatin1Char('"') && !inSingleQuote) {
            inDoubleQuote = !inDoubleQuote;
            continue;
        }
        if (ch.isSpace() && !inSingleQuote && !inDoubleQuote) {
            if (!current.isEmpty()) {
                tokens.append(current);
                current.clear();
            }
            continue;
        }
        current.append(ch);
    }
    if (!current.isEmpty()) {
        tokens.append(current);
    }
    return tokens;
}

inline QString normalizedDesktopDedupeKey(const QString &idOrDesktop)
{
    QString key = idOrDesktop.toLower();
    if (key.endsWith(QLatin1String(".desktop"))) {
        key.chop(8);
    }
    key.remove(QRegularExpression(QStringLiteral("^lomiri-")));
    // Map snap prefix "thunderbird_thunderbird" -> "thunderbird"
    const int underscore = key.indexOf(QLatin1Char('_'));
    if (underscore > 0 && key.left(underscore) == key.mid(underscore + 1)) {
        key = key.left(underscore);
    }
    return key;
}

inline bool isSelfDesktopId(const QString &idOrDesktop)
{
    QString lower = idOrDesktop.toLower();
    if (lower.endsWith(QLatin1String(".desktop"))) {
        lower.chop(8);
    }
    return lower == QLatin1String("morph-browser")
        || lower == QLatin1String("morph-browser-default")
        || lower == QLatin1String("morph-browser-qt6")
        || lower.startsWith(QLatin1String("morph-browser-qt6-win-"))
        || lower.startsWith(QLatin1String("morph-browser."))
        || lower == QLatin1String("webapp-container");
}

/**
 * Parses a freedesktop .desktop file into DesktopAppEntry.
 */
inline bool parseDesktopFile(const QString &filePath,
                             DesktopAppEntry &outEntry,
                             bool allowNoDisplay = false,
                             bool ignoreShowIn = false)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }

    const QString fullLocale = QLocale().name();
    const QString langOnly = fullLocale.section(QLatin1Char('_'), 0, 0);

    bool inDesktopEntry = false;
    QString type;
    QString name;
    QString nameLang;
    QString nameFullLocale;
    QString execLine;
    QString tryExec;
    QString iconName;
    QString onlyShowIn;
    QString notShowIn;
    QStringList mimeTypes;
    bool noDisplay = false;
    bool hidden = false;
    bool terminal = false;

    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (line.startsWith(QLatin1Char('['))) {
            if (line == QLatin1String("[Desktop Entry]")) {
                inDesktopEntry = true;
                continue;
            }
            if (inDesktopEntry) {
                break; // Do not leak [Desktop Action ...] keys into main entry.
            }
            continue;
        }
        if (!inDesktopEntry) {
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) {
            continue;
        }
        const QString key = line.left(eq).trimmed();
        const QString val = line.mid(eq + 1).trimmed();

        if (key == QLatin1String("Type")) {
            type = val;
        } else if (key == QLatin1String("NoDisplay")) {
            noDisplay = parseDesktopBool(val);
        } else if (key == QLatin1String("Hidden")) {
            hidden = parseDesktopBool(val);
        } else if (key == QLatin1String("Terminal")) {
            terminal = parseDesktopBool(val);
        } else if (key == QLatin1String("OnlyShowIn")) {
            onlyShowIn = val;
        } else if (key == QLatin1String("NotShowIn")) {
            notShowIn = val;
        } else if (key == QLatin1String("Name")) {
            name = val;
        } else if (!fullLocale.isEmpty() && key == QStringLiteral("Name[%1]").arg(fullLocale)) {
            nameFullLocale = val;
        } else if (!langOnly.isEmpty() && key == QStringLiteral("Name[%1]").arg(langOnly)) {
            nameLang = val;
        } else if (key == QLatin1String("Exec")) {
            execLine = val;
        } else if (key == QLatin1String("TryExec")) {
            tryExec = val;
        } else if (key == QLatin1String("Icon")) {
            iconName = val;
        } else if (key == QLatin1String("MimeType")) {
            mimeTypes = val.split(QLatin1Char(';'), Qt::SkipEmptyParts);
            for (QString &m : mimeTypes) {
                m = m.trimmed().toLower();
            }
        }
    }

    if (type != QLatin1String("Application") || hidden || terminal) {
        return false;
    }
    if (!allowNoDisplay && noDisplay) {
        return false;
    }
    if (!ignoreShowIn && !showInCurrentDesktop(onlyShowIn, notShowIn)) {
        return false;
    }
    if (!tryExec.isEmpty() && !isExecutableAvailable(tryExec)) {
        return false;
    }
    const QStringList execTokens = splitExecLine(execLine);
    if (execTokens.isEmpty()) {
        return false;
    }
    int cmdIdx = 0;
    if (QFileInfo(execTokens.first()).fileName() == QLatin1String("env")) {
        cmdIdx = 1;
        while (cmdIdx < execTokens.size() && execTokens[cmdIdx].contains(QLatin1Char('='))) {
            ++cmdIdx;
        }
    }
    if (cmdIdx >= execTokens.size() || !isExecutableAvailable(execTokens[cmdIdx])) {
        return false;
    }

    const QString effectiveName = !nameFullLocale.isEmpty() ? nameFullLocale
                                : (!nameLang.isEmpty() ? nameLang : name);
    if (effectiveName.isEmpty()) {
        return false;
    }

    const QFileInfo fi(filePath);
    outEntry.id = fi.completeBaseName();
    outEntry.desktopId = fi.fileName();
    outEntry.desktopFile = filePath;
    outEntry.name = effectiveName;
    outEntry.iconName = iconName;
    outEntry.execLine = execLine;
    outEntry.mimeTypes = mimeTypes;
    outEntry.noDisplay = noDisplay;
    return true;
}

/**
 * Loads valid .desktop application entries across XDG search paths, keeping the
 * highest-priority file for each desktopId.
 */
inline QList<DesktopAppEntry> loadDesktopEntries(bool includeNoDisplay = false)
{
    QList<DesktopAppEntry> entries;
    QSet<QString> seenDesktopIds;

    for (const QString &dirPath : desktopSearchDirs()) {
        QDir dir(dirPath);
        if (!dir.exists()) {
            continue;
        }
        const QStringList files = dir.entryList({ QStringLiteral("*.desktop") },
                                                QDir::Files | QDir::Readable,
                                                QDir::Name);
        for (const QString &fileName : files) {
            if (seenDesktopIds.contains(fileName)) {
                continue;
            }
            DesktopAppEntry entry;
            if (!parseDesktopFile(dir.filePath(fileName), entry, includeNoDisplay)) {
                continue;
            }
            seenDesktopIds.insert(fileName);
            entries.append(entry);
        }
    }
    return entries;
}

/**
 * Finds the highest-priority .desktop entry matching desktopId across XDG search
 * paths, optionally including NoDisplay and NotShowIn entries.
 */
inline bool findDesktopEntryById(const QString &desktopId,
                                 DesktopAppEntry &outEntry,
                                 bool allowNoDisplay = false,
                                 bool ignoreShowIn = false)
{
    const QString target = desktopId.trimmed();
    if (target.isEmpty()) {
        return false;
    }
    for (const QString &dirPath : desktopSearchDirs()) {
        QDir dir(dirPath);
        if (!dir.exists()) {
            continue;
        }
        const QString direct = dir.filePath(target);
        if (QFileInfo::exists(direct)
            && parseDesktopFile(direct, outEntry, allowNoDisplay, ignoreShowIn)) {
            return true;
        }
        const QStringList files = dir.entryList({ QStringLiteral("*.desktop") },
                                                QDir::Files | QDir::Readable,
                                                QDir::Name);
        for (const QString &fileName : files) {
            if (fileName.compare(target, Qt::CaseInsensitive) == 0) {
                if (parseDesktopFile(dir.filePath(fileName), outEntry, allowNoDisplay, ignoreShowIn)) {
                    return true;
                }
                return false;
            }
        }
    }
    return false;
}

/**
 * Expands freedesktop field codes (%u, %U, %f, %F, %c, %k, ...) for launching a desktop app.
 */
inline QStringList expandDesktopExecArgs(const QString &execLine,
                                         const QString &appName,
                                         const QString &desktopFile,
                                         const QStringList &uriArgs,
                                         const QStringList &fileArgs,
                                         QString &programOut)
{
    QStringList tokens = splitExecLine(execLine);
    if (tokens.isEmpty()) {
        programOut.clear();
        return {};
    }

    programOut = tokens.takeFirst();
    QStringList args;
    bool expandedTarget = false;
    for (const QString &tok : tokens) {
        if (tok == QLatin1String("%u")) {
            if (!uriArgs.isEmpty()) {
                args.append(uriArgs.first());
            }
            expandedTarget = true;
        } else if (tok == QLatin1String("%U")) {
            args.append(uriArgs);
            expandedTarget = true;
        } else if (tok == QLatin1String("%f")) {
            if (!fileArgs.isEmpty()) {
                args.append(fileArgs.first());
            }
            expandedTarget = true;
        } else if (tok == QLatin1String("%F")) {
            args.append(fileArgs);
            expandedTarget = true;
        } else if (tok == QLatin1String("%c")) {
            args.append(appName);
        } else if (tok == QLatin1String("%k")) {
            args.append(desktopFile);
        } else if (tok == QLatin1String("%i") || tok == QLatin1String("%m")
                   || tok == QLatin1String("%d") || tok == QLatin1String("%D")
                   || tok == QLatin1String("%n") || tok == QLatin1String("%N")
                   || tok == QLatin1String("%v")) {
            continue;
        } else {
            args.append(tok);
        }
    }

    if (!expandedTarget && !uriArgs.isEmpty()) {
        args.append(uriArgs);
    }
    return args;
}

/**
 * Resolves a .desktop Icon= specification to a file:// URL usable by Qt Quick Image.
 */
inline QString resolveDesktopIconUrl(const QString &iconName)
{
    if (iconName.isEmpty()) {
        return QString();
    }

    const QFileInfo directInfo(iconName);
    if (directInfo.isAbsolute() && directInfo.exists() && directInfo.isFile()) {
        return QUrl::fromLocalFile(directInfo.canonicalFilePath()).toString();
    }

    QStringList iconRoots;
    const QString xdgDataHome = qEnvironmentVariable("XDG_DATA_HOME");
    const QString dataHome = xdgDataHome.isEmpty()
        ? QDir::homePath() + QStringLiteral("/.local/share")
        : xdgDataHome;
    iconRoots.append(dataHome + QStringLiteral("/icons"));
    iconRoots.append(QDir::homePath() + QStringLiteral("/.icons"));

    const QString xdgDataDirs = qEnvironmentVariable("XDG_DATA_DIRS");
    const QStringList dataDirs = xdgDataDirs.isEmpty()
        ? QStringList{ QStringLiteral("/usr/local/share"), QStringLiteral("/usr/share") }
        : xdgDataDirs.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &dir : dataDirs) {
        iconRoots.append(QDir::cleanPath(dir + QStringLiteral("/icons")));
    }
    iconRoots.append(QStringLiteral("/usr/share/icons"));
    iconRoots.append(QStringLiteral("/usr/share/pixmaps"));

    QStringList themes;
    const QString activeTheme = QIcon::themeName();
    if (!activeTheme.isEmpty()) {
        themes.append(activeTheme);
    }
    themes << QStringLiteral("breeze")
           << QStringLiteral("Yaru")
           << QStringLiteral("hicolor")
           << QStringLiteral("Adwaita")
           << QStringLiteral("Humanity");
    themes.removeDuplicates();

    static const QStringList sizes = {
        QStringLiteral("256x256"),
        QStringLiteral("128x128"),
        QStringLiteral("64x64"),
        QStringLiteral("48x48"),
        QStringLiteral("scalable"),
        QStringLiteral("32x32")
    };
    static const QStringList contexts = {
        QStringLiteral("apps"),
        QStringLiteral("mimetypes"),
        QStringLiteral("places"),
        QStringLiteral("actions")
    };
    static const QStringList extensions = {
        QStringLiteral(".png"),
        QStringLiteral(".svg"),
        QStringLiteral(".xpm")
    };

    const bool hasExt = iconName.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)
        || iconName.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive)
        || iconName.endsWith(QLatin1String(".xpm"), Qt::CaseInsensitive);

    QSet<QString> seenRoots;
    for (const QString &root : iconRoots) {
        const QString cleanRoot = QDir::cleanPath(root);
        if (seenRoots.contains(cleanRoot) || !QFileInfo::exists(cleanRoot)) {
            continue;
        }
        seenRoots.insert(cleanRoot);

        // Direct files in icons/ or pixmaps/
        if (hasExt) {
            const QString direct = cleanRoot + QLatin1Char('/') + iconName;
            if (QFileInfo::exists(direct)) {
                return QUrl::fromLocalFile(direct).toString();
            }
        } else {
            for (const QString &ext : extensions) {
                const QString direct = cleanRoot + QLatin1Char('/') + iconName + ext;
                if (QFileInfo::exists(direct)) {
                    return QUrl::fromLocalFile(direct).toString();
                }
            }
        }

        for (const QString &theme : themes) {
            const QString themeDir = cleanRoot + QLatin1Char('/') + theme;
            if (!QFileInfo::exists(themeDir)) {
                continue;
            }
            for (const QString &size : sizes) {
                for (const QString &ctx : contexts) {
                    const QString base = themeDir + QLatin1Char('/') + size
                        + QLatin1Char('/') + ctx + QLatin1Char('/') + iconName;
                    if (hasExt) {
                        if (QFileInfo::exists(base)) {
                            return QUrl::fromLocalFile(base).toString();
                        }
                    } else {
                        for (const QString &ext : extensions) {
                            const QString candidate = base + ext;
                            if (QFileInfo::exists(candidate)) {
                                return QUrl::fromLocalFile(candidate).toString();
                            }
                        }
                    }
                }
            }
        }
    }
    return QString();
}

} // namespace Morph

#endif // __DESKTOP_APP_UTILS_H__

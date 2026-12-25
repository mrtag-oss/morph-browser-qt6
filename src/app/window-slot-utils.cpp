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

#include "window-slot-utils.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <chrono>
#include <unistd.h>

namespace Morph
{

namespace
{

const QRegularExpression &secondaryDesktopRegex()
{
    static const QRegularExpression re(
        QStringLiteral("^morph-browser-qt6-win-([0-9]+)\\.desktop$"));
    return re;
}

QString sanitizeDesktopValue(const QString &value)
{
    QString out = value;
    out.remove(QChar::Null);
    out.replace(QLatin1Char('\r'), QLatin1Char(' '));
    out.replace(QLatin1Char('\n'), QLatin1Char(' '));
    return out.trimmed();
}

bool flagConsumesNextArgument(const QString &arg)
{
    return arg == QLatin1String("-platform")
        || arg == QLatin1String("--platform")
        || arg == QLatin1String("-platformtheme")
        || arg == QLatin1String("-qwindowgeometry")
        || arg == QLatin1String("-qwindowtitle")
        || arg == QLatin1String("-desktop_file_hint")
        || arg == QLatin1String("--desktop_file_hint")
        || arg == QLatin1String("--app-id")
        || arg == QLatin1String("--window-slot")
        || arg == QLatin1String("--inspector")
        || arg == QLatin1String("--tab-handoff")
        || arg == QLatin1String("--tab-attach");
}

} // namespace

QString resolveDataHome()
{
    QString dataHome = QString::fromLocal8Bit(qgetenv("XDG_DATA_HOME"));
    if (dataHome.isEmpty()) {
        const QByteArray home = qgetenv("HOME");
        if (!home.isEmpty()) {
            dataHome = QString::fromLocal8Bit(home) + QStringLiteral("/.local/share");
        }
    }
    return dataHome;
}

QString resolveDesktopExecTarget(const QString &exePath, const QString &exeDir)
{
    QString execTarget = exePath;
    if (!exeDir.isEmpty()) {
        const QFileInfo portableRunner(exeDir + QStringLiteral("/../run.sh"));
        if (portableRunner.exists() && portableRunner.isFile()
            && portableRunner.isExecutable()) {
            const QString canonRunner = portableRunner.canonicalFilePath();
            if (!canonRunner.isEmpty()) {
                execTarget = canonRunner;
            }
        }
    }
    return execTarget;
}

QString resolveWebappDesktopExecTarget(const QString &exePath, const QString &exeDir)
{
    Q_UNUSED(exePath);
    if (!exeDir.isEmpty()) {
        const QFileInfo portableRunner(exeDir + QStringLiteral("/../run-webapp.sh"));
        if (portableRunner.exists() && portableRunner.isFile()
            && portableRunner.isExecutable()) {
            const QString canon = portableRunner.canonicalFilePath();
            if (!canon.isEmpty()) {
                return canon;
            }
        }

        const QFileInfo siblingContainer(exeDir + QStringLiteral("/webapp-container"));
        if (siblingContainer.exists() && siblingContainer.isFile()
            && siblingContainer.isExecutable()) {
            const QString canon = siblingContainer.canonicalFilePath();
            return canon.isEmpty() ? siblingContainer.absoluteFilePath() : canon;
        }

        const QFileInfo buildSiblingContainer(
            exeDir + QStringLiteral("/../webcontainer/webapp-container"));
        if (buildSiblingContainer.exists() && buildSiblingContainer.isFile()
            && buildSiblingContainer.isExecutable()) {
            const QString canon = buildSiblingContainer.canonicalFilePath();
            return canon.isEmpty() ? buildSiblingContainer.absoluteFilePath() : canon;
        }
    }

    const QString fromPath = QStandardPaths::findExecutable(QStringLiteral("webapp-container"));
    return fromPath;
}

QString quoteDesktopExecArg(const QString &arg)
{
    QString sanitized = sanitizeDesktopValue(arg);
    // Freedesktop Desktop Entry Spec: literal '%' in Exec= must be doubled to '%%'.
    sanitized.replace(QLatin1Char('%'), QStringLiteral("%%"));

    bool needsQuotes = sanitized.isEmpty();
    for (const QChar ch : sanitized) {
        if (ch.isSpace() || ch == QLatin1Char('"') || ch == QLatin1Char('\'')
            || ch == QLatin1Char('\\') || ch == QLatin1Char('$')
            || ch == QLatin1Char('`') || ch == QLatin1Char('>')
            || ch == QLatin1Char('<') || ch == QLatin1Char('~')
            || ch == QLatin1Char('|') || ch == QLatin1Char('&')
            || ch == QLatin1Char(';') || ch == QLatin1Char('*')
            || ch == QLatin1Char('?') || ch == QLatin1Char('#')
            || ch == QLatin1Char('(') || ch == QLatin1Char(')')) {
            needsQuotes = true;
            break;
        }
    }
    if (!needsQuotes) {
        return sanitized;
    }
    QString escaped = sanitized;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    escaped.replace(QLatin1Char('$'), QStringLiteral("\\$"));
    escaped.replace(QLatin1Char('`'), QStringLiteral("\\`"));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString siteShortcutDesktopId(const QUrl &url, const QString &title)
{
    QString seed = url.host().trimmed().toLower();
    if (seed.isEmpty()) {
        seed = title.trimmed().toLower();
    }
    QString slug;
    slug.reserve(32);
    bool lastDash = false;
    for (const QChar ch : seed) {
        if ((ch >= QLatin1Char('a') && ch <= QLatin1Char('z'))
            || (ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))) {
            slug.append(ch);
            lastDash = false;
        } else if (!lastDash && !slug.isEmpty()) {
            slug.append(QLatin1Char('-'));
            lastDash = true;
        }
        if (slug.size() >= 12) {
            break;
        }
    }
    while (slug.endsWith(QLatin1Char('-'))) {
        slug.chop(1);
    }
    if (slug.isEmpty()) {
        slug = QStringLiteral("site");
    }

    const QString canonicalUrl = url.toString(QUrl::FullyEncoded);
    const QByteArray digest = QCryptographicHash::hash(
        canonicalUrl.toUtf8(), QCryptographicHash::Sha256).toHex().left(8);
    return QStringLiteral("morph-shortcut-%1-%2")
        .arg(slug, QString::fromLatin1(digest));
}

QString writeSiteShortcutDesktopEntry(const QString &appsDir,
                                      const QString &shortcutId,
                                      const QString &title,
                                      const QUrl &url,
                                      const QString &execLine,
                                      const QString &iconPath,
                                      bool openAsWindow)
{
    const QString cleanId = sanitizeDesktopValue(shortcutId);
    const QString cleanTitle = sanitizeDesktopValue(title);
    const QString cleanUrl = sanitizeDesktopValue(url.toString(QUrl::FullyEncoded));
    const QString cleanExec = sanitizeDesktopValue(execLine);
    const QString cleanIcon = sanitizeDesktopValue(iconPath);

    if (appsDir.isEmpty() || cleanId.isEmpty() || cleanTitle.isEmpty()
        || cleanUrl.isEmpty() || cleanExec.isEmpty()) {
        return QString();
    }
    if (!isOwnSiteShortcutDesktopHintCStr(cleanId.toUtf8().constData())) {
        return QString();
    }

    QDir dir(appsDir);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        return QString();
    }

    const QString fileName = cleanId.endsWith(QLatin1String(".desktop"))
        ? cleanId
        : (cleanId + QStringLiteral(".desktop"));
    const QString desktopPath = dir.filePath(fileName);
    const QString effectiveIcon = cleanIcon.isEmpty()
        ? QStringLiteral("morph-browser")
        : cleanIcon;
    const QString wmClass = openAsWindow
        ? (cleanId.endsWith(QLatin1String(".desktop")) ? cleanId.chopped(8) : cleanId)
        : QStringLiteral("morph-browser");
    const QString modeStr = openAsWindow
        ? QStringLiteral("window")
        : QStringLiteral("tab");

    QString content;
    content += QStringLiteral("[Desktop Entry]\n");
    content += QStringLiteral("Version=1.0\n");
    content += QStringLiteral("Name=%1\n").arg(cleanTitle);
    content += QStringLiteral("Comment=%1\n").arg(cleanUrl);
    content += QStringLiteral("Type=Application\n");
    content += QStringLiteral("Icon=%1\n").arg(effectiveIcon);
    content += QStringLiteral("Exec=%1\n").arg(cleanExec);
    content += QStringLiteral("Terminal=false\n");
    content += QStringLiteral("Categories=Network;WebBrowser;\n");
    content += QStringLiteral("StartupNotify=true\n");
    content += QStringLiteral("StartupWMClass=%1\n").arg(wmClass);
    content += QStringLiteral("X-Morph-Site-Shortcut=true\n");
    content += QStringLiteral("X-Morph-Shortcut-Id=%1\n")
        .arg(cleanId.endsWith(QLatin1String(".desktop")) ? cleanId.chopped(8) : cleanId);
    content += QStringLiteral("X-Morph-Shortcut-Url=%1\n").arg(cleanUrl);
    content += QStringLiteral("X-Morph-Shortcut-Mode=%1\n").arg(modeStr);

    QSaveFile outFile(desktopPath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return QString();
    }
    outFile.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                           | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    const QByteArray utf8 = content.toUtf8();
    if (outFile.write(utf8) != utf8.size() || !outFile.commit()) {
        return QString();
    }
    return desktopPath;
}

bool isOwnSiteShortcutDesktopHintCStr(const char *value)
{
    if (!value || !*value) {
        return false;
    }
    const char *slash = std::strrchr(value, '/');
    const char *base = slash ? (slash + 1) : value;
    static constexpr char kPrefix[] = "morph-shortcut-";
    static constexpr size_t kPrefixLen = sizeof(kPrefix) - 1;
    if (std::strncmp(base, kPrefix, kPrefixLen) != 0) {
        return false;
    }
    const char *p = base + kPrefixLen;
    if (*p == '\0' || *p == '.') {
        return false;
    }
    bool prevDot = false;
    while (*p != '\0') {
        const char c = *p;
        const bool ok = (c >= 'a' && c <= 'z')
            || (c >= '0' && c <= '9')
            || c == '-' || c == '_' || c == '.';
        if (!ok) {
            return false;
        }
        if (c == '.' && prevDot) {
            return false;
        }
        prevDot = (c == '.');
        ++p;
    }
    const size_t len = std::strlen(base);
    if (len <= kPrefixLen) {
        return false;
    }
    return true;
}

QString resolveBrowserAssetPath(const QString &exeDir, const QString &fileName)
{
    QStringList candidates;
    const QByteArray envDir = qgetenv("MORPH_BROWSER_DIR");
    if (!envDir.isEmpty()) {
        candidates << QString::fromLocal8Bit(envDir) + QLatin1Char('/') + fileName;
    }
    if (!exeDir.isEmpty()) {
        candidates << exeDir + QStringLiteral("/../share/morph-browser/") + fileName;
        candidates << exeDir + QStringLiteral("/../../../") + fileName;
        candidates << exeDir + QStringLiteral("/../../../../") + fileName;
    }
    candidates << QStringLiteral("/usr/share/morph-browser/") + fileName;

    for (const QString &candidate : candidates) {
        QFileInfo fi(candidate);
        if (fi.exists() && fi.isFile()) {
            const QString canon = fi.canonicalFilePath();
            return canon.isEmpty() ? fi.absoluteFilePath() : canon;
        }
    }
    return QString();
}

QString defaultBrowserDesktopId()
{
    return QStringLiteral("morph-browser.desktop");
}

QString hiddenDefaultBrowserDesktopId()
{
    return QStringLiteral("morph-browser-default.desktop");
}

QString writeDefaultBrowserDesktopEntry(const QString &appsDir,
                                        const QString &execTarget,
                                        const QString &iconPath,
                                        const QString &splashPath,
                                        bool noDisplay,
                                        const QString &desktopFileName)
{
    if (appsDir.isEmpty() || execTarget.isEmpty()) {
        return QString();
    }
    QDir dir(appsDir);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        return QString();
    }

    const QString effectiveName = desktopFileName.isEmpty()
        ? (noDisplay ? hiddenDefaultBrowserDesktopId() : defaultBrowserDesktopId())
        : desktopFileName;
    const QString desktopPath = dir.filePath(effectiveName);
    const QString quotedExec = quoteDesktopExecArg(execTarget);
    const QString effectiveIcon = iconPath.isEmpty() ? QStringLiteral("morph-browser") : iconPath;

    QString content;
    content += QStringLiteral("[Desktop Entry]\n");
    content += QStringLiteral("Version=1.0\n");
    content += QStringLiteral("Name=Morph Browser\n");
    content += QStringLiteral("GenericName=Morph Web Browser\n");
    content += QStringLiteral("Comment=Browse the World Wide Web using QtWebEngine\n");
    content += QStringLiteral("Keywords=Internet;WWW;Browser;Web;Explorer\n");
    content += QStringLiteral("Type=Application\n");
    content += QStringLiteral("Icon=%1\n").arg(effectiveIcon);
    content += QStringLiteral("Exec=%1 %u\n").arg(quotedExec);
    if (noDisplay) {
        content += QStringLiteral("NoDisplay=true\nNotShowIn=Lomiri;\n");
    }
    content += QStringLiteral("Terminal=false\n");
    content += QStringLiteral("Categories=Network;WebBrowser;\n");
    content += QStringLiteral("MimeType=text/html;text/xml;application/xhtml+xml;application/x-mimearchive;x-scheme-handler/http;x-scheme-handler/https;x-scheme-handler/about;x-scheme-handler/unknown;\n");
    content += QStringLiteral("StartupNotify=true\n");
    content += QStringLiteral("StartupWMClass=morph-browser\n");
    content += QStringLiteral("X-Lomiri-Splash-Color=#0D7499\n");
    if (!splashPath.isEmpty()) {
        content += QStringLiteral("X-Lomiri-Splash-Image=%1\n").arg(splashPath);
    }
    content += QStringLiteral("Actions=new-window;Incognito;\n");
    content += QStringLiteral("\n[Desktop Action new-window]\n");
    content += QStringLiteral("Name=New Window\n");
    content += QStringLiteral("Exec=%1 --new-window\n").arg(quotedExec);
    content += QStringLiteral("\n[Desktop Action Incognito]\n");
    content += QStringLiteral("Name=New Private Window\n");
    content += QStringLiteral("Exec=%1 --incognito\n").arg(quotedExec);

    QFile existing(desktopPath);
    if (existing.open(QIODevice::ReadOnly)) {
        if (existing.readAll() == content.toUtf8()) {
            return desktopPath;
        }
    }

    QSaveFile outFile(desktopPath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return QString();
    }
    const QByteArray utf8 = content.toUtf8();
    if (outFile.write(utf8) != utf8.size() || !outFile.commit()) {
        return QString();
    }
    return desktopPath;
}

QString desktopFileNameForSlot(int slot)
{
    if (slot <= 1) {
        return QStringLiteral("morph-browser-qt6.desktop");
    }
    return QStringLiteral("morph-browser-qt6-win-%1.desktop").arg(slot);
}

QString desktopIdForSlot(int slot)
{
    QString name = desktopFileNameForSlot(slot);
    if (name.endsWith(QLatin1String(".desktop"))) {
        name.chop(8);
    }
    return name;
}

int parseSlotFromDesktopHint(const QString &hint)
{
    const QString trimmed = hint.trimmed();
    if (trimmed.isEmpty()) {
        return 0;
    }
    const QString base = trimmed.section(QLatin1Char('/'), -1);
    if (base == QLatin1String("morph-browser-qt6.desktop")
        || base == QLatin1String("morph-browser-qt6")) {
        return 1;
    }

    QString normalized = base;
    if (!normalized.endsWith(QLatin1String(".desktop"))) {
        normalized += QLatin1String(".desktop");
    }
    const QRegularExpressionMatch match = secondaryDesktopRegex().match(normalized);
    if (!match.hasMatch()) {
        return 0;
    }
    bool ok = false;
    const int slot = match.captured(1).toInt(&ok);
    return (ok && slot >= 2) ? slot : 0;
}

bool isOwnQt6DesktopHint(const QString &value)
{
    return parseSlotFromDesktopHint(value) > 0;
}

bool isOwnQt6DesktopHintCStr(const char *value)
{
    if (!value || !*value) {
        return false;
    }
    const char *slash = std::strrchr(value, '/');
    const char *base = slash ? (slash + 1) : value;
    if (std::strcmp(base, "morph-browser-qt6.desktop") == 0
        || std::strcmp(base, "morph-browser-qt6") == 0) {
        return true;
    }

    static constexpr char kWinPrefix[] = "morph-browser-qt6-win-";
    static constexpr size_t kWinPrefixLen = sizeof(kWinPrefix) - 1;
    if (std::strncmp(base, kWinPrefix, kWinPrefixLen) != 0) {
        return false;
    }
    const char *p = base + kWinPrefixLen;
    if (*p < '0' || *p > '9') {
        return false;
    }
    while (*p >= '0' && *p <= '9') {
        ++p;
    }
    return *p == '\0' || std::strcmp(p, ".desktop") == 0;
}

bool wantsSeparateNewWindowLaunch(const QStringList &arguments)
{
    bool hasPositionalTarget = false;
    bool skipNextValue = false;

    for (const QString &arg : arguments) {
        if (skipNextValue) {
            skipNextValue = false;
            continue;
        }
        if (arg == QLatin1String("--new-window")
            || arg == QLatin1String("--new-session")
            || arg == QLatin1String("--incognito")
            || arg == QLatin1String("--tab-handoff")
            || arg.startsWith(QLatin1String("--tab-handoff="))
            || arg == QLatin1String("--tab-attach")
            || arg.startsWith(QLatin1String("--tab-attach="))) {
            return true;
        }
        if (flagConsumesNextArgument(arg)) {
            skipNextValue = true;
            continue;
        }
        if (arg.startsWith(QLatin1Char('-'))) {
            continue;
        }
        if (!arg.trimmed().isEmpty()) {
            hasPositionalTarget = true;
        }
    }

    return !hasPositionalTarget;
}

QString slotLockFilePath(const QString &lockDir, int slot)
{
    const QString cleanDir = QDir::cleanPath(lockDir);
    return cleanDir + QStringLiteral("/slot-%1.lock").arg(qMax(1, slot));
}

bool setFdCloexec(int fd, bool cloexec)
{
    if (fd < 0) {
        return false;
    }
    const int flags = ::fcntl(fd, F_GETFD);
    if (flags < 0) {
        return false;
    }
    const int updated = cloexec ? (flags | FD_CLOEXEC) : (flags & ~FD_CLOEXEC);
    return ::fcntl(fd, F_SETFD, updated) == 0;
}

bool adoptSlotLockFd(int fd)
{
    if (fd < 0) {
        return false;
    }
    return setFdCloexec(fd, true);
}

bool tryAcquireSlotLock(const QString &lockFilePath, int &fdOut)
{
    fdOut = -1;
    const QFileInfo fi(lockFilePath);
    if (!QDir().mkpath(fi.absolutePath())) {
        return false;
    }

    const QByteArray encoded = QFile::encodeName(lockFilePath);
    const int fd = ::open(encoded.constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }

    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return false;
    }

    if (::ftruncate(fd, 0) == 0) {
        const QByteArray pidLine = QByteArray::number(static_cast<qint64>(::getpid())) + '\n';
        const ssize_t ignored = ::write(fd, pidLine.constData(), static_cast<size_t>(pidLine.size()));
        Q_UNUSED(ignored);
    }

    fdOut = fd;
    return true;
}

bool isSlotLockHeld(const QString &lockFilePath)
{
    if (!QFileInfo::exists(lockFilePath)) {
        return false;
    }
    const QByteArray encoded = QFile::encodeName(lockFilePath);
    const int fd = ::open(encoded.constData(), O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) {
        return errno == EACCES;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) == 0) {
        ::flock(fd, LOCK_UN);
        ::close(fd);
        return false;
    }
    const int err = errno;
    ::close(fd);
    return err == EWOULDBLOCK || err == EAGAIN;
}

int acquireLowestFreeSlot(const QString &lockDir,
                          int minSlot,
                          int &fdOut,
                          QString *lockPathOut)
{
    fdOut = -1;
    const int start = qMax(1, minSlot);
    for (int slot = start; slot < 1024; ++slot) {
        const QString path = slotLockFilePath(lockDir, slot);
        if (tryAcquireSlotLock(path, fdOut)) {
            if (lockPathOut) {
                *lockPathOut = path;
            }
            return slot;
        }
    }
    return -1;
}

void releaseSlotLockAndDesktopFile(int &fd, const QString &slotDesktopFilePath)
{
    if (!slotDesktopFilePath.isEmpty()) {
        const QString fileName = QFileInfo(slotDesktopFilePath).fileName();
        if (isOwnQt6DesktopHint(fileName)) {
            QFile::remove(slotDesktopFilePath);
        }
    }
    if (fd >= 0) {
        ::flock(fd, LOCK_UN);
        ::close(fd);
        fd = -1;
    }
}

void cleanupStaleWindowSlotDesktopFiles(const QString &applicationsDir,
                                        const QString &lockDir,
                                        int activeSlot)
{
    QDir apps(applicationsDir);
    if (!apps.exists()) {
        return;
    }
    const QStringList entries = apps.entryList(
        { QStringLiteral("morph-browser-qt6.desktop"),
          QStringLiteral("morph-browser-qt6-win-*.desktop") },
        QDir::Files);
    for (const QString &fileName : entries) {
        const int slot = parseSlotFromDesktopHint(fileName);
        if (slot < 1 || slot == activeSlot) {
            continue;
        }
        const QString lockPath = slotLockFilePath(lockDir, slot);
        if (!isSlotLockHeld(lockPath)) {
            QFile::remove(apps.filePath(fileName));
        }
    }
}

QString writeQt6DesktopEntry(const QString &appsDir,
                             const QString &execTarget,
                             const QString &iconPath,
                             const QString &splashPath,
                             int slot)
{
    if (appsDir.isEmpty() || execTarget.isEmpty()) {
        return QString();
    }

    const QString desktopName = desktopFileNameForSlot(slot);
    const QString desktopPath = appsDir + QLatin1Char('/') + desktopName;
    const QString quotedExec = quoteDesktopExecArg(execTarget);
    const QString iconValue =
        iconPath.isEmpty() ? QStringLiteral("morph-browser") : iconPath;
    const QString splashLine = splashPath.isEmpty()
        ? QString()
        : (QStringLiteral("X-Lomiri-Splash-Image=") + splashPath + QLatin1Char('\n'));

    const bool secondary = slot >= 2;
    const QString appName = secondary
        ? QStringLiteral("Morph Browser (Qt6) (%1)").arg(slot)
        : QStringLiteral("Morph Browser (Qt6)");
    // Keep runtime taskbar-slot entries hidden from app drawers without setting
    // NotShowIn=Lomiri (qtmir/lomiri-app-launch rejects DESKTOP_FILE_HINT if
    // NotShowIn=Lomiri is present on an active window's desktop entry).
    const QString noDisplayLine = QStringLiteral("NoDisplay=true\n");
    const QString wmClass = secondary
        ? QStringLiteral("morph-browser-win-%1").arg(slot)
        : QStringLiteral("morph-browser");
    const QString execArgs = secondary ? QStringLiteral(" --new-window %u\n")
                                       : QStringLiteral(" %u\n");

    // Deliberately omit X-Lomiri-Touch=true so qtmir keeps
    // exemptFromLifecycle=true and avoids Lomiri's touch surface teardown bug
    // while still displaying the app icon and splash screen.
    const QByteArray desired =
        (QStringLiteral("[Desktop Entry]\n"
                        "Version=1.0\n"
                        "Name=")
         + appName
         + QStringLiteral("\n"
                          "GenericName=Morph Web Browser\n"
                          "Comment=Browse the World Wide Web using QtWebEngine\n"
                          "Type=Application\n"
                          "Icon=")
         + iconValue
         + QStringLiteral("\nExec=")
         + quotedExec
         + execArgs
         + noDisplayLine
         + QStringLiteral("Terminal=false\n"
                          "Categories=Network;WebBrowser;\n"
                          "StartupWMClass=")
         + wmClass
         + QStringLiteral("\nX-Lomiri-Splash-Color=#0D7499\n"
                          "X-Lomiri-Splash-Show-Header=false\n")
         + splashLine
         + QStringLiteral("Actions=new-window;Incognito;\n\n"
                          "[Desktop Action new-window]\n"
                          "Name=New Window\n"
                          "Exec=")
         + quotedExec
         + QStringLiteral(" --new-window\n\n"
                          "[Desktop Action Incognito]\n"
                          "Name=New Private Window\n"
                          "Exec=")
         + quotedExec
         + QStringLiteral(" --incognito\n"))
            .toUtf8();

    QFile existing(desktopPath);
    if (existing.open(QIODevice::ReadOnly)) {
        const QByteArray current = existing.readAll();
        existing.close();
        if (current == desired) {
            return desktopPath;
        }
    }

    if (!QDir().mkpath(appsDir)) {
        return QString();
    }

    const QString tmpPath =
        desktopPath + QStringLiteral(".tmp.") + QString::number(::getpid());
    QFile tmp(tmpPath);
    if (!tmp.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return QString();
    }
    tmp.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                       | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    const qint64 written = tmp.write(desired);
    const bool flushed = tmp.flush();
    tmp.close();

    if (written != desired.size() || !flushed) {
        QFile::remove(tmpPath);
        return QString();
    }
    if (std::rename(tmpPath.toLocal8Bit().constData(),
                    desktopPath.toLocal8Bit().constData()) != 0) {
        QFile::remove(tmpPath);
        return QString();
    }

    return desktopPath;
}

QString resolveCompositorSafeDesktopHint(const QString &preferredHint,
                                         const QString &compositorUserAppsDirOverride)
{
    QStringList searchDirs;
    if (!compositorUserAppsDirOverride.isEmpty()) {
        searchDirs << compositorUserAppsDirOverride;
    } else {
        const struct passwd *pw = ::getpwuid(::getuid());
        if (pw && pw->pw_dir && *pw->pw_dir) {
            searchDirs << (QFile::decodeName(pw->pw_dir)
                           + QStringLiteral("/.local/share/applications"));
        }
        searchDirs << QStringLiteral("/usr/local/share/applications")
                   << QStringLiteral("/usr/share/applications");
    }

    auto existsInSearchDirs = [&searchDirs](const QString &desktopFile) -> bool {
        if (desktopFile.isEmpty()) {
            return false;
        }
        const QString baseName = desktopFile.section(QLatin1Char('/'), -1);
        for (const QString &dir : searchDirs) {
            if (QFileInfo::exists(dir + QLatin1Char('/') + baseName)) {
                return true;
            }
        }
        return false;
    };

    const QString candidates[] = {
        preferredHint,
        QStringLiteral("morph-browser-qt6.desktop"),
        QStringLiteral("morph-browser.desktop")
    };
    for (const QString &candidate : candidates) {
        if (existsInSearchDirs(candidate)) {
            return candidate.section(QLatin1Char('/'), -1);
        }
    }
    return QString();
}

bool forwardArgsToPrimarySingletonSocket(const QString &socketPath,
                                         const QStringList &arguments,
                                         int maxWaitMs)
{
    const QByteArray encodedPath = QFile::encodeName(socketPath);
    if (encodedPath.isEmpty()
        || encodedPath.size() >= static_cast<qsizetype>(sizeof(sockaddr_un::sun_path))) {
        return false;
    }

    QElapsedTimer timer;
    timer.start();

    int sock = -1;
    while (true) {
        sock = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (sock < 0) {
            return false;
        }

        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, encodedPath.constData(), static_cast<size_t>(encodedPath.size()) + 1);

        if (::connect(sock, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr)) == 0) {
            break;
        }

        ::close(sock);
        sock = -1;
        if (timer.elapsed() >= maxWaitMs) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }

    QByteArray block;
    QDataStream message(&block, QIODevice::WriteOnly);
    message.setVersion(QDataStream::Qt_5_0);
    message << QStringLiteral("MESSAGE");
    for (const QString &argument : arguments) {
        message << argument;
    }

    const char *ptr = block.constData();
    qsizetype remaining = block.size();
    while (remaining > 0) {
        const ssize_t sent = ::write(sock, ptr, static_cast<size_t>(remaining));
        if (sent <= 0) {
            if (sent < 0 && errno == EINTR) {
                continue;
            }
            ::close(sock);
            return false;
        }
        ptr += sent;
        remaining -= sent;
    }

    const int ackTimeoutMs = qMax(100, maxWaitMs - static_cast<int>(timer.elapsed()));
    pollfd pfd{};
    pfd.fd = sock;
    pfd.events = POLLIN;
    QByteArray reply;
    while (reply.size() < 64) {
        const int pr = ::poll(&pfd, 1, ackTimeoutMs);
        if (pr <= 0) {
            break;
        }
        char buf[128];
        const ssize_t n = ::read(sock, buf, sizeof(buf));
        if (n <= 0) {
            break;
        }
        reply.append(buf, static_cast<int>(n));
        QDataStream ackStream(reply);
        ackStream.setVersion(QDataStream::Qt_5_0);
        QString ack;
        ackStream >> ack;
        if (ackStream.status() == QDataStream::Ok && ack == QLatin1String("ACK")) {
            ::close(sock);
            return true;
        }
    }

    ::close(sock);
    return false;
}

} // namespace Morph

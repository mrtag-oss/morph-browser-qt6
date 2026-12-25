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

#ifndef __WINDOW_SLOT_UTILS_H__
#define __WINDOW_SLOT_UTILS_H__

#include <QString>
#include <QStringList>
#include <QUrl>

namespace Morph
{

/**
 * Resolves the active XDG_DATA_HOME directory (falling back to ~/.local/share).
 */
QString resolveDataHome();

/**
 * Resolves the executable target suitable for .desktop Exec= lines (prefers the
 * portable run.sh launcher when present next to bin/, otherwise exePath).
 */
QString resolveDesktopExecTarget(const QString &exePath, const QString &exeDir);

/**
 * Resolves the webapp-container executable target suitable for .desktop Exec=
 * lines (prefers portable run-webapp.sh when present next to bin/, then sibling
 * webapp-container binary, then PATH lookup).
 */
QString resolveWebappDesktopExecTarget(const QString &exePath, const QString &exeDir);

/**
 * Quotes and escapes a single argument for a freedesktop .desktop Exec= line,
 * including escaping literal '%' as '%%' so URLs and titles are never corrupted
 * by field-code expansion.
 */
QString quoteDesktopExecArg(const QString &arg);

/**
 * Computes a deterministic, filesystem-safe desktop ID ("morph-shortcut-...")
 * for a user-created website shortcut.
 */
QString siteShortcutDesktopId(const QUrl &url, const QString &title);

/**
 * Atomically writes a visible freedesktop .desktop entry for a user-created
 * website shortcut into appsDir. Returns the written file path, or empty string
 * on error.
 */
QString writeSiteShortcutDesktopEntry(const QString &appsDir,
                                      const QString &shortcutId,
                                      const QString &title,
                                      const QUrl &url,
                                      const QString &execLine,
                                      const QString &iconPath,
                                      bool openAsWindow);

/**
 * Returns true if value (desktop ID, filename, or path) refers to a
 * Morph Browser user-created site shortcut ("morph-shortcut-*.desktop").
 */
bool isOwnSiteShortcutDesktopHintCStr(const char *value);

/**
 * Resolves a bundled morph-browser data asset (icon, splash, etc.) across
 * MORPH_BROWSER_DIR, portable/build layouts, and system /usr/share/morph-browser.
 */
QString resolveBrowserAssetPath(const QString &exeDir, const QString &fileName);

/**
 * Returns the persistent .desktop filename used for OS default-browser registration
 * when no system-wide morph-browser.desktop shortcut already exists.
 */
QString defaultBrowserDesktopId();

/**
 * Returns the hidden (NoDisplay=true) .desktop filename used for OS default-browser
 * registration when another visible morph-browser.desktop already exists in
 * system XDG directories, avoiding duplicate launcher icons.
 */
QString hiddenDefaultBrowserDesktopId();

/**
 * Atomically writes the persistent default-browser .desktop entry into appsDir.
 * Returns the written file path, or an empty string on error.
 */
QString writeDefaultBrowserDesktopEntry(const QString &appsDir,
                                        const QString &execTarget,
                                        const QString &iconPath,
                                        const QString &splashPath,
                                        bool noDisplay = false,
                                        const QString &desktopFileName = QString());

/**
 * Returns the .desktop filename for the given window slot (slot 1 is the
 * primary visible runtime desktop entry; slots >= 2 are hidden per-window
 * entries so Lomiri shows a separate taskbar item for each open browser window).
 */
QString desktopFileNameForSlot(int slot);

/**
 * Returns the desktop ID (basename without ".desktop") for a slot.
 */
QString desktopIdForSlot(int slot);

/**
 * Extracts a positive slot number from a DESKTOP_FILE_HINT value
 * ("morph-browser-qt6.desktop" -> 1, "morph-browser-qt6-win-2.desktop" -> 2),
 * or returns 0 if the hint does not belong to morph-browser Qt6.
 */
int parseSlotFromDesktopHint(const QString &hint);

/**
 * Returns true if value (desktop ID, filename, or path) refers to morph-browser
 * Qt6 primary or any per-window slot entry.
 */
bool isOwnQt6DesktopHint(const QString &value);
bool isOwnQt6DesktopHintCStr(const char *value);

/**
 * Returns true when CLI arguments request a new browser window rather than
 * adding a URL tab to an already running primary window.
 */
bool wantsSeparateNewWindowLaunch(const QStringList &arguments);

/**
 * Returns the SQLite / Chromium singleton lock path for a given slot.
 */
QString slotLockFilePath(const QString &lockDir, int slot);

/**
 * Non-blockingly acquires an exclusive POSIX flock on lockFilePath.
 * On success, fdOut holds the open O_CLOEXEC descriptor and true is returned.
 */
bool tryAcquireSlotLock(const QString &lockFilePath, int &fdOut);

/**
 * Returns true if another live process currently holds the flock for lockFilePath.
 */
bool isSlotLockHeld(const QString &lockFilePath);

/**
 * Finds and locks the lowest free slot >= minSlot inside lockDir.
 * Returns the acquired slot number, or -1 on failure.
 */
int acquireLowestFreeSlot(const QString &lockDir,
                          int minSlot,
                          int &fdOut,
                          QString *lockPathOut = nullptr);

/**
 * Validates and re-applies FD_CLOEXEC on an inherited lock file descriptor.
 */
bool adoptSlotLockFd(int fd);

/**
 * Updates FD_CLOEXEC on an open descriptor.
 */
bool setFdCloexec(int fd, bool cloexec);

/**
 * Releases a slot lock descriptor and, if slotDesktopFilePath is an owned Qt6
 * slot entry (morph-browser-qt6.desktop or morph-browser-qt6-win-<N>.desktop),
 * removes that file from disk before unlocking.
 */
void releaseSlotLockAndDesktopFile(int &fd, const QString &slotDesktopFilePath);

/**
 * Removes unlocked leftover morph-browser-qt6.desktop and
 * morph-browser-qt6-win-<N>.desktop files from applicationsDir, skipping
 * activeSlot.
 */
void cleanupStaleWindowSlotDesktopFiles(const QString &applicationsDir,
                                        const QString &lockDir,
                                        int activeSlot);

/**
 * Atomically writes the primary or secondary .desktop entry file into appsDir.
 * Returns the written file path, or an empty string on error.
 */
QString writeQt6DesktopEntry(const QString &appsDir,
                             const QString &execTarget,
                             const QString &iconPath,
                             const QString &splashPath,
                             int slot);

/**
 * Resolves which DESKTOP_FILE_HINT is safe to expose to the Wayland
 * compositor (only returns preferredHint if its .desktop file is actually
 * discoverable inside the session's real XDG application directories, so
 * custom/sandbox XDG_DATA_HOME overrides cannot trigger qtmir null-derefs).
 */
QString resolveCompositorSafeDesktopHint(const QString &preferredHint,
                                         const QString &compositorUserAppsDirOverride = QString());

/**
 * Forwards arguments directly to an already listening SingleInstanceManager
 * Unix socket without creating a QGuiApplication / Wayland surface.
 */
bool forwardArgsToPrimarySingletonSocket(const QString &socketPath,
                                         const QStringList &arguments,
                                         int maxWaitMs = 1000);

} // namespace Morph

#endif // __WINDOW_SLOT_UTILS_H__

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

#include "browser-utils.h"
#include "site-shortcuts-model.h"
#include "window-slot-utils.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtGui/QImage>
#include <QtTest/QSignalSpy>
#include <QtTest/QtTest>

class SiteShortcutsTests : public QObject
{
    Q_OBJECT

private:
    QString m_origHome;
    QString m_origXdgDataHome;
    QString m_origNoNetwork;
    QString m_origPath;

private Q_SLOTS:
    void initTestCase()
    {
        m_origHome = qEnvironmentVariable("HOME");
        m_origXdgDataHome = qEnvironmentVariable("XDG_DATA_HOME");
        m_origNoNetwork = qEnvironmentVariable("MORPH_SHORTCUT_NO_NETWORK");
        m_origPath = qEnvironmentVariable("PATH");
        qputenv("MORPH_SHORTCUT_NO_NETWORK", "1");
    }

    void cleanupTestCase()
    {
        if (m_origHome.isEmpty()) qunsetenv("HOME"); else qputenv("HOME", m_origHome.toUtf8());
        if (m_origXdgDataHome.isEmpty()) qunsetenv("XDG_DATA_HOME"); else qputenv("XDG_DATA_HOME", m_origXdgDataHome.toUtf8());
        if (m_origNoNetwork.isEmpty()) qunsetenv("MORPH_SHORTCUT_NO_NETWORK"); else qputenv("MORPH_SHORTCUT_NO_NETWORK", m_origNoNetwork.toUtf8());
        if (m_origPath.isEmpty()) qunsetenv("PATH"); else qputenv("PATH", m_origPath.toUtf8());
    }

    void testDesktopExecQuotingAndIds()
    {
        QCOMPARE(Morph::quoteDesktopExecArg(QStringLiteral("/opt/morph/run.sh")),
                 QStringLiteral("/opt/morph/run.sh"));
        QCOMPARE(Morph::quoteDesktopExecArg(QStringLiteral("My App Name")),
                 QStringLiteral("\"My App Name\""));
        QCOMPARE(Morph::quoteDesktopExecArg(QStringLiteral("https://example.com/q?a=1&b=hello%20world")),
                 QStringLiteral("\"https://example.com/q?a=1&b=hello%%20world\""));
        QCOMPARE(Morph::quoteDesktopExecArg(QStringLiteral("Title $HOME `id` \"quoted\"")),
                 QStringLiteral("\"Title \\$HOME \\`id\\` \\\"quoted\\\"\""));

        const QString id1 = Morph::siteShortcutDesktopId(
            QUrl(QStringLiteral("https://keep.google.com/")), QStringLiteral("Google Keep"));
        const QString id2 = Morph::siteShortcutDesktopId(
            QUrl(QStringLiteral("https://keep.google.com/")), QStringLiteral("Keep Renamed"));
        const QString id3 = Morph::siteShortcutDesktopId(
            QUrl(QStringLiteral("https://github.com/")), QStringLiteral("GitHub"));

        QVERIFY(id1.startsWith(QStringLiteral("morph-shortcut-keep-google-")));
        QCOMPARE(id1, id2);
        QVERIFY(id1 != id3);

        QVERIFY(Morph::isOwnSiteShortcutDesktopHintCStr(id1.toUtf8().constData()));
        QVERIFY(Morph::isOwnSiteShortcutDesktopHintCStr(
            QString(id1 + QStringLiteral(".desktop")).toUtf8().constData()));
        QVERIFY(Morph::isOwnSiteShortcutDesktopHintCStr(
            QString(QStringLiteral("/tmp/apps/") + id1 + QStringLiteral(".desktop")).toUtf8().constData()));
        QVERIFY(!Morph::isOwnSiteShortcutDesktopHintCStr("morph-shortcut-..desktop"));
        QVERIFY(!Morph::isOwnSiteShortcutDesktopHintCStr("morph-shortcut-"));
        QVERIFY(!Morph::isOwnSiteShortcutDesktopHintCStr("lomiri-terminal-app.desktop"));
        QVERIFY(!Morph::isOwnSiteShortcutDesktopHintCStr("morph-browser-qt6.desktop"));
    }

    void testNormalizeShortcutUrl()
    {
        BrowserUtils utils;
        QCOMPARE(utils.normalizeShortcutUrl(QStringLiteral("example.com")),
                 QStringLiteral("https://example.com"));
        QCOMPARE(utils.normalizeShortcutUrl(QStringLiteral("  github.com/ubports  ")),
                 QStringLiteral("https://github.com/ubports"));
        QCOMPARE(utils.normalizeShortcutUrl(QStringLiteral("localhost:8080/app")),
                 QStringLiteral("http://localhost:8080/app"));
        QCOMPARE(utils.normalizeShortcutUrl(QStringLiteral("127.0.0.1:3000")),
                 QStringLiteral("http://127.0.0.1:3000"));
        QCOMPARE(utils.normalizeShortcutUrl(QStringLiteral("https://keep.google.com/#home")),
                 QStringLiteral("https://keep.google.com/#home"));
        QCOMPARE(utils.normalizeShortcutUrl(QStringLiteral("javascript:alert(1)")), QString());
        QCOMPARE(utils.normalizeShortcutUrl(QStringLiteral("mailto:user@example.com")), QString());
        QCOMPARE(utils.normalizeShortcutUrl(QStringLiteral("data:text/html,hi")), QString());
        QCOMPARE(utils.normalizeShortcutUrl(QStringLiteral("   ")), QString());
    }

    void testSystemDesktopShortcutsLifecycle()
    {
        QTemporaryDir tempRoot;
        QVERIFY(tempRoot.isValid());
        const QString fakeHome = tempRoot.filePath(QStringLiteral("home"));
        const QString fakeData = fakeHome + QStringLiteral("/.local/share");
        const QString fakeDesktop = fakeHome + QStringLiteral("/Desktop");
        QVERIFY(QDir().mkpath(fakeData));

        qputenv("HOME", fakeHome.toUtf8());
        qputenv("XDG_DATA_HOME", fakeData.toUtf8());

        BrowserUtils utils;
        // Before ~/Desktop exists:
        QVERIFY(!utils.hasDesktopDirectory());

        // Prepare a small 16x16 local favicon PNG to test card rendering
        const QString smallIconPath = tempRoot.filePath(QStringLiteral("fav16.png"));
        QImage fav16(16, 16, QImage::Format_ARGB32);
        fav16.fill(QColor(0x1E, 0x88, 0xE5));
        QVERIFY(fav16.save(smallIconPath, "PNG"));

        QSignalSpy changedSpy(&utils, &BrowserUtils::systemSiteShortcutsChanged);

        // 1. Create browser-tab shortcut with percent-encoded URL
        const QUrl tabUrl(QStringLiteral("https://example.org/search?q=hello%20world"));
        const QVariantMap tabRes = utils.createSiteShortcut(
            tabUrl, QStringLiteral("Example Tab"), QUrl::fromLocalFile(smallIconPath), false, false);
        QVERIFY2(tabRes.value(QStringLiteral("ok")).toBool(),
                 qPrintable(tabRes.value(QStringLiteral("error")).toString()));
        QCOMPARE(changedSpy.count(), 1);

        const QString tabId = tabRes.value(QStringLiteral("id")).toString();
        const QString tabDesktopFile = tabRes.value(QStringLiteral("desktopFile")).toString();
        const QString tabIconPath = tabRes.value(QStringLiteral("iconPath")).toString();
        QVERIFY(QFileInfo::exists(tabDesktopFile));
        QVERIFY(QFileInfo::exists(tabIconPath));

        QImage renderedIcon(tabIconPath);
        QVERIFY(!renderedIcon.isNull());
        QCOMPARE(renderedIcon.size(), QSize(128, 128));

        QFile fTab(tabDesktopFile);
        QVERIFY(fTab.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString tabContent = QString::fromUtf8(fTab.readAll());
        QVERIFY(tabContent.contains(QStringLiteral("Type=Application\n")));
        QVERIFY(tabContent.contains(QStringLiteral("Name=Example Tab\n")));
        QVERIFY(tabContent.contains(QStringLiteral("X-Morph-Site-Shortcut=true\n")));
        QVERIFY(tabContent.contains(QStringLiteral("X-Morph-Shortcut-Mode=tab\n")));
        QVERIFY(tabContent.contains(QStringLiteral("StartupWMClass=morph-browser\n")));
        QVERIFY(tabContent.contains(QStringLiteral("hello%%20world")));
        QVERIFY(!tabContent.contains(QStringLiteral("NoDisplay=true")));
        QVERIFY(!tabContent.contains(QStringLiteral("NotShowIn=Lomiri")));
        QVERIFY(!tabContent.contains(QStringLiteral("X-Lomiri-Touch=true")));

        // 2. Create ~/Desktop and create a standalone-window shortcut with fallback monogram icon
        QVERIFY(QDir().mkpath(fakeDesktop));
        QVERIFY(utils.hasDesktopDirectory());

        // Ensure a discoverable webapp-container executable exists in PATH for isolated unit tests
        const QString fakeBin = tempRoot.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(fakeBin));
        const QString fakeWebapp = fakeBin + QStringLiteral("/webapp-container");
        {
            QFile stub(fakeWebapp);
            QVERIFY(stub.open(QIODevice::WriteOnly | QIODevice::Truncate));
            stub.write("#!/bin/sh\nexit 0\n");
            stub.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        }
        qputenv("PATH", (fakeBin + QLatin1Char(':') + m_origPath).toUtf8());

        const QUrl winUrl(QStringLiteral("https://keep.google.com/"));
        const QVariantMap winRes = utils.createSiteShortcut(
            winUrl, QStringLiteral("Google Keep"), QUrl(), true, true);
        QVERIFY2(winRes.value(QStringLiteral("ok")).toBool(),
                 qPrintable(winRes.value(QStringLiteral("error")).toString()));

        const QString winId = winRes.value(QStringLiteral("id")).toString();
        const QString winDesktopFile = winRes.value(QStringLiteral("desktopFile")).toString();
        const QString winDesktopCopy = winRes.value(QStringLiteral("desktopCopy")).toString();
        const QString winIconPath = winRes.value(QStringLiteral("iconPath")).toString();
        QVERIFY(QFileInfo::exists(winDesktopFile));
        QVERIFY(!winDesktopCopy.isEmpty() && QFileInfo::exists(winDesktopCopy));
        QVERIFY(QFileInfo(winDesktopCopy).isExecutable());
        QVERIFY(QFileInfo::exists(winIconPath));

        QImage monogramIcon(winIconPath);
        QVERIFY(!monogramIcon.isNull());
        QCOMPARE(monogramIcon.size(), QSize(128, 128));

        QFile fWin(winDesktopFile);
        QVERIFY(fWin.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString winContent = QString::fromUtf8(fWin.readAll());
        QVERIFY(winContent.contains(QStringLiteral("X-Morph-Shortcut-Mode=window\n")));
        QVERIFY(winContent.contains(QStringLiteral("--app-id=") + winId));
        QVERIFY(winContent.contains(QStringLiteral("--enable-back-forward")));
        QVERIFY(winContent.contains(QStringLiteral("--enable-addressbar")));
        QVERIFY(winContent.contains(QStringLiteral("--store-session-cookies")));
        QVERIFY(winContent.contains(QStringLiteral("StartupWMClass=") + winId + QLatin1Char('\n')));

        // 3. List both shortcuts (sorted alphabetically)
        const QVariantList listed = utils.listSystemSiteShortcuts();
        QCOMPARE(listed.size(), 2);
        QCOMPARE(listed.at(0).toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Example Tab"));
        QCOMPARE(listed.at(0).toMap().value(QStringLiteral("openAsWindow")).toBool(), false);
        QCOMPARE(listed.at(1).toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Google Keep"));
        QCOMPARE(listed.at(1).toMap().value(QStringLiteral("openAsWindow")).toBool(), true);

        // 4. Reject invalid/traversal removal IDs
        QVERIFY(!utils.removeSystemSiteShortcut(QStringLiteral("../etc/passwd")));
        QVERIFY(!utils.removeSystemSiteShortcut(QStringLiteral("morph-browser")));

        // 5. Remove window shortcut and verify applications/, Desktop/, and icon PNG cleaned up
        QVERIFY(utils.removeSystemSiteShortcut(winId));
        QVERIFY(!QFileInfo::exists(winDesktopFile));
        QVERIFY(!QFileInfo::exists(winDesktopCopy));
        QVERIFY(!QFileInfo::exists(winIconPath));
        QCOMPARE(utils.listSystemSiteShortcuts().size(), 1);

        QVERIFY(utils.removeSystemSiteShortcut(tabId));
        QCOMPARE(utils.listSystemSiteShortcuts().size(), 0);
    }

    void testSiteShortcutsModelPersistenceAndSync()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString storePath = tempDir.filePath(QStringLiteral("site-shortcuts.json"));

        SiteShortcutsModel modelA;
        SiteShortcutsModel modelB;
        modelA.setStoragePath(storePath);
        modelB.setStoragePath(storePath);
        QCOMPARE(modelA.rowCount(), 0);

        const QString id1 = modelA.add(
            QUrl(QStringLiteral("github.com")),
            QStringLiteral("GitHub"),
            QUrl(QStringLiteral("image://favicon/https://github.com/favicon.ico")));
        QVERIFY(!id1.isEmpty());
        QCOMPARE(modelA.rowCount(), 1);
        QVERIFY(modelA.containsUrl(QUrl(QStringLiteral("https://github.com"))));
        QVERIFY(modelA.containsUrl(QUrl(QStringLiteral("https://github.com/"))));

        const QVariantMap item1 = modelA.get(0);
        QCOMPARE(item1.value(QStringLiteral("title")).toString(), QStringLiteral("GitHub"));
        QCOMPARE(item1.value(QStringLiteral("url")).toUrl(), QUrl(QStringLiteral("https://github.com")));
        QCOMPARE(item1.value(QStringLiteral("icon")).toUrl(), QUrl(QStringLiteral("https://github.com/favicon.ico")));

        // Adding same URL updates existing item instead of duplicating
        const QString id1Again = modelA.add(
            QUrl(QStringLiteral("https://github.com/")),
            QStringLiteral("GitHub Home"),
            QUrl());
        QCOMPARE(id1Again, id1);
        QCOMPARE(modelA.rowCount(), 1);
        QCOMPARE(modelA.get(0).value(QStringLiteral("title")).toString(), QStringLiteral("GitHub Home"));

        // Add second item without explicit icon -> defaults to origin /favicon.ico
        const QString id2 = modelA.add(QUrl(QStringLiteral("https://keep.google.com/u/0/")),
                                       QStringLiteral("Keep"));
        QVERIFY(!id2.isEmpty());
        QCOMPARE(modelA.rowCount(), 2);
        QCOMPARE(modelA.get(1).value(QStringLiteral("icon")).toUrl(),
                 QUrl(QStringLiteral("https://keep.google.com/favicon.ico")));

        // Reorder and update
        QVERIFY(modelA.move(1, 0));
        QCOMPARE(modelA.get(0).value(QStringLiteral("id")).toString(), id2);
        QVERIFY(modelA.update(id2, QUrl(QStringLiteral("https://notes.example.com")), QStringLiteral("Notes")));
        QCOMPARE(modelA.get(0).value(QStringLiteral("url")).toUrl(),
                 QUrl(QStringLiteral("https://notes.example.com")));
        QCOMPARE(modelA.get(0).value(QStringLiteral("icon")).toUrl(),
                 QUrl(QStringLiteral("https://notes.example.com/favicon.ico")));

        // Cross-instance sync
        modelB.syncNow();
        QCOMPARE(modelB.rowCount(), 2);
        QCOMPARE(modelB.get(0).value(QStringLiteral("title")).toString(), QStringLiteral("Notes"));
        QCOMPARE(modelB.get(1).value(QStringLiteral("title")).toString(), QStringLiteral("GitHub Home"));

        // Removal
        QVERIFY(modelB.remove(id1));
        QCOMPARE(modelB.rowCount(), 1);
        modelA.syncNow();
        QCOMPARE(modelA.rowCount(), 1);
        QVERIFY(modelA.removeByUrl(QUrl(QStringLiteral("https://notes.example.com"))));
        QCOMPARE(modelA.rowCount(), 0);
    }
};

QTEST_MAIN(SiteShortcutsTests)
#include "tst_SiteShortcutsTests.moc"

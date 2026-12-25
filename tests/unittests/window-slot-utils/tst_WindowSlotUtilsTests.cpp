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

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtTest/QSignalSpy>
#include <QtTest/QtTest>

#include "desktop-app-utils.h"
#include "single-instance-manager.h"
#include "window-slot-utils.h"

class WindowSlotUtilsTests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testDesktopHintParsing()
    {
        QCOMPARE(Morph::desktopFileNameForSlot(1), QStringLiteral("morph-browser-qt6.desktop"));
        QCOMPARE(Morph::desktopFileNameForSlot(2), QStringLiteral("morph-browser-qt6-win-2.desktop"));
        QCOMPARE(Morph::desktopIdForSlot(2), QStringLiteral("morph-browser-qt6-win-2"));

        QCOMPARE(Morph::parseSlotFromDesktopHint(QStringLiteral("morph-browser-qt6.desktop")), 1);
        QCOMPARE(Morph::parseSlotFromDesktopHint(QStringLiteral("/tmp/morph-browser-qt6")), 1);
        QCOMPARE(Morph::parseSlotFromDesktopHint(QStringLiteral("morph-browser-qt6-win-3.desktop")), 3);
        QCOMPARE(Morph::parseSlotFromDesktopHint(QStringLiteral("morph-browser-qt6-win-12")), 12);
        QCOMPARE(Morph::parseSlotFromDesktopHint(QStringLiteral("morph-browser-qt6-win-1")), 0);
        QCOMPARE(Morph::parseSlotFromDesktopHint(QStringLiteral("lomiri-terminal-app.desktop")), 0);

        QVERIFY(Morph::isOwnQt6DesktopHint(QStringLiteral("morph-browser-qt6.desktop")));
        QVERIFY(Morph::isOwnQt6DesktopHint(QStringLiteral("morph-browser-qt6-win-4.desktop")));
        QVERIFY(!Morph::isOwnQt6DesktopHint(QStringLiteral("morph-browser-qt6-win-abc.desktop")));

        QVERIFY(Morph::isOwnQt6DesktopHintCStr("morph-browser-qt6.desktop"));
        QVERIFY(Morph::isOwnQt6DesktopHintCStr("morph-browser-qt6-win-2.desktop"));
        QVERIFY(Morph::isOwnQt6DesktopHintCStr("/path/morph-browser-qt6-win-15"));
        QVERIFY(!Morph::isOwnQt6DesktopHintCStr("lomiri-terminal-app"));
        QVERIFY(!Morph::isOwnQt6DesktopHintCStr("morph-browser-qt6-win-2-extra"));
        QVERIFY(!Morph::isOwnQt6DesktopHintCStr(nullptr));

        QVERIFY(Morph::isSelfDesktopId(QStringLiteral("morph-browser-qt6.desktop")));
        QVERIFY(Morph::isSelfDesktopId(QStringLiteral("morph-browser-qt6-win-2.desktop")));
    }

    void testWantsSeparateNewWindowLaunch()
    {
        QVERIFY(Morph::wantsSeparateNewWindowLaunch({}));
        QVERIFY(Morph::wantsSeparateNewWindowLaunch({QStringLiteral("--new-window"), QStringLiteral("https://example.com")}));
        QVERIFY(Morph::wantsSeparateNewWindowLaunch({QStringLiteral("--incognito"), QStringLiteral("https://example.com")}));
        QVERIFY(Morph::wantsSeparateNewWindowLaunch({QStringLiteral("--new-session"), QStringLiteral("https://example.com")}));
        QVERIFY(Morph::wantsSeparateNewWindowLaunch({QStringLiteral("--tab-handoff=/tmp/handoff.json"), QStringLiteral("https://example.com")}));
        QVERIFY(Morph::wantsSeparateNewWindowLaunch({QStringLiteral("--tab-attach=7"), QStringLiteral("https://example.com")}));
        QVERIFY(Morph::wantsSeparateNewWindowLaunch({QStringLiteral("-platform"), QStringLiteral("offscreen")}));
        QVERIFY(!Morph::wantsSeparateNewWindowLaunch({QStringLiteral("https://example.com")}));
        QVERIFY(!Morph::wantsSeparateNewWindowLaunch({QStringLiteral("-platform"), QStringLiteral("offscreen"), QStringLiteral("https://example.com")}));
    }

    void testSlotAllocationDesktopWriteAndStaleCleanup()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString appsDir = temp.filePath(QStringLiteral("applications"));
        const QString lockDir = temp.filePath(QStringLiteral("window-profiles"));

        int fd1 = -1;
        const int s1 = Morph::acquireLowestFreeSlot(lockDir, 1, fd1);
        QCOMPARE(s1, 1);
        QVERIFY(fd1 >= 0);
        QVERIFY(Morph::isSlotLockHeld(Morph::slotLockFilePath(lockDir, 1)));

        const QString p1Desktop = Morph::writeQt6DesktopEntry(
            appsDir, QStringLiteral("/opt/morph/run.sh"),
            QStringLiteral("/opt/morph/icon.svg"), QString(), 1);
        QVERIFY(QFileInfo::exists(p1Desktop));

        int fd2 = -1;
        const int s2 = Morph::acquireLowestFreeSlot(lockDir, 1, fd2);
        QCOMPARE(s2, 2);
        QVERIFY(fd2 >= 0);
        const QString p2Desktop = Morph::writeQt6DesktopEntry(
            appsDir, QStringLiteral("/opt/morph/run.sh"),
            QStringLiteral("/opt/morph/icon.svg"), QString(), 2);
        QVERIFY(QFileInfo::exists(p2Desktop));

        // Write a stale unlocked slot-9 entry and verify cleanup removes slot 9
        // while keeping active slot 2 and primary slot 1 intact.
        const QString stale9Desktop = Morph::writeQt6DesktopEntry(
            appsDir, QStringLiteral("/opt/morph/run.sh"),
            QStringLiteral("/opt/morph/icon.svg"), QString(), 9);
        QVERIFY(QFileInfo::exists(stale9Desktop));

        Morph::cleanupStaleWindowSlotDesktopFiles(appsDir, lockDir, 2);
        QVERIFY(QFileInfo::exists(p1Desktop)); // slot 1 lock is still held
        QVERIFY(QFileInfo::exists(p2Desktop));
        QVERIFY(!QFileInfo::exists(stale9Desktop));

        // Releasing slot 2 removes morph-browser-qt6-win-2.desktop and unlocks slot 2.
        Morph::releaseSlotLockAndDesktopFile(fd2, p2Desktop);
        QCOMPARE(fd2, -1);
        QVERIFY(!QFileInfo::exists(p2Desktop));
        QVERIFY(!Morph::isSlotLockHeld(Morph::slotLockFilePath(lockDir, 2)));

        // Releasing slot 1 also removes primary runtime morph-browser-qt6.desktop (no leftover shortcut).
        Morph::releaseSlotLockAndDesktopFile(fd1, p1Desktop);
        QCOMPARE(fd1, -1);
        QVERIFY(!QFileInfo::exists(p1Desktop));

        // If slot 1 crashed leaving an unlocked morph-browser-qt6.desktop while slot 2 starts, stale cleanup removes slot 1 too.
        const QString stale1Desktop = Morph::writeQt6DesktopEntry(
            appsDir, QStringLiteral("/opt/morph/run.sh"),
            QStringLiteral("/opt/morph/icon.svg"), QString(), 1);
        QVERIFY(QFileInfo::exists(stale1Desktop));
        Morph::cleanupStaleWindowSlotDesktopFiles(appsDir, lockDir, 2);
        QVERIFY(!QFileInfo::exists(stale1Desktop));

        // Slot 2 is reusable again after slot 1 is held.
        QCOMPARE(Morph::acquireLowestFreeSlot(lockDir, 1, fd1), 1);
        QCOMPARE(Morph::acquireLowestFreeSlot(lockDir, 1, fd2), 2);
        Morph::releaseSlotLockAndDesktopFile(fd2, QString());
        Morph::releaseSlotLockAndDesktopFile(fd1, QString());

        // Safe DESKTOP_FILE_HINT resolution only returns existing entries.
        QTemporaryDir compDir;
        QVERIFY(compDir.isValid());
        const QString fallbackFile = compDir.filePath(QStringLiteral("morph-browser-qt6.desktop"));
        QFile f(fallbackFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[Desktop Entry]\nName=Morph\n");
        f.close();
        QCOMPARE(Morph::resolveCompositorSafeDesktopHint(
                     QStringLiteral("morph-browser-qt6-win-99.desktop"), compDir.path()),
                 QStringLiteral("morph-browser-qt6.desktop"));
    }

    void testForwardArgsToPrimarySingletonSocket()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QByteArray prevDataHome = qgetenv("XDG_DATA_HOME");
        const bool hadDataHome = qEnvironmentVariableIsSet("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", temp.path().toUtf8());
        QCoreApplication::setOrganizationName(QStringLiteral("morph-browser"));
        QCoreApplication::setApplicationName(QStringLiteral("morph-browser"));

        const QString sockPath =
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
            + QStringLiteral("/morph-browser/SingletonSocket");

        SingleInstanceManager server;
        QVERIFY(server.run(QStringList(), QStringLiteral("morph-browser")));
        QSignalSpy spy(&server, &SingleInstanceManager::newInstanceLaunched);

        const QStringList sentArgs{QStringLiteral("https://example.org/test")};
        bool forwarded = false;
        QThread *clientThread = QThread::create([&]() {
            forwarded = Morph::forwardArgsToPrimarySingletonSocket(sockPath, sentArgs, 1500);
        });
        clientThread->start();

        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.takeFirst().at(0).toStringList(), sentArgs);
        QVERIFY(clientThread->wait(2000));
        delete clientThread;
        QVERIFY(forwarded);

        if (hadDataHome) {
            qputenv("XDG_DATA_HOME", prevDataHome);
        } else {
            qunsetenv("XDG_DATA_HOME");
        }
    }
};

QTEST_MAIN(WindowSlotUtilsTests)
#include "tst_WindowSlotUtilsTests.moc"

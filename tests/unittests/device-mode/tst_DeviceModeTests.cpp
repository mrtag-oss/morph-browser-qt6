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
#include "device-mode-utils.h"

#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>
#include <QtTest/QtTest>

using Morph::DeviceChassis;
using Morph::DeviceEnvironmentSignals;
using Morph::detectDesktopEnvironment;

class DeviceModeTests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testChassisParsers()
    {
        QCOMPARE(Morph::parseDmiChassisType(3), DeviceChassis::Desktop);
        QCOMPARE(Morph::parseDmiChassisType(9), DeviceChassis::Laptop);
        QCOMPARE(Morph::parseDmiChassisType(10), DeviceChassis::Laptop);
        QCOMPARE(Morph::parseDmiChassisType(11), DeviceChassis::Handset);
        QCOMPARE(Morph::parseDmiChassisType(30), DeviceChassis::Tablet);
        QCOMPARE(Morph::parseDmiChassisType(1), DeviceChassis::Unknown);

        QCOMPARE(Morph::parseMachineInfoChassis(QStringLiteral("desktop")), DeviceChassis::Desktop);
        QCOMPARE(Morph::parseMachineInfoChassis(QStringLiteral("laptop")), DeviceChassis::Laptop);
        QCOMPARE(Morph::parseMachineInfoChassis(QStringLiteral("vm")), DeviceChassis::VM);
        QCOMPARE(Morph::parseMachineInfoChassis(QStringLiteral("handset")), DeviceChassis::Handset);
        QCOMPARE(Morph::parseMachineInfoChassis(QStringLiteral("tablet")), DeviceChassis::Tablet);
        QCOMPARE(Morph::parseMachineInfoChassis(QStringLiteral("unknown")), DeviceChassis::Unknown);
    }

    void testDesktopEnvironments()
    {
        // Lomiri desktop VM / PC
        {
            DeviceEnvironmentSignals s;
            s.xdgCurrentDesktop = QStringLiteral("Lomiri");
            s.ubuntuPlatformBackend = QStringLiteral("desktop_mirclient");
            s.hasPointerDevice = true;
            s.screenWidthPx = 1280;
            s.screenHeightPx = 720;
            QVERIFY(detectDesktopEnvironment(s));
        }

        // Standard Linux desktop (GNOME/KDE)
        {
            DeviceEnvironmentSignals s;
            s.xdgCurrentDesktop = QStringLiteral("ubuntu:GNOME");
            s.chassis = DeviceChassis::Desktop;
            s.hasPointerDevice = true;
            s.screenWidthPx = 1920;
            s.screenHeightPx = 1080;
            s.screenDiagonalMm = 610.0;
            QVERIFY(detectDesktopEnvironment(s));
        }

        // Touchscreen laptop (2-in-1 with touchpad + touch)
        {
            DeviceEnvironmentSignals s;
            s.xdgCurrentDesktop = QStringLiteral("KDE");
            s.chassis = DeviceChassis::Laptop;
            s.hasPointerDevice = true;
            s.hasTouchScreen = true;
            s.screenWidthPx = 1920;
            s.screenHeightPx = 1080;
            s.screenDiagonalMm = 338.0;
            QVERIFY(detectDesktopEnvironment(s));
        }

        // Generic VM with unknown DMI type (type 1)
        {
            DeviceEnvironmentSignals s;
            s.chassis = DeviceChassis::Unknown;
            s.hasPointerDevice = true;
            s.screenWidthPx = 1280;
            s.screenHeightPx = 720;
            QVERIFY(detectDesktopEnvironment(s));
        }

        // Lomiri Convergence: Ubuntu Touch phone docked to 24" monitor + mouse
        {
            DeviceEnvironmentSignals s;
            s.xdgCurrentDesktop = QStringLiteral("Lomiri");
            s.ubuntuPlatformBackend = QStringLiteral("touch_mirclient");
            s.isHybris = true;
            s.chassis = DeviceChassis::Handset;
            s.hasPointerDevice = true;
            s.hasTouchScreen = true;
            s.screenWidthPx = 1920;
            s.screenHeightPx = 1080;
            s.screenDiagonalMm = 610.0;
            QVERIFY(detectDesktopEnvironment(s));
        }

        // Tablet docked with pointer on large display
        {
            DeviceEnvironmentSignals s;
            s.chassis = DeviceChassis::Tablet;
            s.hasPointerDevice = true;
            s.hasTouchScreen = true;
            s.screenWidthPx = 1280;
            s.screenHeightPx = 800;
            s.screenDiagonalMm = 260.0;
            QVERIFY(detectDesktopEnvironment(s));
        }
    }

    void testMobileEnvironments()
    {
        // Ubuntu Touch phone (Halium / libhybris)
        {
            DeviceEnvironmentSignals s;
            s.xdgCurrentDesktop = QStringLiteral("Lomiri");
            s.ubuntuPlatformBackend = QStringLiteral("touch_mirclient");
            s.isHybris = true;
            s.hasTouchScreen = true;
            s.screenWidthPx = 360;
            s.screenHeightPx = 780;
            s.screenDiagonalMm = 152.0;
            QVERIFY(!detectDesktopEnvironment(s));
        }

        // Ubuntu Touch tablet (touch-only, no mouse)
        {
            DeviceEnvironmentSignals s;
            s.xdgCurrentDesktop = QStringLiteral("Lomiri");
            s.isHybris = true;
            s.chassis = DeviceChassis::Tablet;
            s.hasTouchScreen = true;
            s.screenWidthPx = 1280;
            s.screenHeightPx = 800;
            s.screenDiagonalMm = 256.0;
            QVERIFY(!detectDesktopEnvironment(s));
        }

        // PinePhone / Librem 5 on Phosh
        {
            DeviceEnvironmentSignals s;
            s.xdgCurrentDesktop = QStringLiteral("Phosh:GNOME");
            s.hasTouchScreen = true;
            s.screenWidthPx = 360;
            s.screenHeightPx = 720;
            s.screenDiagonalMm = 150.0;
            QVERIFY(!detectDesktopEnvironment(s));
        }

        // Plasma Mobile
        {
            DeviceEnvironmentSignals s;
            s.qtQuickControlsMobile = true;
            s.plasmaPlatform = QStringLiteral("phone");
            s.hasTouchScreen = true;
            s.screenWidthPx = 412;
            s.screenHeightPx = 915;
            s.screenDiagonalMm = 160.0;
            QVERIFY(!detectDesktopEnvironment(s));
        }

        // Mainline Linux phone running Lomiri with no hybris & unknown chassis
        {
            DeviceEnvironmentSignals s;
            s.xdgCurrentDesktop = QStringLiteral("Lomiri");
            s.hasTouchScreen = true;
            s.screenWidthPx = 360;
            s.screenHeightPx = 720;
            s.screenDiagonalMm = 150.0;
            QVERIFY(!detectDesktopEnvironment(s));
        }

        // Small physical phone screen even if a virtual pointer is present
        {
            DeviceEnvironmentSignals s;
            s.hasPointerDevice = true;
            s.hasTouchScreen = true;
            s.screenWidthPx = 390;
            s.screenHeightPx = 844;
            s.screenDiagonalMm = 154.0;
            QVERIFY(!detectDesktopEnvironment(s));
        }
    }

    void testExplicitOverrides()
    {
        DeviceEnvironmentSignals phoneSignals;
        phoneSignals.isHybris = true;
        phoneSignals.hasTouchScreen = true;
        phoneSignals.screenDiagonalMm = 150.0;
        phoneSignals.envFormFactorOverride = QStringLiteral("desktop");
        QVERIFY(detectDesktopEnvironment(phoneSignals));

        DeviceEnvironmentSignals desktopSignals;
        desktopSignals.chassis = DeviceChassis::Desktop;
        desktopSignals.hasPointerDevice = true;
        desktopSignals.screenWidthPx = 1920;
        desktopSignals.screenHeightPx = 1080;
        desktopSignals.envFormFactorOverride = QStringLiteral("mobile");
        QVERIFY(!detectDesktopEnvironment(desktopSignals));
    }

    void testBrowserUtilsEnvOverrideAndSavedKeyCheck()
    {
        const QByteArray origOverride = qgetenv("MORPH_FORM_FACTOR");
        const QByteArray origXdgConfig = qgetenv("XDG_CONFIG_HOME");

        QTemporaryDir cfgDir;
        QVERIFY(cfgDir.isValid());
        qputenv("XDG_CONFIG_HOME", cfgDir.path().toUtf8());
        QCoreApplication::setOrganizationName(QStringLiteral("morph-browser-test-dm"));
        QCoreApplication::setApplicationName(QStringLiteral("morph-browser-test-dm"));

        BrowserUtils utils;
        QVERIFY(!utils.hasSavedDesktopModeSetting());

        qputenv("MORPH_FORM_FACTOR", "desktop");
        QVERIFY(utils.defaultDesktopMode());

        qputenv("MORPH_FORM_FACTOR", "mobile");
        QVERIFY(!utils.defaultDesktopMode());

        {
            QSettings s;
            s.setValue(QStringLiteral("setDesktopMode"), false);
            s.sync();
        }
        QVERIFY(utils.hasSavedDesktopModeSetting());

        if (origOverride.isEmpty()) qunsetenv("MORPH_FORM_FACTOR");
        else qputenv("MORPH_FORM_FACTOR", origOverride);
        if (origXdgConfig.isEmpty()) qunsetenv("XDG_CONFIG_HOME");
        else qputenv("XDG_CONFIG_HOME", origXdgConfig);
    }
};

QTEST_MAIN(DeviceModeTests)
#include "tst_DeviceModeTests.moc"

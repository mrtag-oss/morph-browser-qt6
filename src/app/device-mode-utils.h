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

#ifndef __DEVICE_MODE_UTILS_H__
#define __DEVICE_MODE_UTILS_H__

#include <QtCore/QFile>
#include <QtCore/QSize>
#include <QtCore/QSizeF>
#include <QtCore/QString>
#include <QtCore/QtMath>
#include <QtGui/QGuiApplication>
#include <QtGui/QInputDevice>
#include <QtGui/QScreen>

namespace Morph
{

enum class DeviceChassis
{
    Unknown,
    Desktop,
    Laptop,
    Server,
    VM,
    Handset,
    Tablet
};

struct DeviceEnvironmentSignals
{
    QString envFormFactorOverride;
    bool qtQuickControlsMobile = false;
    QString xdgCurrentDesktop;
    QString desktopSession;
    QString plasmaPlatform;
    QString ubuntuPlatformBackend;
    bool isHybris = false;
    DeviceChassis chassis = DeviceChassis::Unknown;
    bool hasPointerDevice = false;
    bool hasTouchScreen = false;
    int screenWidthPx = 0;
    int screenHeightPx = 0;
    qreal screenDiagonalMm = 0.0;
};

inline DeviceChassis parseDmiChassisType(int dmiCode)
{
    switch (dmiCode) {
    case 3:  // Desktop
    case 4:  // Low Profile Desktop
    case 6:  // Mini Tower
    case 7:  // Tower
    case 13: // All in One
    case 15: // Space-saving
    case 16: // Lunch Box
    case 35: // Mini PC
    case 36: // Stick PC
        return DeviceChassis::Desktop;
    case 8:  // Portable
    case 9:  // Laptop
    case 10: // Notebook
    case 14: // Sub Notebook
        return DeviceChassis::Laptop;
    case 17: // Main Server Chassis
    case 23: // Rack Mount Chassis
    case 25: // Multi-system
    case 28: // Blade
    case 29: // Blade Enclosure
        return DeviceChassis::Server;
    case 11: // Hand Held
        return DeviceChassis::Handset;
    case 30: // Tablet
    case 31: // Convertible
    case 32: // Detachable
        return DeviceChassis::Tablet;
    default:
        return DeviceChassis::Unknown;
    }
}

inline DeviceChassis parseMachineInfoChassis(const QString &value)
{
    const QString v = value.trimmed().toLower();
    if (v == QLatin1String("desktop") || v == QLatin1String("workstation")
        || v == QLatin1String("all-in-one") || v == QLatin1String("mini-pc")) {
        return DeviceChassis::Desktop;
    }
    if (v == QLatin1String("laptop") || v == QLatin1String("notebook")
        || v == QLatin1String("convertible")) {
        return DeviceChassis::Laptop;
    }
    if (v == QLatin1String("server")) {
        return DeviceChassis::Server;
    }
    if (v == QLatin1String("vm") || v == QLatin1String("container")) {
        return DeviceChassis::VM;
    }
    if (v == QLatin1String("handset") || v == QLatin1String("phone")
        || v == QLatin1String("watch")) {
        return DeviceChassis::Handset;
    }
    if (v == QLatin1String("tablet")) {
        return DeviceChassis::Tablet;
    }
    return DeviceChassis::Unknown;
}

inline bool isMobileShellName(const QString &name)
{
    const QString lower = name.toLower();
    return lower.contains(QLatin1String("phosh"))
        || lower.contains(QLatin1String("plasma-mobile"))
        || lower.contains(QLatin1String("sxmo"))
        || lower.contains(QLatin1String("sailfish"));
}

/**
 * Determines whether Morph Browser should default to Desktop mode (true) or
 * Mobile mode (false) for the given hardware/session signals.
 */
inline bool detectDesktopEnvironment(const DeviceEnvironmentSignals &s)
{
    // 1. Explicit override (e.g. MORPH_FORM_FACTOR=desktop|mobile)
    const QString overrideVal = s.envFormFactorOverride.trimmed().toLower();
    if (overrideVal == QLatin1String("desktop")
        || overrideVal == QLatin1String("pc")
        || overrideVal == QLatin1String("laptop")) {
        return true;
    }
    if (overrideVal == QLatin1String("mobile")
        || overrideVal == QLatin1String("phone")
        || overrideVal == QLatin1String("handset")
        || overrideVal == QLatin1String("tablet")) {
        return false;
    }

    if (s.qtQuickControlsMobile) {
        return false;
    }

    const int maxDim = qMax(s.screenWidthPx, s.screenHeightPx);
    const int minDim = qMin(s.screenWidthPx, s.screenHeightPx);
    const bool hasKnownDiag = s.screenDiagonalMm >= 20.0 && s.screenDiagonalMm < 5000.0;
    const bool smallPhonePhysicalScreen = hasKnownDiag && s.screenDiagonalMm < 190.0;
    const bool largeDesktopPhysicalScreen = !hasKnownDiag || s.screenDiagonalMm >= 220.0;
    const bool largeDesktopLogicalScreen = (maxDim >= 1024 && minDim >= 600);
    const bool smallPhoneLogicalScreen = (maxDim > 0 && minDim > 0 && minDim <= 600 && maxDim < 1024);
    const bool dockedConvergenceDesktop = s.hasPointerDevice && largeDesktopLogicalScreen && largeDesktopPhysicalScreen;

    // 2. Explicit mobile shell / Halium / Ubuntu Touch platform indicators
    const bool mobileShell = isMobileShellName(s.xdgCurrentDesktop)
        || isMobileShellName(s.desktopSession)
        || s.plasmaPlatform.toLower().contains(QLatin1String("phone"));
    const QString backendLower = s.ubuntuPlatformBackend.trimmed().toLower();
    const bool touchPlatformBackend = backendLower.startsWith(QLatin1String("touch_"));
    const bool desktopPlatformBackend = backendLower.startsWith(QLatin1String("desktop_"));

    if (mobileShell || touchPlatformBackend || s.isHybris) {
        return dockedConvergenceDesktop;
    }

    // 3. Explicit desktop Mir/Lomiri backend (e.g. Lomiri desktop session)
    if (desktopPlatformBackend) {
        if (smallPhonePhysicalScreen && s.hasTouchScreen && !s.hasPointerDevice) {
            return false;
        }
        return true;
    }

    // 4. System chassis hints (DMI / /etc/machine-info / device-tree)
    switch (s.chassis) {
    case DeviceChassis::Desktop:
    case DeviceChassis::Laptop:
    case DeviceChassis::Server:
    case DeviceChassis::VM:
        return true;
    case DeviceChassis::Handset:
    case DeviceChassis::Tablet:
        return dockedConvergenceDesktop;
    case DeviceChassis::Unknown:
        break;
    }

    // 5. Input & display heuristics for generic Linux Wayland/X11 hosts
    if (s.hasTouchScreen && !s.hasPointerDevice) {
        return false;
    }
    if (smallPhonePhysicalScreen) {
        return false;
    }
    if (smallPhoneLogicalScreen && s.hasTouchScreen) {
        return false;
    }
    if (s.hasPointerDevice) {
        return true;
    }
    if (smallPhoneLogicalScreen) {
        return false;
    }
    return true;
}

inline DeviceChassis readSystemChassis()
{
    QFile machineInfo(QStringLiteral("/etc/machine-info"));
    if (machineInfo.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QByteArray raw = machineInfo.readAll();
        const QList<QByteArray> lines = raw.split('\n');
        for (const QByteArray &line : lines) {
            const QString trimmed = QString::fromUtf8(line).trimmed();
            if (trimmed.startsWith(QLatin1String("CHASSIS="))) {
                QString val = trimmed.mid(8).trimmed();
                if (val.size() >= 2 && ((val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"')))
                                        || (val.startsWith(QLatin1Char('\'')) && val.endsWith(QLatin1Char('\''))))) {
                    val = val.mid(1, val.size() - 2);
                }
                const DeviceChassis parsed = parseMachineInfoChassis(val);
                if (parsed != DeviceChassis::Unknown) {
                    return parsed;
                }
            }
        }
    }

    QFile dmiChassis(QStringLiteral("/sys/class/dmi/id/chassis_type"));
    if (dmiChassis.open(QIODevice::ReadOnly | QIODevice::Text)) {
        bool ok = false;
        const int code = QString::fromLatin1(dmiChassis.readAll()).trimmed().toInt(&ok);
        if (ok) {
            const DeviceChassis parsed = parseDmiChassisType(code);
            if (parsed != DeviceChassis::Unknown) {
                return parsed;
            }
        }
    }

    QFile dtChassis(QStringLiteral("/sys/firmware/devicetree/base/chassis-type"));
    if (dtChassis.open(QIODevice::ReadOnly)) {
        QByteArray raw = dtChassis.readAll();
        raw.replace('\0', ' ');
        const DeviceChassis parsed = parseMachineInfoChassis(QString::fromUtf8(raw));
        if (parsed != DeviceChassis::Unknown) {
            return parsed;
        }
    }

    return DeviceChassis::Unknown;
}

inline DeviceEnvironmentSignals collectCurrentDeviceSignals()
{
    DeviceEnvironmentSignals s;
    s.envFormFactorOverride = qEnvironmentVariable("MORPH_FORM_FACTOR");
    const QString qtMobile = qEnvironmentVariable("QT_QUICK_CONTROLS_MOBILE").trimmed().toLower();
    s.qtQuickControlsMobile = (qtMobile == QLatin1String("1") || qtMobile == QLatin1String("true"));
    s.xdgCurrentDesktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP");
    s.desktopSession = qEnvironmentVariable("DESKTOP_SESSION");
    s.plasmaPlatform = qEnvironmentVariable("PLASMA_PLATFORM");
    s.ubuntuPlatformBackend = qEnvironmentVariable("UBUNTU_PLATFORM_API_BACKEND");
    s.isHybris = QFile::exists(QStringLiteral("/usr/share/glvnd/egl_vendor.d/10_libhybris.json"))
        || QFile::exists(QStringLiteral("/system/build.prop"))
        || QFile::exists(QStringLiteral("/android/system/build.prop"));
    s.chassis = readSystemChassis();

    if (qApp) {
        const auto devices = QInputDevice::devices();
        for (const QInputDevice *dev : devices) {
            if (!dev) {
                continue;
            }
            const auto type = dev->type();
            if (type == QInputDevice::DeviceType::Mouse
                || type == QInputDevice::DeviceType::TouchPad) {
                s.hasPointerDevice = true;
            } else if (type == QInputDevice::DeviceType::TouchScreen) {
                const QString devName = dev->name().toLower();
                if (devName.contains(QLatin1String("virtualps/2"))
                    || devName.contains(QLatin1String("vmware"))
                    || devName.contains(QLatin1String("vmmouse"))
                    || devName.contains(QLatin1String("qemu"))
                    || devName.contains(QLatin1String("virtualbox"))) {
                    continue;
                }
                s.hasTouchScreen = true;
            }
        }

        if (QScreen *screen = QGuiApplication::primaryScreen()) {
            const QSize logicalSize = screen->size();
            s.screenWidthPx = logicalSize.width();
            s.screenHeightPx = logicalSize.height();
            const QSizeF physSize = screen->physicalSize();
            if (physSize.width() >= 20.0 && physSize.height() >= 20.0
                && physSize.width() < 5000.0 && physSize.height() < 5000.0) {
                s.screenDiagonalMm = qSqrt(physSize.width() * physSize.width()
                                           + physSize.height() * physSize.height());
            }
        }
    }

    return s;
}

inline bool detectCurrentDesktopEnvironment()
{
    return detectDesktopEnvironment(collectCurrentDeviceSignals());
}

} // namespace Morph

#endif // __DEVICE_MODE_UTILS_H__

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

#ifndef __WEBGL_UTILS_H__
#define __WEBGL_UTILS_H__

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <unistd.h>

namespace Morph
{

struct WebGLGpuSignals
{
    bool libglAlwaysSoftware = false;
    QString mesaDriverOverride;
    QString galliumDriver;
    QString qtQuickBackend;
    bool hasAccessibleRenderNode = false;
    QStringList drmDrivers;
};

inline bool isVirtualOrSoftwareDrmDriver(const QString &driver)
{
    const QString d = driver.trimmed().toLower();
    if (d.isEmpty()) {
        return false;
    }
    static const QStringList kVirtualDrivers = {
        QStringLiteral("vmwgfx"),
        QStringLiteral("vboxvideo"),
        QStringLiteral("qxl"),
        QStringLiteral("cirrus"),
        QStringLiteral("bochs"),
        QStringLiteral("bochs-drm"),
        QStringLiteral("simpledrm"),
        QStringLiteral("efifb"),
        QStringLiteral("vesafb"),
        QStringLiteral("vkms"),
        QStringLiteral("vgem"),
        QStringLiteral("hyperv_drm"),
        QStringLiteral("gud"),
        QStringLiteral("udl"),
        QStringLiteral("evdi"),
        QStringLiteral("ast"),
        QStringLiteral("mgag200"),
    };
    return kVirtualDrivers.contains(d);
}

inline bool shouldDisableWebEngineGbm(const WebGLGpuSignals &s)
{
    if (s.libglAlwaysSoftware) {
        return true;
    }
    const QString mesa = s.mesaDriverOverride.trimmed().toLower();
    if (mesa == QLatin1String("swrast") || mesa == QLatin1String("llvmpipe") ||
        mesa == QLatin1String("softpipe")) {
        return true;
    }
    const QString gallium = s.galliumDriver.trimmed().toLower();
    if (gallium == QLatin1String("llvmpipe") || gallium == QLatin1String("softpipe")) {
        return true;
    }
    if (s.qtQuickBackend.trimmed().toLower() == QLatin1String("software")) {
        return true;
    }
    if (!s.hasAccessibleRenderNode) {
        return true;
    }
    if (!s.drmDrivers.isEmpty()) {
        bool hasRealHardwareDriver = false;
        for (const QString &drv : s.drmDrivers) {
            if (!drv.trimmed().isEmpty() && !isVirtualOrSoftwareDrmDriver(drv)) {
                hasRealHardwareDriver = true;
                break;
            }
        }
        if (!hasRealHardwareDriver) {
            return true;
        }
    }
    return false;
}

inline QString parseDrmUeventDriver(const QByteArray &ueventContents)
{
    const QList<QByteArray> lines = ueventContents.split('\n');
    for (const QByteArray &rawLine : lines) {
        const QByteArray line = rawLine.trimmed();
        if (line.startsWith("DRIVER=")) {
            return QString::fromLatin1(line.mid(7)).trimmed();
        }
    }
    return QString();
}

inline WebGLGpuSignals collectCurrentWebGLGpuSignals()
{
    WebGLGpuSignals s;
    const QString swEnv = qEnvironmentVariable("LIBGL_ALWAYS_SOFTWARE").trimmed().toLower();
    s.libglAlwaysSoftware = (swEnv == QLatin1String("1") || swEnv == QLatin1String("true") ||
                             swEnv == QLatin1String("yes"));
    s.mesaDriverOverride = qEnvironmentVariable("MESA_LOADER_DRIVER_OVERRIDE");
    s.galliumDriver = qEnvironmentVariable("GALLIUM_DRIVER");
    s.qtQuickBackend = qEnvironmentVariable("QT_QUICK_BACKEND");

    QDir driDir(QStringLiteral("/dev/dri"));
    if (driDir.exists()) {
        const QStringList renderNodes =
            driDir.entryList({QStringLiteral("renderD*")}, QDir::System | QDir::Files);
        for (const QString &node : renderNodes) {
            const QByteArray path = driDir.filePath(node).toLocal8Bit();
            if (::access(path.constData(), R_OK | W_OK) == 0) {
                s.hasAccessibleRenderNode = true;
                break;
            }
        }
    }

    QDir sysDrm(QStringLiteral("/sys/class/drm"));
    if (sysDrm.exists()) {
        const QStringList cards = sysDrm.entryList({QStringLiteral("card*")}, QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &card : cards) {
            if (card.contains(QLatin1Char('-'))) {
                continue; // skip connector entries like card0-Virtual-1
            }
            QFile uevent(sysDrm.filePath(card + QStringLiteral("/device/uevent")));
            if (uevent.open(QIODevice::ReadOnly)) {
                const QString drv = parseDrmUeventDriver(uevent.readAll());
                if (!drv.isEmpty() && !s.drmDrivers.contains(drv)) {
                    s.drmDrivers.append(drv);
                }
            }
        }
    }

    return s;
}

inline bool hasChromiumFlagToken(const QByteArray &flags, const QByteArray &flag)
{
    const QList<QByteArray> tokens = flags.simplified().split(' ');
    for (const QByteArray &tok : tokens) {
        if (tok == flag || tok.startsWith(flag + '=')) {
            return true;
        }
    }
    return false;
}

inline QByteArray mergeWebGLChromiumFlags(const QByteArray &existingFlags,
                                          bool disableAccelerated2dCanvas = false)
{
    QByteArray out = existingFlags.trimmed();
    if (hasChromiumFlagToken(out, "--disable-webgl") ||
        hasChromiumFlagToken(out, "--disable-gpu")) {
        return out;
    }

    auto appendIfMissing = [&out](const QByteArray &flag) {
        if (!hasChromiumFlagToken(out, flag)) {
            if (!out.isEmpty()) {
                out += ' ';
            }
            out += flag;
        }
    };

    appendIfMissing("--ignore-gpu-blocklist");
    appendIfMissing("--enable-webgl");
    appendIfMissing("--enable-unsafe-swiftshader");
    if (disableAccelerated2dCanvas && !hasChromiumFlagToken(out, "--enable-accelerated-2d-canvas")) {
        appendIfMissing("--disable-accelerated-2d-canvas");
    }
    return out;
}

inline bool shouldEnableAccelerated2dCanvas()
{
    if (qEnvironmentVariable("QTWEBENGINE_FORCE_USE_GBM").trimmed() == QLatin1String("0")) {
        return false;
    }
    const QByteArray flags = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS");
    if (hasChromiumFlagToken(flags, "--disable-accelerated-2d-canvas")) {
        return false;
    }
    return !shouldDisableWebEngineGbm(collectCurrentWebGLGpuSignals());
}

inline void configureWebGLForProcess()
{
    if (qEnvironmentVariable("MORPH_DISABLE_WEBGL").trimmed() == QLatin1String("1")) {
        return;
    }

    const WebGLGpuSignals gpuSignals = collectCurrentWebGLGpuSignals();
    // On software rasterizers and virtual GPUs (e.g. VMware vmwgfx / Mesa llvmpipe),
    // QtWebEngine's direct GBM NativePixmap scanout allocation fails when
    // --ignore-gpu-blocklist is active. Disable GBM only when no real hardware DRM
    // GPU is available, leaving zero-copy GBM intact on native Intel/AMD/NVIDIA/ARM GPUs.
    bool gbmDisabled = (qEnvironmentVariable("QTWEBENGINE_FORCE_USE_GBM").trimmed() == QLatin1String("0"));
    if (qEnvironmentVariableIsEmpty("QTWEBENGINE_FORCE_USE_GBM") &&
        shouldDisableWebEngineGbm(gpuSignals)) {
        qputenv("QTWEBENGINE_FORCE_USE_GBM", "0");
        gbmDisabled = true;
    }

    // Without GBM DMA-BUF interop, Chromium falls back to Vulkan for accelerated 2D
    // canvases while ANGLE WebGL runs on OpenGL ES, causing texImage2D(canvas2d)
    // (e.g. https://get.webgl.org/webgl2/) to upload empty textures. Keeping 2D canvas
    // on CPU when GBM is disabled ensures reliable WebGL/WebGL2 texture uploads.
    const QByteArray merged =
        mergeWebGLChromiumFlags(qgetenv("QTWEBENGINE_CHROMIUM_FLAGS"), gbmDisabled);
    if (!merged.isEmpty()) {
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS", merged);
    }
}

} // namespace Morph

#endif // __WEBGL_UTILS_H__

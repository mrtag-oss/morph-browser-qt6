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

#include <QtTest/QtTest>
#include "webgl-utils.h"

using namespace Morph;

class WebGLUtilsTests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testVirtualDriversIdentified()
    {
        QVERIFY(isVirtualOrSoftwareDrmDriver(QStringLiteral("vmwgfx")));
        QVERIFY(isVirtualOrSoftwareDrmDriver(QStringLiteral("VMWGFX")));
        QVERIFY(isVirtualOrSoftwareDrmDriver(QStringLiteral("vboxvideo")));
        QVERIFY(isVirtualOrSoftwareDrmDriver(QStringLiteral("qxl")));
        QVERIFY(isVirtualOrSoftwareDrmDriver(QStringLiteral("simpledrm")));
        QVERIFY(isVirtualOrSoftwareDrmDriver(QStringLiteral("bochs-drm")));

        QVERIFY(!isVirtualOrSoftwareDrmDriver(QStringLiteral("i915")));
        QVERIFY(!isVirtualOrSoftwareDrmDriver(QStringLiteral("xe")));
        QVERIFY(!isVirtualOrSoftwareDrmDriver(QStringLiteral("amdgpu")));
        QVERIFY(!isVirtualOrSoftwareDrmDriver(QStringLiteral("nvidia-drm")));
        QVERIFY(!isVirtualOrSoftwareDrmDriver(QStringLiteral("msm")));
        QVERIFY(!isVirtualOrSoftwareDrmDriver(QStringLiteral("panfrost")));
        QVERIFY(!isVirtualOrSoftwareDrmDriver(QStringLiteral("virtio-pci")));
    }

    void testShouldDisableGbmForVmAndSoftware()
    {
        // VMware SVGA II -> must bypass GBM
        WebGLGpuSignals vm;
        vm.hasAccessibleRenderNode = true;
        vm.drmDrivers = {QStringLiteral("vmwgfx")};
        QVERIFY(shouldDisableWebEngineGbm(vm));

        // Real Intel GPU -> keep native hardware GBM enabled
        WebGLGpuSignals intel;
        intel.hasAccessibleRenderNode = true;
        intel.drmDrivers = {QStringLiteral("i915")};
        QVERIFY(!shouldDisableWebEngineGbm(intel));

        // Hybrid laptop with simpledrm + amdgpu -> keep hardware GBM enabled
        WebGLGpuSignals hybrid;
        hybrid.hasAccessibleRenderNode = true;
        hybrid.drmDrivers = {QStringLiteral("simpledrm"), QStringLiteral("amdgpu")};
        QVERIFY(!shouldDisableWebEngineGbm(hybrid));

        // Explicit software rendering env -> bypass GBM even on hardware GPU
        WebGLGpuSignals sw = intel;
        sw.libglAlwaysSoftware = true;
        QVERIFY(shouldDisableWebEngineGbm(sw));

        WebGLGpuSignals llvmpipe = intel;
        llvmpipe.galliumDriver = QStringLiteral("llvmpipe");
        QVERIFY(shouldDisableWebEngineGbm(llvmpipe));

        // No accessible /dev/dri/renderD* -> bypass GBM
        WebGLGpuSignals noDri = intel;
        noDri.hasAccessibleRenderNode = false;
        QVERIFY(shouldDisableWebEngineGbm(noDri));
    }

    void testParseDrmUeventDriver()
    {
        const QByteArray sample =
            "DRIVER=vmwgfx\n"
            "PCI_CLASS=30000\n"
            "PCI_ID=15AD:0405\n";
        QCOMPARE(parseDrmUeventDriver(sample), QStringLiteral("vmwgfx"));
        QCOMPARE(parseDrmUeventDriver(QByteArray("MAJOR=226\nMINOR=0\n")), QString());
    }

    void testMergeWebGLFlags()
    {
        const QByteArray merged = mergeWebGLChromiumFlags(QByteArray("--touch-events=disabled"));
        QVERIFY(hasChromiumFlagToken(merged, "--touch-events"));
        QVERIFY(hasChromiumFlagToken(merged, "--ignore-gpu-blocklist"));
        QVERIFY(hasChromiumFlagToken(merged, "--enable-webgl"));
        QVERIFY(hasChromiumFlagToken(merged, "--enable-unsafe-swiftshader"));

        // Idempotent: calling twice does not duplicate flags
        QCOMPARE(mergeWebGLChromiumFlags(merged), merged);

        // When GBM is disabled, accelerated 2D canvas is also disabled so
        // 2D-canvas -> WebGL2 texture uploads do not hit broken Vulkan/GL interop.
        const QByteArray mergedNoGbm = mergeWebGLChromiumFlags(QByteArray("--touch-events=disabled"), true);
        QVERIFY(hasChromiumFlagToken(mergedNoGbm, "--disable-accelerated-2d-canvas"));
        QCOMPARE(mergeWebGLChromiumFlags(mergedNoGbm, true), mergedNoGbm);

        // Respects explicit --enable-accelerated-2d-canvas override
        const QByteArray forcedAccel = mergeWebGLChromiumFlags(QByteArray("--enable-accelerated-2d-canvas"), true);
        QVERIFY(!hasChromiumFlagToken(forcedAccel, "--disable-accelerated-2d-canvas"));

        // Respects explicit user opt-outs
        const QByteArray disabledGl = QByteArray("--touch-events=disabled --disable-webgl");
        QCOMPARE(mergeWebGLChromiumFlags(disabledGl), disabledGl);

        const QByteArray disabledGpu = QByteArray("--disable-gpu");
        QCOMPARE(mergeWebGLChromiumFlags(disabledGpu), disabledGpu);
    }
};

QTEST_MAIN(WebGLUtilsTests)
#include "tst_WebGLUtilsTests.moc"

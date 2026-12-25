#!/usr/bin/env python3
import os
import re
import shutil
import glob
import subprocess
import tempfile

SRC_DIR = "/home/user/Downloads/morph-browser"
PORTABLE_DIR = "/home/user/Downloads/morph-browser/morph-browser-portable"
QT_DIR = "/home/user/Qt/6.12.1/gcc_64"
CODECS_OVERLAY_DIR = "/home/user/Qt/6.12.1/webengine-codecs-overlay"
BUILD_DIR = "/home/user/Downloads/morph-browser/build-qt6.12"
DEPS_CACHE_DIR = "/home/user/Downloads/morph-browser/portable-deps"

# AppImage-style core OS / GPU / Display / Audio / System libraries that MUST
# come from the target host OS so hardware acceleration (Mesa/NVIDIA/Intel/AMD),
# Wayland/X11, Fontconfig, D-Bus, and glibc match the host kernel & drivers.
CORE_HOST_LIB_PREFIXES = (
    "linux-vdso", "ld-linux",
    "libc.so.", "libm.so.", "libdl.so.", "librt.so.", "libpthread.so.",
    "libresolv.so.", "libutil.so.", "libnsl.so.", "libanl.so.", "libcrypt.so.",
    "libBrokenLocale.so.", "libmvec.so.", "libgcc_s.so.", "libstdc++.so.",
    # GPU / OpenGL / Vulkan / DRM / GBM / VDPAU
    "libGL.so.", "libGLX.so.", "libGLdispatch.so.", "libEGL.so.", "libGLESv2.so.",
    "libOpenGL.so.", "libvulkan.so.", "libdrm.so.", "libgbm.so.", "libglapi.so.",
    "libvdpau.so.",
    # Core X11 / Wayland client (auxiliary libxcb-* helpers ARE bundled for X11 safety!)
    "libX11.so.", "libX11-xcb.so.", "libXext.so.", "libXrender.so.", "libXrandr.so.",
    "libXfixes.so.", "libXdamage.so.", "libXcomposite.so.", "libXi.so.", "libXtst.so.",
    "libXcursor.so.", "libXinerama.so.", "libXau.so.", "libXdmcp.so.", "libSM.so.", "libICE.so.",
    "libXt.so.", "libxcb.so.",
    "libwayland-client.so.", "libwayland-cursor.so.", "libwayland-egl.so.", "libwayland-server.so.",
    # Audio / System / Font / Core GLib / Core TLS / NSS / CUPS
    "libasound.so.", "libpulse.so.", "libdbus-1.so.", "libsystemd.so.", "libudev.so.",
    "libfontconfig.so.", "libfreetype.so.", "libexpat.so.", "libz.so.", "libuuid.so.",
    "libglib-2.0.so.", "libgobject-2.0.so.", "libgio-2.0.so.", "libgmodule-2.0.so.", "libgthread-2.0.so.",
    "libffi.so.", "libpcre2-8.so.", "libmount.so.", "libblkid.so.", "libselinux.so.",
    "libgmp.so.", "libgpg-error.so.", "libgcrypt.so.", "libcap.so.", "liblzma.so.", "libzstd.so.", "liblz4.so.",
    "libharfbuzz.so.", "libgraphite2.so.", "libpng16.so.", "libbz2.so.",
    "libcups.so.", "libgssapi_krb5.so.", "libkrb5.so.", "libk5crypto.so.", "libcom_err.so.", "libkrb5support.so.",
    "libkeyutils.so.", "libssl.so.", "libcrypto.so.", "libgnutls.so.", "libnettle.so.", "libhogweed.so.",
    "libp11-kit.so.", "libtasn1.so.",
    "libnss3.so", "libnssutil3.so", "libsmime3.so", "libnspr4.so", "libplc4.so", "libplds4.so",
    "libatk-1.0.so.", "libatk-bridge-2.0.so.", "libatspi.so.", "libcairo.so.", "libpixman-1.so.",
    "libpango-1.0.so.", "libpangocairo-1.0.so.", "libpangoft2-1.0.so.", "libfribidi.so.", "libthai.so.", "libdatrie.so.",
    "libavahi-client.so.", "libavahi-common.so.",
)

# Optional/SONAME-sensitive host libraries placed in lib-fallback/.
# run.sh prefers host system libraries when present (so GPU drivers, system CA
# certs, Wayland/X11 match the host) and automatically symlinks ONLY the missing
# ones from lib-fallback/ into a per-user compat directory at startup.
FALLBACK_HOST_LIBS = [
    # GLVND pure dispatch wrapper (wraps host libGLdispatch.so.0 — zero driver code) & VDPAU loader.
    # NOTE: Real host GPU driver libraries (libGL, libEGL, libGLX, libGLdispatch,
    # libGLESv2, libdrm, libgbm) are intentionally NEVER placed here so hardware
    # acceleration always matches the host OS Mesa/NVIDIA/Intel/AMD drivers.
    "libOpenGL.so.0",
    "libvdpau.so.1",
    # NSS / NSPR + crypto/root-CA modules (often absent on clean Ubuntu with Snap Firefox)
    "libnss3.so", "libnssutil3.so", "libsmime3.so", "libssl3.so",
    "libnspr4.so", "libplc4.so", "libplds4.so",
    "libsoftokn3.so", "libfreebl3.so", "libfreeblpriv3.so", "libnssckbi.so", "libnssdbm3.so",
    # GnuTLS / Nettle / Kerberos (used by libavformat/Samba/SSH/Qt6Network)
    "libgnutls.so.30", "libnettle.so.8", "libhogweed.so.6", "libgmp.so.10",
    "libtasn1.so.6", "libp11-kit.so.0", "libffi.so.8",
    "libgssapi_krb5.so.2", "libkrb5.so.3", "libk5crypto.so.3",
    "libcom_err.so.2", "libkrb5support.so.0", "libkeyutils.so.1",
    # OpenSSL 3 (for distros without OpenSSL 3.x)
    "libcrypto.so.3", "libssl.so.3",
    # X11 extension & legacy toolkit libs (often absent on Wayland-only distros like Ubuntu 26.10)
    "libXcomposite.so.1", "libXdamage.so.1", "libXext.so.6", "libXfixes.so.3",
    "libXrandr.so.2", "libXrender.so.1", "libXtst.so.6",
    "libX11-xcb.so.1", "libXau.so.6", "libXdmcp.so.6",
    "libXt.so.6", "libSM.so.6", "libICE.so.6",
    # Audio / Print / Misc optional runtime libraries
    "libasound.so.2", "libcups.so.2", "libavahi-client.so.3", "libavahi-common.so.3",
    "libcap.so.2", "liblzma.so.5", "libzstd.so.1", "liblz4.so.1",
    "libpng16.so.16", "libharfbuzz.so.0", "libgraphite2.so.3",
    "libcairo.so.2", "libpixman-1.so.0", "libbz2.so.1.0",
    "libgcrypt.so.20", "libgpg-error.so.0", "libpcre2-8.so.0",
    "libexpat.so.1", "libuuid.so.1",
    # Wayland client libs (fallback only on pure-X11 hosts without Wayland)
    "libwayland-client.so.0", "libwayland-cursor.so.0", "libwayland-egl.so.1",
]


def is_core_host_lib(name: str) -> bool:
    return any(name.startswith(p) for p in CORE_HOST_LIB_PREFIXES)


def safe_copy(src, dst):
    if os.path.exists(dst) or os.path.islink(dst):
        tmp_dst = dst + ".tmp"
        if os.path.islink(tmp_dst) or os.path.exists(tmp_dst):
            os.remove(tmp_dst)
        shutil.copy2(src, tmp_dst)
        os.replace(tmp_dst, dst)
    else:
        shutil.copy2(src, dst)


def copy_soname_lib(src_path: str, soname: str, dest_dir: str):
    """Copy real library file and create exact SONAME file/symlink inside dest_dir."""
    if not src_path or not os.path.exists(src_path):
        return False
    real_src = os.path.realpath(src_path)
    real_name = os.path.basename(real_src)
    dst_real = os.path.join(dest_dir, real_name)
    if not os.path.exists(dst_real):
        safe_copy(real_src, dst_real)
    dst_link = os.path.join(dest_dir, soname)
    if soname != real_name:
        if os.path.islink(dst_link) or os.path.exists(dst_link):
            os.remove(dst_link)
        os.symlink(real_name, dst_link)
    return True


def bundle_non_core_deps(targets, dest_lib_dir, extra_ld_paths=()):
    """Recursively bundle all non-core shared libraries required by targets into dest_lib_dir."""
    os.makedirs(dest_lib_dir, exist_ok=True)
    env = os.environ.copy()
    ld_parts = [dest_lib_dir] + list(extra_ld_paths)
    env["LD_LIBRARY_PATH"] = ":".join(ld_parts)

    queue = [t for t in targets if os.path.exists(t)]
    scanned = set()
    bundled_count = 0

    while queue:
        cur = queue.pop(0)
        real_cur = os.path.realpath(cur)
        if real_cur in scanned:
            continue
        scanned.add(real_cur)
        res = subprocess.run(["ldd", cur], env=env, capture_output=True, text=True)
        for line in res.stdout.splitlines():
            line = line.strip()
            if " => " not in line or "not found" in line:
                continue
            soname, rest = line.split(" => ", 1)
            soname = soname.strip()
            path = rest.split(" (")[0].strip()
            if not path or not os.path.exists(path):
                continue
            if path.startswith(dest_lib_dir + "/"):
                if os.path.realpath(path) not in scanned:
                    queue.append(path)
                continue
            if is_core_host_lib(soname):
                continue
            if copy_soname_lib(path, soname, dest_lib_dir):
                bundled_count += 1
                dst_path = os.path.join(dest_lib_dir, soname)
                if os.path.realpath(dst_path) not in scanned:
                    queue.append(dst_path)
    return bundled_count


def ensure_xcb_cursor_lib(dest_lib_dir):
    """Ensure libxcb-cursor.so.0 is bundled so Qt 6.12 X11/xcb works on any Linux Xorg desktop."""
    if os.path.exists(os.path.join(dest_lib_dir, "libxcb-cursor.so.0")):
        return
    # 1. Check host system first
    for host_p in ("/usr/lib/x86_64-linux-gnu/libxcb-cursor.so.0", "/lib/x86_64-linux-gnu/libxcb-cursor.so.0"):
        if os.path.exists(host_p):
            copy_soname_lib(host_p, "libxcb-cursor.so.0", dest_lib_dir)
            return
    # 2. Check local cache directory
    os.makedirs(DEPS_CACHE_DIR, exist_ok=True)
    cached = os.path.join(DEPS_CACHE_DIR, "libxcb-cursor.so.0.0.0")
    if not os.path.exists(cached):
        tmpd = tempfile.mkdtemp(prefix="/tmp/mb-xcbcur-")
        try:
            subprocess.run(["apt-get", "download", "libxcb-cursor0"], cwd=tmpd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            debs = glob.glob(os.path.join(tmpd, "libxcb-cursor0*.deb"))
            if debs:
                ext = os.path.join(tmpd, "ext")
                subprocess.run(["dpkg-deb", "-x", debs[0], ext], check=True)
                found = glob.glob(os.path.join(ext, "usr/lib/*/libxcb-cursor.so.0.*"))
                if found:
                    safe_copy(found[0], cached)
        except Exception as exc:
            print(f"Warning: could not fetch libxcb-cursor0: {exc}")
        finally:
            shutil.rmtree(tmpd, ignore_errors=True)
    if os.path.exists(cached):
        copy_soname_lib(cached, "libxcb-cursor.so.0", dest_lib_dir)


print("1. Updating executables...")
safe_copy(f"{SRC_DIR}/portable-compat.sh", f"{PORTABLE_DIR}/compat-libs.sh")
os.chmod(f"{PORTABLE_DIR}/compat-libs.sh", 0o755)
os.makedirs(f"{PORTABLE_DIR}/bin", exist_ok=True)
safe_copy(f"{BUILD_DIR}/src/app/webbrowser/morph-browser", f"{PORTABLE_DIR}/bin/morph-browser")
safe_copy(f"{BUILD_DIR}/src/app/tabhost/morph-tab-host", f"{PORTABLE_DIR}/bin/morph-tab-host")
safe_copy(f"{BUILD_DIR}/src/app/webcontainer/webapp-container", f"{PORTABLE_DIR}/bin/webapp-container")
safe_copy(f"{QT_DIR}/libexec/QtWebEngineProcess", f"{PORTABLE_DIR}/bin/QtWebEngineProcess")
safe_copy(f"{SRC_DIR}/src/app/webcontainer/run-webapp.sh", f"{PORTABLE_DIR}/run-webapp.sh")
os.chmod(f"{PORTABLE_DIR}/bin/morph-browser", 0o755)
os.chmod(f"{PORTABLE_DIR}/bin/morph-tab-host", 0o755)
os.chmod(f"{PORTABLE_DIR}/bin/webapp-container", 0o755)
os.chmod(f"{PORTABLE_DIR}/bin/QtWebEngineProcess", 0o755)
os.chmod(f"{PORTABLE_DIR}/run-webapp.sh", 0o755)

# Write portable qt.conf so Qt locates plugins/qml/resources relative to bin/
with open(f"{PORTABLE_DIR}/bin/qt.conf", "w") as f:
    f.write(
        "[Paths]\n"
        "Prefix = ..\n"
        "Libraries = lib\n"
        "Plugins = plugins\n"
        "QmlImports = qml\n"
        "Translations = translations\n"
        "Data = .\n"
    )

print("2. Updating Morph Web & Morph Ui plugins...")
morph_web_dest = f"{PORTABLE_DIR}/qml/Morph/Web"
os.makedirs(morph_web_dest, exist_ok=True)
safe_copy(f"{BUILD_DIR}/src/Morph/Web/libmorph-web-plugin.so", f"{morph_web_dest}/libmorph-web-plugin.so")
for f in glob.glob(f"{SRC_DIR}/src/Morph/Web/qml/*.qml") + glob.glob(f"{BUILD_DIR}/src/Morph/Web/*.qml") + [f"{SRC_DIR}/src/Morph/Web/qml/qmldir", f"{BUILD_DIR}/src/Morph/Web/qmldir"]:
    if os.path.isfile(f):
        safe_copy(f, f"{morph_web_dest}/{os.path.basename(f)}")
os.makedirs(f"{morph_web_dest}/assets", exist_ok=True)
for f in glob.glob(f"{SRC_DIR}/src/Morph/Web/assets/*") + glob.glob(f"{BUILD_DIR}/src/Morph/Web/assets/*"):
    if os.path.isfile(f):
        safe_copy(f, f"{morph_web_dest}/assets/{os.path.basename(f)}")

morph_ui_dest = f"{PORTABLE_DIR}/qml/Morph/Ui"
if os.path.exists(morph_ui_dest):
    shutil.rmtree(morph_ui_dest)
shutil.copytree(f"{SRC_DIR}/src/Morph/Ui/qml", morph_ui_dest)
safe_copy(f"{BUILD_DIR}/src/Morph/Ui/libmorph-ui-plugin.so", f"{morph_ui_dest}/libmorph-ui-plugin.so")

print("2b. Updating Morph Content plugin & purging legacy Lomiri/Suru UI...")
morph_content_src = f"{SRC_DIR}/src/Morph/Content"
morph_content_build = f"{BUILD_DIR}/src/Morph/Content"
morph_content_dest = f"{PORTABLE_DIR}/qml/Morph/Content"
os.makedirs(morph_content_dest, exist_ok=True)
safe_copy(f"{morph_content_build}/libmorph-content-plugin.so",
          f"{morph_content_dest}/libmorph-content-plugin.so")
for qml_name in ["ResponsiveGridView.qml", "ContentPeerPicker.qml", "ContentTransferHint.qml", "qmldir"]:
    safe_copy(f"{morph_content_src}/{qml_name}", f"{morph_content_dest}/{qml_name}")

# Purge legacy Lomiri, Suru, and Qt5Compat libraries & QML modules completely (pure Qt 6)
for legacy_lib in ["*lomiri*", "*Lomiri*", "*suru*", "*Suru*", "*Core5Compat*"]:
    for f in glob.glob(f"{PORTABLE_DIR}/lib/{legacy_lib}"):
        if os.path.islink(f) or os.path.isfile(f):
            os.remove(f)
for legacy_dir in [
    "qml/Suru",
    "qml/QtQuick/Controls/Suru",
    "qml/Lomiri",
    "qml/Qt5Compat",
]:
    full_legacy = f"{PORTABLE_DIR}/{legacy_dir}"
    if os.path.exists(full_legacy):
        shutil.rmtree(full_legacy)

print("3. Updating Qt 6.12 libraries...")
os.makedirs(f"{PORTABLE_DIR}/lib", exist_ok=True)
for pat in ("libQt6*", "libicu*", "*.a", "*.prl", "*.la"):
    for f in glob.glob(f"{PORTABLE_DIR}/lib/{pat}"):
        if os.path.islink(f) or os.path.isfile(f):
            os.remove(f)

subprocess.run(f"cp -d {QT_DIR}/lib/libQt6*.so* {PORTABLE_DIR}/lib/", shell=True, check=True)
for f in glob.glob(f"{PORTABLE_DIR}/lib/*Core5Compat*"):
    if os.path.islink(f) or os.path.isfile(f):
        os.remove(f)
subprocess.run(f"cp -d {QT_DIR}/lib/libicu*.so* {PORTABLE_DIR}/lib/", shell=True, check=True)

print("4. Updating Qt plugins...")
plugins_dest = f"{PORTABLE_DIR}/plugins"
for plugin_dir in ["platforms", "imageformats", "sqldrivers", "tls",
                   "wayland-decoration-client", "wayland-graphics-integration-client",
                   "wayland-shell-integration", "egldeviceintegrations", "xcbglintegrations",
                   "platformthemes", "platforminputcontexts", "printsupport", "generic", "iconengines",
                   "networkinformation", "position"]:
    src = f"{QT_DIR}/plugins/{plugin_dir}"
    dst = f"{plugins_dest}/{plugin_dir}"
    if os.path.exists(src):
        if os.path.exists(dst):
            shutil.rmtree(dst)
        shutil.copytree(src, dst, symlinks=True)

# Remove unused DB drivers that pull in Oracle/ODBC/MySQL/Postgres/Firebird
for unused_sql in ["libqsqloci.so", "libqsqlodbc.so", "libqsqlmimer.so",
                   "libqsqlmysql.so", "libqsqlpsql.so", "libqsqlibase.so"]:
    p = f"{plugins_dest}/sqldrivers/{unused_sql}"
    if os.path.exists(p):
        os.remove(p)

maliit_plugin_src = f"{BUILD_DIR}/src/maliit-inputcontext/libmaliitplatforminputcontextplugin.so"
if os.path.exists(maliit_plugin_src):
    os.makedirs(f"{plugins_dest}/platforminputcontexts", exist_ok=True)
    safe_copy(maliit_plugin_src,
              f"{plugins_dest}/platforminputcontexts/libmaliitplatforminputcontextplugin.so")
    os.chmod(f"{plugins_dest}/platforminputcontexts/libmaliitplatforminputcontextplugin.so", 0o755)

print("5. Updating Qt QML modules...")
qml_dest = f"{PORTABLE_DIR}/qml"
for qmltype in ["builtins.qmltypes", "jsroot.qmltypes"]:
    src = f"{QT_DIR}/qml/{qmltype}"
    if os.path.exists(src):
        shutil.copy2(src, f"{qml_dest}/{qmltype}")

qt_qml_modules = ["QML", "QmlTime", "Qt", "QtCore", "QtNetwork",
                  "QtPositioning", "QtQml", "QtQuick", "QtTest", "QtWayland",
                  "QtWebChannel", "QtWebEngine"]
for mod in qt_qml_modules:
    src = f"{QT_DIR}/qml/{mod}"
    dst = f"{qml_dest}/{mod}"
    if os.path.exists(src):
        if os.path.exists(dst):
            shutil.rmtree(dst)
        shutil.copytree(src, dst, symlinks=True)

qtquick_suru = f"{qml_dest}/QtQuick/Controls/Suru"
if os.path.exists(qtquick_suru):
    shutil.rmtree(qtquick_suru)

print("6. Updating WebEngine resources...")
res_dest = f"{PORTABLE_DIR}/resources"
os.makedirs(res_dest, exist_ok=True)
for item in os.listdir(f"{QT_DIR}/resources"):
    s = f"{QT_DIR}/resources/{item}"
    d = f"{res_dest}/{item}"
    if os.path.isfile(s):
        shutil.copy2(s, d)

locales_src = f"{QT_DIR}/translations/qtwebengine_locales"
locales_dst = f"{res_dest}/qtwebengine_locales"
if os.path.exists(locales_dst):
    shutil.rmtree(locales_dst)
shutil.copytree(locales_src, locales_dst)

bin_locales = f"{PORTABLE_DIR}/bin/locales"
if os.path.exists(bin_locales):
    shutil.rmtree(bin_locales)
shutil.copytree(locales_src, bin_locales)

if os.path.isdir(CODECS_OVERLAY_DIR):
    print("6b. Applying QtWebEngine proprietary codecs + FFmpeg overlay...")
    for pattern in ["libQt6WebEngineCore*", "libQt6WebEngineQuick*",
                    "libQt6WebEngineQuickDelegatesQml*", "libQt6WebEngineWidgets*",
                    "libjpeg.so.8*"]:
        for f in glob.glob(f"{PORTABLE_DIR}/lib/{pattern}"):
            if os.path.islink(f) or os.path.isfile(f):
                os.remove(f)
    subprocess.run(f"cp -a {CODECS_OVERLAY_DIR}/lib/* {PORTABLE_DIR}/lib/", shell=True, check=True)

    overlay_proc = f"{CODECS_OVERLAY_DIR}/bin/QtWebEngineProcess"
    if os.path.isfile(overlay_proc):
        safe_copy(overlay_proc, f"{PORTABLE_DIR}/bin/QtWebEngineProcess")
        os.chmod(f"{PORTABLE_DIR}/bin/QtWebEngineProcess", 0o755)

    overlay_qml = f"{CODECS_OVERLAY_DIR}/qml/QtWebEngine"
    if os.path.isdir(overlay_qml):
        dst_qml = f"{qml_dest}/QtWebEngine"
        if os.path.exists(dst_qml):
            shutil.rmtree(dst_qml)
        shutil.copytree(overlay_qml, dst_qml, symlinks=True)

    overlay_res = f"{CODECS_OVERLAY_DIR}/resources"
    if os.path.isdir(overlay_res):
        for item in os.listdir(overlay_res):
            s = f"{overlay_res}/{item}"
            d = f"{res_dest}/{item}"
            if os.path.isfile(s):
                shutil.copy2(s, d)

print("6c. Removing host GPU/driver/core-OS libs from portable/lib for cross-distro compatibility...")
removed_core = 0
for f in list(os.listdir(f"{PORTABLE_DIR}/lib")):
    if is_core_host_lib(f):
        full = os.path.join(f"{PORTABLE_DIR}/lib", f)
        if os.path.islink(full) or os.path.isfile(full):
            os.remove(full)
            removed_core += 1
print(f"    Removed {removed_core} host-driver/core-OS library files from portable/lib")

print("6d. Bundling self-contained runtime libraries (codecs, ICU, XCB helpers, etc.)...")
ensure_xcb_cursor_lib(f"{PORTABLE_DIR}/lib")
# Explicitly bundle libbz2.so.1 (needed by libavformat.so.61; Debian/older Ubuntu only ship libbz2.so.1.0)
for bz2_cand in ("/usr/lib/x86_64-linux-gnu/libbz2.so.1", "/lib/x86_64-linux-gnu/libbz2.so.1", "/usr/lib/x86_64-linux-gnu/libbz2.so.1.0"):
    if os.path.exists(bz2_cand):
        safe_copy(os.path.realpath(bz2_cand), f"{PORTABLE_DIR}/lib/libbz2.so.1")
        break
bundle_targets = [
    f"{PORTABLE_DIR}/bin/morph-browser",
    f"{PORTABLE_DIR}/bin/morph-tab-host",
    f"{PORTABLE_DIR}/bin/webapp-container",
    f"{PORTABLE_DIR}/bin/QtWebEngineProcess",
    f"{PORTABLE_DIR}/qml/Morph/Web/libmorph-web-plugin.so",
    f"{PORTABLE_DIR}/qml/Morph/Ui/libmorph-ui-plugin.so",
    f"{PORTABLE_DIR}/qml/Morph/Content/libmorph-content-plugin.so",
    f"{PORTABLE_DIR}/plugins/sqldrivers/libqsqlite.so",
    f"{PORTABLE_DIR}/plugins/platforms/libqwayland.so",
    f"{PORTABLE_DIR}/plugins/platforms/libqxcb.so",
    f"{PORTABLE_DIR}/plugins/xcbglintegrations/libqxcb-glx-integration.so",
    f"{PORTABLE_DIR}/plugins/xcbglintegrations/libqxcb-egl-integration.so",
    f"{PORTABLE_DIR}/plugins/tls/libqopensslbackend.so",
    f"{PORTABLE_DIR}/plugins/printsupport/libcupsprintersupport.so",
    f"{PORTABLE_DIR}/plugins/platforminputcontexts/libmaliitplatforminputcontextplugin.so",
]
bundled_n = bundle_non_core_deps(
    bundle_targets,
    f"{PORTABLE_DIR}/lib",
    extra_ld_paths=[f"{PORTABLE_DIR}/qml/Morph/Web"],
)
print(f"    Bundled/verified {bundled_n} non-core runtime libraries")

# Patch RUNPATH on portable executables if patchelf is available
patchelf_bin = shutil.which("patchelf")
if patchelf_bin:
    for b in ("morph-browser", "morph-tab-host", "webapp-container", "QtWebEngineProcess"):
        bp = f"{PORTABLE_DIR}/bin/{b}"
        if os.path.isfile(bp):
            subprocess.run([patchelf_bin, "--set-rpath", "$ORIGIN/../lib:$ORIGIN/../qml/Morph/Web", bp], check=False)

# Remove any leftover static archives / libtool metadata from portable/lib
for pat in ("*.a", "*.prl", "*.la"):
    for f in glob.glob(f"{PORTABLE_DIR}/lib/{pat}"):
        if os.path.islink(f) or os.path.isfile(f):
            os.remove(f)

print("6e. Bundling self-contained Ghostscript for out-of-the-box Print Preview...")
gs_sys = shutil.which("gs")
if gs_sys and os.path.isfile(gs_sys):
    gs_libexec = f"{PORTABLE_DIR}/libexec"
    gs_lib_dir = f"{gs_libexec}/gs-lib"
    gs_share_dir = f"{gs_libexec}/gs-share"
    os.makedirs(gs_libexec, exist_ok=True)
    if os.path.exists(gs_lib_dir):
        shutil.rmtree(gs_lib_dir)
    os.makedirs(gs_lib_dir, exist_ok=True)
    safe_copy(os.path.realpath(gs_sys), f"{gs_libexec}/gs")
    os.chmod(f"{gs_libexec}/gs", 0o755)
    gs_bundled = bundle_non_core_deps([f"{gs_libexec}/gs"], gs_lib_dir)
    if patchelf_bin:
        subprocess.run([patchelf_bin, "--set-rpath", "$ORIGIN/gs-lib", f"{gs_libexec}/gs"], check=False)
    # Copy Ghostscript Resource/Init & lib dereferencing symlinks so it is 100% standalone
    gs_ver_dirs = sorted(glob.glob("/usr/share/ghostscript/[0-9]*"))
    if gs_ver_dirs:
        if os.path.exists(gs_share_dir):
            shutil.rmtree(gs_share_dir)
        os.makedirs(gs_share_dir, exist_ok=True)
        src_ver = gs_ver_dirs[-1]
        dst_ver = os.path.join(gs_share_dir, os.path.basename(src_ver))
        shutil.copytree(src_ver, dst_ver, symlinks=False, ignore_dangling_symlinks=True)
    print(f"    Bundled standalone Ghostscript ({gs_bundled} private libs)")

print("6f. Populating host-preferred fallback library directory (lib-fallback/)...")
fallback_dir = f"{PORTABLE_DIR}/lib-fallback"
if os.path.exists(fallback_dir):
    shutil.rmtree(fallback_dir)
os.makedirs(fallback_dir, exist_ok=True)
fallback_search_dirs = [
    "/usr/lib/x86_64-linux-gnu",
    "/lib/x86_64-linux-gnu",
    "/usr/lib/x86_64-linux-gnu/nss",
    "/usr/lib64",
    "/lib64",
    "/usr/lib",
]
fallback_count = 0
fallback_missing = []
for soname in FALLBACK_HOST_LIBS:
    found_src = None
    for d in fallback_search_dirs:
        cand = os.path.join(d, soname)
        if os.path.exists(cand):
            found_src = os.path.realpath(cand)
            break
    if found_src:
        safe_copy(found_src, os.path.join(fallback_dir, soname))
        fallback_count += 1
    else:
        fallback_missing.append(soname)
print(f"    Populated {fallback_count} fallback runtime libraries" + (f" (skipped unavailable: {fallback_missing})" if fallback_missing else ""))

print("7. Updating morph-browser QML share...")
share_mb = f"{PORTABLE_DIR}/share/morph-browser"
os.makedirs(share_mb, exist_ok=True)
for f in glob.glob(f"{BUILD_DIR}/src/app/*.qml") + glob.glob(f"{BUILD_DIR}/src/app/*.js") + glob.glob(f"{BUILD_DIR}/src/app/*.svg") + glob.glob(f"{BUILD_DIR}/src/app/qmldir") + glob.glob(f"{SRC_DIR}/src/app/qml/*.qml") + glob.glob(f"{SRC_DIR}/src/app/qml/*.js"):
    shutil.copy2(f, f"{share_mb}/")
if os.path.isfile(f"{SRC_DIR}/morph-browser.svg"):
    safe_copy(f"{SRC_DIR}/morph-browser.svg", f"{share_mb}/morph-browser.svg")

os.makedirs(f"{share_mb}/actions", exist_ok=True)
for f in glob.glob(f"{SRC_DIR}/src/app/qml/actions/*.qml") + glob.glob(f"{SRC_DIR}/src/app/qml/actions/qmldir"):
    shutil.copy2(f, f"{share_mb}/actions/")

os.makedirs(f"{share_mb}/webbrowser", exist_ok=True)
for f in glob.glob(f"{BUILD_DIR}/src/app/webbrowser/*.qml") + glob.glob(f"{BUILD_DIR}/src/app/webbrowser/*.js") + glob.glob(f"{BUILD_DIR}/src/app/webbrowser/qmldir") + glob.glob(f"{SRC_DIR}/src/app/webbrowser/qml/*.qml") + glob.glob(f"{SRC_DIR}/src/app/webbrowser/qml/*.js"):
    shutil.copy2(f, f"{share_mb}/webbrowser/")

os.makedirs(f"{share_mb}/webbrowser/widevine", exist_ok=True)
for f in glob.glob(f"{BUILD_DIR}/src/app/webbrowser/widevine/*.qml") + glob.glob(f"{SRC_DIR}/src/app/webbrowser/qml/widevine/*.qml"):
    shutil.copy2(f, f"{share_mb}/webbrowser/widevine/")

os.makedirs(f"{share_mb}/webbrowser/scripts", exist_ok=True)
for f in glob.glob(f"{BUILD_DIR}/src/app/webbrowser/scripts/*"):
    shutil.copy2(f, f"{share_mb}/webbrowser/scripts/")
    if os.path.isfile(f"{share_mb}/webbrowser/scripts/{os.path.basename(f)}"):
        os.chmod(f"{share_mb}/webbrowser/scripts/{os.path.basename(f)}", 0o755)

os.makedirs(f"{share_mb}/tabhost", exist_ok=True)
for f in glob.glob(f"{BUILD_DIR}/src/app/tabhost/*.qml") + glob.glob(f"{BUILD_DIR}/src/app/tabhost/*.js") + glob.glob(f"{SRC_DIR}/src/app/tabhost/qml/*.qml") + glob.glob(f"{SRC_DIR}/src/app/tabhost/qml/*.js"):
    shutil.copy2(f, f"{share_mb}/tabhost/")

webcontainer_dst = f"{share_mb}/webcontainer"
os.makedirs(webcontainer_dst, exist_ok=True)
for stale in glob.glob(f"{webcontainer_dst}/Account*.qml") + [f"{webcontainer_dst}/WebViewImplOxide.qml"]:
    if os.path.exists(stale):
        os.remove(stale)
for f in glob.glob(f"{SRC_DIR}/src/app/webcontainer/qml/*.qml") + glob.glob(f"{SRC_DIR}/src/app/webcontainer/qml/*.js"):
    shutil.copy2(f, f"{webcontainer_dst}/")

print("8. Updating translations...")
for gmo in glob.glob(f"{BUILD_DIR}/po/*.gmo"):
    lang = os.path.splitext(os.path.basename(gmo))[0]
    loc_dir = f"{PORTABLE_DIR}/share/locale/{lang}/LC_MESSAGES"
    os.makedirs(loc_dir, exist_ok=True)
    shutil.copy2(gmo, f"{loc_dir}/morph-browser.mo")

print("9. Writing one-click install.sh, uninstall.sh, and README.txt...")
install_sh = """#!/bin/bash
set -e
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
APPS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
BIN_DIR="$HOME/.local/bin"
DESKTOP_FILE="$APPS_DIR/morph-browser-qt6-portable.desktop"
ICON_PATH="$SCRIPT_DIR/share/morph-browser/morph-browser.svg"

mkdir -p "$APPS_DIR" "$BIN_DIR"
cat > "$DESKTOP_FILE" <<EOF
[Desktop Entry]
Type=Application
Name=Morph Browser
GenericName=Web Browser
Comment=Pure Qt 6 Web Browser
Exec="$SCRIPT_DIR/run.sh" %u
Icon=$ICON_PATH
Categories=Network;WebBrowser;
MimeType=text/html;text/xml;application/xhtml+xml;x-scheme-handler/http;x-scheme-handler/https;
StartupNotify=true
StartupWMClass=morph-browser-qt6
EOF

ln -sf "$SCRIPT_DIR/run.sh" "$BIN_DIR/morph-browser"
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$APPS_DIR" 2>/dev/null || true
fi

echo "Morph Browser installed!"
echo "  Menu entry: $DESKTOP_FILE"
echo "  CLI link:   $BIN_DIR/morph-browser"
echo "Run directly anytime via: $SCRIPT_DIR/run.sh"
"""
with open(f"{PORTABLE_DIR}/install.sh", "w") as f:
    f.write(install_sh)
os.chmod(f"{PORTABLE_DIR}/install.sh", 0o755)

uninstall_sh = """#!/bin/bash
set -e
APPS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
rm -f "$APPS_DIR/morph-browser-qt6-portable.desktop"
rm -f "$HOME/.local/bin/morph-browser"
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$APPS_DIR" 2>/dev/null || true
fi
echo "Morph Browser menu entry and symlink removed."
"""
with open(f"{PORTABLE_DIR}/uninstall.sh", "w") as f:
    f.write(uninstall_sh)
os.chmod(f"{PORTABLE_DIR}/uninstall.sh", 0o755)

readme_txt = """Morph Browser (Qt 6 Portable, Linux x86_64)
===========================================

Запуск сразу после распаковки (без установки пакетов):
  ./run.sh

Добавить ярлык в меню приложений (без sudo):
  ./install.sh

Удалить ярлык из меню:
  ./uninstall.sh

---
Quick start (no package installation needed):
  ./run.sh
Add desktop launcher (no sudo):
  ./install.sh
"""
with open(f"{PORTABLE_DIR}/README.txt", "w") as f:
    f.write(readme_txt)

print("10. Verifying zero missing shared libraries in portable bundle...")
verify_env = os.environ.copy()
verify_env["LD_LIBRARY_PATH"] = f"{PORTABLE_DIR}/lib:{PORTABLE_DIR}/qml/Morph/Web"
missing_any = []
for t in bundle_targets:
    if not os.path.exists(t):
        continue
    out = subprocess.run(["ldd", t], env=verify_env, capture_output=True, text=True).stdout
    for line in out.splitlines():
        if "not found" in line:
            missing_any.append((os.path.relpath(t, PORTABLE_DIR), line.strip()))
if missing_any:
    print("WARNING: missing shared libraries detected:")
    for item in missing_any:
        print(" ", item)
else:
    print("    All core binaries & plugins have 0 missing shared libraries!")

print("Portable update complete!")

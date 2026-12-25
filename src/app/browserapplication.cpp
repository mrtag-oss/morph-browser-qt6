/*
 * Copyright 2013-2017 Canonical Ltd.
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

// system
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <dlfcn.h>
#include <pthread.h>
#ifdef HAVE_APPARMOR
#include <sys/apparmor.h>
#endif
#include <thread>
#include <unistd.h>
#include <vector>
#include <utility>

extern char** environ;

// Qt
#include <QtCore/QMetaObject>
#include <QtCore/QSettings>
#include <QtCore/QTimer>
#include <QtCore/QtGlobal>
#include <QtCore/QFile>
#include <QtGui/QIcon>
#include <QtGui/QInputDevice>
#include <QtGui/QWindow>
#include <QtNetwork/QNetworkInterface>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlProperty>
#include <QtQml/QtQml>

// local
#include "autofill-store.h"
#include "browserapplication.h"
#include "browser-utils.h"
#include "config.h"
#include "domain-permissions-model.h"
#include "domain-settings-model.h"
#include "domain-settings-sorted-model.h"
#include "domain-settings-user-agents-model.h"
#include "downloads-model.h"
#include "favicon-fetcher.h"
#include "file-operations.h"
#include "input-method-handler.h"
#include "meminfo.h"
#include "mime-database.h"
#include "remote-tab-viewport.h"
#include "session-storage.h"
#include "tabhost-client.h"
#include "url-utils.h"
#include "widevine-plugin-helper.h"
#include "window-slot-utils.h"

struct wl_display;

namespace {

void* s_waylandLib = nullptr;
wl_display* (*real_wl_display_connect)(const char*) = nullptr;
void (*real_wl_display_disconnect)(wl_display*) = nullptr;
int (*real_wl_display_dispatch_pending)(wl_display*) = nullptr;
int (*real_wl_display_flush)(wl_display*) = nullptr;

pthread_mutex_t s_wlMutex = PTHREAD_MUTEX_INITIALIZER;
wl_display* s_mainWlDisplay = nullptr;
pthread_t s_mainWlTid = 0;

void initWaylandSymbols()
{
    if (!s_waylandLib) {
        s_waylandLib = dlopen("libwayland-client.so.0", RTLD_LAZY | RTLD_LOCAL);
        if (s_waylandLib) {
            real_wl_display_connect = reinterpret_cast<wl_display* (*)(const char*)>(
                dlsym(s_waylandLib, "wl_display_connect"));
            real_wl_display_disconnect = reinterpret_cast<void (*)(wl_display*)>(
                dlsym(s_waylandLib, "wl_display_disconnect"));
            real_wl_display_dispatch_pending = reinterpret_cast<int (*)(wl_display*)>(
                dlsym(s_waylandLib, "wl_display_dispatch_pending"));
            real_wl_display_flush = reinterpret_cast<int (*)(wl_display*)>(
                dlsym(s_waylandLib, "wl_display_flush"));
        }
    }
}

void handleTerminationSignal(int)
{
    if (QCoreApplication::instance()) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), "quit", Qt::QueuedConnection);
    }
}

void sanitizeInheritedLomiriEnv()
{
    // When morph-browser is launched from inside a Lomiri application such as
    // lomiri-terminal-app, it inherits DESKTOP_FILE_HINT / APP_ID in its initial
    // environment block (/proc/<pid>/environ). qtmir's ApplicationManager::tryFindApp(pid)
    // reads /proc/<pid>/environ and attaches the new Wayland session to the parent
    // touch application (e.g. lomiri-terminal-app), where isTouchApp() == true.
    // Due to a bug in qtmir's SurfaceManager::onWindowRemoved (emitting surfaceRemoved
    // before surface->setLive(false)), Lomiri's TopLevelWindowModel fails to delete
    // the closed MirSurface when isTouchApp() == true and the parent app remains open,
    // causing MirSurface::onCloseTimedOut() to fire 3 seconds later and dereference a
    // null m_session pointer (crashing Lomiri with SIGSEGV).
    // Scrubbing these variables in-place from the initial stack environment buffer
    // ensures /proc/<pid>/environ does not expose the parent app's identity to qtmir,
    // while preserving our own non-touch morph-browser-qt6 desktop hint so Lomiri
    // displays the browser icon and name in the launcher dock.
    static const char* const kVars[] = {
        "DESKTOP_FILE_HINT",
        "APP_ID",
        "APP_DESKTOP_FILE_PATH",
        "LOMIRI_APP_LAUNCH_ARCH"
    };

    std::vector<std::pair<char*, std::size_t>> toZero;
    bool keepDesktopHint = false;
    if (environ) {
        for (char** ep = environ; *ep != nullptr; ++ep) {
            for (const char* var : kVars) {
                const std::size_t varLen = std::strlen(var);
                if (std::strncmp(*ep, var, varLen) == 0 && (*ep)[varLen] == '=') {
                    if (std::strcmp(var, "DESKTOP_FILE_HINT") == 0) {
                        const char* hintVal = *ep + varLen + 1;
                        if (Morph::isOwnQt6DesktopHintCStr(hintVal)
                            || Morph::isOwnSiteShortcutDesktopHintCStr(hintVal)) {
                            const QString hintStr = QString::fromLocal8Bit(hintVal);
                            const QString resolved = Morph::resolveCompositorSafeDesktopHint(hintStr);
                            if (!resolved.isEmpty()
                                && resolved == hintStr.section(QLatin1Char('/'), -1)) {
                                keepDesktopHint = true;
                                break;
                            }
                        }
                    }
                    toZero.emplace_back(*ep, std::strlen(*ep));
                    break;
                }
            }
        }
    }

    for (const char* var : kVars) {
        if (keepDesktopHint && std::strcmp(var, "DESKTOP_FILE_HINT") == 0) {
            continue;
        }
        unsetenv(var);
    }

    for (const auto& item : toZero) {
        std::memset(item.first, 0, item.second);
    }
}

struct wl_proxy;

bool s_envSanitized = false;
pthread_once_t s_wlProxyOnce = PTHREAD_ONCE_INIT;
void* (*real_wl_proxy_get_user_data)(wl_proxy*) = nullptr;
const void* (*real_wl_proxy_get_listener)(wl_proxy*) = nullptr;
unsigned int (*real_wl_proxy_get_version)(wl_proxy*) = nullptr;
unsigned int (*real_wl_proxy_get_id)(wl_proxy*) = nullptr;
const char* const* (*real_wl_proxy_get_tag)(wl_proxy*) = nullptr;
const char* (*real_wl_proxy_get_class)(wl_proxy*) = nullptr;
int (*real_wl_proxy_add_listener)(wl_proxy*, void (**)(void), void*) = nullptr;

void initWlProxySymbols();

struct WlDataDeviceListenerAbi {
    void (*data_offer)(void* data, wl_proxy* dd, wl_proxy* id);
    void (*enter)(void* data, wl_proxy* dd, unsigned int serial, wl_proxy* surface, int x, int y, wl_proxy* id);
    void (*leave)(void* data, wl_proxy* dd);
    void (*motion)(void* data, wl_proxy* dd, unsigned int time, int x, int y);
    void (*drop)(void* data, wl_proxy* dd);
    void (*selection)(void* data, wl_proxy* dd, wl_proxy* id);
};

struct TrackedDataDevice {
    wl_proxy* proxy = nullptr;
    void* data = nullptr;
    WlDataDeviceListenerAbi orig{};
    bool hasOffer = false;
};

constexpr int kMaxTrackedDataDevices = 16;
TrackedDataDevice s_trackedDataDevices[kMaxTrackedDataDevices];

TrackedDataDevice* findOrAllocDataDeviceLocked(wl_proxy* dd)
{
    TrackedDataDevice* freeSlot = nullptr;
    for (int i = 0; i < kMaxTrackedDataDevices; ++i) {
        if (s_trackedDataDevices[i].proxy == dd) {
            return &s_trackedDataDevices[i];
        }
        if (!freeSlot && s_trackedDataDevices[i].proxy == nullptr) {
            freeSlot = &s_trackedDataDevices[i];
        }
    }
    if (freeSlot) {
        freeSlot->proxy = dd;
        freeSlot->hasOffer = false;
    }
    return freeSlot;
}

TrackedDataDevice* findDataDeviceLocked(wl_proxy* dd)
{
    for (int i = 0; i < kMaxTrackedDataDevices; ++i) {
        if (s_trackedDataDevices[i].proxy == dd) {
            return &s_trackedDataDevices[i];
        }
    }
    return nullptr;
}

void guarded_data_device_data_offer(void* data, wl_proxy* dd, wl_proxy* id)
{
    pthread_mutex_lock(&s_wlMutex);
    TrackedDataDevice* tracked = findDataDeviceLocked(dd);
    auto orig = tracked ? tracked->orig.data_offer : nullptr;
    pthread_mutex_unlock(&s_wlMutex);
    if (orig) {
        orig(data, dd, id);
    }
}

void guarded_data_device_enter(void* data,
                               wl_proxy* dd,
                               unsigned int serial,
                               wl_proxy* surface,
                               int x,
                               int y,
                               wl_proxy* id)
{
    void* offerUserData = nullptr;
    if (id) {
        pthread_once(&s_wlProxyOnce, initWlProxySymbols);
        offerUserData = real_wl_proxy_get_user_data ? real_wl_proxy_get_user_data(id) : nullptr;
    }

    pthread_mutex_lock(&s_wlMutex);
    TrackedDataDevice* tracked = findDataDeviceLocked(dd);
    auto origLeave = (tracked && tracked->hasOffer) ? tracked->orig.leave : nullptr;
    auto origEnter = tracked ? tracked->orig.enter : nullptr;
    if (!id || !offerUserData) {
        if (tracked) {
            tracked->hasOffer = false;
        }
        pthread_mutex_unlock(&s_wlMutex);
        if (origLeave) {
            origLeave(data, dd);
        }
        return;
    }
    if (tracked) {
        tracked->hasOffer = true;
    }
    pthread_mutex_unlock(&s_wlMutex);
    if (origEnter) {
        origEnter(data, dd, serial, surface, x, y, id);
    }
}

void guarded_data_device_leave(void* data, wl_proxy* dd)
{
    pthread_mutex_lock(&s_wlMutex);
    TrackedDataDevice* tracked = findDataDeviceLocked(dd);
    const bool hadOffer = tracked ? tracked->hasOffer : true;
    auto origLeave = tracked ? tracked->orig.leave : nullptr;
    if (tracked) {
        tracked->hasOffer = false;
    }
    pthread_mutex_unlock(&s_wlMutex);
    if (hadOffer && origLeave) {
        origLeave(data, dd);
    }
}

void guarded_data_device_motion(void* data, wl_proxy* dd, unsigned int time, int x, int y)
{
    pthread_mutex_lock(&s_wlMutex);
    TrackedDataDevice* tracked = findDataDeviceLocked(dd);
    const bool hasOffer = tracked ? tracked->hasOffer : true;
    auto origMotion = tracked ? tracked->orig.motion : nullptr;
    pthread_mutex_unlock(&s_wlMutex);
    if (hasOffer && origMotion) {
        origMotion(data, dd, time, x, y);
    }
}

void guarded_data_device_drop(void* data, wl_proxy* dd)
{
    pthread_mutex_lock(&s_wlMutex);
    TrackedDataDevice* tracked = findDataDeviceLocked(dd);
    const bool hasOffer = tracked ? tracked->hasOffer : true;
    auto origDrop = tracked ? tracked->orig.drop : nullptr;
    pthread_mutex_unlock(&s_wlMutex);
    if (hasOffer && origDrop) {
        origDrop(data, dd);
    }
}

void guarded_data_device_selection(void* data, wl_proxy* dd, wl_proxy* id)
{
    pthread_mutex_lock(&s_wlMutex);
    TrackedDataDevice* tracked = findDataDeviceLocked(dd);
    auto origSelection = tracked ? tracked->orig.selection : nullptr;
    pthread_mutex_unlock(&s_wlMutex);
    if (origSelection) {
        origSelection(data, dd, id);
    }
}

WlDataDeviceListenerAbi s_guardedDataDeviceListener = {
    guarded_data_device_data_offer,
    guarded_data_device_enter,
    guarded_data_device_leave,
    guarded_data_device_motion,
    guarded_data_device_drop,
    guarded_data_device_selection,
};

void initWlProxySymbols()
{
    void* lib = dlopen("libwayland-client.so.0", RTLD_LAZY | RTLD_NOLOAD);
    if (!lib) {
        lib = dlopen("libwayland-client.so.0", RTLD_LAZY);
    }
    auto loadSym = [lib](const char* name) -> void* {
        void* sym = lib ? dlsym(lib, name) : nullptr;
        if (!sym) {
            sym = dlsym(RTLD_NEXT, name);
        }
        return sym;
    };
    real_wl_proxy_get_user_data =
        reinterpret_cast<void* (*)(wl_proxy*)>(loadSym("wl_proxy_get_user_data"));
    real_wl_proxy_get_listener =
        reinterpret_cast<const void* (*)(wl_proxy*)>(loadSym("wl_proxy_get_listener"));
    real_wl_proxy_get_version =
        reinterpret_cast<unsigned int (*)(wl_proxy*)>(loadSym("wl_proxy_get_version"));
    real_wl_proxy_get_id =
        reinterpret_cast<unsigned int (*)(wl_proxy*)>(loadSym("wl_proxy_get_id"));
    real_wl_proxy_get_tag =
        reinterpret_cast<const char* const* (*)(wl_proxy*)>(loadSym("wl_proxy_get_tag"));
    real_wl_proxy_get_class =
        reinterpret_cast<const char* (*)(wl_proxy*)>(loadSym("wl_proxy_get_class"));
    real_wl_proxy_add_listener =
        reinterpret_cast<int (*)(wl_proxy*, void (**)(void), void*)>(loadSym("wl_proxy_add_listener"));
}

__attribute__((constructor(101)))
void sanitizeInheritedLomiriEnvAtStartup()
{
    if (!s_envSanitized) {
        s_envSanitized = true;
        sanitizeInheritedLomiriEnv();
    }
}

} // namespace

// Guard against Mir sending nullable wl_proxy objects (for example,
// wl_data_device.enter with id = NULL during drag-and-drop), which Qt6's
// QWaylandDataDevice::data_device_enter passes straight to
// wl_proxy_get_user_data without a null check.
extern "C" __attribute__((visibility("default")))
void* wl_proxy_get_user_data(wl_proxy* proxy)
{
    if (!proxy) {
        return nullptr;
    }
    pthread_once(&s_wlProxyOnce, initWlProxySymbols);
    return real_wl_proxy_get_user_data ? real_wl_proxy_get_user_data(proxy) : nullptr;
}

extern "C" __attribute__((visibility("default")))
const void* wl_proxy_get_listener(wl_proxy* proxy)
{
    if (!proxy) {
        return nullptr;
    }
    pthread_once(&s_wlProxyOnce, initWlProxySymbols);
    return real_wl_proxy_get_listener ? real_wl_proxy_get_listener(proxy) : nullptr;
}

extern "C" __attribute__((visibility("default")))
unsigned int wl_proxy_get_version(wl_proxy* proxy)
{
    if (!proxy) {
        return 0;
    }
    pthread_once(&s_wlProxyOnce, initWlProxySymbols);
    return real_wl_proxy_get_version ? real_wl_proxy_get_version(proxy) : 0;
}

extern "C" __attribute__((visibility("default")))
unsigned int wl_proxy_get_id(wl_proxy* proxy)
{
    if (!proxy) {
        return 0;
    }
    pthread_once(&s_wlProxyOnce, initWlProxySymbols);
    return real_wl_proxy_get_id ? real_wl_proxy_get_id(proxy) : 0;
}

extern "C" __attribute__((visibility("default")))
const char* const* wl_proxy_get_tag(wl_proxy* proxy)
{
    if (!proxy) {
        return nullptr;
    }
    pthread_once(&s_wlProxyOnce, initWlProxySymbols);
    return real_wl_proxy_get_tag ? real_wl_proxy_get_tag(proxy) : nullptr;
}

extern "C" __attribute__((visibility("default")))
const char* wl_proxy_get_class(wl_proxy* proxy)
{
    if (!proxy) {
        return nullptr;
    }
    pthread_once(&s_wlProxyOnce, initWlProxySymbols);
    return real_wl_proxy_get_class ? real_wl_proxy_get_class(proxy) : nullptr;
}

extern "C" __attribute__((visibility("default")))
int wl_proxy_add_listener(wl_proxy* proxy, void (**implementation)(void), void* data)
{
    pthread_once(&s_wlProxyOnce, initWlProxySymbols);
    if (!real_wl_proxy_add_listener) {
        return -1;
    }

    const char* cls = (proxy && real_wl_proxy_get_class) ? real_wl_proxy_get_class(proxy) : nullptr;
    if (cls && std::strcmp(cls, "wl_data_device") == 0 && implementation != nullptr) {
        const auto* orig = reinterpret_cast<const WlDataDeviceListenerAbi*>(implementation);
        pthread_mutex_lock(&s_wlMutex);
        TrackedDataDevice* slot = findOrAllocDataDeviceLocked(proxy);
        if (slot) {
            slot->data = data;
            slot->orig = *orig;
            slot->hasOffer = false;
            pthread_mutex_unlock(&s_wlMutex);
            return real_wl_proxy_add_listener(
                proxy, reinterpret_cast<void (**)(void)>(&s_guardedDataDeviceListener), data);
        }
        pthread_mutex_unlock(&s_wlMutex);
    }

    return real_wl_proxy_add_listener(proxy, implementation, data);
}

// Ensure the process only opens a single persistent Wayland client connection
// to Lomiri. Mesa's EGL Wayland platform on Chromium's GPU thread calls
// wl_display_connect(NULL) when initializing EGL_DEFAULT_DISPLAY, which would
// otherwise create a second surface-less Wayland session for the same PID and
// trigger a null-dereference in Lomiri's qtmir::Application::updateState() /
// MirSurface::onCloseTimedOut() when closing the browser window.
extern "C" __attribute__((visibility("default")))
wl_display* wl_display_connect(const char* name)
{
    pthread_mutex_lock(&s_wlMutex);
    if (!s_envSanitized) {
        s_envSanitized = true;
        sanitizeInheritedLomiriEnv();
    }
    initWaylandSymbols();

    Dl_info info{};
    if (dladdr(__builtin_return_address(0), &info) && info.dli_fname) {
        if (std::strstr(info.dli_fname, "libVkLayer_MESA_device_select") != nullptr) {
            pthread_mutex_unlock(&s_wlMutex);
            return nullptr;
        }
    }

    if (s_mainWlDisplay != nullptr) {
        wl_display* shared = s_mainWlDisplay;
        pthread_mutex_unlock(&s_wlMutex);
        return shared;
    }
    pthread_mutex_unlock(&s_wlMutex);

    wl_display* dpy = real_wl_display_connect ? real_wl_display_connect(name) : nullptr;

    pthread_mutex_lock(&s_wlMutex);
    if (dpy != nullptr && s_mainWlDisplay == nullptr) {
        s_mainWlDisplay = dpy;
        s_mainWlTid = pthread_self();
    }
    pthread_mutex_unlock(&s_wlMutex);
    return dpy;
}

extern "C" __attribute__((visibility("default")))
int wl_display_dispatch_pending(wl_display* dpy)
{
    initWaylandSymbols();
    if (dpy != nullptr && dpy == s_mainWlDisplay && !pthread_equal(pthread_self(), s_mainWlTid)) {
        return 0;
    }
    return real_wl_display_dispatch_pending ? real_wl_display_dispatch_pending(dpy) : 0;
}

extern "C" __attribute__((visibility("default")))
void wl_display_disconnect(wl_display* dpy)
{
    initWaylandSymbols();
    pthread_mutex_lock(&s_wlMutex);
    if (dpy != nullptr && dpy == s_mainWlDisplay) {
        if (!pthread_equal(pthread_self(), s_mainWlTid)) {
            pthread_mutex_unlock(&s_wlMutex);
            return;
        }
        s_mainWlDisplay = nullptr;
    }
    pthread_mutex_unlock(&s_wlMutex);

    if (real_wl_display_disconnect && dpy != nullptr) {
        real_wl_display_disconnect(dpy);
    }
}

BrowserApplication::BrowserApplication(int& argc, char** argv)
    : QApplication(argc, argv)
    , m_engine(0)
    , m_component(0)
    , m_object(nullptr)
{
    m_arguments = arguments();
    m_arguments.removeFirst();

    std::signal(SIGINT, handleTerminationSignal);
    std::signal(SIGTERM, handleTerminationSignal);
    std::signal(SIGHUP, SIG_IGN);
}

BrowserApplication::~BrowserApplication()
{
    cleanShutdown();
}

void BrowserApplication::setWindowSlot(int slot, int lockFd, const QString& slotDesktopFilePath)
{
    m_windowSlot = qMax(1, slot);
    m_windowSlotLockFd = lockFd;
    m_slotDesktopFilePath = slotDesktopFilePath;
}

void BrowserApplication::cleanShutdown()
{
    if ( m_shuttingDown ) {
        return;
    }
    m_shuttingDown = true;

    Morph::persistClipboardBeforeShutdown();

    Morph::releaseSlotLockAndDesktopFile(m_windowSlotLockFd, m_slotDesktopFilePath);

    // Watchdog to ensure the process never hangs in Chromium/Mesa thread teardown
    // past Lomiri's 3-second surface close timeout.
    std::thread([]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(800));
        if (s_mainWlDisplay && real_wl_display_flush) {
            real_wl_display_flush(s_mainWlDisplay);
        }
        _exit(0);
    }).detach();

    const QWindowList windows = topLevelWindows();
    for (QWindow* window : windows) {
        if (window && window->isVisible()) {
            window->hide();
        }
    }

    if (m_object) {
        const QMetaObject* meta = m_object->metaObject();
        if (meta && meta->indexOfMethod("quitApplication()") != -1) {
            QMetaObject::invokeMethod(m_object, "quitApplication", Qt::DirectConnection);
        }
    }

    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);

    delete m_object;
    m_object = nullptr;

    delete m_component;
    m_component = nullptr;

    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    QSettings().sync();

    if (s_mainWlDisplay && real_wl_display_flush) {
        real_wl_display_flush(s_mainWlDisplay);
    }

    delete m_engine;
    m_engine = nullptr;
}

QString BrowserApplication::inspectorPort() const
{
    QString port;
    Q_FOREACH(const QString& argument, m_arguments) {
        if (argument == "--inspector") {
            // default port
            port = QString::number(REMOTE_INSPECTOR_PORT);
            break;
        }
        if (argument.startsWith("--inspector=")) {
            port = argument.split("--inspector=")[1];
            break;
        }
    }
    return port;
}

QString BrowserApplication::inspectorHost() const
{
    QString host;
    Q_FOREACH(QHostAddress address, QNetworkInterface::allAddresses()) {
        if (!address.isLoopback() && (address.protocol() == QAbstractSocket::IPv4Protocol)) {
            host = address.toString();
            break;
        }
    }
    return host;
}

#define MAKE_SINGLETON_FACTORY(type) \
    static QObject* type##_singleton_factory(QQmlEngine* engine, QJSEngine* scriptEngine) { \
        Q_UNUSED(engine); \
        Q_UNUSED(scriptEngine); \
        return new type(); \
    }

MAKE_SINGLETON_FACTORY(BrowserUtils)
MAKE_SINGLETON_FACTORY(DomainPermissionsModel)
MAKE_SINGLETON_FACTORY(DomainSettingsModel)
MAKE_SINGLETON_FACTORY(DownloadsModel)
MAKE_SINGLETON_FACTORY(FileOperations)
MAKE_SINGLETON_FACTORY(MemInfo)
MAKE_SINGLETON_FACTORY(MimeDatabase)
MAKE_SINGLETON_FACTORY(UrlUtils)
MAKE_SINGLETON_FACTORY(UserAgentsModel)
MAKE_SINGLETON_FACTORY(WidevinePluginHelper)
MAKE_SINGLETON_FACTORY(Defines)

void BrowserApplication::registerCommonQmlTypes()
{
    const char* uri = "webbrowsercommon.private";
    qmlRegisterSingletonType<BrowserUtils>(uri, 0, 1, "BrowserUtils", BrowserUtils_singleton_factory);
    qmlRegisterSingletonType<DomainPermissionsModel>(uri, 0, 1, "DomainPermissionsModel", DomainPermissionsModel_singleton_factory);
    qmlRegisterSingletonType<DomainSettingsModel>(uri, 0, 1, "DomainSettingsModel", DomainSettingsModel_singleton_factory);
    qmlRegisterType<DomainSettingsSortedModel>(uri, 0, 1, "DomainSettingsSortedModel");
    qmlRegisterSingletonType<DownloadsModel>(uri, 0, 1, "DownloadsModel", DownloadsModel_singleton_factory);
    qmlRegisterType<FaviconFetcher>(uri, 0, 1, "FaviconFetcher");
    qmlRegisterSingletonType<FileOperations>(uri, 0, 1, "FileOperations", FileOperations_singleton_factory);
    qmlRegisterSingletonType<MemInfo>(uri, 0, 1, "MemInfo", MemInfo_singleton_factory);
    qmlRegisterSingletonType<MimeDatabase>(uri, 0, 1, "MimeDatabase", MimeDatabase_singleton_factory);
    qmlRegisterType<SessionStorage>(uri, 0, 1, "SessionStorage");
    qmlRegisterSingletonType<UserAgentsModel>(uri, 0, 1, "UserAgentsModel", UserAgentsModel_singleton_factory);
    qmlRegisterSingletonType<UrlUtils>(uri, 0, 1, "UrlUtils", UrlUtils_singleton_factory);
    qmlRegisterSingletonType<WidevinePluginHelper>(uri, 0, 1, "WidevinePluginHelper", WidevinePluginHelper_singleton_factory);
    qmlRegisterSingletonType<Defines>(uri, 0, 1, "Defines", Defines_singleton_factory);
    qmlRegisterSingletonType<TabHostClient>(uri, 0, 1, "TabHostClient",
        [](QQmlEngine* engine, QJSEngine* scriptEngine) -> QObject* {
            Q_UNUSED(engine);
            Q_UNUSED(scriptEngine);
            QQmlEngine::setObjectOwnership(TabHostClient::instance(), QQmlEngine::CppOwnership);
            return TabHostClient::instance();
        });
    qmlRegisterSingletonType<AutofillStore>(uri, 0, 1, "AutofillStore",
        [](QQmlEngine* engine, QJSEngine* scriptEngine) -> QObject* {
            Q_UNUSED(engine);
            Q_UNUSED(scriptEngine);
            QQmlEngine::setObjectOwnership(AutofillStore::instance(), QQmlEngine::CppOwnership);
            return AutofillStore::instance();
        });
    qmlRegisterType<RemoteTabViewport>(uri, 0, 1, "RemoteTabViewport");
}

static bool SnapshottingOff()
{
    const auto envvar = getenv("MORPH_BROWSER_DISABLE_WINDOW_SNAPSHOTTING");
    const auto str = !!envvar ? std::string(envvar) : "";
    return (str == "1" || str == "true");
}

static bool RunningOnHybris()
{
    return QFile::exists("/usr/share/glvnd/egl_vendor.d/10_libhybris.json");
}

bool BrowserApplication::initialize(const QString& qmlFileSubPath
                                    , const QString& appId
                                    , const QString& singletonAppId)
{
    Q_ASSERT(m_object == nullptr);

    if (helpRequested()) {
        printUsage();
        return false;
    }

    if (appId.isEmpty()) {
        qCritical() << "Cannot initialize the runtime environment: "
                       "no application id detected.";
        return false;
    }

    // Ensure that application-specific data is written where it ought to.
    QStringList appIdParts = appId.split('_');

    QCoreApplication::setApplicationName(appIdParts.first());
    QCoreApplication::setOrganizationDomain(QCoreApplication::applicationName());

    // Get also the the first two components of the app ID: <package>_<app>,
    // which is needed by Online Accounts.
    QString unversionedAppId = QStringList(appIdParts.mid(0, 2)).join('_');

    // Ensure only one instance of the app is running.
    // For webapps using the container as a launcher, the predicate that
    // is used to determine if this running instance is a duplicate of
    // a running one, is based on the current APP_ID.
    // The app id is formed as: <package name>_<app name>_<version>

    // Where the <package name> is specified in the the manifest.json as
    // "appName" and is specific for the whole click package.

    // The <app name> portion is based on the desktop file name and is a short
    // app name. This name is meaningful when more than one desktop file is
    // found in a given click package.

    // IMPORTANT:
    // 1. When a click application contains more than one desktop file
    // the bundle is considered a single app from the point of view of the
    // cache and resource file locations. THOSE FILES ARE THEN SHARED between
    // the instances.
    // 2. To make sure that if more than one desktop file is found in a click package,
    // those apps are not considered the same instance, the instance existance predicate
    // is based on the <package name> AND the <app name> detailed above.
    const QString& effectiveSingletonId = singletonAppId.isEmpty() ? appId : singletonAppId;
    if (m_singleton.run(m_arguments, effectiveSingletonId)) {
        connect(&m_singleton, SIGNAL(newInstanceLaunched(const QStringList&)),
                SLOT(onNewInstanceLaunched(const QStringList&)));
    } else {
        return false;
    }

    bool runningConfined = false;
#ifdef HAVE_APPARMOR
    char* label = nullptr;
    char* mode = nullptr;
    if (aa_getcon(&label, &mode) != -1) {
        if (strcmp(label, "unconfined") != 0) {
            runningConfined = true;
        }
        free(label);
    }
#endif

    QString devtoolsPort = inspectorPort();
    QString devtoolsHost = inspectorHost();
    bool inspectorEnabled = !devtoolsPort.isEmpty();
    if (inspectorEnabled) {
        qputenv("UBUNTU_WEBVIEW_DEVTOOLS_HOST", devtoolsHost.toUtf8());
        qputenv("UBUNTU_WEBVIEW_DEVTOOLS_PORT", devtoolsPort.toUtf8());
    }

    // Default to standard Qt 6 Fusion style (no legacy Suru/Lomiri style)
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        qputenv("QT_QUICK_CONTROLS_STYLE", "Fusion");
    }
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor") || QIcon::themeName() == QLatin1String("suru")) {
        QIcon::setThemeName(QStringLiteral("Adwaita"));
    }

    registerCommonQmlTypes();
    Morph::installClipboardTracker();

    m_engine = new QQmlEngine;
    connect(m_engine, SIGNAL(quit()), SLOT(quit()));
    if (!isRunningInstalled()) {
        m_engine->addImportPath(UbuntuBrowserImportsDirectory());
    }
    qmlEngineCreated(m_engine);

    QQmlContext* context = m_engine->rootContext();
    context->setContextProperty("__runningConfined", runningConfined);
    context->setContextProperty("unversionedAppId", unversionedAppId);
    context->setContextProperty("i18nDirectory", I18nDirectory());
    context->setContextProperty("__onHybris", RunningOnHybris());
    context->setContextProperty("__disableWindowSnapshots", SnapshottingOff());
    context->setContextProperty("__windowSlot", m_windowSlot);

    m_component = new QQmlComponent(m_engine);
    m_component->loadUrl(QUrl::fromLocalFile(qmlFileSubPath));
    if (!m_component->isReady()) {
        qWarning() << m_component->errorString();
        return false;
    }

    qmlEngineComponentsLoaded(m_engine);

    m_object = m_component->beginCreate(context);

    QQmlProperty::write(m_object, QStringLiteral("developerExtrasEnabled"), inspectorEnabled);

    bool hasTouchScreen = false;
    Q_FOREACH(const QInputDevice* device, QInputDevice::devices()) {
        if (device->type() == QInputDevice::DeviceType::TouchScreen) {
            QString devName = device->name().toLower();
            if (devName.contains(QLatin1String("virtualps/2")) ||
                devName.contains(QLatin1String("vmware")) ||
                devName.contains(QLatin1String("vmmouse")) ||
                devName.contains(QLatin1String("qemu")) ||
                devName.contains(QLatin1String("virtualbox"))) {
                continue;
            }
            hasTouchScreen = true;
        }
    }
    QQmlProperty::write(m_object, QStringLiteral("hasTouchScreen"), hasTouchScreen);

    inputMethodHandler * handler = new inputMethodHandler();
    this->installEventFilter(handler);

    return true;
}

void BrowserApplication::qmlEngineCreated(QQmlEngine*)
{}

void BrowserApplication::qmlEngineComponentsLoaded(QQmlEngine*)
{}

int BrowserApplication::run()
{
    Q_ASSERT(m_object != nullptr);
    int rc = exec();
    cleanShutdown();
    return rc;
}

QList<QUrl> BrowserApplication::urls() const
{
    QList<QUrl> urls;
    bool skipNext = false;
    Q_FOREACH(const QString& argument, m_arguments) {
        if (skipNext) {
            skipNext = false;
            continue;
        }
        if (argument == QLatin1String("--tab-handoff")
            || argument == QLatin1String("--tab-attach")
            || argument == QLatin1String("--app-id")
            || argument == QLatin1String("--window-slot")) {
            skipNext = true;
            continue;
        }
        if (!argument.startsWith("-")) {
            QUrl url = QUrl::fromUserInput(argument);
            if (url.isValid()) {
                urls.append(url);
            }
        }
    }
    return urls;
}

bool BrowserApplication::helpRequested()
{
    return m_arguments.contains("--help") || m_arguments.contains("-h");
}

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

import QtQuick
import QtQuick.Window
import QtCore
import QtWebEngine
import Morph.Ui 1.0
import Morph.Web 0.1
import ".."
import webbrowsercommon.private 0.1
import webbrowserapp.private 0.1

QtObject {
    id: webbrowserapp

    property bool __sharedSyncAttached: false
    property bool __incognitoSyncAttached: false
    property bool __incognitoScriptsInstalled: false
    property var __winSeqState: ({ "n": 0 })

    function allocateWindowInstanceId() {
        __winSeqState.n += 1;
        return "win-" + BrowserUtils.currentPid + "-" + __winSeqState.n;
    }

    function findWindowByInstanceId(winId) {
        for (var i = 0; i < allWindows.length; ++i) {
            if (allWindows[i] && allWindows[i].windowInstanceId === winId) {
                return allWindows[i];
            }
        }
        return null;
    }

    function findMatchingTabIndex(srcTabs, tabUniqueId, tabIndex, requirePendingTransfer) {
        if (!srcTabs) {
            return -1;
        }
        for (var i = 0; i < srcTabs.count; ++i) {
            var t = srcTabs.get(i);
            if (t && tabUniqueId && t.uniqueId === tabUniqueId) {
                return i;
            }
        }
        if (tabIndex >= 0 && tabIndex < srcTabs.count) {
            var candidate = srcTabs.get(tabIndex);
            if (!requirePendingTransfer || (candidate && candidate.__transferOutPending)) {
                return tabIndex;
            }
        }
        return -1;
    }

    function handleInProcessTabDrop(payload, targetBrowser, insertIndex) {
        if (!payload) {
            return false;
        }
        var dstBrowser = targetBrowser;
        if (!dstBrowser && payload.targetWindowId) {
            var dstWin = findWindowByInstanceId(payload.targetWindowId);
            dstBrowser = dstWin ? dstWin.browser : null;
        }
        if (!dstBrowser || !dstBrowser.tabsModel) {
            return false;
        }
        var srcWin = findWindowByInstanceId(payload.sourceWindowId);
        if (!srcWin || !srcWin.tabsModel) {
            return false;
        }
        if (srcWin.browser === dstBrowser) {
            return false;
        }
        if (!!srcWin.incognito !== !!dstBrowser.incognito) {
            return false;
        }
        var srcTabs = srcWin.tabsModel;
        var foundIdx = findMatchingTabIndex(srcTabs, payload.tabUniqueId, payload.tabIndex, false);
        if (foundIdx < 0) {
            return false;
        }
        var movedTab = srcTabs.get(foundIdx);
        if (!movedTab) {
            return false;
        }
        movedTab.suppressHideOnMove = true;
        srcTabs.removeTabWithoutDestroying(foundIdx);
        dstBrowser.tabsModel.addExistingTab(movedTab, insertIndex);
        movedTab.suppressHideOnMove = false;
        movedTab.visible = (dstBrowser.tabsModel.currentTab === movedTab);
        if (movedTab.visible) {
            movedTab.z = 1;
            movedTab.opacity = 1;
        }
        if (dstBrowser.thisWindow) {
            if (typeof dstBrowser.thisWindow.presentPreservingState === "function") {
                dstBrowser.thisWindow.presentPreservingState();
            } else {
                if (!dstBrowser.thisWindow.visible || dstBrowser.thisWindow.visibility === Window.Hidden) {
                    dstBrowser.thisWindow.show();
                }
                dstBrowser.thisWindow.raise();
                dstBrowser.thisWindow.requestActivate();
            }
        }
        if (srcWin.browser && typeof srcWin.browser.syncTabDropRegistration === "function") {
            srcWin.browser.syncTabDropRegistration();
        }
        if (typeof dstBrowser.syncTabDropRegistration === "function") {
            dstBrowser.syncTabDropRegistration();
        }
        return true;
    }

    property var tabExportConnections: Connections {
        target: BrowserUtils
        function onTabExportRequested(requestId, windowId, tabUniqueId, tabIndex) {
            var win = findWindowByInstanceId(windowId);
            if (!win && allWindows.length === 1) {
                win = allWindows[0];
            }
            if (!win || !win.tabsModel || !win.browser) {
                BrowserUtils.completeTabExportRequest(requestId, {"ok": false});
                return;
            }
            var srcTabs = win.tabsModel;
            var foundIdx = findMatchingTabIndex(srcTabs, tabUniqueId, tabIndex, false);
            if (foundIdx < 0) {
                BrowserUtils.completeTabExportRequest(requestId, {"ok": false});
                return;
            }
            BrowserUtils.flushSharedCookies();
            var exportedState = win.browser.exportTabTransferState(foundIdx);
            var tabObj = srcTabs.get(foundIdx);
            if (tabObj) {
                tabObj.__transferOutPending = true;
            }
            BrowserUtils.completeTabExportRequest(requestId, {"ok": true, "state": exportedState});
        }

        function onTabTransferCommitted(windowId, tabUniqueId, tabIndex) {
            var win = findWindowByInstanceId(windowId);
            if (!win && allWindows.length === 1) {
                win = allWindows[0];
            }
            if (!win || !win.tabsModel) {
                return;
            }
            var srcTabs = win.tabsModel;
            var foundIdx = findMatchingTabIndex(srcTabs, tabUniqueId, tabIndex, true);
            if (foundIdx < 0) {
                return;
            }
            var tabObj = srcTabs.get(foundIdx);
            if (tabObj) {
                tabObj.__transferOutPending = false;
            }
            srcTabs.removeMovedTab(foundIdx);
        }

        function onRemoteTabDropRequested(requestId, windowId, tabState, insertIndex) {
            var win = findWindowByInstanceId(windowId);
            if (!win || win.isClosing || !win.browser) {
                BrowserUtils.respondRemoteTabDrop(requestId, false, "window-not-found");
                return;
            }
            if (!tabState || !!tabState.incognito !== !!win.browser.incognito) {
                BrowserUtils.respondRemoteTabDrop(requestId, false, "incognito-mismatch");
                return;
            }
            var restored = win.browser.restoreTransferredTab(tabState, insertIndex);
            BrowserUtils.respondRemoteTabDrop(requestId, !!restored, restored ? "" : "restore-failed");
        }
    }

    function installAutofillScript(targetContext) {
        if (!targetContext || !targetContext.userScripts) {
            return
        }
        var existing = targetContext.userScripts.find("morph://autofill-bridge/")
        if (existing && existing.length > 0) {
            return
        }
        var script = WebEngine.script()
        script.name = "morph://autofill-bridge/"
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.ApplicationWorld
        script.runsOnSubframes = false
        script.sourceCode = AutofillStore.autofillAppWorldScript()
        targetContext.userScripts.insert(script)
    }

    function installLocalStorageScripts(targetContext) {
        if (!targetContext) {
            return
        }
        var lsHook = WebEngine.script()
        lsHook.name = "morph://localstorage-hook/"
        lsHook.injectionPoint = WebEngineScript.DocumentCreation
        lsHook.worldId = WebEngineScript.MainWorld
        lsHook.runsOnSubframes = false
        lsHook.sourceCode = BrowserUtils.localStorageMainWorldHookScript()
        targetContext.userScripts.insert(lsHook)

        var lsBridge = WebEngine.script()
        lsBridge.name = "morph://localstorage-bridge/"
        lsBridge.injectionPoint = WebEngineScript.DocumentCreation
        lsBridge.worldId = WebEngineScript.ApplicationWorld
        lsBridge.runsOnSubframes = false
        lsBridge.sourceCode = BrowserUtils.localStorageAppWorldBridgeScript()
        targetContext.userScripts.insert(lsBridge)
    }

    function installPreferredVideoDeviceScript(targetContext, deviceId) {
        if (!targetContext || !targetContext.userScripts) {
            return
        }
        var existing = targetContext.userScripts.find("morph://preferred-video-device/")
        if (existing) {
            for (var i = 0; i < existing.length; ++i) {
                targetContext.userScripts.remove(existing[i])
            }
        }
        var script = WebEngine.script()
        script.name = "morph://preferred-video-device/"
        script.injectionPoint = WebEngineScript.DocumentCreation
        script.worldId = WebEngineScript.MainWorld
        script.runsOnSubframes = true
        script.sourceCode = BrowserUtils.preferredVideoDeviceScript(deviceId || "")
        targetContext.userScripts.insert(script)
    }

    function applyDefaultVideoDevice(deviceId) {
        var dev = deviceId || ""
        BrowserUtils.setDefaultVideoCaptureDevice(dev)
        if (!TabHostClient.enabled) {
            installPreferredVideoDeviceScript(SharedWebContext.sharedContext, dev)
            installPreferredVideoDeviceScript(SharedWebContext.sharedIncognitoContext, dev)
            var runtimeJs = BrowserUtils.preferredVideoDeviceRuntimeUpdateScript(dev)
            for (var i = 0; i < allWindows.length; ++i) {
                var w = allWindows[i]
                var tm = (w && w.tabsModel) ? w.tabsModel : ((w && w.browser) ? w.browser.tabsModel : null)
                if (tm) {
                    for (var t = 0; t < tm.count; ++t) {
                        var tab = tm.get(t)
                        if (tab && tab.webview && typeof tab.webview.runJavaScript === "function") {
                            tab.webview.runJavaScript(runtimeJs)
                        }
                    }
                }
            }
        }
    }

    function ensureSharedSyncAttached(incognitoWindow) {
        if (incognitoWindow) {
            ensureIncognitoSyncAttached()
            return
        }
        if (TabHostClient.enabled || __sharedSyncAttached || !SharedWebContext.sharedContext) {
            return
        }
        __sharedSyncAttached = true
        BrowserUtils.attachSharedCookieSync(SharedWebContext.sharedContext)
        installLocalStorageScripts(SharedWebContext.sharedContext)
    }

    function ensureIncognitoSyncAttached() {
        if (__incognitoSyncAttached || !SharedWebContext.sharedIncognitoContext) {
            return
        }
        __incognitoSyncAttached = true
        BrowserUtils.acquireIncognitoSession()
        if (!TabHostClient.enabled) {
            BrowserUtils.attachSharedCookieSync(SharedWebContext.sharedIncognitoContext)
            if (!__incognitoScriptsInstalled) {
                __incognitoScriptsInstalled = true
                installLocalStorageScripts(SharedWebContext.sharedIncognitoContext)
            }
        }
        DownloadsModel.incognitoDatabasePath = BrowserUtils.incognitoDownloadsDatabasePath()
    }

    function releaseIncognitoSyncIfNeeded() {
        if (!__incognitoSyncAttached) {
            return
        }
        __incognitoSyncAttached = false
        if (!TabHostClient.enabled) {
            BrowserUtils.flushSharedCookies()
        }
        DownloadsModel.pruneIncognitoDownloads()
        DownloadsModel.incognitoDatabasePath = ""
        if (!TabHostClient.enabled && SharedWebContext.sharedIncognitoContext) {
            SharedWebContext.sharedIncognitoContext.clearHttpCache()
        }
        BrowserUtils.releaseIncognitoSession()
    }

    function init(urls, newSession, incognito, tabHandoffFile, tabAttachId) {
        i18n.domain = "morph-browser"
        i18n.bindtextdomain("morph-browser", i18nDirectory)
        BrowserUtils.ensureTabTransferServer();

        // Resolve auto-detected desktop/mobile default before any tabs or contexts are initialized.
        if (settings._desktopModeAutoManaged && !settings.desktopModeUserChosen) {
            settings.tabletMode = false;
            settings.setDesktopMode = BrowserUtils.defaultDesktopMode;
        } else if (!BrowserUtils.hasSavedDesktopModeSetting()) {
            settings._desktopModeAutoManaged = true;
            settings.tabletMode = false;
            settings.setDesktopMode = BrowserUtils.defaultDesktopMode;
        }
        if (settings.tabletMode && !settings.setDesktopMode) {
            settings.setDesktopMode = true;
        }

        // Immediately synchronize Desktop/Mobile mode and UA to SharedWebContext before any tabs are loaded
        if (SharedWebContext.sharedContext && SharedWebContext.sharedContext.__ua) {
            SharedWebContext.sharedContext.__ua.setDesktopMode(settings.setDesktopMode);
            if (SharedWebContext.sharedContext.customUserAgent === "") {
                SharedWebContext.sharedContext.httpUserAgent = SharedWebContext.sharedContext.__ua.defaultUA;
            }
        }
        if (SharedWebContext.sharedIncognitoContext && SharedWebContext.sharedIncognitoContext.__ua) {
            SharedWebContext.sharedIncognitoContext.__ua.setDesktopMode(settings.setDesktopMode);
            if (SharedWebContext.sharedIncognitoContext.customUserAgent === "") {
                SharedWebContext.sharedIncognitoContext.httpUserAgent = SharedWebContext.sharedIncognitoContext.__ua.defaultUA;
            }
        }
        BrowserUtils.desktopMode = settings.setDesktopMode;
        if (settings.defaultAudioDevice && settings.defaultAudioDevice.length > 0) {
            BrowserUtils.setDefaultAudioCaptureDevice(settings.defaultAudioDevice);
        }
        applyDefaultVideoDevice(settings.defaultVideoDevice || "");

        BookmarksModel.databasePath = dataLocation + "/bookmarks.sqlite";
        HistoryModel.databasePath = dataLocation + "/history.sqlite";
        SiteShortcutsModel.storagePath = dataLocation + "/site-shortcuts.json";
        DownloadsModel.databasePath = dataLocation + "/downloads.sqlite";
        DomainPermissionsModel.databasePath = dataLocation + "/domainpermissions.sqlite";
        DomainPermissionsModel.whiteListMode = settings.domainWhiteListMode;
        DomainSettingsModel.defaultZoomFactor = settings.zoomFactor;
        DomainSettingsModel.databasePath = dataLocation + "/domainsettings.sqlite";
        UserAgentsModel.databasePath = DomainSettingsModel.databasePath;
        AutofillStore.storagePath = dataLocation + "/autofill-vault.json";
        AutofillStore.autofillPasswordsEnabled = settings.autofillPasswordsEnabled;
        AutofillStore.autofillFormsEnabled = settings.autofillFormsEnabled;
        AutofillStore.offerSavePasswords = settings.offerSavePasswords;
        if (!TabHostClient.enabled) {
            installAutofillScript(SharedWebContext.sharedContext);
            installAutofillScript(SharedWebContext.sharedIncognitoContext);
        }

        // create path for pages printed to PDF
        FileOperations.mkpath(Qt.resolvedUrl(cacheLocation) + "/pdf_tmp");

        if (tabHandoffFile && tabHandoffFile.length > 0) {
            var handoff = BrowserUtils.consumeTabHandoffFile(tabHandoffFile);
            if (handoff && handoff.valid) {
                if ((!handoff.attachTabId || handoff.attachTabId <= 0) && tabAttachId && tabAttachId > 0) {
                    handoff.attachTabId = tabAttachId;
                }
                var handoffIncog = !!handoff.incognito;
                ensureSharedSyncAttached(handoffIncog);
                BrowserUtils.pullSharedState(handoffIncog);
                var winProps = {"incognito": handoffIncog};
                if (handoff.windowWidth > 0) {
                    winProps["width"] = handoff.windowWidth;
                }
                if (handoff.windowHeight > 0) {
                    winProps["height"] = handoff.windowHeight;
                }
                var handoffWindow = windowFactory.createObject(null, winProps);
                handoffWindow.browser.restoreTransferredTab(handoff, 0, false);
                if (typeof handoffWindow.showWithVisibility === "function" && handoff.windowVisibility !== undefined) {
                    handoffWindow.showWithVisibility(handoff.windowVisibility);
                } else {
                    handoffWindow.show();
                    handoffWindow.raise();
                    handoffWindow.requestActivate();
                }
                return;
            }
        }

        if (tabAttachId && tabAttachId > 0 && TabHostClient.enabled) {
            ensureSharedSyncAttached(incognito || settings.incognitoOnStart);
            var attachWindow = windowFactory.createObject(null, {"incognito": !!(incognito || settings.incognitoOnStart)});
            attachWindow.browser.restoreTransferredTab({"valid": true, "attachTabId": tabAttachId, "incognito": !!(incognito || settings.incognitoOnStart)}, 0, false);
            attachWindow.presentPreservingState();
            return;
        }

        ensureSharedSyncAttached(incognito || settings.incognitoOnStart);

        if ((typeof __windowSlot === "undefined" || __windowSlot <= 1) && !newSession && settings.restoreSession && ! (incognito || settings.incognitoOnStart)) {
            session.restore();
        }
        if (allWindows.length == 0) {
            windowFactory.createObject(null, {"incognito": (incognito || settings.incognitoOnStart)}).show();
        }
        var window = allWindows[allWindows.length - 1];
        for (var i in urls) {
            window.addTab(urls[i]).load();
            window.tabsModel.currentIndex = window.tabsModel.count - 1;
        }
        for (var w = 0; w < allWindows.length; ++w) {
            var win = allWindows[w];
            if (win.tabsModel && win.tabsModel.count === 0) {
                win.addTab(homepageForWindow(win)).load();
                win.tabsModel.currentIndex = 0;
            }
            if (win.tabsModel && win.tabsModel.currentTab) {
                win.tabsModel.currentTab.load();
            }
        }
    }

    function homepageForWindow(win) {
        if ((!win || !win.incognito) && settings && settings.homepage) {
            var hp = settings.homepage.toString().trim();
            if (hp.length > 0) {
                return settings.homepage;
            }
        }
        return "";
    }

    // Array of all windows, sorted chronologically (most recently active last)
    readonly property var allWindows: []
    property bool isShuttingDown: false
    property bool startupSplashPending: typeof splashImageUrl !== "undefined" && splashImageUrl.toString().length > 0

    function consumeStartupSplash() {
        if (!startupSplashPending) {
            return false
        }
        startupSplashPending = false
        return true
    }

    function closeWindow(closingWindow) {
        if (isShuttingDown || !closingWindow || closingWindow.isClosing) {
            return
        }

        if (allWindows.length <= 1) {
            quitApplication()
            return
        }

        BrowserUtils.persistClipboardBeforeClose()
        closingWindow.isClosing = true
        BrowserUtils.unregisterTabDropWindow(closingWindow.windowInstanceId)

        if (closingWindow.incognito) {
            var incognitoWindows = 0
            for (var w = 0; w < allWindows.length; ++w) {
                var win = allWindows[w]
                if ((win !== closingWindow) && win.incognito) {
                    ++incognitoWindows
                }
            }
            if (incognitoWindows === 0) {
                releaseIncognitoSyncIfNeeded()
            }
        }

        var idx = allWindows.indexOf(closingWindow)
        if (idx > -1) {
            allWindows.splice(idx, 1)
        }

        if (!closingWindow.incognito) {
            var remainingNonIncognito = false
            for (var r = 0; r < allWindows.length; ++r) {
                if (allWindows[r] && !allWindows[r].incognito) {
                    remainingNonIncognito = true
                    break
                }
            }
            if (!remainingNonIncognito) {
                session.clear()
            } else {
                delayedSessionSaver.restart()
            }
        }

        closingWindow.currentWebview = null
        closingWindow.hide()

        var tabs = closingWindow.tabsModel
        if (tabs) {
            for (var t = tabs.count - 1; t >= 0; --t) {
                var tab = tabs.remove(t)
                if (tab) {
                    tab.close()
                }
            }
        }

        closingWindow.destroy()
    }

    function quitApplication() {
        if (isShuttingDown) {
            return
        }
        isShuttingDown = true

        BrowserUtils.persistClipboardBeforeClose()
        BrowserUtils.flushSharedCookies()
        delayedSessionSaver.stop()
        periodicSessionSaver.stop()

        var hasNonIncognitoWindow = false
        var hasNonIncognitoTabs = false
        for (var i = 0; i < allWindows.length; ++i) {
            var w = allWindows[i]
            if (w && !w.incognito) {
                hasNonIncognitoWindow = true
                if (w.tabsModel && w.tabsModel.count > 0) {
                    hasNonIncognitoTabs = true
                }
            }
        }

        if (hasNonIncognitoWindow) {
            if (hasNonIncognitoTabs) {
                session.save()
            } else {
                var savedEmptySession = false
                for (var ei = 0; ei < allWindows.length; ++ei) {
                    var ew = allWindows[ei]
                    if (ew && !ew.incognito && ew.browser && ew.browser.allowZeroTabs) {
                        savedEmptySession = true
                        break
                    }
                }
                if (savedEmptySession) {
                    session.save()
                } else {
                    session.clear()
                }
            }
        }

        for (var winIdx = allWindows.length - 1; winIdx >= 0; --winIdx) {
            var win = allWindows[winIdx]
            if (!win) {
                continue
            }
            win.currentWebview = null
            win.hide()

            var tabs = win.tabsModel
            if (tabs) {
                for (var t = tabs.count - 1; t >= 0; --t) {
                    var tab = tabs.remove(t)
                    if (tab) {
                        tab.isClosing = true
                        tab.visible = false
                        tab.unload()
                    }
                }
            }
        }

        allWindows.splice(0, allWindows.length)
        releaseIncognitoSyncIfNeeded()
        Reparenter.cleanup()
        Qt.quit()
    }

    function getLastActiveWindow(incognito) {
        for (var i = allWindows.length - 1; i >= 0; --i) {
            var window = allWindows[i]
            if (window.incognito === incognito) {
                return window
            }
        }
        return null
    }

    function createBrowserWindow(incognito, referenceWindow) {
        ensureSharedSyncAttached(incognito)
        var props = {"incognito": incognito}
        var ref = referenceWindow || getLastActiveWindow(incognito) ||
                  (allWindows.length > 0 ? allWindows[allWindows.length - 1] : null)
        if (ref) {
            if (ref.width > 0) {
                props["width"] = ref.width
            }
            if (ref.height > 0) {
                props["height"] = ref.height
            }
        }
        return windowFactory.createObject(null, props)
    }

    function openInNewWindow(url, newViewRequest, incognito, referenceWindow) {
        var newWin = createBrowserWindow(incognito, referenceWindow)
        if (newViewRequest) {
            newWin.addTab(url, newViewRequest)
        } else if (url && url.toString().length > 0) {
            newWin.addTab(url)
        } else {
            newWin.addTab()
        }
        newWin.tabsModel.currentIndex = newWin.tabsModel.count - 1
        if (newWin.tabsModel.currentTab) {
            newWin.tabsModel.currentTab.load()
        }
        newWin.show()
        newWin.raise()
        newWin.requestActivate()
        return newWin
    }

    function openUrls(urls, newWindow, incognito) {
        var window = getLastActiveWindow(incognito)
        if (!window || newWindow) {
            window = createBrowserWindow(incognito, window)
        }
        for (var i in urls) {
            window.addTab(urls[i]).load()
        }
        if (window.tabsModel.count === 0) {
            window.addTab(homepageForWindow(window)).load()
            if (window.browser && typeof window.browser.resetRecentView === "function") {
                window.browser.resetRecentView()
            }
        }
        window.tabsModel.currentIndex = window.tabsModel.count - 1
        if (typeof window.presentPreservingState === "function") {
            window.presentPreservingState()
        } else {
            if (!window.visible || window.visibility === Window.Hidden) {
                window.show()
            }
            window.raise()
            window.requestActivate()
        }
    }

    property var windowFactory: Component {
        BrowserWindow {
            id: window

            readonly property string windowInstanceId: webbrowserapp.allocateWindowInstanceId()
            property bool isClosing: false
            property bool enableStartupSplash: false
            property bool startupSplashShown: false
            property bool startupSplashFading: false

            color: startupSplashShown ? "#0D7499" : "#FF111111"

            property alias incognito: browser.incognito
            readonly property alias model: browser.tabsModel
            readonly property var tabsModel: browser.tabsModel
            readonly property alias browser: browser

            currentWebview: browser.currentWebview

            title: {
                if (browser.title) {
                    // TRANSLATORS: %1 refers to the current page’s title
                    return i18n.tr("%1 - Morph Web Browser").arg(browser.title)
                } else {
                    return i18n.tr("Morph Web Browser")
                }
            }

            onActiveChanged: {
                if (active) {
                    var index = allWindows.indexOf(this)
                    if (index > -1) {
                        allWindows.push(allWindows.splice(index, 1)[0])
                    }
                }
            }

            onClosing: (close) => {
                webbrowserapp.closeWindow(this)
            }

            Shortcut {
                sequences: [ StandardKey.Quit ]
                onActivated: webbrowserapp.quitApplication()
            }

            function toggleApplicationLevelFullscreen() {
                setApplicationFullscreen(visibility !== Window.FullScreen)
            }

            Shortcut {
                sequence: StandardKey.FullScreen
                onActivated: window.toggleApplicationLevelFullscreen()
            }

            Shortcut {
                sequence: "F11"
                onActivated: window.toggleApplicationLevelFullscreen()
            }

            Shortcut {
                sequence: "Ctrl+N"
                onActivated: browser.newWindowRequested(false)
            }

            Shortcut {
                sequence: "Ctrl+Shift+N"
                onActivated: browser.newWindowRequested(true)
            }

            Component.onCompleted: {
                allWindows.push(this)
                if (webbrowserapp.consumeStartupSplash()) {
                    enableStartupSplash = true
                    startupSplashShown = true
                    splashMinTimer.start()
                    splashMaxTimer.start()
                }
            }

            Browser {
                id: browser
                anchors.fill: parent
                thisWindow: window
                settings: webbrowserapp.settings
                windowFactory: webbrowserapp.windowFactory
                inProcessTabDropHandler: webbrowserapp.handleInProcessTabDrop
                onNewWindowRequested: function(incognito) {
                    if (!BrowserUtils.openNewWindowProcess("", incognito)) {
                        webbrowserapp.openInNewWindow("", null, incognito, window)
                    }
                }
                onOpenLinkInNewWindowRequested: function(url, incognito) {
                    if (browser.handleCustomSchemeUrl(url, browser.currentWebview ? browser.currentWebview.url : "", false)) {
                        return
                    }
                    if (!BrowserUtils.openNewWindowProcess(url, incognito)) {
                        webbrowserapp.openInNewWindow(url, null, incognito, window)
                    }
                }

                onNewViewInNewWindowRequested: function(request, incognito) {
                    if (browser.handleCustomSchemeUrl(request.requestedUrl, browser.currentWebview ? browser.currentWebview.url : "", false)) {
                        return
                    }
                    if (TabHostClient.enabled && request && request.newTabId > 0) {
                        var attachState = {
                            "url": request.requestedUrl ? request.requestedUrl.toString() : "",
                            "valid": true
                        }
                        if (BrowserUtils.openNewWindowWithTabAttach(request.newTabId, attachState, !!incognito)) {
                            return
                        }
                    }
                    webbrowserapp.openInNewWindow(request.requestedUrl, request, incognito, window)
                }

                // Not handled as a window-level shortcut as it would take
                // precedence over key events in web content.
                Keys.onEscapePressed: {
                    if (browser.overlayDragActive) {
                        browser.cancelOverlayTabDrag()
                        return
                    }
                    if (window.startupSplashShown) {
                        startupSplashOverlay.dismiss()
                        return
                    }
                    // ESC to exit fullscreen, regardless of whether it was
                    // requested by the page or toggled on by the user.
                    window.setFullscreen(false)
                }
            }

            Item {
                id: startupSplashOverlay
                objectName: "startupSplashOverlay"
                anchors.fill: parent
                z: 9999
                clip: true
                visible: window.startupSplashShown
                opacity: window.startupSplashFading ? 0.0 : 1.0

                Behavior on opacity {
                    NumberAnimation {
                        duration: 240
                        easing.type: Easing.OutQuad
                    }
                }

                onOpacityChanged: {
                    if (opacity <= 0.0) {
                        window.startupSplashShown = false
                    }
                }

                function dismiss() {
                    if (!window.startupSplashShown || window.startupSplashFading) {
                        return
                    }
                    splashMinTimer.stop()
                    splashMaxTimer.stop()
                    window.startupSplashFading = true
                }

                Rectangle {
                    anchors.fill: parent
                    color: "#0D7499"
                }

                Image {
                    id: splashLogo
                    anchors.centerIn: parent
                    readonly property real targetSize: Math.max(units.gu(40), Math.min(units.gu(128), Math.min(parent.width, parent.height) * 1.45))
                    width: targetSize
                    height: targetSize
                    source: window.startupSplashShown ? splashImageUrl : ""
                    sourceSize.width: Math.max(1, Math.round(targetSize))
                    sourceSize.height: Math.max(1, Math.round(targetSize))
                    fillMode: Image.PreserveAspectFit
                    asynchronous: false
                    smooth: true
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: parent.visible && !window.startupSplashFading
                    onClicked: startupSplashOverlay.dismiss()
                }

                Timer {
                    id: splashMinTimer
                    interval: 600
                    onTriggered: {
                        if (!window.currentWebview || !window.currentWebview.loading) {
                            startupSplashOverlay.dismiss()
                        }
                    }
                }

                Timer {
                    id: splashMaxTimer
                    interval: 1400
                    onTriggered: startupSplashOverlay.dismiss()
                }

                Connections {
                    target: (window.startupSplashShown && !window.startupSplashFading) ? window.currentWebview : null
                    function onLoadingChanged() {
                        if (!splashMinTimer.running && (!window.currentWebview || !window.currentWebview.loading)) {
                            startupSplashOverlay.dismiss()
                        }
                    }
                }
            }

            Connections {
                target: window.tabsModel
                function onCountChanged() {
                    if (!window.isClosing && (window.tabsModel.count === 0) && browser.wide &&
                            (!browser.allowZeroTabs || browser._lastTabMovedOut)) {
                        Qt.callLater(function() {
                            if (window && !window.isClosing && !webbrowserapp.isShuttingDown && window.tabsModel &&
                                    (window.tabsModel.count === 0) && browser.wide &&
                                    (!browser.allowZeroTabs || browser._lastTabMovedOut)) {
                                window.close()
                            }
                        })
                    }
                }
            }

            Connections {
                target: window.incognito ? null : window.tabsModel
                function onCurrentIndexChanged() { delayedSessionSaver.restart() }
                function onCountChanged() { delayedSessionSaver.restart() }
                function onDataChanged() { delayedSessionSaver.restart() }
            }

            Connections {
                target: (session.restoring || !window.visible || browser.wide) ? null : window.tabsModel
                function onCurrentIndexChanged() {
                    // In narrow mode, the tabslist is a stack:
                    // the current tab is always at the top.
                    window.tabsModel.move(window.tabsModel.currentIndex, 0)
                }
            }

            function serializeTabState(tab) {
                return browser.serializeTabState(tab)
            }

            function restoreTabState(state) {
                return browser.restoreTabState(state)
            }

            function addTab(url, newViewRequest) {
                var tab = browser.createTab({
                    "initialUrl": url || "",
                    "request": newViewRequest,
                })
                tabsModel.add(tab)
                return tab
            }

            // Workaround for QtWebEngine 6.10 with libhybris ANGLE & Ozone buffer sharing
            Loader {
                anchors.fill: parent
                active: __onHybris && !__disableWindowSnapshots
                sourceComponent: Component {
                    RedrawOrchestrator { browserWindow: window }
                }
            }
        }
    }

    property var settings: Settings {
        property url homepage: ""
        property string searchEngine: "duckduckgo"
        property bool _syncingActiveSearchEngine: false
        property bool _searchEngineSyncReady: false

        onSearchEngineChanged: {
            if (_searchEngineSyncReady && !_syncingActiveSearchEngine) {
                activeSearchEngineSync.publishActiveEngine(searchEngine)
            }
        }
        property bool restoreSession: true
        property bool setDesktopMode: BrowserUtils.defaultDesktopMode
        property bool tabletMode: false
        property bool desktopModeUserChosen: false
        property bool _desktopModeAutoManaged: false
        onSetDesktopModeChanged: {
            if (!setDesktopMode) {
                if (tabletMode) {
                    tabletMode = false;
                }
                if (zoomFactor < 1.0) {
                    zoomFactor = 1.0;
                }
            }
        }
        onTabletModeChanged: {
            if (tabletMode && !setDesktopMode) {
                setDesktopMode = true;
            }
        }
        property bool autoFitToWidthEnabled: false
        property bool bottomToolbarInMobileMode: false
        property bool mobileToolbarPositionChosen: false
        property real zoomFactor: 1.0
        property bool loadImages: true
        property int newTabDefaultSection: 0
        property string defaultAudioDevice: ""
        property string defaultVideoDevice: ""
        onDefaultVideoDeviceChanged: {
            if (!TabHostClient.enabled) {
                webbrowserapp.applyDefaultVideoDevice(defaultVideoDevice)
            }
        }
        property bool domainWhiteListMode: false
        property bool incognitoOnStart: false
        property bool autofillPasswordsEnabled: true
        property bool autofillFormsEnabled: true
        property bool offerSavePasswords: true

        onAutofillPasswordsEnabledChanged: {
            AutofillStore.autofillPasswordsEnabled = autofillPasswordsEnabled;
            if (TabHostClient.enabled) {
                TabHostClient.setGlobalConfig({ "autofillPasswordsEnabled": autofillPasswordsEnabled });
            }
        }
        onAutofillFormsEnabledChanged: {
            AutofillStore.autofillFormsEnabled = autofillFormsEnabled;
            if (TabHostClient.enabled) {
                TabHostClient.setGlobalConfig({ "autofillFormsEnabled": autofillFormsEnabled });
            }
        }
        onOfferSavePasswordsChanged: {
            AutofillStore.offerSavePasswords = offerSavePasswords;
            if (TabHostClient.enabled) {
                TabHostClient.setGlobalConfig({ "offerSavePasswords": offerSavePasswords });
            }
        }

        function restoreDefaults() {
            homepage = ""
            restoreDefault_searchEngine();
            restoreSession = true;
            desktopModeUserChosen = false;
            _desktopModeAutoManaged = true;
            tabletMode = false;
            setDesktopMode = BrowserUtils.defaultDesktopMode;
            autoFitToWidthEnabled = false;
            bottomToolbarInMobileMode = false;
            mobileToolbarPositionChosen = false;
            zoomFactor = 1.0;
            loadImages = true;
            newTabDefaultSection = 0;
            defaultAudioDevice = "";
            defaultVideoDevice = "";
            domainWhiteListMode = false;
            incognitoOnStart = false;
            autofillPasswordsEnabled = true;
            autofillFormsEnabled = true;
            offerSavePasswords = true;
        }

        function restoreDefault_searchEngine() {
            searchEngine = "duckduckgo";
        }

        Component.onCompleted: {
            if (activeSearchEngineSync.activeEngine && searchEngine !== activeSearchEngineSync.activeEngine) {
                _syncingActiveSearchEngine = true;
                searchEngine = activeSearchEngineSync.activeEngine;
                _syncingActiveSearchEngine = false;
            }
            _searchEngineSyncReady = true;
        }

        function resetDomainPermissions() {
            DomainPermissionsModel.deleteAndResetDataBase();
        }

        function resetDomainSettings() {
            DomainSettingsModel.deleteAndResetDataBase();
            // it is a common database with DomainSettingsModel, so it is only for reset here
            UserAgentsModel.deleteAndResetDataBase();
        }
    }

    property var activeSearchEngineSync: SearchEngine {
        id: activeSearchEngineSync
        watchActiveConfig: true
        onActiveEngineChanged: function(engine) {
            if (settings._searchEngineSyncReady && engine && settings.searchEngine !== engine) {
                settings._syncingActiveSearchEngine = true;
                settings.searchEngine = engine;
                settings._syncingActiveSearchEngine = false;
            }
        }
    }

    // Handle runtime requests to open urls as defined
    // by the freedesktop application dbus interface's open
    // method for DBUS application activation:
    // http://standards.freedesktop.org/desktop-entry-spec/desktop-entry-spec-latest.html#dbus
    // The dispatch on the org.freedesktop.Application if is done per appId at the
    // url-dispatcher/upstart level.
    property var openUrlsHandler: Connections {
        target: UriHandler
        function onOpened(uris) { webbrowserapp.openUrls(uris, false, settings.incognitoOnStart) }
    }

    property var session: SessionStorage {
        dataFile: (typeof __windowSlot === "undefined" || __windowSlot <= 1) ? (dataLocation + "/session.json") : ""

        function save() {
            if (!locked || restoring) {
                return
            }
            var windows = []
            for (var w in allWindows) {
                var window = allWindows[w]
                if (!window || window.incognito) {
                    continue
                }
                var state = serializeWindowState(window)
                if (state) {
                    windows.push(state)
                }
            }
            if (windows.length > 0) {
                store(JSON.stringify({windows: windows}))
            } else {
                clear()
            }
        }

        property bool restoring: false
        function restore() {
            restoring = true
            _doRestore()
            restoring = false
        }
        function _doRestore() {
            if (!locked) {
                return
            }
            var raw = retrieve()
            var state = null
            try {
                state = JSON.parse(raw)
            } catch (e) {
                return
            }
            if (state) {
                var windows = state.windows
                if (windows) {
                    for (var w = 0; w < windows.length; ++w) {
                        restoreWindowState(windows[w])
                    }
                } else if (state.tabs) {
                    // One-off code path: when launching the app for the first time
                    // after the upgrade that adds support for multiple windows, the
                    // saved session contains a list of tabs, not windows.
                    restoreWindowState(state)
                }
                if (allWindows.length > 0) {
                    var window = allWindows[allWindows.length - 1]
                    window.requestActivate()
                    window.raise()
                }
            }
        }

        function isNonEmptyTabState(tabState) {
            return Boolean(tabState && tabState.url && tabState.url.toString().trim().length > 0)
        }

        function filterRestorableTabs(count, getItem, oldCurrentIndex, getState) {
            var targetIndex = (typeof oldCurrentIndex === "number" && oldCurrentIndex >= 0) ? oldCurrentIndex : 0
            var candidates = []
            var firstEmptyIdx = -1
            var activeEmptyIdx = -1

            for (var i = 0; i < count; ++i) {
                var item = getItem(i)
                if (!item) {
                    continue
                }
                var tabState = getState ? getState(item) : item
                if (!tabState) {
                    continue
                }
                var nonEmpty = isNonEmptyTabState(tabState)
                if (!nonEmpty) {
                    if (firstEmptyIdx < 0) {
                        firstEmptyIdx = i
                    }
                    if (i === targetIndex) {
                        activeEmptyIdx = i
                    }
                }
                candidates.push({origIndex: i, state: tabState, nonEmpty: nonEmpty})
            }

            // Retain all real tabs and at most one empty "New tab" (preferring the active one).
            var keptEmptyIdx = (activeEmptyIdx >= 0) ? activeEmptyIdx : firstEmptyIdx
            var tabs = []
            var newCurrentIndex = -1
            for (var j = 0; j < candidates.length; ++j) {
                var c = candidates[j]
                if (!c.nonEmpty && c.origIndex !== keptEmptyIdx) {
                    continue
                }
                if (c.origIndex <= targetIndex) {
                    newCurrentIndex = tabs.length
                }
                tabs.push(c.state)
            }
            if (tabs.length > 0 && newCurrentIndex < 0) {
                newCurrentIndex = 0
            }
            return {tabs: tabs, currentIndex: newCurrentIndex}
        }

        function serializeWindowState(window) {
            if (!window || !window.tabsModel) {
                return null
            }
            var filtered = filterRestorableTabs(
                window.tabsModel.count,
                function(i) { return window.tabsModel.get(i) },
                window.tabsModel.currentIndex,
                function(tab) {
                    return window.serializeTabState(tab)
                }
            )
            if (filtered.tabs.length === 0) {
                if (window.browser && window.browser.allowZeroTabs) {
                    return {tabs: [], currentIndex: -1,
                            width: window.width, height: window.height}
                }
                return null
            }
            return {tabs: filtered.tabs, currentIndex: filtered.currentIndex,
                    width: window.width, height: window.height}
        }

        function restoreWindowState(state) {
            if (!state || !state.tabs) {
                return
            }
            var filtered = filterRestorableTabs(
                state.tabs.length,
                function(i) { return state.tabs[i] },
                state.currentIndex
            )
            if (filtered.tabs.length === 0 && !Array.isArray(state.tabs)) {
                return
            }
            var windowProperties = {}
            if (state.width) {
                windowProperties["width"] = state.width
            }
            if (state.height) {
                windowProperties["height"] = state.height
            }
            var window = windowFactory.createObject(null, windowProperties)
            for (var i = 0; i < filtered.tabs.length; ++i) {
                window.tabsModel.add(window.restoreTabState(filtered.tabs[i]))
            }
            if (filtered.tabs.length > 0) {
                window.tabsModel.currentIndex = filtered.currentIndex
            }
            window.show()
        }

        function clear() {
            if (!locked) {
                return
            }
            store("")
        }
    }

    property var delayedSessionSaver: Timer {
        interval: 500
        onTriggered: session.save()
    }

    property var periodicSessionSaver: Timer {
        // Save session periodically to mitigate state loss when the application crashes
        interval: 60000 // every minute
        repeat: true
        running: true
        onTriggered: delayedSessionSaver.restart()
    }

    property var applicationMonitor: Connections {
        target: Qt.application
        function onStateChanged() {
            if (!webbrowserapp.isShuttingDown && Qt.application.state !== Qt.ApplicationActive) {
                session.save()
            }
        }
        function onAboutToQuit() {
            if (!webbrowserapp.isShuttingDown && allWindows.length > 0) {
                webbrowserapp.quitApplication()
            }
        }
    }

    property var memoryPressureMonitor: Connections {
        target: MemInfo
        function onFreeChanged() {
            var freeMemRatio = (MemInfo.total > 0) ? (MemInfo.free / MemInfo.total) : 1.0
            var lowMemoryThresholdPercent = 0.2;
            // Under that threshold, available memory is considered "low", and the
            // browser is going to try and free up memory from unused tabs. This
            // value was chosen empirically, it is subject to change to better
            // reflect what a system under memory pressure might look like.
            if (freeMemRatio < lowMemoryThresholdPercent) {
                // Unload an inactive tab to (hopefully) free up some memory
                function getCandidate(model) {
                    // Naive implementation that only takes into account the
                    // last time a tab was current. In the future we might
                    // want to take into account other parameters such as
                    // whether the tab is currently playing audio/video.
                    var candidate = null
                    for (var i = 0; i < model.count; ++i) {
                        var tab = model.get(i)
                        if (tab.current || !tab.webview) {
                            continue
                        }
                        if (!candidate || (candidate.lastCurrent > tab.lastCurrent)) {
                            candidate = tab
                        }
                    }
                    return candidate
                }
                for (var w in allWindows) {
                    var candidate = getCandidate(allWindows[w].tabsModel)
                    if (candidate) {
                        if (allWindows[w].incognito) {
                            console.warn("Unloading a background incognito tab to free up some memory")
                        } else {
                            console.warn("Unloading background tab (%1) to free up some memory".arg(candidate.url))
                        }
                        candidate.unload()
                        return
                    }
                }
                console.warn("System low on memory, but unable to pick a tab to unload")
            }
        }
    }

    property var historyModelMonitor: Connections {
        target: HistoryModel
        function onLoaded() {
            var doNotCleanUrls = []
            for (var x in allWindows) {
                var tabs = allWindows[x].tabsModel
                for (var t = 0; t < tabs.count; ++t) {
                    doNotCleanUrls.push(tabs.get(t).url)
                }
            }
            PreviewManager.cleanUnusedPreviews(doNotCleanUrls)
        }
    }
}

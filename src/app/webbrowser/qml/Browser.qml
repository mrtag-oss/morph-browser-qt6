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
import Morph.Ui 1.0
import QtWebEngine
import QtCore
import Morph.Web 0.1
// import QtQuick.Controls as QQC2
import webbrowserapp.private 0.1
import webbrowsercommon.private 0.1
import "../actions" as Actions
import ".." as Common
import "." as Local

Common.BrowserView {
    id: browser

    property Settings settings
    onSettingsChanged: syncDesktopMode()
    Component.onCompleted: {
        if (TabHostClient.enabled) {
            TabHostClient.ensureConnected(browser.windowInstanceId, width > 0 ? Math.round(width) : 1280, height > 0 ? Math.round(height) : 720, Screen.devicePixelRatio);
        }
        syncDesktopMode()
        syncMobileSelectionMode()
        internal.syncClosedTabHistory()
        syncTabDropRegistration()
    }

    function installDesktopModeFlagScript(targetContext, dm) {
        if (!targetContext || !targetContext.userScripts) {
            return;
        }
        var existing = targetContext.userScripts.find("morph://desktop-mode-flag/");
        if (existing) {
            for (var i = 0; i < existing.length; ++i) {
                targetContext.userScripts.remove(existing[i]);
            }
        }
        var script = WebEngine.script();
        script.name = "morph://desktop-mode-flag/";
        script.injectionPoint = WebEngineScript.DocumentCreation;
        script.worldId = WebEngineScript.MainWorld;
        script.runsOnSubframes = true;
        script.sourceCode = "window.__morphDesktopMode = " + (dm ? "true" : "false") + ";";
        targetContext.userScripts.insert(script);
    }

    function installMobileSelectionFlagScript(targetContext, enabled) {
        if (!targetContext || !targetContext.userScripts) {
            return;
        }
        var existing = targetContext.userScripts.find("morph://mobile-selection-flag/");
        if (existing) {
            for (var i = 0; i < existing.length; ++i) {
                targetContext.userScripts.remove(existing[i]);
            }
        }
        var script = WebEngine.script();
        script.name = "morph://mobile-selection-flag/";
        script.injectionPoint = WebEngineScript.DocumentCreation;
        script.worldId = WebEngineScript.MainWorld;
        script.runsOnSubframes = true;
        script.sourceCode = "window.__morphMobileSelection = " + (enabled ? "true" : "false") + ";";
        targetContext.userScripts.insert(script);
    }

    function syncMobileSelectionMode() {
        var ms = browser.mobileSelectionMode;
        if (TabHostClient.enabled) {
            TabHostClient.setGlobalConfig({
                "mobileSelectionMode": ms
            });
            return;
        }
        installMobileSelectionFlagScript(SharedWebContext.sharedContext, ms);
        installMobileSelectionFlagScript(SharedWebContext.sharedIncognitoContext, ms);
        var jsFlag = "if (typeof window.__morphSetMobileSelection === 'function') window.__morphSetMobileSelection(" + (ms ? "true" : "false") + ");" +
                     "else window.__morphMobileSelection = " + (ms ? "true" : "false") + ";";
        if (tabsModel) {
            for (var t = 0; t < tabsModel.count; ++t) {
                var tabObj = tabsModel.get(t);
                if (tabObj && tabObj.webview && typeof tabObj.webview.runJavaScript === "function") {
                    tabObj.webview.runJavaScript(jsFlag);
                }
            }
        }
    }

    function syncDesktopMode() {
        if (!settings) return;
        var dm = settings.setDesktopMode;
        if (TabHostClient.enabled) {
            var ua = (SharedWebContext.sharedContext && SharedWebContext.sharedContext.customUserAgent) ? SharedWebContext.sharedContext.customUserAgent : "";
            TabHostClient.setGlobalConfig({
                "desktopMode": dm,
                "mobileSelectionMode": browser.mobileSelectionMode,
                "customUserAgent": ua,
                "defaultAudioDevice": settings.defaultAudioDevice || "",
                "defaultVideoDevice": settings.defaultVideoDevice || "",
                "autofillPasswordsEnabled": settings.autofillPasswordsEnabled !== false,
                "autofillFormsEnabled": settings.autofillFormsEnabled !== false,
                "offerSavePasswords": settings.offerSavePasswords !== false
            });
        }
        if (SharedWebContext.sharedContext && SharedWebContext.sharedContext.__ua) {
            SharedWebContext.sharedContext.__ua.setDesktopMode(dm);
            if (SharedWebContext.sharedContext.customUserAgent === "") {
                SharedWebContext.sharedContext.httpUserAgent = SharedWebContext.sharedContext.__ua.defaultUA;
            }
        }
        if (SharedWebContext.sharedIncognitoContext && SharedWebContext.sharedIncognitoContext.__ua) {
            SharedWebContext.sharedIncognitoContext.__ua.setDesktopMode(dm);
            if (SharedWebContext.sharedIncognitoContext.customUserAgent === "") {
                SharedWebContext.sharedIncognitoContext.httpUserAgent = SharedWebContext.sharedIncognitoContext.__ua.defaultUA;
            }
        }
        if (currentWebview && currentWebview.context && currentWebview.context.__ua) {
            currentWebview.context.__ua.setDesktopMode(dm);
            if (currentWebview.context.customUserAgent === "") {
                currentWebview.context.httpUserAgent = currentWebview.context.__ua.defaultUA;
            }
        }
        if (!TabHostClient.enabled) {
            installDesktopModeFlagScript(SharedWebContext.sharedContext, dm);
            installDesktopModeFlagScript(SharedWebContext.sharedIncognitoContext, dm);
            var jsFlag = "window.__morphDesktopMode = " + (dm ? "true" : "false") + ";" +
                         "if (typeof window.__morphApplyScrollbarMode === 'function') window.__morphApplyScrollbarMode(" + (dm ? "true" : "false") + ");";
            if (tabsModel) {
                for (var t = 0; t < tabsModel.count; ++t) {
                    var tabObj = tabsModel.get(t);
                    if (tabObj && tabObj.webview && typeof tabObj.webview.runJavaScript === "function") {
                        tabObj.webview.runJavaScript(jsFlag);
                    }
                }
            }
        }
        BrowserUtils.desktopMode = dm;
    }
    function applyDeviceMode(mode) {
        if (!settings) return;
        if (settings.desktopModeUserChosen !== undefined) {
            settings.desktopModeUserChosen = true;
        }
        if (mode === "mobile") {
            if (settings.tabletMode !== undefined) {
                settings.tabletMode = false;
            }
            settings.setDesktopMode = false;
            if (settings.zoomFactor < 1.0) {
                settings.zoomFactor = 1.0;
            }
        } else if (mode === "tablet") {
            if (settings.tabletMode !== undefined) {
                settings.tabletMode = true;
            }
            settings.setDesktopMode = true;
        } else {
            if (settings.tabletMode !== undefined) {
                settings.tabletMode = false;
            }
            settings.setDesktopMode = true;
        }
    }

    property var bookmarksModel: BookmarksModel

    currentWebview: tabsModel && tabsModel.currentTab ? tabsModel.currentTab.webview : null

    TabChrome {
        id: invisibleTabChrome
        visible: false
    }

    property bool incognito: false
    readonly property bool allowZeroTabs: !!settings && !settings.setDesktopMode
    property bool _lastTabMovedOut: false
    readonly property bool mobileSelectionMode: !browser.wide || (!!settings && !!settings.tabletMode)
    onMobileSelectionModeChanged: syncMobileSelectionMode()

    function openUrlFromAddressBar(url) {
        internal.navigateCurrentTab(url)
    }

    function resetRecentView() {
        recentView.reset()
    }
    readonly property bool bottomChrome: !browser.wide && !!settings && !!settings.bottomToolbarInMobileMode
    readonly property bool oskForChrome: chrome.editing || chrome.findInPageMode || suggestionsList.activeFocus || chrome.contextMenuVisible || chrome.drawerOpen
    property bool _oskOwnedByChrome: false

    onOskForChromeChanged: {
        if (oskForChrome) {
            _oskOwnedByChrome = true
        } else if (osk.keyboardVisible || osk.height <= 0) {
            _oskOwnedByChrome = false
        }
    }

    Connections {
        target: osk
        function onKeyboardVisibleChanged() {
            if (osk.keyboardVisible) {
                browser._oskOwnedByChrome = browser.oskForChrome
            } else if (osk.height <= 0) {
                browser._oskOwnedByChrome = false
            }
        }
        function onHeightChanged() {
            if (osk.height <= 0 && !osk.keyboardVisible) {
                browser._oskOwnedByChrome = false
            }
        }
    }

    readonly property string windowInstanceId: (thisWindow && thisWindow.windowInstanceId) ? thisWindow.windowInstanceId : browser.toString()
    readonly property bool overlayDragActive: tabDragOverlay.active
    property var inProcessTabDropHandler: null

    function syncTabDropRegistration() {
        if (!browser.windowInstanceId) {
            return;
        }
        var winVisible = !browser.thisWindow || (browser.thisWindow.visible && !browser.thisWindow.isClosing);
        if (!winVisible || tabsModel.count <= 0) {
            BrowserUtils.unregisterTabDropWindow(browser.windowInstanceId);
            return;
        }
        var titles = [];
        for (var i = 0; i < tabsModel.count; ++i) {
            var t = tabsModel.get(i);
            titles.push(t && t.title ? t.title : (t && t.url ? t.url.toString() : ""));
        }
        var cur = tabsModel.currentTab;
        var activeTitle = (cur && cur.title)
            ? cur.title
            : ((cur && cur.url && cur.url.toString().length > 0) ? cur.url.toString() : (browser.title || ""));
        BrowserUtils.registerTabDropWindow(
            browser.windowInstanceId,
            !!browser.incognito,
            activeTitle,
            tabsModel.count,
            titles
        );
    }

    function beginOverlayTabDrag(barItem, tabItem, index, barX, barY) {
        var tab = tabsModel.get(index);
        if (!tab || !barItem) {
            return false;
        }
        syncTabDropRegistration();
        tabDragOverlay.sourceTabsBar = barItem;
        tabDragOverlay.sourceIndex = index;
        tabDragOverlay.sourceTabObj = tab;
        tabDragOverlay.dragTitle = tab.title || (tab.url ? tab.url.toString() : "") || i18n.tr("Tab");
        tabDragOverlay.targets = BrowserUtils.listTabTransferTargets(browser.windowInstanceId, !!browser.incognito);
        tabDragOverlay.dockTopY = browser.bottomChrome
            ? units.gu(2)
            : Math.max(chrome.tabsBarHeight + units.dp(8),
                       barItem.mapToItem(tabDragOverlay, 0, barItem.height).y + units.dp(10));
        var pos = barItem.mapToItem(tabDragOverlay, barX, barY);
        tabDragOverlay.pointerX = pos.x;
        tabDragOverlay.pointerY = pos.y;
        tabDragOverlay.active = true;
        tabDragOverlay.updateHoverTarget(pos.x, pos.y);
        return true;
    }

    function updateOverlayTabDrag(barItem, barX, barY, latestIdx, tabObj) {
        if (!tabDragOverlay.active || !barItem) {
            return;
        }
        tabDragOverlay.sourceTabsBar = barItem;
        if (latestIdx >= 0) {
            tabDragOverlay.sourceIndex = latestIdx;
        }
        if (tabObj) {
            tabDragOverlay.sourceTabObj = tabObj;
        }
        var pos = barItem.mapToItem(tabDragOverlay, barX, barY);
        tabDragOverlay.pointerX = pos.x;
        tabDragOverlay.pointerY = pos.y;
        tabDragOverlay.updateHoverTarget(pos.x, pos.y);
    }

    function endOverlayTabDrag(barItem, barX, barY, latestIdx, tabObj) {
        if (!tabDragOverlay.active) {
            return;
        }
        if (barItem) {
            var pos = barItem.mapToItem(tabDragOverlay, barX, barY);
            tabDragOverlay.pointerX = pos.x;
            tabDragOverlay.pointerY = pos.y;
            tabDragOverlay.updateHoverTarget(pos.x, pos.y);
        }
        var resolvedObj = tabObj || tabDragOverlay.sourceTabObj;
        var finalIdx = (resolvedObj && typeof tabsModel.indexOf === "function")
            ? tabsModel.indexOf(resolvedObj)
            : (latestIdx >= 0 ? latestIdx : tabDragOverlay.sourceIndex);

        var targetIdx = tabDragOverlay.hoveredWindowTargetIdx;
        var targets = tabDragOverlay.targets || [];
        var chosenTarget = (targetIdx >= 0 && targetIdx < targets.length) ? targets[targetIdx] : null;
        var openNewWin = tabDragOverlay.hoveredNewWindow && (tabsModel.count > 1);

        cancelOverlayTabDrag();

        if (finalIdx < 0 || finalIdx >= tabsModel.count) {
            return;
        }
        if (chosenTarget) {
            var liveTab = tabsModel.get(finalIdx);
            if (chosenTarget.sameProcess && browser.inProcessTabDropHandler) {
                var movedLive = browser.inProcessTabDropHandler({
                    "sourcePid": BrowserUtils.currentPid,
                    "sourceWindowId": browser.windowInstanceId,
                    "targetWindowId": chosenTarget.windowId,
                    "tabUniqueId": liveTab ? liveTab.uniqueId : "",
                    "tabIndex": finalIdx
                }, null, -1);
                if (movedLive) {
                    return;
                }
            }
            if (TabHostClient.enabled && liveTab && liveTab.webview && liveTab.webview.tabId > 0) {
                liveTab.webview.suppressCloseOnDestroy = true;
                if (TabHostClient.transferTab(liveTab.webview.tabId, chosenTarget.windowId, -1, true)) {
                    tabsModel.removeMovedTab(finalIdx);
                    return;
                }
                liveTab.webview.suppressCloseOnDestroy = false;
            }
            var state = exportTabTransferState(finalIdx);
            if (BrowserUtils.pushTabToTransferTarget(chosenTarget.serverName, chosenTarget.windowId, state, -1)) {
                tabsModel.removeMovedTab(finalIdx);
            }
        } else if (openNewWin) {
            detachTabToNewWindow(finalIdx);
        }
    }

    function cancelOverlayTabDrag() {
        tabDragOverlay.active = false;
        tabDragOverlay.hoveredWindowTargetIdx = -1;
        tabDragOverlay.hoveredNewWindow = false;
        tabDragOverlay.sourceTabsBar = null;
        tabDragOverlay.sourceIndex = -1;
        tabDragOverlay.sourceTabObj = null;
        tabDragOverlay.targets = [];
    }

    Component.onDestruction: BrowserUtils.unregisterTabDropWindow(browser.windowInstanceId)
    onTitleChanged: syncTabDropRegistration()
    onIncognitoChanged: {
        internal.syncClosedTabHistory();
        syncTabDropRegistration();
    }

    property var tabsModel: TabsModel {
        // These methods are required by the TabsBar component
        readonly property int selectedIndex: currentIndex

        onCountChanged: browser.syncTabDropRegistration()
        onCurrentIndexChanged: browser.syncTabDropRegistration()

        function addTab() {
            internal.openUrlInNewTab("", true, true, count)
        }

        function addExistingTab(tab, insertIndex) {
            var idx = (insertIndex !== undefined && insertIndex >= 0 && insertIndex <= count) ? insert(tab, insertIndex) : add(tab);

            browser.bindExistingTab(tab, idx);
        }

        function moveTab(from, to) {
            if (from === to
                || from < 0 || from >= count
                || to < 0 || to >= count) {
                return;
            }

            move(from, to);
        }

        function removeTab(index) {
            internal.closeTab(index, false, true);
        }

        function removeTabWithoutDestroying(index) {
            internal.closeTab(index, true, false);
        }

        function removeMovedTab(index) {
            internal.closeTab(index, true, true);
        }

        function selectTab(index) {
            internal.switchToTab(index, true);
        }

        function selectTabImmediate(index) {
            internal.switchToTab(index, false);
        }
    }

    property Common.BrowserWindow thisWindow

    Connections {
        target: browser.thisWindow
        function onActiveChanged() {
            if (browser.thisWindow && browser.thisWindow.active) {
                BookmarksModel.syncNow();
                HistoryModel.syncNow();
                DownloadsModel.syncNow();
                internal.syncClosedTabHistory();
                browser.syncTabDropRegistration();
            }
        }
        function onVisibleChanged() {
            browser.syncTabDropRegistration();
        }
    }
    Connections {
        target: BrowserUtils
        function onClosedTabsChanged() { internal.syncClosedTabHistory() }
        function onPdfPreviewReady(requestId, ok, pageImageUrls, totalPages, previewDir, error) {
            internal.handlePdfPreviewReady(requestId, ok, pageImageUrls, totalPages, previewDir, error)
        }
    }
    property Component windowFactory

    function serializeTabState(tab) {
        var state = {};
        state.uniqueId = tab.uniqueId;
        state.url = tab.url.toString();
        state.title = tab.title;

        if (UrlUtils.schemeIs(tab.icon, "image") && UrlUtils.hostIs(tab.icon, "favicon")) {
            state.icon = tab.icon.toString().substring(("image://favicon/").length)
        } else {
            state.icon = tab.icon.toString()
        }

        state.preview = Qt.resolvedUrl(PreviewManager.previewPathFromUrl(tab.url)).toString();
        return state;
    }

    function restoreTabState(state) {
        var properties = {'initialUrl': UrlUtils.urlFromString(state.url),
                          'initialTitle': state.title, 'uniqueId': state.uniqueId,
                          'initialIcon': state.icon, 'preview': state.preview}
        return createTab(properties)
    }

    function createTab(properties) {
        return internal.createTabHelper(properties)
    }

    function bindExistingTab(tab, targetIdx) {
        Reparenter.reparent(tab, tabContainer);
        tab.isClosing = false;
        tab.__transferOutPending = false;

        var properties = internal.buildContextProperties();

        for (var prop in properties) {
            tab[prop] = properties[prop];
        }

        // Ensure that we have switched to the tab
        // otherwise chrome position can break
        var switchIdx = (targetIdx !== undefined && targetIdx >= 0) ? targetIdx : (tabsModel.count - 1);
        internal.switchToTab(switchIdx, false);
        tab.suppressHideOnMove = false;
        tab.visible = (tabsModel.currentTab === tab);
        if (tab.visible) {
            tab.z = 1;
            tab.opacity = 1;
        }
    }

    function exportTabTransferState(index) {
        var tab = tabsModel.get(index);
        if (!tab) {
            return {};
        }
        var state = {};
        state.uniqueId = tab.uniqueId;
        state.incognito = !!browser.incognito;
        var srcWin = browser.thisWindow;
        var srcVis = srcWin ? srcWin.visibility : Window.Windowed;
        state.windowVisibility = srcVis;
        if (srcWin && (srcVis === Window.FullScreen || srcVis === Window.Maximized)
                && srcWin.preferredNormalWidth > 0 && srcWin.preferredNormalHeight > 0) {
            state.windowWidth = srcWin.preferredNormalWidth;
            state.windowHeight = srcWin.preferredNormalHeight;
        } else {
            state.windowWidth = srcWin ? srcWin.width : browser.width;
            state.windowHeight = srcWin ? srcWin.height : browser.height;
        }

        var rawIcon = "";
        if (tab.webview) {
            var wvState = BrowserUtils.captureWebViewState(tab.webview);
            var histState = (typeof tab.webview.morphExportHistoryState === "function")
                ? tab.webview.morphExportHistoryState()
                : { "back": (wvState.backItems || []), "forward": (wvState.forwardItems || []) };
            state.url = (wvState.url && wvState.url.length > 0) ? wvState.url : tab.url.toString();
            state.title = (wvState.title && wvState.title.length > 0) ? wvState.title : tab.title;
            rawIcon = wvState.icon || tab.icon.toString();
            state.zoomFactor = (wvState.zoomFactor > 0) ? wvState.zoomFactor : (tab.initialZoomFactor || 0);
            state.scrollX = wvState.scrollX || 0;
            state.scrollY = wvState.scrollY || 0;
            state.hasScrollPosition = (state.scrollX > 0 || state.scrollY > 0);
            state.restoredBack = histState.back || [];
            state.restoredForward = histState.forward || [];
            state.sessionStorage = tab.webview.__tabSessionStorageByOrigin || tab.initialSessionStorage || ({});
        } else {
            state.url = tab.url.toString();
            state.title = tab.title;
            rawIcon = tab.icon.toString();
            state.zoomFactor = tab.initialZoomFactor || 0;
            state.scrollX = tab.initialScrollX || 0;
            state.scrollY = tab.initialScrollY || 0;
            state.hasScrollPosition = !!tab.hasInitialScrollPosition;
            state.restoredBack = tab.restoredBackHistory || [];
            state.restoredForward = tab.restoredForwardHistory || [];
            state.sessionStorage = tab.initialSessionStorage || ({});
        }

        if (UrlUtils.schemeIs(rawIcon, "image") && UrlUtils.hostIs(rawIcon, "favicon")) {
            state.icon = rawIcon.substring(("image://favicon/").length);
        } else {
            state.icon = rawIcon;
        }
        state.preview = state.url ? Qt.resolvedUrl(PreviewManager.previewPathFromUrl(state.url)).toString() : "";
        state.valid = true;
        return state;
    }

    function restoreTransferredTab(state, insertIndex, presentWindow) {
        if (!state) {
            return null;
        }
        BrowserUtils.pullSharedState(!!state.incognito);
        var properties = {
            "initialUrl": UrlUtils.urlFromString(state.url || ""),
            "initialTitle": state.title || "",
            "uniqueId": state.uniqueId || ("tab-" + Date.now() + "-" + Math.random()),
            "initialIcon": state.icon || "",
            "preview": state.preview || "",
            "restoredBackHistory": state.restoredBack || [],
            "restoredForwardHistory": state.restoredForward || [],
            "initialSessionStorage": state.sessionStorage || ({}),
            "initialZoomFactor": state.zoomFactor || 0,
            "initialScrollX": state.scrollX || 0,
            "initialScrollY": state.scrollY || 0,
            "hasInitialScrollPosition": !!state.hasScrollPosition
        };
        if (TabHostClient.enabled && state.attachTabId && state.attachTabId > 0) {
            properties["attachTabId"] = state.attachTabId;
            properties["windowIdHint"] = browser.windowInstanceId;
        }
        var tab = createTab(properties);
        if (!tab) {
            return null;
        }
        var targetIdx = (insertIndex !== undefined && insertIndex >= 0 && insertIndex <= tabsModel.count)
            ? insertIndex
            : tabsModel.count;
        internal.addTab(tab, true, targetIdx);
        internal.switchToTab(targetIdx, false);
        tab.load();
        if (presentWindow !== false && browser.thisWindow) {
            if (typeof browser.thisWindow.presentPreservingState === "function") {
                browser.thisWindow.presentPreservingState();
            } else {
                if (!browser.thisWindow.visible || browser.thisWindow.visibility === Window.Hidden) {
                    browser.thisWindow.show();
                }
                browser.thisWindow.raise();
                browser.thisWindow.requestActivate();
            }
        }
        return tab;
    }

    function detachTabToNewWindow(index) {
        var tab = tabsModel.get(index);
        if (!tab) {
            return false;
        }

        // Launch an independent browser process per window slot so each window
        // preserves its own Lomiri Dock entry and process isolation.
        var state = exportTabTransferState(index);
        if (TabHostClient.enabled && tab.webview && tab.webview.tabId > 0) {
            tab.webview.suppressCloseOnDestroy = true;
            if (BrowserUtils.openNewWindowWithTabAttach(tab.webview.tabId, state, !!browser.incognito)) {
                tabsModel.removeMovedTab(index);
                return true;
            }
            tab.webview.suppressCloseOnDestroy = false;
        }
        BrowserUtils.flushSharedCookies();

        if (BrowserUtils.openNewWindowWithTabState(state, !!browser.incognito)) {
            tabsModel.removeMovedTab(index);
            return true;
        }

        var wWidth = browser.thisWindow ? browser.thisWindow.width : browser.width;
        var wHeight = browser.thisWindow ? browser.thisWindow.height : browser.height;
        if (browser.windowFactory) {
            var props = {
                "incognito": !!browser.incognito,
                "width": wWidth > 0 ? wWidth : units.gu(100),
                "height": wHeight > 0 ? wHeight : units.gu(75)
            };
            var win = browser.windowFactory.createObject(null, props);
            var dstTabsModel = win ? (win.model ? win.model : (win.browser ? win.browser.tabsModel : win.tabsModel)) : null;
            if (win && dstTabsModel) {
                tab.suppressHideOnMove = true;
                tabsModel.removeTabWithoutDestroying(index);
                dstTabsModel.addExistingTab(tab);
                tab.suppressHideOnMove = false;
                tab.visible = true;
                tab.z = 1;
                tab.opacity = 1;
                if (typeof win.showWithVisibility === "function") {
                    win.showWithVisibility(state.windowVisibility);
                } else {
                    win.show();
                    win.raise();
                    win.requestActivate();
                }
                syncTabDropRegistration();
                if (win.browser && typeof win.browser.syncTabDropRegistration === "function") {
                    win.browser.syncTabDropRegistration();
                }
                return true;
            }
        }
        return false;
    }

    function acceptTabDrop(payload, dropEvent, insertIndex) {
        if (!payload || !!payload.incognito !== !!browser.incognito) {
            return false;
        }
        if (payload.sourcePid === BrowserUtils.currentPid) {
            if (payload.sourceWindowId === browser.windowInstanceId) {
                return false;
            }
            if (browser.inProcessTabDropHandler) {
                return browser.inProcessTabDropHandler(payload, browser, insertIndex);
            }
            if (dropEvent && dropEvent.source && dropEvent.source.thisTab) {
                tabsModel.addExistingTab(dropEvent.source.thisTab, insertIndex);
                return true;
            }
            return false;
        }

        var res = BrowserUtils.requestCrossProcessTabTransfer(
            payload.sourceIpcServer,
            payload.sourceWindowId || "",
            payload.tabUniqueId || "",
            (payload.tabIndex !== undefined) ? payload.tabIndex : -1
        );
        if (!res || !res.ok || !res.state) {
            return false;
        }
        var restored = restoreTransferredTab(res.state, insertIndex);
        if (!restored) {
            return false;
        }
        BrowserUtils.confirmCrossProcessTabTransfer(
            payload.sourceIpcServer,
            payload.sourceWindowId || "",
            payload.tabUniqueId || "",
            (payload.tabIndex !== undefined) ? payload.tabIndex : -1
        );
        return true;
    }

    signal newWindowRequested(bool incognito)
    signal newWindowFromTab(var tab, var callback)
    signal openLinkInNewWindowRequested(url url, bool incognito)
    signal openLinkInNewTabRequested(url url, bool background)
    signal newViewInNewWindowRequested(var request, bool incognito)
    signal newViewInNewTabRequested(var request, bool background)
    signal shareLinkRequested(url linkUrl, string title)
    signal shareTextRequested(string text)

    function handleCustomSchemeUrl(targetUrl, sourceUrl, isTypedNavigation) {
        return internal.handleCustomSchemeUrl(targetUrl, sourceUrl, isTypedNavigation);
    }

    onOpenLinkInNewTabRequested: function(url, background) {
        if (internal.handleCustomSchemeUrl(url, currentWebview ? currentWebview.url : "", false)) {
            return;
        }
        internal.openUrlInNewTab(url, !background, true, tabsModel.selectedIndex + 1)
    }

    onNewViewInNewTabRequested: function(request, background) {
        if (internal.handleCustomSchemeUrl(request.requestedUrl, currentWebview ? currentWebview.url : "", false)) {
            return;
        }
        internal.openUrlInNewTab(request.requestedUrl, !background, true, tabsModel.selectedIndex + 1, request)
    }

    onShareLinkRequested: {

        internal.shareLink(linkUrl, title);
    }

    onShareTextRequested: {

        internal.shareText(text)
    }

    function searchText(text) {
        if (!text) return;
        var terms = text.trim().split(/\s+/).map(function(t) { return encodeURIComponent(t); });
        var tpl = (currentSearchEngine && currentSearchEngine.urlTemplate) ? currentSearchEngine.urlTemplate : "https://www.google.com/search?q={searchTerms}";
        var searchUrl = tpl.replace(/\{searchTerms\}/g, terms.join("+"));
        internal.openUrlInNewTab(searchUrl, true, true, tabsModel.selectedIndex + 1);
    }

    Connections {
        target: currentWebview

        // this opens the file as download
        function onPdfPrintingFinished(filePath, success) {
            if (internal.handlePdfPrintingFinished(filePath, success)) {
                return;
            }
            if (success && filePath && filePath.indexOf("%1/pdf_tmp".arg(cacheLocation)) === 0)
            {
             internal.openUrlInNewTab("file://%1".arg(filePath.replace(/\W/g, encodeURIComponent)), false)
            }
            else if (!success)
            {
              console.debug(incognito ? "creating pdf failed" : "creating pdf %1 failed".arg(filePath))
            }
        }

        function onPrintRequested() {
            internal.openPrintDialog(currentWebview);
        }

        function onNavigationRequested(request) {

            var url = request.url;
            var isMainFrame = request.isMainFrame;

            // for file urls we set currentDomain to "scheme:file", because there is no host
            var currentDomain = UrlUtils.schemeIs(currentWebview.url, "file") ? "scheme:file" : UrlUtils.extractHost(currentWebview.url);

            // handle custom schemes
            if (UrlUtils.hasCustomScheme(url))
            {
                request.reject();
                var sourceUrl = (request.sourceUrl && request.sourceUrl.toString())
                    ? request.sourceUrl
                    : (currentWebview ? currentWebview.url : "");
                internal.handleCustomSchemeUrl(url, sourceUrl,
                                               request.navigationType === WebEngineNavigationRequest.TypedNavigation);
                return;
            }

            // handle domain permissions
            var requestDomain = UrlUtils.schemeIs(url, "file") ? "scheme:file" : UrlUtils.extractHost(url);
            var requestDomainWithoutSubdomain = DomainPermissionsModel.getDomainWithoutSubdomain(requestDomain);
            var currentDomainWithoutSubdomain = DomainPermissionsModel.getDomainWithoutSubdomain(UrlUtils.extractHost(currentWebview.url));
            var domainPermission = DomainPermissionsModel.getPermission(requestDomainWithoutSubdomain);

            if (domainPermission !== DomainPermissionsModel.NotSet)
            {
                if (isMainFrame) {
                  DomainPermissionsModel.setRequestedByDomain(requestDomainWithoutSubdomain, "", browser.incognito);
                }
                else if (requestDomainWithoutSubdomain !== currentDomainWithoutSubdomain) {
                  DomainPermissionsModel.setRequestedByDomain(requestDomainWithoutSubdomain, currentDomainWithoutSubdomain, browser.incognito);
                }
            }

            if (domainPermission === DomainPermissionsModel.Blocked)
            {
                if (isMainFrame)
                {
                    var alertDialog = PopupUtils.open(Qt.resolvedUrl("../AlertDialog.qml"), browser.currentWebview);
                    alertDialog.title = i18n.tr("Blocked domain");
                    alertDialog.message = i18n.tr("Blocked navigation request to domain %1.").arg(requestDomainWithoutSubdomain);
                }
                request.reject();
                return;
            }

            if ((domainPermission === DomainPermissionsModel.NotSet) && DomainPermissionsModel.whiteListMode)
            {
                var allowOrBlockDialog = PopupUtils.open(Qt.resolvedUrl("../AllowOrBlockDomainDialog.qml"), currentWebview);
                allowOrBlockDialog.domain = requestDomainWithoutSubdomain;
                if (isMainFrame)
                {
                    allowOrBlockDialog.parentDomain = "";
                    allowOrBlockDialog.allow.connect(function() {
                        DomainPermissionsModel.setRequestedByDomain(requestDomainWithoutSubdomain, "", browser.incognito);
                        DomainPermissionsModel.setPermission(requestDomainWithoutSubdomain, DomainPermissionsModel.Whitelisted, browser.incognito);
                        currentWebview.url = url;
                    });
                }
                else
                {
                    allowOrBlockDialog.parentDomain = currentDomainWithoutSubdomain;
                    allowOrBlockDialog.allow.connect(function() {
                        DomainPermissionsModel.setRequestedByDomain(requestDomainWithoutSubdomain, currentDomainWithoutSubdomain, browser.incognito);
                        DomainPermissionsModel.setPermission(requestDomainWithoutSubdomain, DomainPermissionsModel.Whitelisted, browser.incognito);
                        var alertDialog = PopupUtils.open(Qt.resolvedUrl("../AlertDialog.qml"), browser.currentWebview);
                        alertDialog.title = i18n.tr("Whitelisted domain");
                        alertDialog.message = i18n.tr("domain %1 is now whitelisted, it will be active on the next page reload.").arg(requestDomainWithoutSubdomain);
                    });
                }
                allowOrBlockDialog.block.connect(function() {
                    DomainPermissionsModel.setRequestedByDomain(requestDomainWithoutSubdomain, isMainFrame ? "" : currentDomainWithoutSubdomain, browser.incognito);
                    DomainPermissionsModel.setPermission(requestDomainWithoutSubdomain, DomainPermissionsModel.Blocked, browser.incognito);
                  });
                request.reject();
                return;
            }

            // handle user agents
            if (isMainFrame)
            {
                currentWebview.hideContextMenu();

                // Newer version of QWE crashes when trying to change user agent from this handler.
                // So defer this handling after we leave this handler as a workaround.
                // https://qt-project.atlassian.net/browse/QTBUG-148069
                // https://gitlab.com/ubports/development/core/morph-browser/-/work_items/633

                var newUserAgentId = (UserAgentsModel.count > 0) ? DomainSettingsModel.getUserAgentId(requestDomain) : 0;
                Qt.callLater(delayedUserAgentHandling, newUserAgentId, url);

                if (newUserAgentId !== currentWebview.context.userAgentId)
                {
                    // for some reason when letting through the request, another navigation request will take us back to the
                    // to the previous page. Therefore we block it first and navigate to the new url with the correct user agent.
                    request.reject();
                }
            }
        }
    }

    function delayedUserAgentHandling(newUserAgentId, url) {
        if (!currentWebview || !currentWebview.context) {
            return;
        }
        // change of the custom user agent
        if (newUserAgentId !== currentWebview.context.userAgentId)
        {
            currentWebview.context.userAgentId = newUserAgentId;
            currentWebview.context.customUserAgent = (newUserAgentId > 0) ? UserAgentsModel.getUserAgentString(newUserAgentId) : "";

            currentWebview.url = url;
        }
        else
        {
            let oldUa = currentWebview.context.httpUserAgent;

            currentWebview.context.__ua.setDesktopMode(browser.settings?.setDesktopMode ?? false);
            if (currentWebview.context.customUserAgent === "") {
                currentWebview.context.httpUserAgent = currentWebview.context.__ua.defaultUA;
            }
            console.log("user agent: " + currentWebview.context.httpUserAgent);

            if (oldUa !== currentWebview.context.httpUserAgent)
            {
                currentWebview.url = url;
            }
        }
    }

    currentWebcontext: SharedWebContext.sharedContext

    InputDeviceModel {
        id: miceModel
        filter: InputInfo.Mouse
        onRowsInserted: internal.inputDevicesRevision++
        onRowsRemoved: internal.inputDevicesRevision++
        onModelReset: internal.inputDevicesRevision++
        onAdded: internal.inputDevicesRevision++
        onRemoved: internal.inputDevicesRevision++
    }

    InputDeviceModel {
        id: touchPadModel
        filter: InputInfo.TouchPad
        onRowsInserted: internal.inputDevicesRevision++
        onRowsRemoved: internal.inputDevicesRevision++
        onModelReset: internal.inputDevicesRevision++
        onAdded: internal.inputDevicesRevision++
        onRemoved: internal.inputDevicesRevision++
    }

    InputDeviceModel {
        id: touchScreenModel
        filter: InputInfo.TouchScreen
        onRowsInserted: internal.inputDevicesRevision++
        onRowsRemoved: internal.inputDevicesRevision++
        onModelReset: internal.inputDevicesRevision++
        onAdded: internal.inputDevicesRevision++
        onRemoved: internal.inputDevicesRevision++
    }

    Common.FilteredKeyboardModel {
        id: keyboardModel
    }

    actions: [
        Actions.GoTo {
            onTriggered: internal.navigateCurrentTab(value)
        },
        Actions.Back {
            enabled: currentWebview ? !!(currentWebview.morphCanGoBack !== undefined ? currentWebview.morphCanGoBack : currentWebview.canGoBack) : false
            onTriggered: {
                if (currentWebview.loading) {
                    currentWebview.stop()
                }
                if (typeof currentWebview.morphGoBack === "function") {
                    currentWebview.morphGoBack()
                } else {
                    currentWebview.goBack()
                }
            }
        },
        Actions.Forward {
            enabled: currentWebview ? !!(currentWebview.morphCanGoForward !== undefined ? currentWebview.morphCanGoForward : currentWebview.canGoForward) : false
            onTriggered: {
                if (currentWebview.loading) {
                    currentWebview.stop()
                }
                if (typeof currentWebview.morphGoForward === "function") {
                    currentWebview.morphGoForward()
                } else {
                    currentWebview.goForward()
                }
            }
        },
        Actions.Reload {
            enabled: currentWebview
            onTriggered: currentWebview.reload()
        },
        Actions.Bookmark {
            enabled: currentWebview
            // QtWebEngine icons are provided as e.g. image://favicon/https://duckduckgo.com/favicon.ico
            onTriggered: internal.addBookmark(currentWebview.url, currentWebview.title, (UrlUtils.schemeIs(currentWebview.icon, "image") && UrlUtils.hostIs(currentWebview.icon, "favicon")) ? currentWebview.icon.toString().substring(("image://favicon/").length) : currentWebview.icon)
        },
        Actions.NewTab {
            onTriggered: internal.openUrlInNewTab("", true)
        },
        Actions.ClearHistory {
            onTriggered: {
                HistoryModel.clearAll()
                BrowserUtils.clearClosedTabs()
            }
        },
        Actions.FindInPage {
            enabled: !chrome.findInPageMode && !newTabViewLoader.active
            onTriggered: {
                chrome.findInPageMode = true
                chrome.focus = true
            }
        }
    ]

    FocusScope {
        id: contentsContainer
        objectName: "contentsContainer"
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            top: browser.bottomChrome ? bottomEdgeBar.bottom : chrome.bottom
        }
        visible: !settingsViewLoader.active && !historyViewLoader.active && !bookmarksViewLoader.active && !downloadsViewLoader.active && !certificateDetailsViewLoader.active
        onVisibleChanged: {
            if (!visible) {
                chrome.hideSecurityCertificateDetails()
            }
        }

        FocusScope {
            id: tabContainer
            objectName: "tabContainer"
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
            }

            height: browser.bottomChrome
                    ? Math.max(0, Math.min(browser.height - osk.height, chrome.y) - contentsContainer.y)
                    : Math.max(0, parent.height - osk.height - bottomEdgeBar.height)
            // disable when newTabView is shown otherwise webview can capture drag events
            // do not use visible otherwise when a new tab is opened the locationBarController.offset
            // doesn't get updated, causing the Chrome to disappear
            enabled: !newTabViewLoader.active

            focus: !errorSheetLoader.focus &&
                   !invalidCertificateErrorSheetLoader.focus &&
                   !newTabViewLoader.focus &&
                   !sadTabLoader.focus

            Keys.onPressed: {
                if (tabContainer.visible && (event.key === Qt.Key_Backspace)) {
                    // Not handled as a window-level shortcut as it would take
                    // precedence over backspace events in HTML text fields
                    // (https://launchpad.net/bugs/1569938).
                    if (event.modifiers === Qt.NoModifier) {
                        internal.historyGoBack()
                        event.accepted = true
                    } else if (event.modifiers === Qt.ShiftModifier) {
                        internal.historyGoForward()
                        event.accepted = true
                    }
                }
            }
        }

        Loader {
            id: errorSheetLoader
            anchors {
                fill: tabContainer
            }
            Component.onCompleted: setSource("../ErrorSheet.qml", {
                                                 "visible": Qt.binding(function(){ return currentWebview ? (! currentWebview.loading && currentWebview.lastLoadFailed) : false;}),
                                                 "url": Qt.binding(function(){ return currentWebview ? currentWebview.url : "";}),
                                                 "errorString" : Qt.binding(function() {return currentWebview ? currentWebview.lastLoadRequestErrorString : "";}),
                                                 "errorDomain" : Qt.binding(function() {return currentWebview ? currentWebview.lastLoadRequestErrorDomain : -1;}),
                                                 "canGoBack" : Qt.binding(function() {return currentWebview && !!(currentWebview.morphCanGoBack !== undefined ? currentWebview.morphCanGoBack : currentWebview.canGoBack);})
                                             })
            Connections {
                target: errorSheetLoader.item
                function onBackToSafetyClicked() {
                    if (typeof currentWebview.morphGoBack === "function") {
                        currentWebview.morphGoBack()
                    } else {
                        currentWebview.goBack()
                    }
                }
                function onRefreshClicked() { currentWebview.reload() }
            }

            focus: item && item.visible
            asynchronous: true
        }

        Loader {
            id: invalidCertificateErrorSheetLoader
            anchors {
                fill: tabContainer
                topMargin: (!browser.bottomChrome && chrome.state == "shown") ? chrome.height : 0
            }
            Component.onCompleted: setSource("../InvalidCertificateErrorSheet.qml", {
                                                 "visible": Qt.binding(function(){ return currentWebview && currentWebview.certificateError != null }),
                                                 "certificateError": Qt.binding(function(){ return currentWebview ? currentWebview.certificateError : null })
                                             })
            Connections {
                target: invalidCertificateErrorSheetLoader.item
                function onAllowed() {
                    // Automatically allow future requests involving this
                    // certificate for the duration of the session.
                    internal.allowCertificateError(currentWebview.certificateError)
                    currentWebview.resetCertificateError()
                }
                function onDenied () {
                    currentWebview.resetCertificateError()
                }
            }
            focus: item && item.visible
            asynchronous: true
        }

        Loader {
            id: newTabViewLoader

            anchors {
                fill: tabContainer
            }
            clip: true  // prevents component from overlapping bottom edge etc

            // Avoid loading the new tab view if the webview has or will have content
            Connections {
                target: tabsModel.currentTab
                function onEmptyChanged() { newTabViewLoader.setActive(tabsModel.currentTab && tabsModel.currentTab.empty) }
            }
            Connections {
                target: tabsModel
                function onCurrentTabChanged() { newTabViewLoader.setActive(tabsModel.currentTab && tabsModel.currentTab.empty) }
            }
            active: false
            visible: active
            focus: active
            asynchronous: true

            Connections {
                target: browser
                function onWideChanged() {
                    if (newTabViewLoader.active) {
                        newTabViewLoader.selectTabView()
                    } else {
                        newTabViewLoader.setSource("", {})
                    }
                }
            }
            Component.onCompleted: newTabViewLoader.setActive(tabsModel.currentTab && tabsModel.currentTab.empty)

            // XXX: this is a workaround for bug #1659435 caused by QTBUG-54657.
            // New tab view was sometimes overlaid on top of other tabs because
            // it was not unloaded even though active was set to false.
            // Ref.: https://launchpad.net/bugs/1659435
            //       https://bugreports.qt.io/browse/QTBUG-54657
            function setActive(active) {
                var want = !!active;
                if (want) {
                    if (newTabViewLoader.source == "") {
                        selectTabView();
                    }
                } else {
                    newTabViewLoader.setSource("", {});
                }
                newTabViewLoader.active = want;
            }

            function selectTabView() {
                var source = browser.incognito ? "NewPrivateTabView.qml" :
                                                 (browser.wide ? "NewTabViewWide.qml" :
                                                                 "NewTabView.qml");
                var properties = browser.incognito ? {} : {"settingsObject": settings,
                                                           "focus": true};

                newTabViewLoader.setSource(source, properties);
            }

            Connections {
                target: newTabViewLoader.item && !browser.incognito ? newTabViewLoader.item : null
                function onBookmarkClicked(url) {
                    chrome.requestedUrl = url
                    Qt.callLater(internal.navigateCurrentTab, url)
                }
                function onBookmarkRemoved(url) { BookmarksModel.remove(url) }
                function onHistoryEntryClicked(url) {
                    chrome.requestedUrl = url
                    Qt.callLater(internal.navigateCurrentTab, url)
                }
                function onShortcutClicked(url) {
                    chrome.requestedUrl = url
                    Qt.callLater(internal.navigateCurrentTab, url)
                }
                function onShortcutOpenInNewTabRequested(url) {
                    internal.openUrlInNewTab(url, true, true)
                }
                function onCreateSystemShortcutRequested(title, url, icon) {
                    internal.openCreateShortcutDialog(url, title, icon, false)
                }
            }
            Keys.onUpPressed: chrome.focus = true
        }

        Item {
            id: noTabsView
            objectName: "noTabsView"
            anchors.fill: tabContainer
            clip: true
            visible: !!tabsModel && tabsModel.count === 0

            Rectangle {
                anchors.fill: parent
                color: browser.incognito ? theme.palette.normal.base : theme.palette.normal.background
            }

            Column {
                anchors.centerIn: parent
                width: Math.min(parent.width - units.gu(6), units.gu(44))
                spacing: units.dp(14)

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: units.dp(64)
                    height: units.dp(64)
                    radius: units.dp(32)
                    color: browser.incognito
                           ? Qt.rgba(1, 1, 1, 0.08)
                           : (theme.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.06))

                    Icon {
                        anchors.centerIn: parent
                        width: units.dp(28)
                        height: width
                        name: browser.incognito ? "private-browsing" : "browser-tabs"
                        color: browser.incognito
                               ? theme.palette.normal.baseText
                               : theme.palette.normal.backgroundSecondaryText
                    }
                }

                Label {
                    objectName: "noTabsTitleLabel"
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    textSize: Label.Large
                    font.weight: Font.Medium
                    color: browser.incognito
                           ? theme.palette.normal.baseText
                           : theme.palette.normal.backgroundText
                    text: i18n.tr("No open tabs")
                }

                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    textSize: Label.Small
                    color: browser.incognito
                           ? Qt.rgba(1, 1, 1, 0.68)
                           : theme.palette.normal.backgroundSecondaryText
                    text: browser.incognito
                          ? i18n.tr("Open a new private tab to start browsing")
                          : i18n.tr("Open a new tab to start browsing")
                }

                Item {
                    width: 1
                    height: units.dp(4)
                }

                Button {
                    objectName: "noTabsNewTabButton"
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width, units.gu(28))
                    color: theme.palette.normal.focus
                    text: i18n.tr("New tab")
                    onClicked: internal.openUrlInNewTab("", true)
                }

                Button {
                    objectName: "noTabsHomepageButton"
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width, units.gu(28))
                    visible: !browser.incognito && internal.homepageUrl().toString().length > 0
                    text: i18n.tr("Homepage")
                    onClicked: internal.openUrlInNewTab(internal.homepageUrl(), true)
                }

                Button {
                    objectName: "noTabsReopenTabButton"
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width, units.gu(28))
                    visible: !browser.incognito && internal.closedTabHistory.length > 0
                    text: i18n.tr("Reopen closed tab")
                    onClicked: internal.undoCloseTab()
                }
            }
        }

        Loader {
            id: sadTabLoader
            anchors {
                fill: tabContainer
                topMargin: (!browser.bottomChrome && chrome.state == "shown") ? chrome.height : 0
            }

            active: webProcessMonitor.crashed || (webProcessMonitor.killed && !currentWebview.loading)
            focus: active

            Component.onCompleted: setSource("SadTab.qml", {
                                                 "webview": Qt.binding(function () {return browser.currentWebview})
                                             })
            Connections {
                target: sadTabLoader.item
                function onCloseTabRequested() { internal.closeCurrentTab() }
            }

            Common.WebProcessMonitor {
                id: webProcessMonitor
                webview: currentWebview
            }

            asynchronous: true
        }

        HoveredUrlLabel {
            anchors {
                left: tabContainer.left
                leftMargin: units.dp(-1)
                bottom: tabContainer.bottom
                bottomMargin: units.dp(-1)
            }
            height: units.gu(3)
            collapsedWidth: Math.min(units.gu(40), tabContainer.width)
            webview: browser.currentWebview
        }

        Rectangle {
            id: shortcutToast
            objectName: "shortcutToast"
            z: 500
            visible: opacity > 0.01
            opacity: 0.0
            radius: units.dp(8)
            color: theme.dark ? "#2E3440" : "#1E293B"
            border.width: 1
            border.color: theme.dark ? "#4C566A" : "#334155"
            height: toastLabel.implicitHeight + units.dp(18)
            width: Math.min(tabContainer.width - units.gu(4), toastLabel.implicitWidth + units.gu(4))
            anchors {
                horizontalCenter: tabContainer.horizontalCenter
                bottom: tabContainer.bottom
                bottomMargin: (browser.bottomChrome && chrome.state == "shown")
                              ? (chrome.height + units.gu(2))
                              : units.gu(2.5)
            }

            property string message: ""

            function showMessage(text) {
                message = text || "";
                if (message.length === 0) {
                    return;
                }
                opacity = 0.96;
                toastTimer.restart();
            }

            Behavior on opacity {
                NumberAnimation { duration: 180 }
            }

            Timer {
                id: toastTimer
                interval: 3200
                repeat: false
                onTriggered: shortcutToast.opacity = 0.0
            }

            Label {
                id: toastLabel
                anchors.centerIn: parent
                width: Math.min(implicitWidth, shortcutToast.width - units.gu(3))
                text: shortcutToast.message
                textSize: Label.Small
                color: "#FFFFFF"
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
            }
        }

        AutofillSaveBanner {
            id: autofillSaveBanner
            y: units.dp(10)
            x: browser.wide
               ? Math.max(units.dp(12), parent.width - width - units.dp(14))
               : Math.round((parent.width - width) / 2)
            onSaved: function(origin, username) {
                shortcutToast.showMessage(i18n.tr("Password saved"));
            }
        }
    }

    FocusScope {
        id: recentView
        objectName: "recentView"

        anchors.fill: parent
        z: 10
        visible: bottomEdgeHandle.dragging || tabslist.animating || (state == "shown")
        onVisibleChanged: {
            if (visible) {
                Qt.inputMethod.hide()
                if (currentWebview) {
                    currentWebview.hideContextMenu();
                }
                chrome.state = "hidden";
            }
            else {
                chrome.state = "shown";
            }
        }

        states: State {
            name: "shown"
        }

        function open() {
            state = "shown"
            recentToolbar.state = "shown"
            forceActiveFocus()
        }

        function closeAndSwitchToTab(index) {
            recentView.reset()
            if (tabsModel.count > 0 && index >= 0 && index < tabsModel.count) {
                internal.switchToTab(index, false)
            }
        }

        Keys.onEscapePressed: closeAndSwitchToTab(0)

        TabsList {
            id: tabslist
            anchors.fill: parent
            model: tabsModel
            incognito: browser.incognito
            readonly property real delegateMinHeight: units.gu(20)
            delegateHeight: {
                if (recentView.state == "shown") {
                    return Math.max(height / 3, delegateMinHeight)
                } else if (bottomEdgeHandle.stage == 0) {
                    return height
                } else if (bottomEdgeHandle.stage == 1) {
                    return (1 - 1.8 * bottomEdgeHandle.dragFraction) * height
                } else if (bottomEdgeHandle.stage >= 2) {
                    return Math.max(height / 3, delegateMinHeight)
                } else {
                    return delegateMinHeight
                }
            }
            chromeHeight: chrome.height
            onScheduleTabSwitch: {
                chrome.hidden = false
                internal.nextTabIndex = index
            }
            onTabSelected: recentView.closeAndSwitchToTab(index)
            onTabClosed: internal.closeTab(index)
        }

        Local.Toolbar {
            id: recentToolbar
            objectName: "recentToolbar"

            anchors {
                left: parent.left
                right: parent.right
            }
            height: units.gu(7)
            state: "hidden"

            color: browser.incognito ? theme.palette.normal.base : theme.palette.normal.foreground

            Button {
                objectName: "doneButton"
                anchors {
                    left: parent.left
                    leftMargin: units.gu(2)
                    verticalCenter: parent.verticalCenter
                }

                text: i18n.tr("Done")

                onClicked: recentView.closeAndSwitchToTab(0)
            }
            
            Row {
                id: rightActionsRow

                spacing: units.gu(2)
                height: parent.height - units.gu(2)

                anchors {
                    right: parent.right
                    rightMargin: units.gu(2)
                    verticalCenter: parent.verticalCenter
                }

                ToolbarAction {
                    objectName: "reopenTabButton"
                    visible: !incognito && internal.closedTabHistory.length > 0
                    anchors {
                        top: parent.top
                        bottom: parent.bottom
                    }

                    text: i18n.tr("Reopen Tab")

                    iconName: "undo"
                    color: theme.palette.normal.foregroundText

                    onClicked: {
                        recentView.reset()
                        internal.undoCloseTab()
                    }
                }

                ToolbarAction {
                    objectName: "newTabButton"
                    anchors {
                        top: parent.top
                        bottom: parent.bottom
                    }

                    text: i18n.tr("New Tab")

                    iconName: browser.incognito ? "private-tab-new" : "add"
                    color: theme.palette.normal.foregroundText

                    onClicked: {
                        recentView.reset()
                        internal.openUrlInNewTab("", true)
                    }
                }
            }
        }

        function reset() {
            state = ""
            recentToolbar.state = "hidden"
            tabslist.reset()
            internal.resetFocus()
        }
    }

    SearchEngine {
        id: currentSearchEngine
        searchPaths: searchEnginesSearchPaths
        filename: settings.searchEngine

        Component.onCompleted: {
            /*
             * A search engine could have been removed since the last time 
             * Morph is opened.
             */

            if (!valid)
                settings.restoreDefault_searchEngine();
        }

        onValidChanged: {
            if (!valid && settings.searchEngine !== "duckduckgo") {
                settings.restoreDefault_searchEngine();
            }
        }
    }

    Chrome {
        id: chrome

        tab: internal.nextTab || tabsModel.currentTab
        tabsModel: browser.tabsModel
        searchUrl: currentSearchEngine.urlTemplate

        incognito: browser.incognito

        bottomPosition: browser.bottomChrome
        suppressed: browser.bottomChrome && (osk.keyboardVisible || osk.height > 0) && !browser._oskOwnedByChrome
        bottomOffset: (browser.bottomChrome && browser._oskOwnedByChrome) ? osk.height : 0
        mobileSelectionMode: browser.mobileSelectionMode
        deviceMode: (settings && settings.setDesktopMode) ? (settings.tabletMode ? "tablet" : "desktop") : "mobile"
        onDeviceModeSelected: function(mode) { browser.applyDeviceMode(mode) }
        oskHeight: osk.height
        showTabsBar: browser.wide
        showFaviconInAddressBar: !browser.wide
        showTabListButton: false
        tabCount: tabsModel ? tabsModel.count : 0

        thisWindow: browser.thisWindow
        windowFactory: browser.windowFactory
        browser: browser

        availableHeight: browser.bottomChrome
                         ? Math.max(0, chrome.y - (bottomEdgeBar.visible ? bottomEdgeBar.height : 0))
                         : (tabContainer.height - (bottomEdgeHandle.enabled ? bottomEdgeHandle.height : 0))

        touchEnabled: internal.hasTouchScreen

        tabsBarDimmed: dropAreaTopCover.containsDrag || dropAreaBottomCover.containsDrag
        tabListMode: recentView.visible

        property bool hidden: false
        onHiddenChanged: {
            if (hidden) {
                hideSecurityCertificateDetails()
            }
        }

        function isCurrentUrlBookmarked() {
            return tab ? BookmarksModel.contains(tab.url) : false
        }
        bookmarked: isCurrentUrlBookmarked()
        onCloseTabRequested: internal.closeCurrentTab()
        onToggleBookmark: {
            if (!tab) return
            if (isCurrentUrlBookmarked()) BookmarksModel.remove(tab.url)
            // QtWebEngine icons are provided as e.g. image://favicon/https://duckduckgo.com/favicon.ico
            else internal.addBookmark(tab.url, tab.title, (UrlUtils.schemeIs(tab.icon, "image") && UrlUtils.hostIs(tab.icon, "favicon")) ? tab.icon.toString().substring(("image://favicon/").length) : tab.icon)
        }
        onToggleDownloads: {
            internal.toggleDownloadsDialog()
        }
        onShowCertificateDetailsRequested: {
            browser.openCertificateDetails()
        }
        onOpenTabListRequested: {
            recentView.open()
        }
        onWebviewChanged: bookmarked = isCurrentUrlBookmarked()
        Connections {
            target: chrome.tab
            function onUrlChanged() { chrome.bookmarked = chrome.isCurrentUrlBookmarked() }
        }
        Connections {
            target: BookmarksModel
            function onCountChanged() { chrome.bookmarked = chrome.isCurrentUrlBookmarked() }
            function onAdded() { chrome.bookmarked = chrome.isCurrentUrlBookmarked() }
            function onRemoved() { chrome.bookmarked = chrome.isCurrentUrlBookmarked() }
            function onModelReset() { chrome.bookmarked = chrome.isCurrentUrlBookmarked() }
        }

        onSwitchToTab: internal.switchToTab(index, true)
        onRequestNewTab: internal.openUrlInNewTab("", makeCurrent, true, index)
        onTabClosed: internal.closeTab(index, moving)

        onFindInPageModeChanged: {
            if (!chrome.findInPageMode) {
                internal.resetFocus()
            } else {
                chrome.state = "shown"
                chrome.focusInput()
                Qt.inputMethod.show()
            }
        }
        onEditingChanged: {
            if (chrome.editing) {
                chrome.state = "shown"
            }
        }

        anchors {
            left: parent.left
            right: parent.right
        }

        drawerActions: [
            Action {
                objectName: "newwindow"
                text: i18n.tr("New window")
                iconName: "browser-tabs"
                onTriggered: browser.newWindowRequested(false)
            },
            Action {
                objectName: "newprivatewindow"
                text: i18n.tr("New private window")
                iconName: "private-browsing"
                onTriggered: browser.newWindowRequested(true)
            },
            Action {
                objectName: "reopenclosedtab"
                text: i18n.tr("Reopen closed tab")
                iconName: "undo"
                enabled: !incognito && internal.closedTabHistory.length > 0
                onTriggered: internal.undoCloseTab()
            },
            Action {
                objectName: "share"
                text: i18n.tr("Share")
                iconName: "share"
                enabled: (contentHandlerLoader.status == Loader.Ready) &&
                         chrome.tab && chrome.tab.url.toString()
                onTriggered: internal.shareLink(chrome.tab.url, chrome.tab.title)
            },
            Action {
                objectName: "createshortcut"
                text: i18n.tr("Create shortcut…")
                iconName: "stock_application"
                enabled: currentWebview && (currentWebview.url.toString() !== "") &&
                         !UrlUtils.schemeIs(currentWebview.url, "about")
                onTriggered: internal.openCreateShortcutDialog(currentWebview.url,
                                                               currentWebview.title,
                                                               currentWebview.icon,
                                                               !browser.incognito)
            },
            Action {
                objectName: "reloadbypasscache"
                text: i18n.tr("Reload without cache")
                iconName: "reload"
                enabled: currentWebview && (currentWebview.url.toString() !== "")
                onTriggered: internal.reloadCurrentTabBypassingCache()
            },
            Action {
                objectName: "bookmarks"
                text: i18n.tr("Bookmarks")
                iconName: "bookmark"
                onTriggered: bookmarksViewLoader.active = true
            },
            Action {
                objectName: "history"
                text: i18n.tr("History")
                iconName: "history"
                onTriggered: historyViewLoader.active = true
            },
            Action {
                objectName: "findinpage"
                text: i18n.tr("Find in page")
                iconName: "search"
                enabled: !chrome.findInPageMode && !newTabViewLoader.active && !!currentWebview
                onTriggered: chrome.findInPageMode = true
            },
            Action {
                objectName: "downloads"
                text: i18n.tr("Downloads")
                iconName: "save-to"
                enabled: true
                onTriggered: downloadsViewLoader.active = !downloadsViewLoader.active
            },
            Action {
                objectName: "settings"
                text: i18n.tr("Settings")
                iconName: "settings"
                onTriggered: settingsViewLoader.active = true
            },
            Action {
                objectName: "addfrequentsearchengine"
                text: searchDiscoveryEngine.topCandidate
                      ? i18n.tr("Add %1 as default search engine").arg(searchDiscoveryEngine.topCandidate.name)
                      : ""
                iconName: "search"
                enabled: !incognito && searchDiscoveryEngine.topCandidate !== null
                onTriggered: browser.openSuggestedEngineDialog(searchDiscoveryEngine.topCandidate, browser)
            },
            Action {
                objectName: "view source"
                text: i18n.tr("View source")
                iconName: "text-xml-symbolic"
                enabled: currentWebview && (currentWebview.url.toString() !== "") && (currentWebview.url.toString().substring(0,12) !== "view-source:")
                onTriggered: {
                    var currentUrl = currentWebview.url;
                    if (UrlUtils.isPdfViewerExtensionUrl(currentWebview.url)) {
                        currentUrl = currentWebview.url.toString().substr(UrlUtils.getPdfViewerExtensionUrlPrefix().length);
                    }
                    openLinkInNewTabRequested("view-source:%1".arg(currentUrl), false);
                }
            },
            Action {
                objectName: "print"
                text: i18n.tr("Print")
                iconName: "document-print"
                enabled: currentWebview && (currentWebview.url.toString() !== "")
                onTriggered: internal.openPrintDialog(currentWebview)
            },
            Action {
                objectName: "save"
                text: i18n.tr("Save as HTML / PDF")
                iconName: "save-as"
                enabled: currentWebview && (currentWebview.url.toString() !== "")
                onTriggered: {
                    var targetView = currentWebview;
                    if (!targetView) {
                        return;
                    }
                    targetView.runJavaScript("document.querySelector('embed[type=\"application/x-google-chrome-pdf\"]') ? 'application/pdf' : document.contentType", function(docContentType) {
                        var contentType = (typeof docContentType === "string") ? docContentType : "";
                        const xmlTypes = ["application/xhtml+xml", "application/xml"];
                        var isPdfUrl = (contentType === "application/pdf") || UrlUtils.isPdfViewerExtensionUrl(targetView.url);
                        var savePageDialog = PopupUtils.open(Qt.resolvedUrl("../SavePageDialog.qml"), targetView);
                        savePageDialog.saveAsHtml.connect( function() { targetView.triggerWebAction(WebEngineView.SavePage);});
                        savePageDialog.canSaveAsHtml = (contentType.startsWith("text/") || xmlTypes.includes(contentType)) && !isPdfUrl;

                        savePageDialog.download.connect( function() {targetView.runJavaScript("var link = document.createElement('a');link.download='';link.href=%1;link.click();".arg(JSON.stringify(UrlUtils.isPdfViewerExtensionUrl(targetView.url) ? targetView.url.toString().substr(UrlUtils.getPdfViewerExtensionUrlPrefix().length) : targetView.url.toString())));});
                        var downloadDir = (targetView.profile && targetView.profile.downloadPath) ? targetView.profile.downloadPath : "";
                        var rawTargetUrl = UrlUtils.isPdfViewerExtensionUrl(targetView.url)
                            ? targetView.url.toString().substr(UrlUtils.getPdfViewerExtensionUrlPrefix().length)
                            : targetView.url.toString();
                        savePageDialog.canDownload = (contentType !== "text/html" || isPdfUrl) && (rawTargetUrl.indexOf("file://%1".arg(downloadDir)) !== 0);

                        savePageDialog.saveAsPdf.connect( function() {
                            internal.saveWebviewAsPdf(targetView);
                        });
                        savePageDialog.canSaveAsPdf = (contentType.startsWith("text/") || contentType.startsWith("image/") || xmlTypes.includes(contentType)) && !isPdfUrl;
                    });
                }
            },
            Action {
                objectName: "certificateDetails"
                text: i18n.tr("Certificate details")
                iconName: {
                    var host = currentWebview ? UrlUtils.extractHost(currentWebview.url) : "";
                    var errMap = (currentWebview && currentWebview.profile) ? currentWebview.profile.certificateErrorsMap : null;
                    return (host && errMap && errMap[host] !== undefined) ? "security-alert" : "network-secure";
                }
                enabled: currentWebview && UrlUtils.schemeIs(currentWebview.url, "https")
                onTriggered: browser.openCertificateDetails()
            },
            Action {
                objectName: "zoom"
                text: i18n.tr("Zoom")
                iconName: "zoom-in"
                enabled: currentWebview && (currentWebview.url.toString() !== "")
                onTriggered: currentWebview.showZoomMenu()
            },
            Action {
                objectName: "desktopmode"
                text: i18n.tr("Device mode")
                iconName: (settings.setDesktopMode && settings.tabletMode) ? "tablet"
                          : (settings.setDesktopMode ? "computer" : "phone")
                onTriggered: {
                    var currentlyDesktop = settings.setDesktopMode && !settings.tabletMode
                    browser.applyDeviceMode(currentlyDesktop ? "mobile" : "desktop")
                }
            },
            Action {
                objectName: "mobileToolbarPosition"
                text: (settings && settings.bottomToolbarInMobileMode)
                      ? i18n.tr("Move toolbar to top")
                      : i18n.tr("Move toolbar to bottom")
                iconName: (settings && settings.bottomToolbarInMobileMode) ? "up" : "down"
                enabled: !browser.wide && !!settings
                onTriggered: {
                    settings.bottomToolbarInMobileMode = !settings.bottomToolbarInMobileMode
                    settings.mobileToolbarPositionChosen = true
                }
            }

        ]

        canSimplifyText: !browser.wide
        editing: activeFocus || suggestionsList.activeFocus

        Keys.onUpPressed: {
            if (browser.bottomChrome && suggestionsList.count) {
                suggestionsList.focus = true
            }
        }

        Keys.onDownPressed: {
            if (!browser.bottomChrome && suggestionsList.count) suggestionsList.focus = true
            else if (!incognito && (newTabViewLoader.status == Loader.Ready)) {
                newTabViewLoader.forceActiveFocus()
            }
        }

        Keys.onEscapePressed: {
            if (chrome.findInPageMode) {
                chrome.findInPageMode = false
            } else {
                internal.resetFocus()
            }
        }

        Connections {
            target: browser.currentWebview
            function onLoadingChanged() {
                if (browser.currentWebview && browser.currentWebview.loading && !recentView.visible) {
                    chrome.state = "shown";
                } else if (browser.currentWebview && browser.currentWebview.isFullScreen) {
                    chrome.state = "hidden"
                }
            }
            function onIsFullScreenChanged() {
                if (browser.currentWebview && browser.currentWebview.isFullScreen) {
                    chrome.state = "hidden";
                } else {
                    chrome.state = "shown";
                }
            }
        }
    }

    Common.ChromeStateTracker {
        webview: browser.currentWebview
        header: chrome
     }

    Suggestions {
        id: suggestionsList
        objectName: "suggestionsOverlay"
        opacity: (chrome.effectivelyShown && (activeFocus || chrome.activeFocus) &&
                  (count > 0) && !chrome.drawerOpen && !chrome.findInPageMode && !chrome.contextMenuVisible) ? 1.0 : 0.0
        Behavior on opacity {
            MorphNumberAnimation {}
        }
        enabled: opacity > 0
        anchors {
            horizontalCenter: parent.horizontalCenter
        }
        y: browser.bottomChrome
           ? Math.max((bottomEdgeBar.visible ? bottomEdgeBar.height : 0) + units.gu(0.5), chrome.y - height - units.gu(0.5))
           : (chrome.y + chrome.height)
        width: chrome.width - units.gu(5)
        height: enabled
                ? Math.min(contentHeight, Math.max(0, browser.bottomChrome
                                                      ? (chrome.y - (bottomEdgeBar.visible ? bottomEdgeBar.height : 0) - units.gu(1))
                                                      : (tabContainer.height - units.gu(2))))
                : 0

        searchTerms: chrome.text.split(/\s+/g).filter(function(term) { return term.length > 0 })

        Keys.onUpPressed: {
            if (!browser.bottomChrome) chrome.focus = true
        }
        Keys.onDownPressed: {
            if (browser.bottomChrome) chrome.focus = true
        }
        Keys.onEscapePressed: internal.resetFocus()

        models: searchTerms && searchTerms.length > 0 ?
                [historySuggestions,
                 bookmarksSuggestions,
                 searchSuggestions.limit(4)] : []

        LimitProxyModel {
            id: historySuggestions
            limit: 2
            readonly property string icon: "history"
            readonly property bool displayUrl: true
            sourceModel: TextSearchFilterModel {
                sourceModel: HistoryModel
                terms: suggestionsList.searchTerms
                searchFields: ["url", "title"]
            }
        }

        LimitProxyModel {
            id: bookmarksSuggestions
            limit: 2
            readonly property string icon: "non-starred"
            readonly property bool displayUrl: true
            sourceModel: TextSearchFilterModel {
                sourceModel: BookmarksModel
                terms: suggestionsList.searchTerms
                searchFields: ["url", "title"]
            }
        }

        SearchSuggestions {
            id: searchSuggestions
            terms: suggestionsList.searchTerms
            searchEngine: currentSearchEngine
            active: (chrome.activeFocus || suggestionsList.activeFocus) &&
                     !browser.incognito && !chrome.findInPageMode &&
                     !UrlUtils.looksLikeAUrl(chrome.text.replace(/ /g, "+"))

            function limit(number) {
                var slice = results.slice(0, number)
                slice.icon = 'search'
                slice.displayUrl = false
                return slice
            }
        }

        onActivated: {
            browser.currentWebview.url = url
            tabContainer.forceActiveFocus()
            chrome.requestedUrl = url
        }
    }

    onWideChanged: {
        if (wide) {
            recentView.reset()
        } else {
            // In narrow mode, the tabslist is a stack:
            // the current tab is always at the top.
            tabsModel.move(tabsModel.currentIndex, 0)
        }
    }

    Rectangle {
        id: bottomEdgeHint
        objectName: "bottomEdgeHint"
        color: theme.palette.normal.background
        border.color: (color.hslLightness > 0.5) ? Qt.darker(color, 1.05) : Qt.lighter(color, 1.5)
        radius: units.gu(1.5)
        height: units.gu(4)
        width: units.gu(10)
        property bool forceShow: false
        readonly property bool edgeShown: (((chrome.state == "shown") && browser.currentWebview && !browser.currentWebview.isFullScreen) || forceShow)
        anchors.horizontalCenter: parent.horizontalCenter
        y: browser.bottomChrome
           ? (edgeShown ? -height / 2 : -height)
           : (parent.height - (edgeShown ? height / 2 : 0))
        Behavior on y {
            enabled: !chrome._skipYAnimation
            MorphNumberAnimation {}
        }
        visible: bottomEdgeHandle.enabled && !internal.hasMouse && !suggestionsList.enabled
        opacity: recentView.visible ? 0 : 1
        Behavior on opacity {
            MorphNumberAnimation {}
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            y: browser.bottomChrome ? (parent.height - height - units.dp(2)) : units.dp(2)
            textSize: Label.Small
            color: theme.palette.normal.backgroundText
            // TRANSLATORS: %1 refers to the current number of tabs opened
            text: i18n.tr("(%1)").arg(tabsModel ? tabsModel.count : 0)
        }
        MouseArea {
            id: bottomEdgeHintMouseArea
            objectName: "bottomEdgeHintMouseArea"
            anchors.fill: parent
            enabled: bottomEdgeHint.visible
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            Accessible.role: Accessible.Button
            Accessible.name: i18n.tr("Open tabs (%1)").arg(tabsModel ? tabsModel.count : 0)
            Accessible.ignored: !bottomEdgeHint.visible
            Accessible.onPressAction: recentView.open()

            property real pressY: 0
            property bool openedByDrag: false

            onPressed: function(mouse) {
                pressY = mouse.y
                openedByDrag = false
            }
            onPositionChanged: function(mouse) {
                var dragDelta = browser.bottomChrome ? (mouse.y - pressY) : (pressY - mouse.y)
                if (pressed && !openedByDrag && dragDelta >= units.gu(2)) {
                    openedByDrag = true
                    recentView.open()
                }
            }
            onClicked: {
                if (!openedByDrag) {
                    recentView.open()
                }
            }
        }
    }

    BottomEdgeHandle {
        id: bottomEdgeHandle
        objectName: "bottomEdgeHandle"

        direction: browser.bottomChrome ? SwipeArea.Downwards : SwipeArea.Upwards

        anchors {
            left: parent.left
            right: parent.right
        }
        y: browser.bottomChrome ? 0 : (parent.height - height)
        height: units.gu(2)

        enabled: !browser.wide && (recentView.state == "") &&
                 contentsContainer.visible && !chrome.drawerOpen &&
                 browser.currentWebview && !browser.currentWebview.isFullScreen &&
                 (Screen.orientation == Screen.primaryOrientation)

        onDraggingChanged: {
            if (dragging) {
                if (browser.thisWindow) {
                    browser.thisWindow.setFullscreen(false)
                }
            } else {
                if (stage == 1) {
                    if (tabsModel.count > 1) {
                        tabslist.selectAndAnimateTab(1)
                    } else {
                        recentView.open()
                    }
                } else if (stage == 2) {
                    recentView.open()
                } else if (stage >= 3) {
                    recentView.open()
                }
            }
        }
    }

    MouseArea {
        id: bottomEdgeBar
        objectName: "bottomEdgeBar"
        anchors {
            left: parent.left
            right: parent.right
        }
        y: browser.bottomChrome ? 0 : (parent.height - height)
        visible: !browser.wide && internal.hasMouse &&
                 contentsContainer.visible &&
                 !(browser.currentWebview && browser.currentWebview.isFullScreen) &&
                 (browser.bottomChrome || osk.state == "hidden") && !recentView.visible
        enabled: visible && !chrome.drawerOpen
        height: visible ? units.gu(4) : 0
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        Accessible.role: Accessible.Button
        Accessible.name: i18n.tr("Open tabs (%1)").arg(tabsModel ? tabsModel.count : 0)
        Accessible.ignored: !visible
        Accessible.onPressAction: recentView.open()
        // Ensure that this ends up below the chrome, so that the
        // drawer menu’s inverse mouse area covers it.
        z: -1

        onClicked: recentView.open()

        Rectangle {
            anchors.fill: parent
            color: theme.palette.normal.foreground
            border {
                width: units.dp(1)
                color: theme.palette.normal.base
            }

            Rectangle {
                anchors.fill: parent
                color: theme.palette.normal.foregroundText
                opacity: bottomEdgeBar.pressed ? 0.12 : (bottomEdgeBar.containsMouse ? 0.06 : 0.0)
            }
        }

        Label {
            anchors.centerIn: parent
            color: theme.palette.normal.foregroundText
            // TRANSLATORS: %1 refers to the current number of tabs opened
            text: i18n.tr("(%1)").arg(tabsModel ? tabsModel.count : 0)
        }
    }

    // First-time default toolbar position chooser for mobile/narrow mode.
    // Non-blocking floating card so it never locks out clicks on the page or bottom edge bar.
    MorphShape {
        id: mobileToolbarPositionMenu
        objectName: "mobileToolbarPositionMenu"

        visible: !browser.wide && !!settings && !settings.mobileToolbarPositionChosen
                 && contentsContainer.visible && !recentView.visible
                 && !chrome.drawerOpen && !chrome.findInPageMode && !suggestionsList.enabled
                 && !(browser.currentWebview && browser.currentWebview.isFullScreen)
                 && (osk.state == "hidden")
        z: 5

        anchors {
            horizontalCenter: parent.horizontalCenter
            bottom: parent.bottom
            bottomMargin: Math.max(bottomEdgeBar.height, units.gu(3.5)) + units.gu(1.5)
        }
        width: Math.min(parent.width - units.gu(3), units.gu(42))
        height: mobileToolbarMenuCol.implicitHeight + units.gu(3)

        aspect: MorphShape.DropShadow
        backgroundColor: theme.palette.normal.background
        radius: "medium"

        MouseArea {
            anchors.fill: parent
        }

        Column {
            id: mobileToolbarMenuCol
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                margins: units.gu(1.5)
            }
            spacing: units.gu(1.2)

            Item {
                width: parent.width
                height: Math.max(mobileToolbarTitle.implicitHeight, mobileToolbarCloseBtn.height)

                Label {
                    id: mobileToolbarTitle
                    anchors {
                        left: parent.left
                        right: mobileToolbarCloseBtn.left
                        rightMargin: units.gu(1)
                        verticalCenter: parent.verticalCenter
                    }
                    text: i18n.tr("Mobile toolbar position")
                    font.weight: Font.DemiBold
                    color: theme.palette.normal.backgroundText
                    elide: Text.ElideRight
                }

                AbstractButton {
                    id: mobileToolbarCloseBtn
                    objectName: "mobileToolbarChoiceDismiss"
                    anchors {
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                    }
                    width: units.gu(3.5)
                    height: units.gu(3.5)
                    Accessible.role: Accessible.Button
                    Accessible.name: i18n.tr("Close")
                    onClicked: {
                        if (settings) {
                            settings.bottomToolbarInMobileMode = false
                            settings.mobileToolbarPositionChosen = true
                        }
                    }

                    Icon {
                        anchors.centerIn: parent
                        name: "close"
                        width: units.gu(2)
                        height: width
                        color: theme.palette.normal.backgroundSecondaryText
                    }
                }
            }

            Label {
                width: parent.width
                text: i18n.tr("Choose default position for address bar and tabs (can be changed anytime in Settings):")
                textSize: Label.Small
                wrapMode: Text.WordWrap
                color: theme.palette.normal.backgroundSecondaryText
            }

            Row {
                width: parent.width
                spacing: units.gu(1.5)

                AbstractButton {
                    id: mobileToolbarChoiceTop
                    objectName: "mobileToolbarChoiceTop"
                    width: (parent.width - parent.spacing) / 2
                    height: units.gu(14.5)
                    Accessible.role: Accessible.Button
                    Accessible.name: i18n.tr("Top")
                    onClicked: {
                        if (settings) {
                            settings.bottomToolbarInMobileMode = false
                            settings.mobileToolbarPositionChosen = true
                        }
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: units.dp(8)
                        color: mobileToolbarChoiceTop.pressed
                               ? theme.palette.selected.background
                               : theme.palette.normal.foreground
                        border.width: units.dp(1.5)
                        border.color: theme.palette.normal.base

                        Column {
                            anchors.centerIn: parent
                            spacing: units.gu(0.6)

                            // Mini phone wireframe: bar at top
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: units.gu(6.5)
                                height: units.gu(8.5)
                                radius: units.dp(5)
                                color: theme.palette.normal.background
                                border.width: units.dp(1)
                                border.color: theme.palette.normal.base

                                Rectangle {
                                    anchors {
                                        top: parent.top
                                        left: parent.left
                                        right: parent.right
                                        margins: units.dp(3)
                                    }
                                    height: units.gu(1.5)
                                    radius: units.dp(2)
                                    color: theme.palette.normal.focus
                                }

                                Rectangle {
                                    anchors {
                                        bottom: parent.bottom
                                        horizontalCenter: parent.horizontalCenter
                                        bottomMargin: units.dp(3)
                                    }
                                    width: units.gu(2.2)
                                    height: units.dp(4)
                                    radius: units.dp(2)
                                    color: theme.palette.normal.base
                                }
                            }

                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: i18n.tr("Top")
                                font.weight: Font.DemiBold
                                textSize: Label.Small
                                color: theme.palette.normal.foregroundText
                            }

                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: i18n.tr("Classic")
                                textSize: Label.XSmall
                                color: theme.palette.normal.backgroundSecondaryText
                            }
                        }
                    }
                }

                AbstractButton {
                    id: mobileToolbarChoiceBottom
                    objectName: "mobileToolbarChoiceBottom"
                    width: (parent.width - parent.spacing) / 2
                    height: units.gu(14.5)
                    Accessible.role: Accessible.Button
                    Accessible.name: i18n.tr("Bottom")
                    onClicked: {
                        if (settings) {
                            settings.bottomToolbarInMobileMode = true
                            settings.mobileToolbarPositionChosen = true
                        }
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: units.dp(8)
                        color: mobileToolbarChoiceBottom.pressed
                               ? theme.palette.selected.background
                               : theme.palette.normal.foreground
                        border.width: units.dp(1.5)
                        border.color: theme.palette.normal.focus

                        Column {
                            anchors.centerIn: parent
                            spacing: units.gu(0.6)

                            // Mini phone wireframe: tabs handle at top, toolbar at bottom
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: units.gu(6.5)
                                height: units.gu(8.5)
                                radius: units.dp(5)
                                color: theme.palette.normal.background
                                border.width: units.dp(1)
                                border.color: theme.palette.normal.base

                                Rectangle {
                                    anchors {
                                        top: parent.top
                                        horizontalCenter: parent.horizontalCenter
                                        topMargin: units.dp(3)
                                    }
                                    width: units.gu(2.2)
                                    height: units.dp(4)
                                    radius: units.dp(2)
                                    color: theme.palette.normal.base
                                }

                                Rectangle {
                                    anchors {
                                        bottom: parent.bottom
                                        left: parent.left
                                        right: parent.right
                                        margins: units.dp(3)
                                    }
                                    height: units.gu(1.5)
                                    radius: units.dp(2)
                                    color: theme.palette.normal.focus
                                }
                            }

                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: i18n.tr("Bottom")
                                font.weight: Font.DemiBold
                                textSize: Label.Small
                                color: theme.palette.normal.foregroundText
                            }

                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: i18n.tr("Mirrored")
                                textSize: Label.XSmall
                                color: theme.palette.normal.backgroundSecondaryText
                            }
                        }
                    }
                }
            }
        }
    }

    Loader {
        id: bookmarksViewLoader

        anchors.fill: parent
        active: false
        asynchronous: true
        Connections {
            target: browser
            function onWideChanged() { bookmarksViewLoader.selectBookmarksView() }
        }
        Component.onCompleted: bookmarksViewLoader.selectBookmarksView()

        function selectBookmarksView() {
            bookmarksViewLoader.setSource(browser.wide ? "BookmarksViewWide.qml" : "BookmarksView.qml",
                                          {"focus": true,
                                           "homepageUrl": Qt.binding(function () {return settings.homepage})
            });
        }

        onStatusChanged: {
            if (status == Loader.Ready) {
                chrome.findInPageMode = false
                forceActiveFocus()
            } else {
                internal.resetFocus()
            }
        }

        Connections {
            target: bookmarksViewLoader.item

            function onBookmarkEntryClicked(url) {
                internal.openUrlInNewTab(url, true)
                bookmarksViewLoader.active = false
            }
            function onBack() { bookmarksViewLoader.active = false }
            function onNewTabClicked() {
                internal.openUrlInNewTab("", true)
                bookmarksViewLoader.active = false
            }
        }
    }

    Loader {
        id: historyViewLoader

        anchors.fill: parent
        active: false
        asynchronous: true
        Connections {
            target: browser
            function onWideChanged() { historyViewLoader.selectHistoryView() }
        }
        Component.onCompleted: historyViewLoader.selectHistoryView()

        function selectHistoryView() {
            historyViewLoader.setSource(browser.wide ? "HistoryViewWide.qml" : "HistoryViewWithExpansion.qml",
                                        {"focus": true});
        }

        Connections {
            target: historyViewLoader.item
            function onHistoryEntryClicked(url) {
                historyViewLoader.active = false
                internal.openUrlInNewTab(url, true)
            }
            function onNewTabRequested() {
                historyViewLoader.active = false
                internal.openUrlInNewTab("", true)
            }
            function onDone() {
                historyViewLoader.active = false
                internal.resetFocus()
            }
            function onBack() { historyViewLoader.active = false }
        }

        onStatusChanged: {
            if (status == Loader.Ready) {
                chrome.findInPageMode = false
                forceActiveFocus()
                historyViewLoader.item.loadModel()
            } else {
                internal.resetFocus()
            }
        }
    }

    SearchEngine {
        id: searchDiscoveryEngine
        searchPaths: searchEnginesSearchPaths
        watchSuggestions: true
        readonly property var topCandidate: (!browser.incognito && suggestedEngines.length > 0)
                                            ? suggestedEngines[0]
                                            : null
    }

    property var _fetchedOpenSearchUrls: ({})

    function recordDiscoveredSearchVisit(visitUrl, pageTitle, openSearchTitle) {
        if (!incognito) {
            searchDiscoveryEngine.recordSearchVisit(visitUrl, pageTitle, openSearchTitle)
        }
    }

    function fetchAndApplyOpenSearchXml(pageUrl, openSearchHref) {
        if (incognito || !openSearchHref || !/^https?:\/\//i.test(openSearchHref)) {
            return
        }
        if (_fetchedOpenSearchUrls[openSearchHref]) {
            return
        }
        _fetchedOpenSearchUrls[openSearchHref] = true
        var xhr = new XMLHttpRequest()
        xhr.timeout = 4000
        xhr.onreadystatechange = function() {
            if (xhr.readyState === XMLHttpRequest.DONE && xhr.status === 200
                    && xhr.responseText && xhr.responseText.length <= 65536) {
                searchDiscoveryEngine.applyOpenSearchXml(pageUrl, xhr.responseText)
            }
        }
        xhr.open("GET", openSearchHref)
        xhr.send()
    }

    function openSuggestedEngineDialog(candidate, callerItem) {
        if (!candidate) {
            return
        }
        var dlg = PopupUtils.open(
            Qt.resolvedUrl("SearchEngineDialog.qml"),
            callerItem || browser,
            {
                "initialName": candidate.name,
                "initialUrlTemplate": candidate.urlTemplate,
                "initialSuggestionsUrlTemplate": candidate.suggestionsUrlTemplate || "",
                "makeDefault": true,
                "suggestedMode": true,
                "suggestedKey": candidate.key
            }
        )
        dlg.saved.connect(function(engineName, urlTemplate, suggestionsUrlTemplate, setAsDefault) {
            var fname = searchDiscoveryEngine.installSuggestedEngine(
                candidate.key, engineName, urlTemplate, suggestionsUrlTemplate, "")
            if (fname && setAsDefault) {
                settings.searchEngine = fname
            }
        })
        dlg.dismissedSuggestion.connect(function(key) {
            searchDiscoveryEngine.dismissSuggestedEngine(key)
        })
    }

    property bool _openAutofillSettingsOnLoad: false

    function showAutofillSavePrompt(payload) {
        if (browser.incognito || !payload) {
            return;
        }
        autofillSaveBanner.openPrompt(payload);
    }

    function printPage() {
        if (!currentWebview) {
            return;
        }
        internal.openPrintDialog(currentWebview, false, "");
    }

    function printSelection(fallbackSelectedText) {
        if (!currentWebview) {
            return;
        }
        internal.openPrintDialog(currentWebview, true, fallbackSelectedText || "");
    }

    function openAutofillSettings() {
        _openAutofillSettingsOnLoad = true;
        settingsViewLoader.active = true;
        if (settingsViewLoader.status === Loader.Ready
                && settingsViewLoader.item
                && typeof settingsViewLoader.item.openAutofillPage === "function") {
            _openAutofillSettingsOnLoad = false;
            settingsViewLoader.item.openAutofillPage();
        }
    }

    Loader {
        id: settingsViewLoader

        anchors.fill: parent
        active: false
        asynchronous: true

        onStatusChanged: {
            if (status == Loader.Ready) {
                chrome.findInPageMode = false
                forceActiveFocus()
                if (browser._openAutofillSettingsOnLoad
                        && item
                        && typeof item.openAutofillPage === "function") {
                    browser._openAutofillSettingsOnLoad = false
                    item.openAutofillPage()
                }
            } else {
                internal.resetFocus()
            }
        }

        Component.onCompleted: setSource("SettingsPage.qml", {
                                             "focus": true,
                                             "settingsObject": settings
                                         })
        Connections {
            target: settingsViewLoader.item
            function onClearCache() {
                // clear Http cache
                SharedWebContext.sharedContext.clearHttpCache();
                SharedWebContext.sharedIncognitoContext.clearHttpCache();

                var cacheLocationUrl = Qt.resolvedUrl(cacheLocation);
                var dataLocationUrl = Qt.resolvedUrl(dataLocation);
                var profileDataUrl = SharedWebContext.sharedContext && SharedWebContext.sharedContext.dataPath
                                     ? Qt.resolvedUrl(SharedWebContext.sharedContext.dataPath)
                                     : dataLocationUrl;

                // clear favicons
                FileOperations.removeDirRecursively(cacheLocationUrl + "/favicons");

                // remove captures
                FileOperations.removeDirRecursively(cacheLocationUrl + "/captures");

                var dirsToClean = [profileDataUrl];
                if (dataLocationUrl !== profileDataUrl) {
                    dirsToClean.push(dataLocationUrl);
                }
                for (var i = 0; i < dirsToClean.length; ++i) {
                    var targetDataUrl = dirsToClean[i];
                    FileOperations.removeDirRecursively(targetDataUrl + "/Application Cache");
                    FileOperations.removeDirRecursively(targetDataUrl + "/File System");
                    FileOperations.removeDirRecursively(targetDataUrl + "/Local Storage");
                    FileOperations.removeDirRecursively(targetDataUrl + "/Service Worker");
                    FileOperations.remove(targetDataUrl + "/Visited Links");
                }
                BrowserUtils.clearSharedLocalStorage();
            }
            function onClearAllCookies() {

                BrowserUtils.deleteAllCookiesOfProfile(SharedWebContext.sharedContext);
                BrowserUtils.deleteAllCookiesOfProfile(SharedWebContext.sharedIncognitoContext);
                if (TabHostClient.enabled) {
                    TabHostClient.deleteAllCookies();
                }
            }
            function onDone() { settingsViewLoader.active = false }
        }
    }

    function openCertificateDetails() {
        if (!currentWebview || !UrlUtils.schemeIs(currentWebview.url, "https")) {
            return;
        }
        chrome.hideSecurityCertificateDetails();
        chrome.findInPageMode = false;
        var targetUrl = currentWebview.url;
        var host = UrlUtils.extractHost(targetUrl);
        var errMap = currentWebview.profile ? currentWebview.profile.certificateErrorsMap : null;
        var certErr = (host && errMap && errMap[host] !== undefined) ? errMap[host] : null;
        certificateDetailsViewLoader.setSource("CertificateDetailsPage.qml", {
            "focus": true,
            "pageUrl": targetUrl,
            "host": host,
            "certificateError": certErr
        });
        certificateDetailsViewLoader.active = true;
    }

    Loader {
        id: certificateDetailsViewLoader
        anchors.fill: parent
        active: false
        asynchronous: false

        Connections {
            target: certificateDetailsViewLoader.item
            function onDone() { certificateDetailsViewLoader.active = false }
        }

        onStatusChanged: {
            if (status == Loader.Ready) {
                forceActiveFocus()
            } else {
                internal.resetFocus()
            }
        }
    }

    Loader {
        id: downloadsViewLoader

        anchors.fill: parent
        active: false
        asynchronous: true
        Component.onCompleted: {
            setSource("../DownloadsPage.qml", {
                          "incognito": incognito,
                          "focus": true
            })
        }

        function loadSynchronously() {
            // temporarily set asynchronous to false
            asynchronous = false;
            active = true;
            asynchronous = true;
        }

        Connections {
            target: downloadsViewLoader.item
            function onDone() { downloadsViewLoader.active = false }
        }

        onActiveChanged: {
            if (active) {
                DownloadsModel.syncNow();
            }
        }

        onStatusChanged: {
            if (status == Loader.Ready) {
                forceActiveFocus()
            } else {
                internal.resetFocus()
            }
        }
    }

    property Component tabComponent
    Loader {
        source: "TabComponent.qml"
        onLoaded: tabComponent = item
    }

    QtObject {
        id: internal
        property var closedTabHistory: []

        function syncClosedTabHistory() {
            closedTabHistory = browser.incognito ? [] : BrowserUtils.loadClosedTabs()
        }

        property int nextTabIndex: -1
        readonly property var nextTab: (nextTabIndex > -1) ? tabsModel.get(nextTabIndex) : null
        onNextTabChanged: {
            if (nextTab) {
                nextTab.aboutToShow()
            }
        }

        property int inputDevicesRevision: 0
        readonly property bool hasMouse: (inputDevicesRevision >= 0) &&
                                         ((miceModel.count + touchPadModel.count) > 0 || BrowserUtils.hasPointerDevice())
        readonly property bool hasTouchScreen: (inputDevicesRevision >= 0) &&
                                               (touchScreenModel.count > 0 || browser.hasTouchScreen)

        // Ref: https://code.google.com/p/chromium/codesearch#chromium/src/components/ui/zoom/page_zoom_constants.cc
        //readonly property var zoomFactors: [0.25, 0.333, 0.5, 0.666, 0.75, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0, 4.0, 5.0]

        function instantiateShareComponent() {
            var component = Qt.createComponent("../Share.qml")
            if (component.status === Component.Ready) {
                var share = component.createObject(browser)
                share.onDone.connect(share.destroy)
                return share
            }
            return null
        }

        function shareLink(url, title) {
            var share = instantiateShareComponent()
            if (share) share.shareLink(url, title)
        }

        function shareText(text) {
            var share = instantiateShareComponent()
            if (share) share.shareText(text)
        }

        function openUrlInNewTab(url, setCurrent, load, index, newViewRequest) {
            load = typeof load !== 'undefined' ? load : true
            var tab = internal.createTabHelper({
                "initialUrl": url,
                "request": newViewRequest,
            })
            addTab(tab, setCurrent, index)
            if (load) {
                tab.load()
            }
            if (!url.toString() && !newViewRequest) {
                focusAddressBar()
            }
        }

        function addTab(tab, setCurrent, index) {
            browser._lastTabMovedOut = false
            if (index === undefined) index = tabsModel.add(tab)
            else index = tabsModel.insert(tab, index)
            if (setCurrent) {
                chrome.requestedUrl = tab.initialUrl
                switchToTab(index, true)
            }
        }

        function buildContextProperties(properties) {
            if (properties === undefined) {
                properties = {};
            }

            properties["bottomEdgeHandle"] = bottomEdgeHandle;
            properties["browser"] = browser;
            properties["chrome"] = chrome;
            properties["contentHandlerLoader"] = contentHandlerLoader;
            properties["downloadDialogLoader"] = downloadDialogLoader;
            properties["downloadsViewLoader"] = downloadsViewLoader;
            //properties["filePickerLoader"] = filePickerLoader;
            properties["internal"] = internal;
            properties["recentView"] = recentView;
            properties["tabsModel"] = tabsModel;

            return properties;
        }

        function createTabHelper(properties) {
            return Reparenter.createObject(tabComponent, tabContainer, internal.buildContextProperties(properties));
        }

        function homepageUrl() {
            if (!incognito && settings && settings.homepage) {
                var hp = settings.homepage.toString().trim();
                if (hp.length > 0) {
                    return settings.homepage;
                }
            }
            return "";
        }

        function closeTab(index, moving, destroyOldTab) {
            moving = moving === undefined ? false : moving;
            destroyOldTab = destroyOldTab === undefined ? !moving : destroyOldTab;

            var tab = tabsModel.get(index)
            if (tab && !moving) {
                tab.isClosing = true
                tab.visible = false
                if (!incognito && tab.url.toString().length > 0) {
                    closedTabHistory = BrowserUtils.pushClosedTab(serializeTabState(tab), index)
                }
            }
            tabsModel.remove(index)

            var movedLastTabOut = moving && (tabsModel.count === 0) && browser.wide && !!browser.thisWindow;
            browser._lastTabMovedOut = movedLastTabOut;

            var shouldKeepZeroTabs = (tabsModel.count === 0) && !moving && browser.allowZeroTabs;
            var shouldOpenHomepage = (tabsModel.count === 0) &&
                !shouldKeepZeroTabs &&
                (!browser.thisWindow || !browser.thisWindow.isClosing) &&
                (!moving || !browser.wide || !browser.thisWindow);

            if (shouldOpenHomepage) {
                internal.openUrlInNewTab(internal.homepageUrl(), true)
                recentView.reset()
            } else if (shouldKeepZeroTabs) {
                chrome.requestedUrl = ""
                chrome.findInPageMode = false
                recentView.reset()
            }

            if (tab && destroyOldTab) {
                // Destroy tab (for normal closes and serialized cross-process moves)
                tab.close()
            }
            if (!shouldOpenHomepage && tabsModel.currentTab) {
                tabsModel.currentTab.load()
            }
        }

        function closeCurrentTab() {
            if (tabsModel.count > 0) {
                closeTab(tabsModel.currentIndex)
            }
        }

        function closeTabsWithUrl(url) {
            var i;
            for (i = 0; i < tabsModel.count; i++) {
                if (tabsModel.get(i).url === url)
                    closeTab(i);
            }
        }

        function undoCloseTab() {
            if (!incognito) {
                var tabInfo = BrowserUtils.popClosedTab()
                closedTabHistory = BrowserUtils.loadClosedTabs()
                if (tabInfo && tabInfo.state && tabInfo.state.url) {
                    var tab = restoreTabState(tabInfo.state)
                    addTab(tab, true, tabInfo.index)
                    tab.load()
                }
            }
        }

        function switchToPreviousTab() {
            if (browser.wide) {
                internal.switchToTab((tabsModel.currentIndex - 1 + tabsModel.count) % tabsModel.count, true)
            } else {
                internal.switchToTab(tabsModel.count - 1, true)
            }
        }

        function switchToNextTab() {
            if (browser.wide) {
                internal.switchToTab((tabsModel.currentIndex + 1) % tabsModel.count, true)
            } else {
                internal.switchToTab(tabsModel.count - 1, true)
            }
        }

        function navigateCurrentTab(url) {
            var tab = tabsModel.currentTab
            if (!tab) {
                internal.openUrlInNewTab(url ? url : "", true)
                recentView.reset()
                return
            }
            var targetUrl = url ? url : ""
            chrome.requestedUrl = targetUrl
            if (!tab.webview) {
                tab.initialUrl = targetUrl
                tab.loadSync()
            }
            if (tab.webview) {
                if (tab.webview.url.toString() !== targetUrl.toString()) {
                    tab.webview.url = targetUrl
                }
                tab.webview.forceActiveFocus()
            } else {
                tabContainer.forceActiveFocus()
            }
        }

        function switchToTab(index, delayed) {
            if (delayed) {
                nextTabIndex = index
                delayedTabSwitcher.restart()
            } else {
                delayedTabSwitcher.stop()
                tabsModel.currentIndex = index
                nextTabIndex = -1
                var tab = tabsModel.currentTab
                if (recentView.visible) {
                    recentView.focus = true
                } else if (tab) {
                    tab.load()
                    if (tab.empty) {
                        focusAddressBar()
                    } else {
                        tabContainer.forceActiveFocus()
                    }
                }
            }
        }

        function focusAddressBar(selectContent) {
            chrome.state = "shown"
            chrome.focusInput()
            Qt.inputMethod.show() // work around http://pad.lv/1316057
            if (selectContent) chrome.selectAll()
        }

        function resetFocus() {
            var currentTab = tabsModel.currentTab;
            if (currentTab) {
                if (currentTab.empty) {
                    internal.focusAddressBar()
                } else if (currentWebview) {
                    currentWebview.forceActiveFocus();
                } else {
                    contentsContainer.forceActiveFocus();
                }
            }
        }

        // Invalid certificates the user has explicitly allowed for this session
        property var allowedCertificateErrors: []

        function allowCertificateError(error) {
            var host = UrlUtils.extractHost(error.url)
            var code = error.certError
            var fingerprint = error.certificate.fingerprintSHA1
            allowedCertificateErrors.push([host, code, fingerprint])
        }

        function isCertificateErrorAllowed(error) {
            var host = UrlUtils.extractHost(error.url)
            var code = error.certError
            var fingerprint = error.certificate.fingerprintSHA1
            for (var i in allowedCertificateErrors) {
                var allowed = allowedCertificateErrors[i]
                if ((host === allowed[0]) &&
                    (code === allowed[1]) &&
                    (fingerprint === allowed[2])) {
                    return true
                }
            }
            return false
        }

        // domains the user has allowed custom protocols for this (incognito) session
        property var domainsWithCustomUrlSchemesAllowed: []

        function allowCustomUrlSchemes(domain, allowPermanently) {
           if (browser.incognito || !allowPermanently) {
               if (domainsWithCustomUrlSchemesAllowed.indexOf(domain) === -1) {
                   domainsWithCustomUrlSchemesAllowed.push(domain);
               }
           }

           if (allowPermanently)
           {
                DomainSettingsModel.allowCustomUrlSchemes(domain, true);
           }
        }

        function areCustomUrlSchemesAllowed(domain) {
            if (!browser.incognito && DomainSettingsModel.areCustomUrlSchemesAllowed(domain))
            {
                return true;
            }

            for (var i in domainsWithCustomUrlSchemesAllowed) {
                if (domain === domainsWithCustomUrlSchemesAllowed[i]) {
                    return true;
                }
            }

            return false;
        }

        function historyGoBack() {
            if (currentWebview && !!(currentWebview.morphCanGoBack !== undefined ? currentWebview.morphCanGoBack : currentWebview.canGoBack)) {
                internal.resetFocus()
                if (typeof currentWebview.morphGoBack === "function") {
                    currentWebview.morphGoBack()
                } else {
                    currentWebview.goBack()
                }
            }
        }

        function historyGoForward() {
            if (currentWebview && !!(currentWebview.morphCanGoForward !== undefined ? currentWebview.morphCanGoForward : currentWebview.canGoForward)) {
                internal.resetFocus()
                if (typeof currentWebview.morphGoForward === "function") {
                    currentWebview.morphGoForward()
                } else {
                    currentWebview.goForward()
                }
            }
        }

        function handleCustomSchemeUrl(targetUrl, sourceUrl, isTypedNavigation)
        {
            if (!UrlUtils.hasCustomScheme(targetUrl))
            {
                return false;
            }

            var originUrl = (sourceUrl && sourceUrl.toString()) ? sourceUrl : "";
            // for file urls we set currentDomain to "scheme:file", because there is no host
            var originDomain = UrlUtils.schemeIs(originUrl, "file") ? "scheme:file" : UrlUtils.extractHost(originUrl);

            if (isTypedNavigation || (originDomain && internal.areCustomUrlSchemesAllowed(originDomain)))
            {
                BrowserUtils.openUrlExternally(targetUrl);
                return true;
            }

            var parentItem = currentWebview ? currentWebview : browser;
            var allowCustomSchemesDialog = PopupUtils.open(Qt.resolvedUrl("../AllowCustomSchemesDialog.qml"), parentItem, {
                url: targetUrl.toString(),
                domain: originDomain ? originDomain : (originUrl ? originUrl.toString() : UrlUtils.extractScheme(targetUrl)),
                showAllowPermanentlyCheckBox: !browser.incognito && originDomain !== ""
            });
            allowCustomSchemesDialog.allow.connect(function(desktopId) {
                BrowserUtils.openUrlWithApp(targetUrl, desktopId, false);
            });
            allowCustomSchemesDialog.allowPermanently.connect(function(desktopId) {
                if (originDomain) {
                    internal.allowCustomUrlSchemes(originDomain, true);
                }
                BrowserUtils.openUrlWithApp(targetUrl, desktopId, true);
            });
            return true;
        }

        property var currentBookmarkOptionsDialog: null
        function addBookmark(url, title, icon, location) {
            if (title === "") title = UrlUtils.removeScheme(url)
            BookmarksModel.add(url, title, icon, "")
            if (location === undefined) location = chrome.bookmarkTogglePlaceHolder
            var properties = {"bookmarkUrl": url, "bookmarkTitle": title}
            internal.currentBookmarkOptionsDialog = PopupUtils.open(Qt.resolvedUrl("BookmarkOptions.qml"),
                                                           location, properties)
        }

        function openCreateShortcutDialog(url, title, icon, allowNewTabOption) {
            if (!url || url.toString().trim().length === 0) {
                return;
            }
            var targetUrl = url;
            if (UrlUtils.isPdfViewerExtensionUrl(url)) {
                targetUrl = url.toString().substr(UrlUtils.getPdfViewerExtensionUrlPrefix().length);
            }
            var dlg = PopupUtils.open(Qt.resolvedUrl("CreateShortcutDialog.qml"), browser, {
                "pageUrl": targetUrl,
                "initialTitle": title || "",
                "iconUrl": icon || "",
                "allowNewTabOption": allowNewTabOption !== false,
                "defaultAddToSystem": true,
                "defaultAddToNewTab": allowNewTabOption !== false && !SiteShortcutsModel.containsUrl(targetUrl)
            });
            if (dlg && dlg.shortcutCreated) {
                dlg.shortcutCreated.connect(function(summaryMessage) {
                    shortcutToast.showMessage(summaryMessage || i18n.tr("Shortcut created"));
                });
            }
        }

        function reloadCurrentTabBypassingCache() {
            if (!currentWebview || currentWebview.url.toString() === "") {
                return;
            }
            if (typeof currentWebview.reloadAndBypassCache === "function") {
                currentWebview.reloadAndBypassCache();
            } else {
                currentWebview.reload();
            }
        }
        
        property var recentDownloads: []
        property var activeOwnedDownloads: []
        property var currentDownloadsDialog: null
        property var currentPrintDialog: null
        property var pendingPdfExports: ({})
        property var pendingPrintJobs: ({})
        property var pendingPreviewPdfs: ({})
        property var activePreviewState: null
        property int nextPdfDownloadId: -1

        function printLayoutKey(cfg) {
            if (!cfg) {
                return "";
            }
            return (cfg.selectionOnly ? "sel" : "page")
                + "|" + (cfg.pageSizeName || "A4")
                + "|" + (cfg.landscape ? "L" : "P");
        }

        function cleanupPrintPreviewState(dlg) {
            var st = activePreviewState;
            if (!st || (dlg && st.dialog !== dlg)) {
                return;
            }
            activePreviewState = null;
            if (st.activeRasterRequestId) {
                BrowserUtils.cancelPdfPreview(st.activeRasterRequestId);
            }
            if (st.currentPreviewDir) {
                BrowserUtils.removeLocalDirectory(st.currentPreviewDir);
            }
            if (st.cachedPdfOwned && st.cachedPdfPath) {
                BrowserUtils.removeLocalFile(st.cachedPdfPath);
            }
            if (st.cachedRemotePdfPath && st.cachedRemotePdfPath !== st.cachedPdfPath) {
                BrowserUtils.removeLocalFile(st.cachedRemotePdfPath);
            }
        }

        function startPreviewRasterize(dlg, seq, pdfPath, owned, cacheKey) {
            var st = activePreviewState;
            if (!st || st.dialog !== dlg || st.seq !== seq) {
                if (owned && pdfPath) {
                    BrowserUtils.removeLocalFile(pdfPath);
                }
                return;
            }
            if (st.cachedPdfOwned && st.cachedPdfPath && st.cachedPdfPath !== pdfPath && st.cachedPdfPath !== st.cachedRemotePdfPath) {
                BrowserUtils.removeLocalFile(st.cachedPdfPath);
            }
            st.cachedPdfPath = pdfPath;
            st.cachedPdfKey = cacheKey;
            st.cachedPdfOwned = !!owned;

            var reqId = BrowserUtils.renderPdfPreviewAsync(pdfPath, 140, 30);
            if (reqId && reqId.length > 0) {
                st.activeRasterRequestId = reqId;
            } else if (dlg) {
                dlg.setPreviewPages([], 0, i18n.tr("Failed to render print preview"));
            }
        }

        function handlePdfPreviewReady(requestId, ok, pageImageUrls, totalPages, previewDir, error) {
            var st = activePreviewState;
            if (!st || st.activeRasterRequestId !== requestId || !st.dialog) {
                if (previewDir) {
                    BrowserUtils.removeLocalDirectory(previewDir);
                }
                return;
            }
            st.activeRasterRequestId = "";
            if (st.currentPreviewDir && st.currentPreviewDir !== previewDir) {
                BrowserUtils.removeLocalDirectory(st.currentPreviewDir);
            }
            st.currentPreviewDir = ok ? (previewDir || "") : "";
            st.dialog.setPreviewPages(
                ok ? (pageImageUrls || []) : [],
                totalPages || 0,
                ok ? "" : (error || i18n.tr("Failed to render print preview"))
            );
        }

        function requestPrintPreview(dlg, previewConfig) {
            var st = activePreviewState;
            if (!st || st.dialog !== dlg || !previewConfig) {
                return;
            }
            var seq = ++st.seq;
            if (st.activeRasterRequestId) {
                BrowserUtils.cancelPdfPreview(st.activeRasterRequestId);
                st.activeRasterRequestId = "";
            }
            var key = printLayoutKey(previewConfig);
            var view = st.view;
            var selData = st.selectionData;
            var wantSel = !!(previewConfig.selectionOnly && selData
                && ((selData.text && selData.text.length > 0) || (selData.html && selData.html.length > 0)));

            if (wantSel) {
                var selTmp = BrowserUtils.createTempPrintPdfPath();
                var okSel = BrowserUtils.renderSelectionToPdf(
                    selTmp,
                    selData.html || "",
                    selData.text || "",
                    (view && view.title) ? view.title : "",
                    st.rawUrl || "",
                    previewConfig.pageSizeName || "A4",
                    !!previewConfig.landscape
                );
                if (okSel) {
                    startPreviewRasterize(dlg, seq, selTmp, true, key);
                } else {
                    BrowserUtils.removeLocalFile(selTmp);
                    dlg.setPreviewPages([], 0, i18n.tr("Failed to render selected text as PDF"));
                }
                return;
            }

            if (st.isPdfDoc && st.localPdfSrc && st.localPdfSrc.length > 0) {
                startPreviewRasterize(dlg, seq, st.localPdfSrc, false, key);
                return;
            }

            if (st.isPdfDoc && st.rawUrl && st.rawUrl.length > 0) {
                if (st.cachedRemotePdfPath && BrowserUtils.fileSize(st.cachedRemotePdfPath) > 0) {
                    startPreviewRasterize(dlg, seq, st.cachedRemotePdfPath, false, key);
                    return;
                }
                var remoteTmp = BrowserUtils.createTempPrintPdfPath();
                fetchRemotePdfToFile(view, st.rawUrl, remoteTmp, function(fetched) {
                    var cur = activePreviewState;
                    if (!cur || cur.dialog !== dlg || cur.seq !== seq) {
                        BrowserUtils.removeLocalFile(remoteTmp);
                        return;
                    }
                    if (fetched && BrowserUtils.fileSize(remoteTmp) > 0) {
                        cur.cachedRemotePdfPath = remoteTmp;
                        startPreviewRasterize(dlg, seq, remoteTmp, false, key);
                        return;
                    }
                    BrowserUtils.removeLocalFile(remoteTmp);
                    if (view && typeof view.printToPdf === "function") {
                        var fbTmp = BrowserUtils.createTempPrintPdfPath();
                        pendingPreviewPdfs[fbTmp] = { "seq": seq, "dialog": dlg, "key": key };
                        view.printToPdf(fbTmp, previewConfig.pageSizeId, previewConfig.orientation);
                    } else {
                        dlg.setPreviewPages([], 0, i18n.tr("Failed to render print preview"));
                    }
                });
                return;
            }

            if (st.cachedPdfPath && st.cachedPdfKey === key && BrowserUtils.fileSize(st.cachedPdfPath) > 0) {
                startPreviewRasterize(dlg, seq, st.cachedPdfPath, st.cachedPdfOwned, key);
                return;
            }

            if (view && typeof view.printToPdf === "function") {
                var pageTmp = BrowserUtils.createTempPrintPdfPath();
                pendingPreviewPdfs[pageTmp] = { "seq": seq, "dialog": dlg, "key": key };
                view.printToPdf(pageTmp, previewConfig.pageSizeId, previewConfig.orientation);
            } else {
                dlg.setPreviewPages([], 0, i18n.tr("Failed to render print preview"));
            }
        }

        function createPdfDownloadProxy(view, targetDir, targetFileName) {
            var did = nextPdfDownloadId--
            var dlProxy = Qt.createQmlObject(
                'import QtQuick; import QtWebEngine; QtObject {' +
                ' property int id: ' + did + ';' +
                ' property url url: "";' +
                ' property string mimeType: "application/pdf";' +
                ' property string downloadDirectory: "";' +
                ' property string downloadFileName: "";' +
                ' property string suggestedFileName: "";' +
                ' property real totalBytes: 0;' +
                ' property real receivedBytes: 0;' +
                ' property int state: WebEngineDownloadRequest.DownloadInProgress;' +
                ' readonly property bool isFinished: state === WebEngineDownloadRequest.DownloadCompleted || state === WebEngineDownloadRequest.DownloadCancelled || state === WebEngineDownloadRequest.DownloadInterrupted;' +
                ' property int interruptReason: WebEngineDownloadRequest.NoReason;' +
                ' property string interruptReasonString: "";' +
                ' property bool isPaused: false;' +
                ' property bool isSavePageDownload: true;' +
                ' property bool incognito: false;' +
                ' property var view: null;' +
                ' function accept() {}' +
                ' function pause() {}' +
                ' function resume() {}' +
                ' function cancel() { state = WebEngineDownloadRequest.DownloadCancelled; interruptReason = WebEngineDownloadRequest.UserCanceled; }' +
                '}', browser, "PdfExportDownloadProxy")
            dlProxy.url = (view && view.url) ? view.url : ""
            dlProxy.downloadDirectory = targetDir || ""
            dlProxy.downloadFileName = targetFileName || ""
            dlProxy.suggestedFileName = targetFileName || ""
            dlProxy.incognito = !!browser.incognito
            dlProxy.view = view || null
            return dlProxy
        }

        function registerCompletedPdfDownload(view, filePath, targetDir, targetFileName) {
            var bytes = BrowserUtils.fileSize(filePath)
            if (bytes <= 0) {
                return false
            }
            var dlProxy = createPdfDownloadProxy(view, targetDir, targetFileName)
            browser.startDownload(dlProxy)
            dlProxy.totalBytes = bytes
            dlProxy.receivedBytes = bytes
            dlProxy.state = WebEngineDownloadRequest.DownloadCompleted
            browser.setDownloadComplete(dlProxy)
            return true
        }

        function saveWebviewAsPdfToTarget(view, target, pageSizeId, orientation, dialogRef) {
            if (!view || !target || !target.filePath) {
                return false
            }
            var dlProxy = createPdfDownloadProxy(view, target.directory, target.fileName)
            pendingPdfExports[target.filePath] = { "proxy": dlProxy, "dialog": dialogRef || null }
            browser.startDownload(dlProxy)

            if (typeof view.printToPdf === "function") {
                if (pageSizeId !== undefined && pageSizeId >= 0 && orientation !== undefined && orientation >= 0) {
                    view.printToPdf(target.filePath, pageSizeId, orientation)
                } else {
                    view.printToPdf(target.filePath)
                }
                return true
            }
            handlePdfPrintingFinished(target.filePath, false)
            return false
        }

        function saveWebviewAsPdf(view) {
            if (!view) {
                return false
            }
            var preferredDir = (view.profile && view.profile.downloadPath) ? view.profile.downloadPath : ""
            var target = BrowserUtils.allocatePdfSaveTarget(view.title || "", view.url || "", preferredDir)
            return saveWebviewAsPdfToTarget(view, target, -1, -1, null)
        }

        function fetchRemotePdfToFile(view, rawUrl, dstPath, callback) {
            if (!view || !rawUrl || !dstPath) {
                callback(false);
                return;
            }
            var js = "(function(){" +
                "try{" +
                "  var xhr = new XMLHttpRequest();" +
                "  xhr.open('GET', " + JSON.stringify(rawUrl) + ", false);" +
                "  xhr.overrideMimeType('text/plain; charset=x-user-defined');" +
                "  xhr.send(null);" +
                "  if (xhr.status >= 200 && xhr.status < 300 && xhr.responseText && xhr.responseText.length > 0) {" +
                "    var txt = xhr.responseText;" +
                "    var chunks = [];" +
                "    for (var i = 0; i < txt.length; i += 8192) {" +
                "      var s = '';" +
                "      var end = Math.min(i + 8192, txt.length);" +
                "      for (var j = i; j < end; ++j) { s += String.fromCharCode(txt.charCodeAt(j) & 0xff); }" +
                "      chunks.push(s);" +
                "    }" +
                "    return btoa(chunks.join(''));" +
                "  }" +
                "}catch(e){}" +
                "return '';" +
                "})()";
            view.runJavaScript(js, function(b64) {
                if (typeof b64 === "string" && b64.length > 0 && BrowserUtils.writeBase64File(dstPath, b64)) {
                    callback(true);
                } else {
                    callback(false);
                }
            });
        }

        function executePrintJob(view, isPdfDoc, rawUrl, jobConfig, dialog, selectionData) {
            if (!view || !jobConfig) {
                if (dialog) {
                    dialog.setStatus(i18n.tr("Nothing to print"), true);
                }
                return;
            }

            var localPdfSrc = isPdfDoc ? BrowserUtils.localFilePathFromUrl(UrlUtils.urlFromString(rawUrl)) : "";
            var jobTitle = (view.title && view.title.length > 0) ? view.title : (rawUrl || i18n.tr("Document"));
            var printSelectionOnly = !!(jobConfig.selectionOnly && selectionData
                && ((selectionData.text && selectionData.text.length > 0)
                    || (selectionData.html && selectionData.html.length > 0)));
            var jobLayoutKey = printLayoutKey(jobConfig);
            var reusablePreviewPdf = (activePreviewState
                && activePreviewState.dialog === dialog
                && activePreviewState.cachedPdfKey === jobLayoutKey
                && activePreviewState.cachedPdfPath
                && BrowserUtils.fileSize(activePreviewState.cachedPdfPath) > 0)
                ? activePreviewState.cachedPdfPath : "";

            if (jobConfig.saveAsPdf) {
                var target = BrowserUtils.resolvePdfDestinationPath(jobConfig.directory || "", jobConfig.fileName || "document.pdf");
                if (!target || !target.filePath) {
                    if (dialog) dialog.setStatus(i18n.tr("Invalid output file path"), true);
                    return;
                }
                var selectedPagesCsv = (jobConfig.selectedPagesCsv && String(jobConfig.selectedPagesCsv).trim().length > 0)
                    ? String(jobConfig.selectedPagesCsv).trim() : "";
                if (reusablePreviewPdf.length > 0) {
                    var wrotePreview = selectedPagesCsv.length > 0
                        ? BrowserUtils.extractPdfPages(reusablePreviewPdf, target.filePath, selectedPagesCsv)
                        : BrowserUtils.copyLocalFile(reusablePreviewPdf, target.filePath);
                    if (wrotePreview) {
                        registerCompletedPdfDownload(view, target.filePath, target.directory, target.fileName);
                        if (dialog) dialog.finishSuccess();
                        return;
                    }
                }
                if (printSelectionOnly) {
                    var rendered = BrowserUtils.renderSelectionToPdf(
                        target.filePath,
                        selectionData.html || "",
                        selectionData.text || "",
                        view.title || "",
                        rawUrl || "",
                        jobConfig.pageSizeName || "A4",
                        !!jobConfig.landscape
                    );
                    if (rendered) {
                        registerCompletedPdfDownload(view, target.filePath, target.directory, target.fileName);
                        if (dialog) dialog.finishSuccess();
                    } else if (dialog) {
                        dialog.setStatus(i18n.tr("Failed to render selected text as PDF"), true);
                    }
                    return;
                }
                if (localPdfSrc.length > 0) {
                    var copied = BrowserUtils.copyLocalFile(localPdfSrc, target.filePath);
                    if (copied) {
                        registerCompletedPdfDownload(view, target.filePath, target.directory, target.fileName);
                        if (dialog) dialog.finishSuccess();
                    } else if (dialog) {
                        dialog.setStatus(i18n.tr("Failed to save PDF file"), true);
                    }
                    return;
                }
                if (isPdfDoc && rawUrl.length > 0) {
                    fetchRemotePdfToFile(view, rawUrl, target.filePath, function(fetched) {
                        if (fetched) {
                            registerCompletedPdfDownload(view, target.filePath, target.directory, target.fileName);
                            if (dialog) dialog.finishSuccess();
                        } else {
                            saveWebviewAsPdfToTarget(view, target, jobConfig.pageSizeId, jobConfig.orientation, dialog);
                        }
                    });
                    return;
                }
                saveWebviewAsPdfToTarget(view, target, jobConfig.pageSizeId, jobConfig.orientation, dialog);
                return;
            }

            // Physical CUPS printer path
            var printOpts = {
                "copies": jobConfig.copies || 1,
                "pageSize": jobConfig.pageSizeName || "A4",
                "landscape": !!jobConfig.landscape,
                "pageRanges": jobConfig.pageRanges || "",
                "duplex": !!jobConfig.duplex
            };

            function submitPreparedPdf(pdfFilePath, deleteAfter) {
                var res = BrowserUtils.printPdfFileToPrinter(jobConfig.printerName, pdfFilePath, jobTitle, printOpts);
                if (deleteAfter) {
                    BrowserUtils.removeLocalFile(pdfFilePath);
                }
                if (res && res.ok) {
                    if (dialog) dialog.finishSuccess();
                } else if (dialog) {
                    dialog.setStatus((res && res.error) ? res.error : i18n.tr("Failed to print document"), true);
                }
            }

            if (reusablePreviewPdf.length > 0) {
                submitPreparedPdf(reusablePreviewPdf, false);
                return;
            }

            if (printSelectionOnly) {
                var selTempPath = BrowserUtils.createTempPrintPdfPath();
                var okSel = BrowserUtils.renderSelectionToPdf(
                    selTempPath,
                    selectionData.html || "",
                    selectionData.text || "",
                    view.title || "",
                    rawUrl || "",
                    jobConfig.pageSizeName || "A4",
                    !!jobConfig.landscape
                );
                if (okSel) {
                    submitPreparedPdf(selTempPath, true);
                } else if (dialog) {
                    dialog.setStatus(i18n.tr("Failed to render selected text as PDF"), true);
                }
                return;
            }

            if (localPdfSrc.length > 0) {
                submitPreparedPdf(localPdfSrc, false);
                return;
            }

            var tempPath = BrowserUtils.createTempPrintPdfPath();
            if (isPdfDoc && rawUrl.length > 0) {
                fetchRemotePdfToFile(view, rawUrl, tempPath, function(fetched) {
                    if (fetched) {
                        submitPreparedPdf(tempPath, true);
                    } else {
                        pendingPrintJobs[tempPath] = {
                            "printerName": jobConfig.printerName,
                            "jobTitle": jobTitle,
                            "options": printOpts,
                            "dialog": dialog || null
                        };
                        view.printToPdf(tempPath, jobConfig.pageSizeId, jobConfig.orientation);
                    }
                });
                return;
            }

            pendingPrintJobs[tempPath] = {
                "printerName": jobConfig.printerName,
                "jobTitle": jobTitle,
                "options": printOpts,
                "dialog": dialog || null
            };
            view.printToPdf(tempPath, jobConfig.pageSizeId, jobConfig.orientation);
        }

        function openPrintDialog(targetView, preferSelection, fallbackSelectedText) {
            if (!targetView || (currentPrintDialog && currentPrintDialog.visible)) {
                return;
            }
            var rawUrl = UrlUtils.isPdfViewerExtensionUrl(targetView.url)
                ? targetView.url.toString().substr(UrlUtils.getPdfViewerExtensionUrlPrefix().length)
                : (targetView.url ? targetView.url.toString() : "");
            if (!rawUrl) {
                return;
            }

            function showDialog(isPdfDoc, selectionData) {
                if (currentPrintDialog && currentPrintDialog.visible) {
                    return;
                }
                var selText = (selectionData && selectionData.text) ? String(selectionData.text) : "";
                var selHtml = (selectionData && selectionData.html) ? String(selectionData.html) : "";
                if (selText.trim().length === 0 && fallbackSelectedText && String(fallbackSelectedText).trim().length > 0) {
                    selText = String(fallbackSelectedText);
                }
                var hasSel = selText.trim().length > 0;
                var collapsedPreview = hasSel ? selText.replace(/\s+/g, " ").trim() : "";
                if (collapsedPreview.length > 220) {
                    collapsedPreview = collapsedPreview.substring(0, 220) + "…";
                }
                var effectiveSelData = hasSel ? { "text": selText, "html": selHtml } : null;

                var preferredDir = (targetView.profile && targetView.profile.downloadPath) ? targetView.profile.downloadPath : "";
                var target = BrowserUtils.allocatePdfSaveTarget(targetView.title || "", UrlUtils.urlFromString(rawUrl), preferredDir);
                var printers = BrowserUtils.listPrinters();
                var dlg = PopupUtils.open(Qt.resolvedUrl("../PrintDialog.qml"), targetView, {
                    "documentTitle": targetView.title || "",
                    "documentUrl": rawUrl,
                    "isPdfDocument": !!isPdfDoc,
                    "hasSelection": hasSel,
                    "selectionOnly": !!preferSelection && hasSel,
                    "selectedTextPreview": collapsedPreview,
                    "printers": printers,
                    "suggestedDirectory": target ? (target.directory || "") : "",
                    "suggestedFileName": target ? (target.fileName || "document.pdf") : "document.pdf"
                });
                currentPrintDialog = dlg;
                cleanupPrintPreviewState(null);
                activePreviewState = {
                    "dialog": dlg,
                    "view": targetView,
                    "isPdfDoc": !!isPdfDoc,
                    "rawUrl": rawUrl,
                    "localPdfSrc": isPdfDoc ? BrowserUtils.localFilePathFromUrl(UrlUtils.urlFromString(rawUrl)) : "",
                    "selectionData": effectiveSelData,
                    "seq": 0,
                    "activeRasterRequestId": "",
                    "currentPreviewDir": "",
                    "cachedPdfPath": "",
                    "cachedPdfKey": "",
                    "cachedPdfOwned": false,
                    "cachedRemotePdfPath": ""
                };
                var clearRef = function() {
                    cleanupPrintPreviewState(dlg);
                    if (currentPrintDialog === dlg) {
                        currentPrintDialog = null;
                    }
                };
                dlg.Component.destruction.connect(clearRef);
                dlg.cancelled.connect(clearRef);
                dlg.visibleChanged.connect(function() {
                    if (!dlg.visible) {
                        clearRef();
                    }
                });
                dlg.previewRequested.connect(function(previewConfig) {
                    requestPrintPreview(dlg, previewConfig);
                });
                dlg.printSubmitted.connect(function(jobConfig) {
                    executePrintJob(targetView, !!isPdfDoc, rawUrl, jobConfig, dlg, effectiveSelData);
                });
            }

            if (UrlUtils.isPdfViewerExtensionUrl(targetView.url) || rawUrl.toLowerCase().endsWith(".pdf")) {
                showDialog(true, null);
                return;
            }

            var probeJs = "(function(){" +
                "var ct = document.querySelector('embed[type=\"application/x-google-chrome-pdf\"]') ? 'application/pdf' : (document.contentType || '');" +
                "var txt = ''; var html = '';" +
                "try {" +
                "  var sel = window.getSelection();" +
                "  if (sel && sel.rangeCount > 0 && !sel.isCollapsed) {" +
                "    txt = sel.toString() || '';" +
                "    var wrap = document.createElement('div');" +
                "    for (var i = 0; i < sel.rangeCount; ++i) { wrap.appendChild(sel.getRangeAt(i).cloneContents()); }" +
                "    html = wrap.innerHTML || '';" +
                "  }" +
                "  if (!txt) {" +
                "    var ae = document.activeElement;" +
                "    if (ae && (ae.tagName === 'TEXTAREA' || (ae.tagName === 'INPUT' && /^(text|search|url|email|tel)$/i.test(ae.type || 'text')))) {" +
                "      var s = ae.selectionStart || 0, e = ae.selectionEnd || 0;" +
                "      if (e > s) { txt = (ae.value || '').substring(s, e); }" +
                "    }" +
                "  }" +
                "} catch (err) {}" +
                "return JSON.stringify({ contentType: ct, text: txt, html: html });" +
                "})()";

            targetView.runJavaScript(probeJs, function(rawJson) {
                var parsed = null;
                try {
                    parsed = (typeof rawJson === "string") ? JSON.parse(rawJson) : rawJson;
                } catch (e) {}
                var contentType = (parsed && typeof parsed.contentType === "string") ? parsed.contentType : "";
                var selData = parsed ? { "text": parsed.text || "", "html": parsed.html || "" } : null;
                showDialog(contentType === "application/pdf", selData);
            });
        }

        function handlePdfPrintingFinished(filePath, success) {
            if (filePath && Object.prototype.hasOwnProperty.call(pendingPreviewPdfs, filePath)) {
                var prevEntry = pendingPreviewPdfs[filePath];
                delete pendingPreviewPdfs[filePath];
                var st = activePreviewState;
                if (!st || !prevEntry || st.dialog !== prevEntry.dialog || st.seq !== prevEntry.seq) {
                    BrowserUtils.removeLocalFile(filePath);
                    return true;
                }
                if (!success || BrowserUtils.fileSize(filePath) <= 0) {
                    BrowserUtils.removeLocalFile(filePath);
                    if (prevEntry.dialog) {
                        prevEntry.dialog.setPreviewPages([], 0, i18n.tr("Failed to render print preview"));
                    }
                    return true;
                }
                startPreviewRasterize(prevEntry.dialog, prevEntry.seq, filePath, true, prevEntry.key);
                return true;
            }

            if (filePath && Object.prototype.hasOwnProperty.call(pendingPrintJobs, filePath)) {
                var job = pendingPrintJobs[filePath];
                delete pendingPrintJobs[filePath];
                var dlg = job ? job.dialog : null;
                if (!success || BrowserUtils.fileSize(filePath) <= 0) {
                    BrowserUtils.removeLocalFile(filePath);
                    if (dlg) {
                        dlg.setStatus(i18n.tr("Failed to render page for printing"), true);
                    }
                    return true;
                }
                var res = BrowserUtils.printPdfFileToPrinter(job.printerName, filePath, job.jobTitle, job.options);
                BrowserUtils.removeLocalFile(filePath);
                if (res && res.ok) {
                    if (dlg) dlg.finishSuccess();
                } else if (dlg) {
                    dlg.setStatus((res && res.error) ? res.error : i18n.tr("Failed to submit print job"), true);
                }
                return true;
            }

            if (!filePath || !Object.prototype.hasOwnProperty.call(pendingPdfExports, filePath)) {
                return false
            }
            var entry = pendingPdfExports[filePath]
            delete pendingPdfExports[filePath]
            var dlProxy = entry ? entry.proxy : null
            var exportDlg = entry ? entry.dialog : null
            if (!dlProxy) {
                if (exportDlg) {
                    if (success) exportDlg.finishSuccess()
                    else exportDlg.setStatus(i18n.tr("Failed to save PDF"), true)
                }
                return true
            }
            if (dlProxy.state === WebEngineDownloadRequest.DownloadCancelled) {
                BrowserUtils.removeLocalFile(filePath)
                browser.setDownloadComplete(dlProxy)
                if (exportDlg) exportDlg.finishSuccess()
                return true
            }
            var bytes = success ? BrowserUtils.fileSize(filePath) : 0
            if (success && bytes > 0) {
                dlProxy.totalBytes = bytes
                dlProxy.receivedBytes = bytes
                dlProxy.state = WebEngineDownloadRequest.DownloadCompleted
                if (exportDlg) exportDlg.finishSuccess()
            } else {
                BrowserUtils.removeLocalFile(filePath)
                dlProxy.interruptReason = WebEngineDownloadRequest.FileFailed
                dlProxy.interruptReasonString = i18n.tr("Failed to save PDF")
                dlProxy.state = WebEngineDownloadRequest.DownloadInterrupted
                if (exportDlg) exportDlg.setStatus(i18n.tr("Failed to save PDF"), true)
            }
            browser.setDownloadComplete(dlProxy)
            return true
        }

        function ownsWebview(view) {
            if (!view) {
                return false
            }
            for (var i = 0; i < tabsModel.count; i++) {
                var tab = tabsModel.get(i)
                if (tab && tab.webview === view) {
                    return true
                }
            }
            return false
        }

        function toggleDownloadsDialog(caller) {
            if (internal.currentDownloadsDialog) {
                PopupUtils.close(internal.currentDownloadsDialog)
                internal.currentDownloadsDialog = null
            } else {
                showDownloadsDialog(caller)
            }
        }

        function showDownloadsDialog(caller) {
            if (!internal.currentDownloadsDialog) {
                chrome.downloadNotify = false
                if (caller === undefined) caller = chrome.downloadsButtonPlaceHolder
                var properties = {"downloadsList": recentDownloads}

                var dialog = PopupUtils.open(Qt.resolvedUrl("../DownloadsDialog.qml"),
                                             caller, properties)
                internal.currentDownloadsDialog = dialog
                if (dialog) {
                    dialog.Component.destruction.connect(function() {
                        if (internal.currentDownloadsDialog === dialog) {
                            internal.currentDownloadsDialog = null
                        }
                    })
                }
            }
        }

        function addNewDownload(download) {
            recentDownloads.unshift(download)
            chrome.showDownloadButton = Qt.binding(
                                        function(){
                                            if (browser.wide) {
                                                return true;
                                            } else {
                                                if (internal.currentDownloadsDialog) {
                                                    if (internal.currentDownloadsDialog.isEmpty) {
                                                        return false;
                                                    } else {
                                                        return true;
                                                    }
                                                } else {
                                                    if (recentDownloads.length > 0) {
                                                        return true;
                                                    } else {
                                                        return false;
                                                    }
                                                }
                                            }
                                        })
            if (internal.currentDownloadsDialog) {
                internal.currentDownloadsDialog.downloadsList = recentDownloads.slice()
            }
        }
    }

    Connections {
        target: internal.currentDownloadsDialog

        function onShowDownloadsPage() { showDownloadsPage() }
    }

    // Work around https://launchpad.net/bugs/1502675 by delaying the switch to
    // the next tab for a fraction of a second to avoid a black flash.
    Timer {
        id: delayedTabSwitcher
        interval: 50
        onTriggered: internal.switchToTab(internal.nextTabIndex, false)
    }

    Connections {
        target: tabsModel
        function onCurrentTabChanged() {
            chrome.findInPageMode = false
            internal.resetFocus()
        }
    }

    // TODO: internationalize non-standard key sequences?

    // Ctrl+Tab or Ctrl+PageDown: cycle through open tabs
    Shortcut {
        sequences: [ StandardKey.NextChild ]
        enabled: contentsContainer.visible || recentView.visible
        onActivated: internal.switchToNextTab()
    }
    Shortcut {
        sequence: "Ctrl+PgDown"
        enabled: contentsContainer.visible || recentView.visible
        onActivated: internal.switchToNextTab()
    }

    // Ctrl+Shift+Tab or Ctrl+PageUp: cycle through open tabs in reverse order
    Shortcut {
        sequences: [ StandardKey.PreviousChild ]
        enabled: contentsContainer.visible || recentView.visible
        onActivated: internal.switchToPreviousTab()
    }
    Shortcut {
        sequence: "Ctrl+Shift+Tab"
        enabled: contentsContainer.visible || recentView.visible
        onActivated: internal.switchToPreviousTab()
    }
    Shortcut {
        sequence: "Ctrl+PgUp"
        enabled: contentsContainer.visible || recentView.visible
        onActivated: internal.switchToPreviousTab()
    }

    // Ctrl+W or Ctrl+F4: Close the current tab
    Shortcut {
        sequences: [ StandardKey.Close ]
        enabled: contentsContainer.visible || recentView.visible
        onActivated: internal.closeCurrentTab()
    }
    Shortcut {
        sequence: "Ctrl+F4"
        enabled: contentsContainer.visible || recentView.visible
        onActivated: internal.closeCurrentTab()
    }

    // Ctrl+Shift+W or Ctrl+Shift+T: Undo close tab
    Shortcut {
        sequence: "Ctrl+Shift+W"
        enabled: contentsContainer.visible || recentView.visible
        onActivated: internal.undoCloseTab()
    }
    Shortcut {
        sequence: "Ctrl+Shift+T"
        enabled: contentsContainer.visible || recentView.visible
        onActivated: internal.undoCloseTab()
    }

    // Ctrl+T: Open a new Tab
    Shortcut {
        sequence: StandardKey.AddTab
        enabled: contentsContainer.visible || recentView.visible ||
                 bookmarksViewLoader.active || historyViewLoader.active
        onActivated: {
            internal.openUrlInNewTab("", true)
            if (recentView.visible) recentView.reset()
            bookmarksViewLoader.active = false
            historyViewLoader.active = false
        }
    }

    // F6 or Ctrl+L or Alt+D: Select the content in the address bar
    Shortcut {
        sequence: "F6"
        enabled: contentsContainer.visible
        onActivated: internal.focusAddressBar(true)
    }
    Shortcut {
        sequence: "Ctrl+L"
        enabled: contentsContainer.visible
        onActivated: internal.focusAddressBar(true)
    }
    Shortcut {
        sequence: "Alt+D"
        enabled: contentsContainer.visible
        onActivated: internal.focusAddressBar(true)
    }

    // Ctrl+D: Toggle bookmarked state on current Tab
    Shortcut {
        sequence: "Ctrl+D"
        enabled: contentsContainer.visible && !newTabViewLoader.active
        onActivated: {
            if (internal.currentBookmarkOptionsDialog) {
                internal.currentBookmarkOptionsDialog.hide()
            } else if (currentWebview) {
                if (BookmarksModel.contains(currentWebview.url)) {
                    BookmarksModel.remove(currentWebview.url)
                } else {
                    internal.addBookmark(currentWebview.url, currentWebview.title, currentWebview.icon)
                }
            }
        }
    }

    // Ctrl+H: Show History
    Shortcut {
        sequence: "Ctrl+H"
        enabled: contentsContainer.visible
        onActivated: historyViewLoader.active = true
    }

    // Ctrl+Shift+O: Show Bookmarks
    Shortcut {
        sequence: "Ctrl+Shift+O"
        enabled: contentsContainer.visible
        onActivated: bookmarksViewLoader.active = true
    }

    // Alt+← or Backspace: Goes to the previous page in history
    Shortcut {
        sequences: [ StandardKey.Back ]
        enabled: contentsContainer.visible
        onActivated: internal.historyGoBack()
    }

    // Alt+→ or Shift+Backspace: Goes to the next page in history
    Shortcut {
        sequences: [ StandardKey.Forward ]
        enabled: contentsContainer.visible
        onActivated: internal.historyGoForward()
    }

    // F5 or Ctrl+R: Reload current Tab
    Shortcut {
        sequence: "Ctrl+R"
        enabled: contentsContainer.visible
        onActivated: if (currentWebview) currentWebview.reload()
    }
    Shortcut {
        sequence: "F5"
        enabled: contentsContainer.visible
        onActivated: if (currentWebview) currentWebview.reload()
    }

    // Ctrl+Shift+R, Ctrl+F5, Shift+F5: Hard reload current Tab bypassing HTTP cache
    Shortcut {
        sequence: "Ctrl+Shift+R"
        enabled: contentsContainer.visible
        onActivated: internal.reloadCurrentTabBypassingCache()
    }
    Shortcut {
        sequence: "Ctrl+F5"
        enabled: contentsContainer.visible
        onActivated: internal.reloadCurrentTabBypassingCache()
    }
    Shortcut {
        sequence: "Shift+F5"
        enabled: contentsContainer.visible
        onActivated: internal.reloadCurrentTabBypassingCache()
    }

    // Ctrl+P: Print current page or PDF
    Shortcut {
        sequences: [ StandardKey.Print ]
        enabled: contentsContainer.visible && !newTabViewLoader.active && currentWebview && currentWebview.url.toString() !== ""
        onActivated: internal.openPrintDialog(currentWebview)
    }

    // Ctrl+F: Find in Page
    Shortcut {
        sequences: [ StandardKey.Find ]
        enabled: contentsContainer.visible && !newTabViewLoader.active
        onActivated: chrome.findInPageMode = true
    }

    // Ctrl+J: Toggle downloads page
    Shortcut {
        sequence: "Ctrl+J"
        enabled: chrome.visible
        onActivated: downloadsViewLoader.active = !downloadsViewLoader.active
    }

    // Ctrl+G: Find next
    Shortcut {
        sequences: [ StandardKey.FindNext ]
        enabled: currentWebview && chrome.findInPageMode
        onActivated: currentWebview.findController.next()
    }

    // Ctrl+Shift+G: Find previous
    Shortcut {
        sequences: [ StandardKey.FindPrevious ]
        enabled: currentWebview && chrome.findInPageMode
        onActivated: currentWebview.findController.previous()
    }

    // Ctrl+Plus: zoom in
    Shortcut {
        sequences: [ StandardKey.ZoomIn ]
        enabled: currentWebview
        onActivated: currentWebview.zoomController.zoomIn()
    }
    // For improved compatibility with qwerty-based keyboard layouts, where "="
    // and "+" are on the same key (see https://launchpad.net/bugs/1624381):
    Shortcut {
        sequence: "Ctrl+="
        enabled: currentWebview
        onActivated: currentWebview.zoomController.zoomIn()
    }

    // Ctrl+Minus: zoom out
    Shortcut {
        sequences: [ StandardKey.ZoomOut ]
        enabled: currentWebview
        onActivated: currentWebview.zoomController.zoomOut()
    }
    // For improved compatibility with qwerty-based keyboard layouts, where "-"
    // and "_" are on the same key (see https://launchpad.net/bugs/1624381):
    Shortcut {
        sequence: "Ctrl+_"
        enabled: currentWebview
        onActivated: currentWebview.zoomController.zoomOut()
    }

    // Ctrl+0: reset zoom factor to default
    Shortcut {
        sequence: "Ctrl+0"
        enabled: currentWebview
        onActivated: currentWebview.zoomController.resetSaveFit()
    }

    Loader {
        id: contentHandlerLoader
        source: "../ContentHandler.qml"
        asynchronous: true
    }

    Connections {
        target: contentHandlerLoader.item
        function onExportFromDownloads(transfer, mimetypeFilter, multiSelect) {
            downloadsViewLoader.loadSynchronously();
            // export from downloads
            downloadsViewLoader.item.mimetypeFilter = mimetypeFilter
            downloadsViewLoader.item.activeTransfer = transfer
            downloadsViewLoader.item.multiSelect = multiSelect
            downloadsViewLoader.item.pickingMode = true
        }
    }

    Loader {
        id: contentExportLoader
        source: "../ContentExportDialog.qml"
        asynchronous: true
    }

    Connections {
        target: contentExportLoader.item

        function onPreview(url) {
            if (internal.currentDownloadsDialog) {
                PopupUtils.close(internal.currentDownloadsDialog)
                internal.currentDownloadsDialog = null
            }
            downloadsViewLoader.active = false
            internal.navigateCurrentTab(url);
            chrome.syncTabUrl(url);
        }
    }

    Loader {
        id: downloadDialogLoader
        source: "ContentDownloadDialog.qml"
        asynchronous: true
    }

    function showDownloadsPage() {
        downloadsViewLoader.active = true
        return downloadsViewLoader.item
    }

    function startDownload(download) {

        var downloadIdDataBase = Common.ActiveDownloadsSingleton.downloadIdPrefixOfCurrentSession.concat(download.id)

        // check if the ID has already been added
        if ( Common.ActiveDownloadsSingleton.currentDownloads[downloadIdDataBase] === download )
        {
           console.log("the download id " + downloadIdDataBase + " has already been added.")
           return
        }

        console.log("adding download with id " + downloadIdDataBase)
        Common.ActiveDownloadsSingleton.currentDownloads[downloadIdDataBase] = download
        internal.activeOwnedDownloads.push(download)
        DownloadsModel.add(downloadIdDataBase, (download.url.toString().indexOf("file://%1/pdf_tmp".arg(cacheLocation)) === 0) ? "" : download.url, `${download.downloadDirectory}/${download.downloadFileName}`, download.mimeType, incognito)

        internal.addNewDownload(download)
        internal.showDownloadsDialog()
    }

    function setDownloadComplete(download) {

        var downloadIdDataBase = Common.ActiveDownloadsSingleton.downloadIdPrefixOfCurrentSession.concat(download.id)

        if ( Common.ActiveDownloadsSingleton.currentDownloads[downloadIdDataBase] !== download )
        {
            console.log("the download id " + downloadIdDataBase + " is not in the current downloads.")
            return
        }

        if (download.state === WebEngineDownloadRequest.DownloadCancelled) {
            console.log("download with id " + downloadIdDataBase + " was cancelled.")
            DownloadsModel.cancelDownload(downloadIdDataBase)
            delete Common.ActiveDownloadsSingleton.currentDownloads[downloadIdDataBase]
            return
        }

        console.log("download with id " + downloadIdDataBase + " is complete.")

        DownloadsModel.setComplete(downloadIdDataBase, true)

        if (download.state === WebEngineDownloadRequest.DownloadInterrupted)
        {
          DownloadsModel.setError(downloadIdDataBase, download.interruptReasonString)
        }

        delete Common.ActiveDownloadsSingleton.currentDownloads[downloadIdDataBase]

        if (!internal.currentDownloadsDialog) {
            chrome.downloadNotify = true
        }
    }

    Connections {
        target: DownloadsModel

        function onDownloadCancellationRequested(downloadId) {
            var dl = Common.ActiveDownloadsSingleton.currentDownloads[downloadId]
            if (dl && !dl.isFinished) {
                dl.cancel()
            }
        }
    }

    property var remoteDownloads: ({})

    Connections {
        target: TabHostClient

        function onRemoteTabAttached(tabId, insertIndex, makeActive, state) {
            if (!TabHostClient.enabled || tabId <= 0) {
                return;
            }
            var attachState = state ? Object.assign({}, state) : ({});
            attachState.attachTabId = tabId;
            attachState.incognito = !!browser.incognito;
            var attached = restoreTransferredTab(attachState, insertIndex);
            if (attached && makeActive) {
                var idx = tabsModel.indexOf(attached);
                if (idx >= 0) {
                    tabsModel.currentIndex = idx;
                }
            }
        }

        function onDownloadRequested(payload) {
            if (!TabHostClient.enabled || !payload || !payload.downloadId || !!payload.incognito !== !!browser.incognito) {
                return;
            }
            var did = payload.downloadId;
            var dlProxy = Qt.createQmlObject(
                'import QtQuick; import QtWebEngine; QtObject {' +
                ' property int id: ' + did + ';' +
                ' property var hostClient: null;' +
                ' property url url: "";' +
                ' property string mimeType: "";' +
                ' property string downloadDirectory: "";' +
                ' property string downloadFileName: "";' +
                ' property string suggestedFileName: "";' +
                ' property real totalBytes: 0;' +
                ' property real receivedBytes: 0;' +
                ' property int state: WebEngineDownloadRequest.DownloadInProgress;' +
                ' readonly property bool isFinished: state === WebEngineDownloadRequest.DownloadCompleted || state === WebEngineDownloadRequest.DownloadCancelled || state === WebEngineDownloadRequest.DownloadInterrupted;' +
                ' property int interruptReason: WebEngineDownloadRequest.NoReason;' +
                ' property string interruptReasonString: "";' +
                ' property bool isPaused: false;' +
                ' property bool isSavePageDownload: false;' +
                ' property bool incognito: false;' +
                ' property var view: null;' +
                ' function accept() { if (hostClient) hostClient.downloadAction(id, "accept", downloadDirectory, downloadFileName); }' +
                ' function pause() { isPaused = true; if (hostClient) hostClient.downloadAction(id, "pause"); }' +
                ' function resume() { isPaused = false; if (hostClient) hostClient.downloadAction(id, "resume"); }' +
                ' function cancel() { state = WebEngineDownloadRequest.DownloadCancelled; interruptReason = WebEngineDownloadRequest.UserCanceled; if (hostClient) hostClient.downloadAction(id, "cancel"); }' +
                '}', browser, "RemoteDownloadProxy");
            dlProxy.hostClient = TabHostClient;
            dlProxy.url = payload.url || "";
            dlProxy.mimeType = payload.mimeType || "";
            dlProxy.downloadDirectory = payload.downloadDirectory || DownloadsModel.downloadsDirectory || "";
            dlProxy.downloadFileName = payload.downloadFileName || "";
            dlProxy.suggestedFileName = payload.suggestedFileName || "";
            dlProxy.totalBytes = payload.totalBytes || 0;
            dlProxy.isSavePageDownload = !!payload.isSavePageDownload;
            dlProxy.incognito = !!payload.incognito;

            var sourceView = currentWebview;
            if (payload.tabId && payload.tabId > 0) {
                for (var i = 0; i < tabsModel.count; ++i) {
                    var t = tabsModel.get(i);
                    if (t && t.webview && t.webview.tabId === payload.tabId) {
                        sourceView = t.webview;
                        break;
                    }
                }
            }
            dlProxy.view = sourceView;
            remoteDownloads[did] = dlProxy;
            dlProxy.accept();
            browser.startDownload(dlProxy);
        }

        function onDownloadUpdated(payload) {
            if (!payload || !payload.downloadId) {
                return;
            }
            var p = remoteDownloads[payload.downloadId];
            if (!p) {
                return;
            }
            p.receivedBytes = payload.receivedBytes || 0;
            p.totalBytes = payload.totalBytes || 0;
            if (payload.downloadDirectory) p.downloadDirectory = payload.downloadDirectory;
            if (payload.downloadFileName) p.downloadFileName = payload.downloadFileName;
            if (payload.interruptReason !== undefined) p.interruptReason = payload.interruptReason;
            if (payload.interruptReasonString !== undefined) p.interruptReasonString = payload.interruptReasonString;
            if (payload.isPaused !== undefined) p.isPaused = !!payload.isPaused;
            if (payload.state !== undefined) p.state = payload.state;
            if (p.isFinished) {
                delete remoteDownloads[payload.downloadId];
                browser.setDownloadComplete(p);
            }
        }

        function onPdfPrintingFinished(tabId, filePath, success) {
            internal.handlePdfPrintingFinished(filePath, success);
        }
    }

    Connections {

        target: currentWebview ? currentWebview.context : null

        function onDownloadRequested(download) {
            var downloadIdDataBase = Common.ActiveDownloadsSingleton.downloadIdPrefixOfCurrentSession.concat(download.id)
            if (Common.ActiveDownloadsSingleton.currentDownloads[downloadIdDataBase] === download) {
                return
            }

            var sourceView = download.view
            if (sourceView) {
                if (!internal.ownsWebview(sourceView)) {
                    return
                }
            } else if (thisWindow && !thisWindow.active && Qt.application.active) {
                return
            }

            var targetView = sourceView ? sourceView : currentWebview
            if (!targetView) {
                return
            }

            if (targetView.url.toString().match(/^view-source:/i)) {
                console.log(incognito ? "a download was rejected" : "a download was rejected with url %1".arg(download.url));
                return;
            }

            // already downloaded item
            if ((download.url.toString().indexOf("file://%1".arg(targetView.profile.downloadPath)) === 0) && FileOperations.extension(download.downloadFileName) !== "mhtml" ) {
               console.log(incognito ? "download rejected (item has already been downloaded)" : "download rejected (%1 has already been downloaded)".arg(download.url));
               if (typeof targetView.showMessage === "function") {
                   targetView.showMessage(i18n.tr("the file is already in the downloads folder."))
               } else if (currentWebview) {
                   currentWebview.showMessage(i18n.tr("the file is already in the downloads folder."))
               }
               return;
            }

            console.log(`a download was requested with path ${download.downloadDirectory}/${download.downloadFileName}`)
            download.accept();
            browser.startDownload(download);
        }

        function onDownloadFinished(download) {
            var ownedIndex = internal.activeOwnedDownloads.indexOf(download)
            if (ownedIndex === -1) {
                return
            }
            internal.activeOwnedDownloads.splice(ownedIndex, 1)

            console.log(incognito? "download finished" : `a download was finished with path ${download.downloadDirectory}/${download.downloadFileName}.`);
            browser.setDownloadComplete(download);

            // delete pdf in cache / close the tab
            if (download.url.toString().indexOf("file://%1/pdf_tmp".arg(cacheLocation)) === 0) {
              FileOperations.remove(download.url);
              internal.closeTabsWithUrl(download.url);
            }
        }
    }

    Connections {
        target: settings
        function onZoomFactorChanged() { DomainSettingsModel.defaultZoomFactor = settings.zoomFactor }
        function onDomainWhiteListModeChanged() { DomainPermissionsModel.whiteListMode = settings.domainWhiteListMode }
        function onSetDesktopModeChanged() {
            if (!settings.setDesktopMode) {
                if (settings.zoomFactor < 1.0) {
                    settings.zoomFactor = 1.0;
                }
                if (currentWebview) {
                    if (currentWebview.zoomFactor < 1.0) {
                        currentWebview.zoomFactor = 1.0;
                    }
                    if (currentWebview.zoomController) {
                        currentWebview.zoomController.resetSaveFit();
                    }
                }
            }
            browser.syncDesktopMode();
            if (settings.setDesktopMode && tabsModel.count === 0 &&
                (!browser.thisWindow || !browser.thisWindow.isClosing)) {
                internal.openUrlInNewTab(internal.homepageUrl(), true);
                recentView.reset();
                return;
            }
            if (currentWebview) {
                if (settings.setDesktopMode && currentWebview.url) {
                    var u = currentWebview.url.toString();
                    var targetUrl = u.replace(/^(https?:\/\/)(?:([a-z]{2,3})\.)?m\./i, function(match, proto, lang) {
                        return lang ? (proto + lang + ".") : proto;
                    });
                    if (targetUrl !== u) {
                        currentWebview.url = targetUrl;
                        return;
                    }
                }
                currentWebview.reload();
            }
        }
    }
    /*

    Loader {
        id: filePickerLoader
        source: "ContentPickerDialog.qml"
        asynchronous: true
    }

    */

    // Cover the webview (gaps around tabsbar) with DropArea so that webview doesn't steal events
    DropArea {
        id: dropAreaTopCover
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
        }
        height: units.gu(1)
        keys: ["webbrowser/tab-" + (incognito ? "incognito" : "public")]
        visible: chrome.showTabsBar

        onEntered: {
            var w = browser.thisWindow || (typeof window !== "undefined" ? window : null)
            if (w) {
                w.raise()
                w.requestActivate()
            }
        }

        onDropped: function(drop) {
            var payload = {};
            if (typeof drop.getDataAsArrayBuffer === "function") {
                payload = BrowserUtils.parseTabDragData(drop.getDataAsArrayBuffer("application/x-morph-browser-tab"));
            }
            if ((!payload || Object.keys(payload).length === 0) && typeof drop.getDataAsString === "function") {
                payload = BrowserUtils.parseTabDragData(drop.getDataAsString("application/x-morph-browser-tab"));
            }
            var sameWin = (drop.source && drop.source.thisWindow === browser.thisWindow)
                || (payload && payload.sourcePid === BrowserUtils.currentPid
                    && payload.sourceWindowId === browser.windowInstanceId);
            if (sameWin) {
                drop.accept(Qt.CopyAction);
                return;
            }
            if (browser.acceptTabDrop(payload, drop, 0)) {
                drop.accept(Qt.MoveAction);
            }
        }
    }

    DropArea {
        id: dropAreaBottomCover
        anchors {
            fill: parent
            topMargin: chrome.tabsBarHeight
        }
        keys: ["webbrowser/tab-" + (incognito ? "incognito" : "public")]

        onEntered: {
            var w = browser.thisWindow || (typeof window !== "undefined" ? window : null)
            if (w) {
                w.raise()
                w.requestActivate()
            }
        }
    }

    // Wayland-safe overlay tab drag target picker & floating preview (avoids QDrag::exec / Mir wl_data_device crash)
    Item {
        id: tabDragOverlay
        objectName: "tabDragOverlay"
        anchors.fill: parent
        z: 9999
        visible: active
        enabled: false

        property bool active: false
        property var sourceTabsBar: null
        property int sourceIndex: -1
        property var sourceTabObj: null
        property string dragTitle: ""
        property real pointerX: 0
        property real pointerY: 0
        property real dockTopY: chrome.tabsBarHeight + units.dp(10)
        property var targets: []
        property int hoveredWindowTargetIdx: -1
        property bool hoveredNewWindow: false

        function updateHoverTarget(px, py) {
            var pad = units.dp(6);
            var list = targets || [];
            for (var i = 0; i < tabDropTargetRepeater.count; ++i) {
                var card = tabDropTargetRepeater.itemAt(i);
                if (!card || !card.visible) {
                    continue;
                }
                var loc = tabDragOverlay.mapToItem(card, px, py);
                if (loc.x >= -pad && loc.x <= card.width + pad &&
                        loc.y >= -pad && loc.y <= card.height + pad) {
                    hoveredWindowTargetIdx = i;
                    hoveredNewWindow = false;
                    return;
                }
            }
            if (newWindowDropCard.visible) {
                var nloc = tabDragOverlay.mapToItem(newWindowDropCard, px, py);
                if (nloc.x >= -pad && nloc.x <= newWindowDropCard.width + pad &&
                        nloc.y >= -pad && nloc.y <= newWindowDropCard.height + pad) {
                    hoveredWindowTargetIdx = -1;
                    hoveredNewWindow = true;
                    return;
                }
            }
            hoveredWindowTargetIdx = -1;
            hoveredNewWindow = (tabsModel.count > 1) && (py >= dockTopY - units.dp(4));
        }

        Rectangle {
            anchors {
                fill: parent
                topMargin: chrome.tabsBarHeight
            }
            color: browser.incognito ? Qt.rgba(0.06, 0.06, 0.09, 0.45) : Qt.rgba(0.05, 0.07, 0.11, 0.35)
        }

        Rectangle {
            id: tabDropDock
            objectName: "tabDropDock"
            anchors.horizontalCenter: parent.horizontalCenter
            y: tabDragOverlay.dockTopY
            width: Math.min(parent.width - units.gu(4), Math.max(units.gu(34), dockColumn.implicitWidth + units.gu(3)))
            height: dockColumn.implicitHeight + units.gu(2.5)
            radius: units.dp(10)
            color: browser.incognito ? "#E81E1E28" : "#F0FFFFFF"
            border.width: units.dp(1)
            border.color: browser.incognito ? "#55FFFFFF" : "#33000000"

            Column {
                id: dockColumn
                anchors {
                    top: parent.top
                    topMargin: units.gu(1.25)
                    horizontalCenter: parent.horizontalCenter
                }
                width: Math.min(tabDragOverlay.width - units.gu(7), Math.max(units.gu(30), dropTargetFlow.implicitWidth))
                spacing: units.gu(1)

                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textSize: Label.Small
                    color: browser.incognito ? "#CCFFFFFF" : "#AA222222"
                    text: {
                        var hasTargets = tabDragOverlay.targets && tabDragOverlay.targets.length > 0;
                        if (hasTargets || tabsModel.count > 1) {
                            return i18n.tr("Drop onto a target to move tab");
                        }
                        return i18n.tr("No other compatible window is open");
                    }
                }

                Flow {
                    id: dropTargetFlow
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width, implicitWidth)
                    spacing: units.gu(1.25)

                    Repeater {
                        id: tabDropTargetRepeater
                        model: tabDragOverlay.targets

                        delegate: Rectangle {
                            objectName: "tabDropTargetCard_" + modelData.windowId
                            width: Math.min(units.gu(32), Math.max(units.gu(20), cardTextCol.implicitWidth + units.gu(3)))
                            height: units.gu(6.5)
                            radius: units.dp(8)
                            readonly property bool isHovered: tabDragOverlay.hoveredWindowTargetIdx === index
                            color: isHovered
                                ? (browser.incognito ? "#40E95420" : "#26E95420")
                                : (browser.incognito ? "#22FFFFFF" : "#10000000")
                            border.width: isHovered ? units.dp(2) : units.dp(1)
                            border.color: isHovered ? theme.palette.normal.focus : (browser.incognito ? "#44FFFFFF" : "#33000000")

                            Column {
                                id: cardTextCol
                                anchors.centerIn: parent
                                width: Math.min(units.gu(29), implicitWidth)
                                spacing: units.dp(2)

                                Label {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    horizontalAlignment: Text.AlignHCenter
                                    font.bold: isHovered
                                    color: browser.incognito ? "#FFFFFF" : "#111111"
                                    text: modelData.activeTabTitle || i18n.tr("Window")
                                }

                                Label {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    horizontalAlignment: Text.AlignHCenter
                                    textSize: Label.XSmall
                                    color: isHovered ? theme.palette.normal.focus : (browser.incognito ? "#B0FFFFFF" : "#88222222")
                                    text: modelData.tabCount === 1
                                        ? i18n.tr("1 tab")
                                        : i18n.tr("%1 tabs").arg(modelData.tabCount)
                                }
                            }
                        }
                    }

                    Rectangle {
                        id: newWindowDropCard
                        objectName: "tabDropTargetNewWindow"
                        visible: tabsModel.count > 1
                        width: Math.max(units.gu(20), newWinLabel.implicitWidth + units.gu(3))
                        height: units.gu(6.5)
                        radius: units.dp(8)
                        readonly property bool isHovered: tabDragOverlay.hoveredNewWindow
                        color: isHovered
                            ? (browser.incognito ? "#4019B6EE" : "#2619B6EE")
                            : (browser.incognito ? "#22FFFFFF" : "#10000000")
                        border.width: isHovered ? units.dp(2) : units.dp(1)
                        border.color: isHovered ? "#19B6EE" : (browser.incognito ? "#44FFFFFF" : "#33000000")

                        Label {
                            id: newWinLabel
                            anchors.centerIn: parent
                            font.bold: newWindowDropCard.isHovered
                            color: browser.incognito ? "#FFFFFF" : "#111111"
                            text: "+ " + i18n.tr("New Window")
                        }
                    }
                }
            }
        }

        Rectangle {
            id: tabDragGhostCard
            objectName: "tabDragGhostCard"
            width: Math.min(units.gu(28), Math.max(units.gu(18), ghostCol.implicitWidth + units.gu(2.5)))
            height: ghostCol.implicitHeight + units.gu(1.5)
            radius: units.dp(8)
            x: Math.max(units.dp(4), Math.min(tabDragOverlay.width - width - units.dp(4), tabDragOverlay.pointerX - width * 0.5))
            y: Math.max(units.dp(4), Math.min(tabDragOverlay.height - height - units.dp(4), tabDragOverlay.pointerY - height * 0.5))
            color: browser.incognito ? "#F2242430" : "#F5FFFFFF"
            border.width: units.dp(2)
            border.color: (tabDragOverlay.hoveredWindowTargetIdx >= 0) ? theme.palette.normal.focus : "#308CC6"

            Column {
                id: ghostCol
                anchors.centerIn: parent
                width: Math.min(units.gu(25), implicitWidth)
                spacing: units.dp(2)

                Label {
                    width: parent.width
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    font.bold: true
                    color: browser.incognito ? "#FFFFFF" : "#111111"
                    text: tabDragOverlay.dragTitle
                }

                Label {
                    width: parent.width
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    textSize: Label.XSmall
                    color: (tabDragOverlay.hoveredWindowTargetIdx >= 0)
                        ? theme.palette.normal.focus
                        : (tabDragOverlay.hoveredNewWindow ? "#19B6EE" : (browser.incognito ? "#CCFFFFFF" : "#88222222"))
                    text: {
                        if (tabDragOverlay.hoveredWindowTargetIdx >= 0 && tabDragOverlay.targets) {
                            var tgt = tabDragOverlay.targets[tabDragOverlay.hoveredWindowTargetIdx];
                            return i18n.tr("Move to: %1").arg((tgt && tgt.activeTabTitle) ? tgt.activeTabTitle : i18n.tr("Window"));
                        }
                        if (tabDragOverlay.hoveredNewWindow && tabsModel.count > 1) {
                            return i18n.tr("Open in New Window");
                        }
                        return (tabDragOverlay.targets && tabDragOverlay.targets.length > 0)
                            ? i18n.tr("Drop onto a window target")
                            : i18n.tr("Release to keep tab here");
                    }
                }
            }
        }
    }
}

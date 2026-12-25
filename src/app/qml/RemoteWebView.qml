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

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Window
import QtWebEngine
import Morph.Ui 1.0
import Morph.Web 0.1
import webbrowsercommon.private 0.1
import "actions" as Actions
import "EditableSelectionHelper.js" as EditableSelectionHelper

RemoteTabViewport {
    id: remoteWebview
    objectName: "remoteWebView"

    readonly property real scaleFactor: Screen.devicePixelRatio
    property var webview: remoteWebview
    property var currentWebview: remoteWebview
    property var tab: null
    property bool incognito: false
    property bool developerExtrasEnabled: false
    readonly property bool isWebApp: false
    readonly property var browserOrWebAppSettings: (typeof browser !== 'undefined' && browser && browser.settings) ? browser.settings : null
    readonly property bool mobileSelectionMode: (typeof browser !== 'undefined' && browser)
        ? browser.mobileSelectionMode
        : (Window.contentItem ? (Window.contentItem.width < units.gu(90)) : (width > 0 && width < units.gu(90)))

    function syncMobileSelectionToPage() {
        var ms = remoteWebview.mobileSelectionMode;
        remoteWebview.runJavaScript(
            "if (typeof window.__morphSetMobileSelection === 'function') window.__morphSetMobileSelection(" + (ms ? "true" : "false") + ");" +
            "else window.__morphMobileSelection = " + (ms ? "true" : "false") + ";"
        );
    }

    onMobileSelectionModeChanged: {
        if (!mobileSelectionMode) {
            quickMenu.visible = false;
            quickMenu.manualContextMenu = false;
            quickMenu.showMoreActions = false;
        } else {
            desktopSelectionMenu.close();
        }
        syncMobileSelectionToPage();
    }

    property var attachTabId: 0
    property var initialSessionStorage: ({})
    property real initialZoomFactor: 1.0
    property bool suppressCloseOnDestroy: false
    property string windowIdHint: ""

    activeTab: {
        var bt = __btRef();
        return bt ? !!bt.current : true;
    }
    Accessible.role: Accessible.WebDocument
    Accessible.name: title

    property url url: ""
    property string title: ""
    property url icon: ""
    property int loadProgress: 0
    property bool canGoBack: false
    property bool canGoForward: false
    property bool lastLoadSucceeded: false
    property bool lastLoadStopped: false
    property bool lastLoadFailed: false
    property int lastLoadRequestErrorDomain: -1
    property string lastLoadRequestErrorString: ""
    property bool isFullScreen: false
    property bool isMobileEmulation: false
    property real zoomFactor: 1.0
    property point scrollPosition: Qt.point(0, 0)
    property size contentsSize: Qt.size(0, 0)
    property var certificateError: null
    property var certificateErrorsMap: ({})
    property var __tabSessionStorageByOrigin: ({})
    property var __backEntries: []
    property var __forwardEntries: []
    property int __historyRev: 0
    property bool __updatingFromHost: false
    property bool __initializedTab: false
    property string __syncedHostUrl: ""
    property string __pendingNavUrl: ""
    property string __hoveredLinkUrl: ""

    property var context: incognito ? SharedWebContext.sharedIncognitoContext : SharedWebContext.sharedContext
    property alias profile: remoteWebview.context
    property var contextMenu: null
    property var contextualActions: null
    property var settings: QtObject {
        property bool javascriptCanAccessClipboard: false
    }

    readonly property QtObject locationBarController: QtObject {
        property real height: 0
        property real offset: 0
    }

    readonly property alias zoomController: zoomMenu.controller
    readonly property QtObject findController: findCtrl
    readonly property QtObject touchSelectionController: QtObject {
        readonly property int status: (remoteWebview.mobileSelectionMode && selectionOverlay.hasSelection) ? 1 : 0
        readonly property rect bounds: quickMenu.bounds
        readonly property bool handleDragInProgress: selectionOverlay.draggingHandle
        function hide() {
            quickMenu.visible = false;
        }
    }

    readonly property bool morphCanGoBack: (__historyRev >= 0) && (canGoBack || (!!__btRef() && !!__btRef().restoredBackHistory && __btRef().restoredBackHistory.length > 0))
    readonly property bool morphCanGoForward: (__historyRev >= 0) && (canGoForward || (!!__btRef() && !!__btRef().restoredForwardHistory && __btRef().restoredForwardHistory.length > 0))

    signal newWindowRequested(var request)
    signal windowCloseRequested()
    signal fullScreenRequested(var request)
    signal linkHovered(url hoveredUrl)
    signal renderProcessTerminated(int terminationStatus, int exitCode)
    signal pdfPrintingFinished(string filePath, bool success)
    signal printRequested()
    signal navigationRequested(var request)

    function __btRef() {
        if (tab) {
            return tab;
        }
        return (typeof browserTab !== "undefined" && browserTab) ? browserTab : null;
    }

    function applyHostSnapshot(state) {
        if (!state) {
            return;
        }
        __updatingFromHost = true;
        if (state.url !== undefined) {
            if (state.url === "" && __pendingNavUrl.length > 0) {
                // Ignore stale pre-navigation empty-URL host snapshots while
                // navigating away from an empty New Tab.
            } else {
                if (state.url.length > 0) {
                    __pendingNavUrl = "";
                }
                __syncedHostUrl = state.url;
                if (remoteWebview.url.toString() !== state.url) {
                    remoteWebview.url = state.url;
                }
            }
        }
        if (state.title !== undefined) {
            remoteWebview.title = state.title;
        }
        if (state.loading !== undefined) {
            remoteWebview.loading = !!state.loading;
        }
        if (state.loadProgress !== undefined) {
            remoteWebview.loadProgress = state.loadProgress;
        }
        if (state.canGoBack !== undefined) {
            remoteWebview.canGoBack = !!state.canGoBack;
        }
        if (state.canGoForward !== undefined) {
            remoteWebview.canGoForward = !!state.canGoForward;
        }
        if (state.lastLoadSucceeded !== undefined) {
            remoteWebview.lastLoadSucceeded = !!state.lastLoadSucceeded;
        }
        if (state.lastLoadStopped !== undefined) {
            remoteWebview.lastLoadStopped = !!state.lastLoadStopped;
        }
        if (state.lastLoadFailed !== undefined) {
            remoteWebview.lastLoadFailed = !!state.lastLoadFailed;
        }
        if (state.lastLoadRequestErrorDomain !== undefined) {
            remoteWebview.lastLoadRequestErrorDomain = state.lastLoadRequestErrorDomain;
        }
        if (state.lastLoadRequestErrorString !== undefined) {
            remoteWebview.lastLoadRequestErrorString = state.lastLoadRequestErrorString;
        }
        if (state.isFullScreen !== undefined) {
            remoteWebview.isFullScreen = !!state.isFullScreen;
        }
        if (state.zoomFactor !== undefined && state.zoomFactor > 0) {
            remoteWebview.zoomFactor = state.zoomFactor;
        }
        if (state.scrollX !== undefined && state.scrollY !== undefined) {
            remoteWebview.scrollPosition = Qt.point(state.scrollX, state.scrollY);
        }
        if (state.contentsWidth !== undefined && state.contentsHeight !== undefined) {
            remoteWebview.contentsSize = Qt.size(state.contentsWidth, state.contentsHeight);
        }
        if (state.backItems !== undefined) {
            remoteWebview.__backEntries = state.backItems;
        }
        if (state.forwardItems !== undefined) {
            remoteWebview.__forwardEntries = state.forwardItems;
        }
        if (state.certificateError !== undefined) {
            remoteWebview.certificateError = state.certificateError;
        }
        if (state.icon !== undefined && state.icon === "") {
            remoteWebview.icon = "";
        }
        __historyRev++;
        __updatingFromHost = false;
    }

    onUrlChanged: {
        webTooltip.hideTip();
        autofillPopup.hide();
        autoscrollOverlay.stop();
        __hoveredLinkUrl = "";
        remoteWebview.linkHovered("");
        var nextUrl = url ? url.toString() : "";
        if (!__updatingFromHost) {
            __pendingNavUrl = nextUrl;
        }
        if (!__updatingFromHost && __initializedTab && tabId > 0 && nextUrl !== __syncedHostUrl) {
            __syncedHostUrl = nextUrl;
            TabHostClient.setTabUrl(tabId, url);
        }
    }

    onActiveTabChanged: {
        if (activeTab && tabId > 0) {
            TabHostClient.setActiveTab(tabId);
        } else if (!activeTab) {
            webTooltip.hideTip();
            autofillPopup.hide();
            autoscrollOverlay.stop();
            __hoveredLinkUrl = "";
            remoteWebview.linkHovered("");
            remoteWebview.setCursorShape(Qt.ArrowCursor);
        }
    }

    property real __lastViewportHeight: 0

    Timer {
        id: oskScrollIntoViewTimer
        interval: 260
        repeat: false
        onTriggered: {
            if (remoteWebview.activeTab && remoteWebview.activeFocus && remoteWebview.tabId > 0 && Qt.inputMethod.visible) {
                remoteWebview.runJavaScript(EditableSelectionHelper.buildScrollActiveEditableIntoViewScript());
            }
        }
    }

    onHeightChanged: {
        var prev = __lastViewportHeight;
        __lastViewportHeight = height;
        if (prev > 0 && height > 0 && height < prev && activeTab && activeFocus && Qt.inputMethod.visible) {
            oskScrollIntoViewTimer.restart();
        }
    }

    Connections {
        target: Qt.inputMethod
        function onVisibleChanged() {
            if (Qt.inputMethod.visible && remoteWebview.activeTab && remoteWebview.activeFocus) {
                oskScrollIntoViewTimer.restart();
            }
        }
    }

    onVisibleChanged: {
        if (!visible) {
            webTooltip.hideTip();
            remoteWebview.linkHovered("");
            remoteWebview.setCursorShape(Qt.ArrowCursor);
        }
    }

    onPointerDismissed: {
        webTooltip.hideTip();
    }

    onZoomFactorChanged: {
        if (!__updatingFromHost && __initializedTab && tabId > 0) {
            TabHostClient.setTabZoomFactor(tabId, zoomFactor);
        }
    }

    function morphTimeline() {
        var bt = __btRef();
        var rBack = (bt && bt.restoredBackHistory) ? bt.restoredBackHistory.slice() : [];
        var rFwd = (bt && bt.restoredForwardHistory) ? bt.restoredForwardHistory.slice() : [];
        var nBack = remoteWebview.__backEntries || [];
        var nFwd = remoteWebview.__forwardEntries || [];
        var cur = {
            "url": remoteWebview.url ? remoteWebview.url.toString() : "",
            "title": remoteWebview.title || "",
            "icon": remoteWebview.icon ? remoteWebview.icon.toString() : ""
        };
        var full = rBack.concat(nBack).concat([cur]).concat(nFwd).concat(rFwd);
        var currentIdx = rBack.length + nBack.length;
        return {
            "full": full,
            "currentIdx": currentIdx,
            "nativeMin": rBack.length,
            "nativeMax": rBack.length + nBack.length + nFwd.length,
            "rBack": rBack,
            "nBack": nBack,
            "nFwd": nFwd,
            "rFwd": rFwd
        };
    }

    function morphExportHistoryState() {
        var tl = morphTimeline();
        return {
            "back": tl.rBack.concat(tl.nBack),
            "forward": tl.nFwd.concat(tl.rFwd)
        };
    }

    function morphBackHistoryEntries() {
        var tl = morphTimeline();
        var res = [];
        for (var i = tl.currentIdx - 1; i >= 0; --i) {
            var item = tl.full[i];
            res.push({
                "title": item.title || item.url || "",
                "url": item.url || "",
                "icon": item.icon || "",
                "offset": i - tl.currentIdx
            });
        }
        return res;
    }

    function morphForwardHistoryEntries() {
        var tl = morphTimeline();
        var res = [];
        for (var i = tl.currentIdx + 1; i < tl.full.length; ++i) {
            var item = tl.full[i];
            res.push({
                "title": item.title || item.url || "",
                "url": item.url || "",
                "icon": item.icon || "",
                "offset": i - tl.currentIdx
            });
        }
        return res;
    }

    function morphGoBack() {
        if (canGoBack && tabId > 0) {
            TabHostClient.goBack(tabId);
        } else {
            morphGoBackOrForward(-1);
        }
    }

    function morphGoForward() {
        if (canGoForward && tabId > 0) {
            TabHostClient.goForward(tabId);
        } else {
            morphGoBackOrForward(1);
        }
    }

    function morphGoBackOrForward(offset) {
        if (offset === 0) {
            return;
        }
        var bt = __btRef();
        var tl = morphTimeline();
        var targetIdx = tl.currentIdx + offset;
        if (targetIdx < 0 || targetIdx >= tl.full.length) {
            return;
        }
        if (targetIdx >= tl.nativeMin && targetIdx <= tl.nativeMax && tabId > 0) {
            TabHostClient.goBackOrForward(tabId, targetIdx - tl.currentIdx);
            return;
        }
        if (!bt) {
            return;
        }
        var targetEntry = tl.full[targetIdx];
        if (!targetEntry || !targetEntry.url) {
            return;
        }
        bt.restoredBackHistory = tl.full.slice(0, targetIdx);
        bt.restoredForwardHistory = tl.full.slice(targetIdx + 1);
        __historyRev++;
        remoteWebview.url = targetEntry.url;
    }

    function reload() {
        if (tabId > 0) TabHostClient.reload(tabId);
    }
    function reloadAndBypassCache() {
        if (tabId > 0) TabHostClient.reloadAndBypassCache(tabId);
    }
    function stop() {
        if (tabId > 0) TabHostClient.stop(tabId);
    }
    function goBack() { morphGoBack(); }
    function goForward() { morphGoForward(); }
    function goBackOrForward(offset) { morphGoBackOrForward(offset); }

    function triggerWebAction(action) {
        if (tabId > 0) TabHostClient.triggerWebAction(tabId, action);
    }

    function runJavaScript(code, callback) {
        if (tabId > 0) TabHostClient.runJavaScript(tabId, code, callback);
    }

    function findText(text, flags) {
        if (tabId > 0) TabHostClient.findText(tabId, text, flags || 0);
    }

    function showZoomMenu() {
        quickMenu.visible = false;
        zoomMenu.visible = true;
    }
    function hideZoomMenu() { zoomMenu.visible = false; }
    function hideContextMenu() {
        quickMenu.visible = false;
        desktopSelectionMenu.close();
        if (internal.contextPopover) {
            PopupUtils.close(internal.contextPopover);
            internal.contextPopover = null;
        }
    }
    function resetCertificateError() {
        certificateError = null;
        if (tabId > 0) TabHostClient.resetCertificateError(tabId);
    }
    function clearPageSelection() {
        selectionOverlay.hasSelection = false;
        quickMenu.visible = false;
        if (tabId > 0) TabHostClient.clearPageSelection(tabId);
    }
    function moveSelectionBoundary(isStart, cssX, cssY) {
        if (tabId > 0) TabHostClient.moveSelectionBoundary(tabId, isStart, cssX, cssY);
    }
    function syncSelectionGeometry() {
        if (tabId > 0) TabHostClient.syncSelectionGeometry(tabId);
    }
    function fullScreenCancelled() {
        if (tabId > 0) TabHostClient.fullScreenCancelled(tabId);
    }
    function printToPdf(filePath, pageSizeId, orientation) {
        if (tabId > 0 && typeof filePath === "string" && filePath.length > 0) {
            TabHostClient.printToPdf(
                tabId,
                filePath,
                (pageSizeId !== undefined) ? pageSizeId : -1,
                (orientation !== undefined) ? orientation : -1
            );
        }
    }
    function findOpenSearchDescriptors(callback) {
        if (tabId > 0) TabHostClient.findOpenSearchDescriptors(tabId, callback);
    }
    function activateInHost() {
        if (tabId > 0) {
            TabHostClient.setActiveTab(tabId);
        }
    }

    QtObject {
        id: findCtrl
        property string searchText: ""
        property int activeMatch: 0
        property int numberOfMatches: 0
        readonly property bool foundMatch: numberOfMatches > 0

        onSearchTextChanged: {
            if (remoteWebview.tabId > 0) {
                TabHostClient.findText(remoteWebview.tabId, searchText, 0);
            }
        }
        function next() {
            if (remoteWebview.tabId > 0 && searchText.length > 0) {
                TabHostClient.findText(remoteWebview.tabId, searchText, 0);
            }
        }
        function previous() {
            if (remoteWebview.tabId > 0 && searchText.length > 0) {
                TabHostClient.findText(remoteWebview.tabId, searchText, WebEngineView.FindBackward);
            }
        }
    }

    ZoomControls {
        id: zoomMenu
        focus: visible
    }

    QtObject {
        id: internal
        property var contextPopover: null
    }

    onTabIdChanged: {
        var bt = __btRef();
        if (tabId > 0 && bt && bt.current) {
            TabHostClient.setActiveTab(tabId);
        }
        if (tabId > 0) {
            syncMobileSelectionToPage();
        }
    }

    Connections {
        target: __btRef()
        function onCurrentChanged() {
            var bt = __btRef();
            if (bt && bt.current && remoteWebview.tabId > 0) {
                TabHostClient.setActiveTab(remoteWebview.tabId);
            }
        }
    }

    // Native selection handles & quickMenu (matching WebViewImpl objectNames)
    QtObject {
        id: selectionOverlay
        property bool hasSelection: false
        property bool mouseDown: false
        property string selectedText: ""
        property real startX: 0
        property real startY: 0
        property real startTop: 0
        property real endX: 0
        property real endY: 0
        property real endTop: 0
        readonly property bool draggingHandle: leftHandleMouseArea.pressed || rightHandleMouseArea.pressed
    }

    Item {
        id: leftSelectionHandle
        objectName: "leftSelectionHandle"
        visible: remoteWebview.mobileSelectionMode && selectionOverlay.hasSelection && (!selectionOverlay.mouseDown || selectionOverlay.draggingHandle) && !quickMenu.dismissed && remoteWebview.visible
        width: units.dp(22)
        height: units.dp(22)
        x: Math.round(selectionOverlay.startX - width)
        y: Math.round(selectionOverlay.startY - units.dp(2))
        z: 99

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "#0B57D0"
            antialiasing: true
        }
        Rectangle {
            width: parent.width / 2
            height: parent.height / 2
            anchors.top: parent.top
            anchors.right: parent.right
            color: "#0B57D0"
            antialiasing: true
        }

        MouseArea {
            id: leftHandleMouseArea
            anchors.fill: parent
            anchors.margins: -units.dp(6)
            preventStealing: true
            property real offsetX: 0
            property real offsetY: 0
            onPressed: function(mouse) {
                var p = mapToItem(remoteWebview, mouse.x, mouse.y);
                offsetX = p.x - selectionOverlay.startX;
                offsetY = p.y - (selectionOverlay.startTop + selectionOverlay.startY) / 2;
                quickMenu.visible = false;
                mouse.accepted = true;
            }
            onPositionChanged: function(mouse) {
                if (!pressed) return;
                var p = mapToItem(remoteWebview, mouse.x, mouse.y);
                var zf = remoteWebview.zoomFactor > 0 ? remoteWebview.zoomFactor : 1.0;
                remoteWebview.moveSelectionBoundary(true, (p.x - offsetX) / zf, (p.y - offsetY) / zf);
            }
            onReleased: {
                remoteWebview.syncSelectionGeometry();
            }
        }
    }

    Item {
        id: rightSelectionHandle
        objectName: "rightSelectionHandle"
        visible: remoteWebview.mobileSelectionMode && selectionOverlay.hasSelection && (!selectionOverlay.mouseDown || selectionOverlay.draggingHandle) && !quickMenu.dismissed && remoteWebview.visible
        width: units.dp(22)
        height: units.dp(22)
        x: Math.round(selectionOverlay.endX)
        y: Math.round(selectionOverlay.endY - units.dp(2))
        z: 99

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "#0B57D0"
            antialiasing: true
        }
        Rectangle {
            width: parent.width / 2
            height: parent.height / 2
            anchors.top: parent.top
            anchors.left: parent.left
            color: "#0B57D0"
            antialiasing: true
        }

        MouseArea {
            id: rightHandleMouseArea
            anchors.fill: parent
            anchors.margins: -units.dp(6)
            preventStealing: true
            property real offsetX: 0
            property real offsetY: 0
            onPressed: function(mouse) {
                var p = mapToItem(remoteWebview, mouse.x, mouse.y);
                offsetX = p.x - selectionOverlay.endX;
                offsetY = p.y - (selectionOverlay.endTop + selectionOverlay.endY) / 2;
                quickMenu.visible = false;
                mouse.accepted = true;
            }
            onPositionChanged: function(mouse) {
                if (!pressed) return;
                var p = mapToItem(remoteWebview, mouse.x, mouse.y);
                var zf = remoteWebview.zoomFactor > 0 ? remoteWebview.zoomFactor : 1.0;
                remoteWebview.moveSelectionBoundary(false, (p.x - offsetX) / zf, (p.y - offsetY) / zf);
            }
            onReleased: {
                remoteWebview.syncSelectionGeometry();
            }
        }
    }

    // Floating white pill selection toolbar (COPY | SELECT ALL | WEB SEARCH | ⋮)
    Item {
        id: quickMenu
        objectName: "touchSelectionActions"
        visible: false
        z: 100
        readonly property int horizontalPadding: units.dp(10)
        width: touchSelectionActionsRow.width + horizontalPadding * 2
        height: units.dp(42)

        property rect bounds: Qt.rect(10, 10, 10, 10)
        readonly property real spacing: units.dp(10)
        readonly property real touchHandleHeight: units.dp(26)

        readonly property real xCentered: bounds.x + (bounds.width - width) / 2
        readonly property bool fitsAbove: (bounds.y - height - spacing) >= units.dp(6)
        readonly property bool fitsBelow: (bounds.y + bounds.height + touchHandleHeight + height + spacing) <= (remoteWebview.height - units.dp(6))

        x: Math.round(Math.max(units.dp(8), Math.min(remoteWebview.width - width - units.dp(8), xCentered)))
        y: Math.round(fitsAbove ? (bounds.y - height - spacing)
                      : fitsBelow ? (bounds.y + bounds.height + touchHandleHeight + spacing)
                      : Math.max(units.dp(8), Math.min(remoteWebview.height - height - units.dp(8), bounds.y + units.dp(8))))

        property bool isContentEditable: false
        property bool canSelectAll: false
        property bool canPaste: false
        property bool manualContextMenu: false
        property bool dismissed: false
        property bool showMoreActions: false
        property int selectedTextLength: 0

        // Soft multi-layer elevation shadow behind the pill
        Rectangle {
            anchors.fill: pillBackground
            anchors.margins: -units.dp(2.5)
            anchors.topMargin: -units.dp(0.5)
            anchors.bottomMargin: -units.dp(3.5)
            radius: height / 2
            color: "#0A000000"
            antialiasing: true
        }
        Rectangle {
            anchors.fill: pillBackground
            anchors.margins: -units.dp(1)
            anchors.topMargin: 0
            anchors.bottomMargin: -units.dp(2)
            radius: height / 2
            color: "#12000000"
            antialiasing: true
        }

        Rectangle {
            id: pillBackground
            anchors.fill: parent
            radius: height / 2
            color: "#FFFFFF"
            border.width: units.dp(1)
            border.color: "#0E000000"
            antialiasing: true
        }

        MouseArea {
            anchors.fill: parent
            preventStealing: true
            onPressed: function(mouse) { mouse.accepted = true; }
            onClicked: {}
        }

        Row {
            id: touchSelectionActionsRow
            x: parent.horizontalPadding
            anchors.verticalCenter: parent.verticalCenter
            height: parent.height
            spacing: units.dp(2)

            Repeater {
                model: touchSelectionActions.children
                Item {
                    objectName: "touchSelectionAction_" + modelData.name
                    visible: modelData.visible
                    height: touchSelectionActionsRow.height
                    width: visible ? (actionLabel.implicitWidth + units.dp(20)) : 0

                    Rectangle {
                        anchors.fill: parent
                        anchors.topMargin: units.dp(4)
                        anchors.bottomMargin: units.dp(4)
                        radius: height / 2
                        color: actionMouseArea.pressed ? "#14000000" : "transparent"
                    }

                    Text {
                        id: actionLabel
                        anchors.centerIn: parent
                        text: modelData.text
                        color: "#1F1F1F"
                        font.pixelSize: units.dp(13)
                        font.weight: Font.Medium
                        font.letterSpacing: 0.3
                    }

                    MouseArea {
                        id: actionMouseArea
                        anchors.fill: parent
                        preventStealing: true
                        onClicked: modelData.trigger()
                    }
                }
            }

            // Three vertical dots (⋮) button on the right of the pill
            Item {
                id: overflowDotsButton
                objectName: "touchSelectionAction_overflow"
                width: units.dp(30)
                height: touchSelectionActionsRow.height

                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: units.dp(4)
                    anchors.bottomMargin: units.dp(4)
                    radius: height / 2
                    color: overflowMouseArea.pressed ? "#14000000" : "transparent"
                }

                Column {
                    anchors.centerIn: parent
                    spacing: units.dp(3)
                    Repeater {
                        model: 3
                        Rectangle {
                            width: units.dp(3.5)
                            height: units.dp(3.5)
                            radius: width / 2
                            color: "#1F1F1F"
                            antialiasing: true
                        }
                    }
                }

                MouseArea {
                    id: overflowMouseArea
                    anchors.fill: parent
                    preventStealing: true
                    onClicked: {
                        quickMenu.showMoreActions = !quickMenu.showMoreActions;
                    }
                }
            }
        }

        ActionList {
            id: touchSelectionActions

            Action {
                name: "cut"
                text: "CUT"
                iconName: "edit-cut"
                enabled: quickMenu.isContentEditable && quickMenu.selectedTextLength > 0
                visible: enabled && !quickMenu.showMoreActions
                onTriggered: {
                    quickMenu.dismissed = true;
                    quickMenu.manualContextMenu = false;
                    quickMenu.visible = false;
                    remoteWebview.triggerWebAction(WebEngineView.Cut);
                }
            }
            Action {
                name: "copy"
                text: "COPY"
                iconName: "edit-copy"
                enabled: quickMenu.selectedTextLength > 0
                visible: enabled && !quickMenu.showMoreActions
                onTriggered: {
                    if (selectionOverlay.selectedText.length > 0) {
                        Clipboard.push(["text/plain", selectionOverlay.selectedText]);
                    }
                    remoteWebview.triggerWebAction(WebEngineView.Copy);
                    quickMenu.dismissed = true;
                    quickMenu.manualContextMenu = false;
                    quickMenu.visible = false;
                    remoteWebview.clearPageSelection();
                }
            }
            Action {
                name: "paste"
                text: "PASTE"
                iconName: "edit-paste"
                enabled: quickMenu.isContentEditable && quickMenu.canPaste
                visible: enabled && !quickMenu.showMoreActions
                onTriggered: {
                    quickMenu.dismissed = true;
                    quickMenu.manualContextMenu = false;
                    quickMenu.visible = false;
                    remoteWebview.triggerWebAction(WebEngineView.Paste);
                }
            }
            Action {
                name: "selectall"
                text: "SELECT ALL"
                iconName: "edit-select-all"
                enabled: quickMenu.canSelectAll
                visible: enabled && !quickMenu.showMoreActions
                onTriggered: {
                    quickMenu.manualContextMenu = false;
                    quickMenu.dismissed = false;
                    remoteWebview.triggerWebAction(WebEngineView.SelectAll);
                    syncTimerAfterSelectAll.restart();
                }
            }
            Action {
                name: "websearch"
                text: "WEB SEARCH"
                iconName: "search"
                enabled: quickMenu.selectedTextLength > 0
                visible: enabled && !quickMenu.showMoreActions
                onTriggered: {
                    var q = selectionOverlay.selectedText.trim();
                    quickMenu.dismissed = true;
                    quickMenu.manualContextMenu = false;
                    quickMenu.visible = false;
                    if (q.length > 0) {
                        if (!isWebApp && typeof browser !== 'undefined' && browser && typeof browser.searchText === 'function') {
                            browser.searchText(q);
                        } else if (!isWebApp && typeof browser !== 'undefined' && browser && typeof browser.openLinkInNewTabRequested === 'function') {
                            browser.openLinkInNewTabRequested("https://www.google.com/search?q=" + encodeURIComponent(q), false);
                        } else {
                            remoteWebview.url = "https://www.google.com/search?q=" + encodeURIComponent(q);
                        }
                    }
                }
            }
            Action {
                name: "undo"
                text: "UNDO"
                iconName: "edit-undo"
                enabled: quickMenu.isContentEditable
                visible: enabled && quickMenu.showMoreActions
                onTriggered: {
                    remoteWebview.triggerWebAction(WebEngineView.Undo);
                }
            }
            Action {
                name: "redo"
                text: "REDO"
                iconName: "edit-redo"
                enabled: quickMenu.isContentEditable
                visible: enabled && quickMenu.showMoreActions
                onTriggered: {
                    remoteWebview.triggerWebAction(WebEngineView.Redo);
                }
            }
            Action {
                name: "print"
                text: i18n.tr("PRINT")
                iconName: "document-print"
                enabled: !isWebApp && quickMenu.selectedTextLength > 0
                visible: enabled && quickMenu.showMoreActions
                onTriggered: {
                    var txt = selectionOverlay.selectedText;
                    quickMenu.showMoreActions = false;
                    quickMenu.dismissed = true;
                    quickMenu.manualContextMenu = false;
                    quickMenu.visible = false;
                    if (typeof browser !== 'undefined' && browser && typeof browser.printSelection === 'function') {
                        browser.printSelection(txt || "");
                    }
                }
            }
            Action {
                name: "share"
                text: "SHARE"
                iconName: "share"
                enabled: !isWebApp && typeof browserTab !== 'undefined' && browserTab && browserTab.contentHandlerLoader && browserTab.contentHandlerLoader.status === Loader.Ready && quickMenu.selectedTextLength > 0
                visible: enabled && quickMenu.showMoreActions
                onTriggered: {
                    quickMenu.showMoreActions = false;
                    var txt = selectionOverlay.selectedText;
                    if (txt && txt.length > 0 && typeof browser !== 'undefined' && browser && typeof browser.shareTextRequested === 'function') {
                        browser.shareTextRequested(txt);
                    } else {
                        remoteWebview.runJavaScript("window.getSelection ? window.getSelection().toString() : ''", function(result) {
                            if (result && result.length > 0 && typeof browser !== 'undefined' && browser && typeof browser.shareTextRequested === 'function') {
                                browser.shareTextRequested(result);
                            }
                        });
                    }
                }
            }
            Action {
                name: "close"
                text: "CLOSE"
                iconName: "close"
                enabled: true
                visible: quickMenu.showMoreActions
                onTriggered: {
                    quickMenu.showMoreActions = false;
                    quickMenu.dismissed = true;
                    quickMenu.manualContextMenu = false;
                    quickMenu.visible = false;
                    remoteWebview.clearPageSelection();
                }
            }
        }
    }

    // Standard desktop right-click menu when in Desktop mode
    QQC2.Menu {
        id: desktopSelectionMenu
        objectName: "desktopSelectionContextMenu"
        popupType: Qt.platform.pluginName !== "wayland" ? QQC2.Popup.Window : QQC2.Popup.Item
        focus: false

        property string selectedText: ""
        property bool isContentEditable: false
        property bool canSelectAll: false
        property bool canPaste: false

        QQC2.MenuItem {
            text: i18n.tr("Cut")
            focusPolicy: Qt.NoFocus
            visible: desktopSelectionMenu.isContentEditable
            height: visible ? implicitHeight : 0
            enabled: desktopSelectionMenu.isContentEditable && desktopSelectionMenu.selectedText.length > 0
            onTriggered: remoteWebview.triggerWebAction(WebEngineView.Cut)
        }
        QQC2.MenuItem {
            text: i18n.tr("Copy")
            focusPolicy: Qt.NoFocus
            enabled: desktopSelectionMenu.selectedText.length > 0
            onTriggered: {
                if (desktopSelectionMenu.selectedText.length > 0) {
                    Clipboard.push(["text/plain", desktopSelectionMenu.selectedText]);
                }
                remoteWebview.triggerWebAction(WebEngineView.Copy);
            }
        }
        QQC2.MenuItem {
            text: i18n.tr("Paste")
            focusPolicy: Qt.NoFocus
            visible: desktopSelectionMenu.isContentEditable
            height: visible ? implicitHeight : 0
            enabled: desktopSelectionMenu.isContentEditable && desktopSelectionMenu.canPaste
            onTriggered: remoteWebview.triggerWebAction(WebEngineView.Paste)
        }
        QQC2.MenuItem {
            text: i18n.tr("Select All")
            focusPolicy: Qt.NoFocus
            enabled: desktopSelectionMenu.canSelectAll
            onTriggered: remoteWebview.triggerWebAction(WebEngineView.SelectAll)
        }
        QQC2.MenuSeparator {
            visible: desktopSelectionMenu.selectedText.trim().length > 0 || desktopSelectionMenu.isContentEditable
            height: visible ? implicitHeight : 0
        }
        QQC2.MenuItem {
            text: i18n.tr("Search Web")
            focusPolicy: Qt.NoFocus
            visible: desktopSelectionMenu.selectedText.trim().length > 0
            height: visible ? implicitHeight : 0
            onTriggered: {
                var q = desktopSelectionMenu.selectedText.trim();
                if (q.length > 0) {
                    if (!isWebApp && typeof browser !== 'undefined' && browser && typeof browser.searchText === 'function') {
                        browser.searchText(q);
                    } else if (!isWebApp && typeof browser !== 'undefined' && browser && typeof browser.openLinkInNewTabRequested === 'function') {
                        browser.openLinkInNewTabRequested("https://www.google.com/search?q=" + encodeURIComponent(q), false);
                    } else {
                        remoteWebview.url = "https://www.google.com/search?q=" + encodeURIComponent(q);
                    }
                }
            }
        }
        QQC2.MenuItem {
            objectName: "desktopSelectionMenu.printSelection"
            text: i18n.tr("Print selection…")
            focusPolicy: Qt.NoFocus
            visible: !isWebApp && desktopSelectionMenu.selectedText.trim().length > 0
            height: visible ? implicitHeight : 0
            onTriggered: {
                var txt = desktopSelectionMenu.selectedText;
                if (typeof browser !== 'undefined' && browser && typeof browser.printSelection === 'function') {
                    browser.printSelection(txt);
                }
            }
        }
        QQC2.MenuItem {
            text: i18n.tr("Undo")
            focusPolicy: Qt.NoFocus
            visible: desktopSelectionMenu.isContentEditable
            height: visible ? implicitHeight : 0
            onTriggered: remoteWebview.triggerWebAction(WebEngineView.Undo)
        }
        QQC2.MenuItem {
            text: i18n.tr("Redo")
            focusPolicy: Qt.NoFocus
            visible: desktopSelectionMenu.isContentEditable
            height: visible ? implicitHeight : 0
            onTriggered: remoteWebview.triggerWebAction(WebEngineView.Redo)
        }
    }

    Timer {
        id: syncTimerAfterSelectAll
        interval: 40
        onTriggered: remoteWebview.syncSelectionGeometry()
    }

    // Properly positioned modern tooltip (replaces QtWebEngine's misplaced Basic ControlsDelegates/ToolTip)
    AutoscrollOverlay {
        id: autoscrollOverlay
        targetWebview: remoteWebview
        hoveredUrl: remoteWebview.__hoveredLinkUrl
        eligible: remoteWebview.visible && remoteWebview.enabled && remoteWebview.activeTab
                  && !quickMenu.visible
    }

    Item {
        id: webTooltip
        objectName: "webTooltip"
        z: 105
        visible: text.length > 0 && remoteWebview.visible && remoteWebview.activeTab

        property string text: ""
        property real anchorX: 0
        property real anchorY: 0

        function showTip(tipText, reqX, reqY) {
            if (!tipText || tipText.length === 0) {
                hideTip();
                return;
            }
            anchorX = (remoteWebview.lastHoverX >= 0) ? remoteWebview.lastHoverX : (reqX || 0);
            anchorY = (remoteWebview.lastHoverY >= 0) ? remoteWebview.lastHoverY : (reqY || 0);
            text = tipText;
        }

        function hideTip() {
            text = "";
        }

        readonly property real padX: units.dp(8)
        readonly property real padY: units.dp(5)
        readonly property real maxTipWidth: Math.max(units.dp(80), Math.min(units.gu(40), remoteWebview.width - units.dp(16)))
        width: Math.min(maxTipWidth, tipLabel.implicitWidth + padX * 2)
        height: tipLabel.implicitHeight + padY * 2

        readonly property real desiredX: anchorX + units.dp(12)
        readonly property real desiredYBelow: anchorY + units.dp(20)
        readonly property bool fitsBelow: (desiredYBelow + height + units.dp(6)) <= remoteWebview.height

        x: Math.round(Math.max(units.dp(6), Math.min(Math.max(units.dp(6), remoteWebview.width - width - units.dp(6)), desiredX)))
        y: Math.round(fitsBelow
                      ? desiredYBelow
                      : Math.max(units.dp(6), anchorY - height - units.dp(8)))

        Rectangle {
            anchors.fill: parent
            anchors.margins: -units.dp(1)
            anchors.bottomMargin: -units.dp(2)
            radius: units.dp(5)
            color: "#22000000"
        }

        Rectangle {
            anchors.fill: parent
            radius: units.dp(4)
            color: "#F2242424"
            border.width: units.dp(1)
            border.color: "#33FFFFFF"
        }

        Text {
            id: tipLabel
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: webTooltip.padX
                rightMargin: webTooltip.padX
            }
            text: webTooltip.text
            color: "#FFFFFF"
            font.pixelSize: units.dp(12)
            wrapMode: Text.Wrap
            maximumLineCount: 6
            elide: Text.ElideRight
        }
    }

    property var __pendingWebFileDialogs: ({})
    property var __pendingDesktopMediaDialogs: ({})

    Component {
        id: remoteSelectOverrideComponent
        MorphSelectOverrideDialog {}
    }

    Connections {
        target: TabHostClient

        function onTabStateChanged(tid, state) {
            if (tid !== remoteWebview.tabId) return;
            remoteWebview.applyHostSnapshot(state);
        }

        function onTabFaviconUpdated(tid, iconUrl) {
            if (tid !== remoteWebview.tabId) return;
            remoteWebview.__updatingFromHost = true;
            remoteWebview.icon = "";
            remoteWebview.icon = iconUrl;
            remoteWebview.__updatingFromHost = false;
        }

        function onLoadingChanged(tid, loadInfo) {
            if (tid !== remoteWebview.tabId) return;
            remoteWebview.emitLoadingChanged(loadInfo);
            if (loadInfo && loadInfo.status === WebEngineView.LoadSucceededStatus) {
                remoteWebview.syncMobileSelectionToPage();
            }
        }

        function onFindFinished(tid, text, activeMatch, numberOfMatches) {
            if (tid !== remoteWebview.tabId) return;
            findCtrl.activeMatch = activeMatch;
            findCtrl.numberOfMatches = numberOfMatches;
        }

        function onFullscreenRequested(tid, toggleOn) {
            if (tid !== remoteWebview.tabId) return;
            remoteWebview.fullScreenRequested({
                toggleOn: !!toggleOn,
                accept: function() {},
                reject: function() { remoteWebview.fullScreenCancelled(); }
            });
        }

        function onWindowCloseRequested(tid) {
            if (tid !== remoteWebview.tabId) return;
            remoteWebview.windowCloseRequested();
        }

        function onCustomSchemeRequested(tid, payload) {
            if (tid !== remoteWebview.tabId) return;
            var targetUrlStr = (payload && payload.url) ? payload.url : "";
            if (!targetUrlStr) return;
            var sourceUrlStr = (payload && payload.sourceUrl) ? payload.sourceUrl : "";
            if (UrlUtils.hasCustomScheme(remoteWebview.url)) {
                remoteWebview.__updatingFromHost = true;
                remoteWebview.__syncedHostUrl = sourceUrlStr;
                remoteWebview.url = sourceUrlStr;
                remoteWebview.__updatingFromHost = false;
            }
            remoteWebview.navigationRequested({
                url: UrlUtils.urlFromString(targetUrlStr),
                sourceUrl: sourceUrlStr ? UrlUtils.urlFromString(sourceUrlStr) : remoteWebview.url,
                isMainFrame: payload.isMainFrame !== false,
                navigationType: (payload.navigationType !== undefined)
                    ? payload.navigationType
                    : WebEngineNavigationRequest.LinkClickedNavigation,
                accept: function() {},
                reject: function() {}
            });
        }

        function onPdfPrintingFinished(tid, filePath, success) {
            if (tid !== remoteWebview.tabId) return;
            remoteWebview.pdfPrintingFinished(filePath || "", !!success);
        }

        function onPrintRequested(tid) {
            if (tid !== remoteWebview.tabId) return;
            remoteWebview.printRequested();
        }

        function onNewWindowRequested(parentTid, payload) {
            if (parentTid !== remoteWebview.tabId) return;
            remoteWebview.newWindowRequested({
                requestedUrl: payload.url || "",
                destination: payload.destination,
                userInitiated: !!payload.userInitiated,
                newTabId: payload.newTabId || 0,
                openIn: function(targetView) {
                    if (targetView && payload.newTabId) {
                        targetView.attachTabId = payload.newTabId;
                    }
                }
            });
        }

        function onInputMethodStateChanged(tid, im) {
            if (tid !== remoteWebview.tabId) return;
            var zf = remoteWebview.zoomFactor > 0 ? remoteWebview.zoomFactor : 1.0;
            var ed = !!(im && im.editable);
            var rect = ed
                ? Qt.rect((im.rectX || 0) * zf, (im.rectY || 0) * zf,
                          Math.max(1, (im.rectW || 0) * zf), Math.max(1, (im.rectH || 0) * zf))
                : Qt.rect(0, 0, 0, 0);
            remoteWebview.setInputMethodState(ed, ed ? (im.hints || 0) : 0, rect, ed ? (im.tapSeq || 0) : 0);
        }

        function onTooltipRequested(tid, tip) {
            if (tid !== remoteWebview.tabId) return;
            if (tip && tip.visible && tip.text && tip.text.length > 0) {
                webTooltip.showTip(tip.text, tip.x || 0, tip.y || 0);
            } else {
                webTooltip.hideTip();
            }
        }

        function onAutofillSuggestionsChanged(tid, payload) {
            if (tid !== remoteWebview.tabId) return;
            autofillPopup.showPayload(payload);
        }

        function onAutofillSavePromptRequested(tid, payload) {
            if (tid !== remoteWebview.tabId || remoteWebview.incognito) return;
            if (typeof browser !== "undefined" && browser && typeof browser.showAutofillSavePrompt === "function") {
                browser.showAutofillSavePrompt(payload);
            }
        }

        function onLinkHovered(tid, hoveredUrl) {
            if (tid !== remoteWebview.tabId) return;
            remoteWebview.__hoveredLinkUrl = hoveredUrl || "";
            remoteWebview.linkHovered(hoveredUrl || "");
        }

        function onCursorShapeChanged(tid, shape) {
            if (tid !== remoteWebview.tabId) return;
            remoteWebview.setCursorShape(shape);
        }

        function onSelectionStateChanged(tid, sel) {
            if (tid !== remoteWebview.tabId) return;
            if (sel && sel.hasSelection && sel.text && sel.text.length > 0) {
                var zf = remoteWebview.zoomFactor > 0 ? remoteWebview.zoomFactor : 1.0;
                if (sel.text !== selectionOverlay.selectedText) {
                    quickMenu.dismissed = false;
                    quickMenu.showMoreActions = false;
                }
                selectionOverlay.selectedText = sel.text;
                selectionOverlay.mouseDown = !!sel.mouseDown && !selectionOverlay.draggingHandle;
                selectionOverlay.startX = sel.startX * zf;
                selectionOverlay.startY = sel.startY * zf;
                selectionOverlay.startTop = sel.startTop * zf;
                selectionOverlay.endX = sel.endX * zf;
                selectionOverlay.endY = sel.endY * zf;
                selectionOverlay.endTop = sel.endTop * zf;
                selectionOverlay.hasSelection = true;

                quickMenu.isContentEditable = !!sel.isEditable;
                quickMenu.canSelectAll = true;
                quickMenu.canPaste = !!sel.isEditable && !!(Clipboard.data && Clipboard.data.text && Clipboard.data.text.length > 0);
                quickMenu.selectedTextLength = sel.text.length;
                quickMenu.bounds = Qt.rect(sel.boundsX * zf, sel.boundsY * zf, sel.boundsW * zf, sel.boundsH * zf);
                if (remoteWebview.mobileSelectionMode && !selectionOverlay.mouseDown && !selectionOverlay.draggingHandle && !quickMenu.dismissed) {
                    quickMenu.visible = true;
                } else if (!remoteWebview.mobileSelectionMode) {
                    quickMenu.visible = false;
                }
            } else {
                selectionOverlay.hasSelection = false;
                selectionOverlay.mouseDown = false;
                selectionOverlay.selectedText = "";
                quickMenu.dismissed = false;
                if (!quickMenu.manualContextMenu) {
                    quickMenu.visible = false;
                }
            }
        }

        function onContextMenuRequested(tid, payload) {
            if (tid !== remoteWebview.tabId) return;
            if ((payload.linkUrl || payload.mediaUrl) && remoteWebview.contextMenu) {
                var modelObj = Qt.createQmlObject('import QtQuick; QtObject { property url linkUrl: ""; property url srcUrl: ""; property string linkText: ""; property int mediaType: 0; property point position: Qt.point(0, 0); property string selectionText: ""; signal closeRequested(); function close() { closeRequested(); } function saveMedia() {} }', remoteWebview, "RemoteContextModel");
                modelObj.linkUrl = payload.linkUrl || "";
                modelObj.srcUrl = payload.mediaUrl || "";
                modelObj.linkText = payload.linkText || "";
                modelObj.mediaType = payload.mediaType || 0;
                modelObj.position = Qt.point(payload.x || 0, payload.y || 0);
                modelObj.selectionText = payload.selectedText || "";
                var pop = PopupUtils.open(remoteWebview.contextMenu, remoteWebview, {
                    contextModel: modelObj,
                    actions: remoteWebview.contextualActions,
                    webview: remoteWebview
                });
                internal.contextPopover = pop;
                modelObj.closeRequested.connect(function() {
                    if (internal.contextPopover === pop) {
                        PopupUtils.close(pop);
                        internal.contextPopover = null;
                    }
                    modelObj.destroy();
                });
            } else if (!remoteWebview.mobileSelectionMode) {
                quickMenu.manualContextMenu = false;
                quickMenu.visible = false;
                var selTxt = (payload.selectedText && payload.selectedText.length > 0)
                    ? payload.selectedText
                    : selectionOverlay.selectedText;
                var editable = !!payload.isContentEditable;
                if ((selTxt && selTxt.length > 0) || editable) {
                    desktopSelectionMenu.selectedText = selTxt || "";
                    desktopSelectionMenu.isContentEditable = editable;
                    desktopSelectionMenu.canSelectAll = (payload.editFlags & ContextMenuRequest.CanSelectAll) !== 0 || true;
                    desktopSelectionMenu.canPaste = (payload.editFlags & ContextMenuRequest.CanPaste) !== 0
                        || (editable && !!(Clipboard.data && Clipboard.data.text && Clipboard.data.text.length > 0));
                    desktopSelectionMenu.popup(Math.round(payload.x || 0), Math.round(payload.y || 0));
                } else {
                    desktopSelectionMenu.close();
                }
            } else {
                quickMenu.manualContextMenu = true;
                quickMenu.dismissed = false;
                quickMenu.showMoreActions = false;
                quickMenu.isContentEditable = !!payload.isContentEditable;
                quickMenu.canSelectAll = (payload.editFlags & ContextMenuRequest.CanSelectAll) !== 0;
                quickMenu.canPaste = (payload.editFlags & ContextMenuRequest.CanPaste) !== 0;
                quickMenu.selectedTextLength = payload.selectedText ? payload.selectedText.length : 0;
                quickMenu.bounds = Qt.rect(payload.x || 0, payload.y || 0, 0, 0);
                quickMenu.visible = true;
            }
        }

        function onDialogRequested(tid, kind, payload) {
            if (tid !== remoteWebview.tabId) return;
            var did = payload.dialogId;
            if (kind === "cert") {
                var host = UrlUtils.extractHost(payload.url || "");
                var dlg = PopupUtils.open(Qt.resolvedUrl("CertificateVerificationDialog.qml"), remoteWebview, {
                    host: host,
                    localizedErrorMessage: payload.description || "",
                    errorIsOverridable: !!payload.isOverridable
                });
                var certHandled = false;
                var dlgShown = !!dlg.visible;
                var finishCert = function(accepted) {
                    if (certHandled) return;
                    certHandled = true;
                    if (host && remoteWebview) {
                        var copy = Object.assign({}, remoteWebview.certificateErrorsMap);
                        var profCopy = (remoteWebview.profile && remoteWebview.profile.certificateErrorsMap !== undefined)
                            ? Object.assign({}, remoteWebview.profile.certificateErrorsMap)
                            : null;
                        if (accepted) {
                            var entry = {
                                url: payload.url || "",
                                description: payload.description || "",
                                overridable: !!payload.isOverridable,
                                isOverridable: !!payload.isOverridable,
                                type: payload.type
                            };
                            copy[host] = entry;
                            if (profCopy) {
                                profCopy[host] = entry;
                            }
                        } else {
                            delete copy[host];
                            if (profCopy) {
                                delete profCopy[host];
                            }
                        }
                        remoteWebview.certificateErrorsMap = copy;
                        if (profCopy && remoteWebview.profile) {
                            remoteWebview.profile.certificateErrorsMap = profCopy;
                        }
                    }
                    if (remoteWebview && remoteWebview.tabId) {
                        TabHostClient.respondDialog(remoteWebview.tabId, "cert", did, accepted);
                    }
                };
                dlg.visibleChanged.connect(function() {
                    if (!dlg) return;
                    if (dlg.visible) {
                        dlgShown = true;
                    } else if (dlgShown && !dlg.__decisionMade) {
                        finishCert(false);
                    }
                });
                dlg.accept.connect(function() { finishCert(true); });
                dlg.reject.connect(function() { finishCert(false); });
                dlg.Component.destruction.connect(function() { finishCert(false); });
            } else if (kind === "js") {
                if (payload.type === JavaScriptDialogRequest.DialogTypeAlert) {
                    var ad = PopupUtils.open(Qt.resolvedUrl("AlertDialog.qml"), remoteWebview, { message: payload.message || "" });
                    ad.accept.connect(function() { TabHostClient.respondDialog(tid, "js", did, true); });
                } else if (payload.type === JavaScriptDialogRequest.DialogTypeConfirm) {
                    var cd = PopupUtils.open(Qt.resolvedUrl("ConfirmDialog.qml"), remoteWebview, { message: payload.message || "" });
                    cd.accept.connect(function() { TabHostClient.respondDialog(tid, "js", did, true); });
                    cd.reject.connect(function() { TabHostClient.respondDialog(tid, "js", did, false); });
                } else if (payload.type === JavaScriptDialogRequest.DialogTypePrompt && payload.message === "XX-MORPH-SELECT-OVERRIDE-XX") {
                    var selDlg = PopupUtils.open(remoteSelectOverrideComponent, remoteWebview, {
                        options: payload.defaultText || "",
                        anchorItem: remoteWebview,
                        zoomFactor: remoteWebview.zoomFactor > 0 ? remoteWebview.zoomFactor : 1.0,
                        desktopStyle: BrowserUtils.desktopMode
                    });
                    if (!selDlg) {
                        TabHostClient.respondDialog(tid, "js", did, false);
                    } else {
                        selDlg.accept.connect(function(chosenIdx) {
                            TabHostClient.respondDialog(tid, "js", did, true, { text: String(chosenIdx) });
                        });
                        selDlg.reject.connect(function() {
                            TabHostClient.respondDialog(tid, "js", did, false);
                        });
                    }
                } else if (payload.type === JavaScriptDialogRequest.DialogTypePrompt) {
                    var pd = PopupUtils.open(Qt.resolvedUrl("PromptDialog.qml"), remoteWebview, {
                        message: payload.message || "",
                        defaultValue: payload.defaultText || ""
                    });
                    pd.accept.connect(function(txt) { TabHostClient.respondDialog(tid, "js", did, true, { text: txt }); });
                    pd.reject.connect(function() { TabHostClient.respondDialog(tid, "js", did, false); });
                } else {
                    var bud = PopupUtils.open(Qt.resolvedUrl("BeforeUnloadDialog.qml"), remoteWebview);
                    bud.accept.connect(function() { TabHostClient.respondDialog(tid, "js", did, true); });
                    bud.reject.connect(function() { TabHostClient.respondDialog(tid, "js", did, false); });
                }
            } else if (kind === "auth") {
                var authDlg = PopupUtils.open(Qt.resolvedUrl("HttpAuthenticationDialog.qml"), remoteWebview, {
                    host: UrlUtils.extractHost(payload.url || ""),
                    realm: payload.realm || ""
                });
                authDlg.accept.connect(function(u, p) {
                    TabHostClient.respondDialog(tid, "auth", did, true, { user: u, password: p });
                });
                authDlg.reject.connect(function() {
                    TabHostClient.respondDialog(tid, "auth", did, false);
                });
            } else if (kind === "color") {
                var colDlg = PopupUtils.open(Qt.resolvedUrl("ColorSelectDialog.qml"), remoteWebview, {
                    defaultValue: payload.color || "#ffffff"
                });
                colDlg.accept.connect(function(c) { TabHostClient.respondDialog(tid, "color", did, true, { color: c }); });
                colDlg.reject.connect(function() { TabHostClient.respondDialog(tid, "color", did, false); });
            } else if (kind === "file") {
                var useContentHub = (typeof __runningConfined !== "undefined" && __runningConfined
                                     && typeof screenDiagonal !== "undefined" && screenDiagonal < 190
                                     && (payload.mode === FileDialogRequest.FileModeOpen
                                         || payload.mode === FileDialogRequest.FileModeOpenMultiple));
                if (useContentHub) {
                    var chDlg = PopupUtils.open(Qt.resolvedUrl("ContentPickerDialog.qml"), remoteWebview);
                    chDlg.allowMultipleFiles = (payload.mode === FileDialogRequest.FileModeOpenMultiple);
                    chDlg.accept.connect(function(files) {
                        TabHostClient.respondDialog(tid, "file", did, files && files.length > 0, { files: files || [] });
                    });
                    chDlg.reject.connect(function() {
                        TabHostClient.respondDialog(tid, "file", did, false);
                    });
                } else {
                    var wfDlg = PopupUtils.open(Qt.resolvedUrl("WebFileDialog.qml"), remoteWebview, {
                        mode: payload.mode,
                        defaultFileName: payload.defaultFileName || "",
                        acceptedMimeTypes: payload.acceptedMimeTypes || []
                    });
                    if (wfDlg) {
                        var wfKey = String(did);
                        remoteWebview.__pendingWebFileDialogs[wfKey] = { tabId: tid, dialogId: did, dialog: wfDlg };
                        wfDlg.accepted.connect(function(files) {
                            delete remoteWebview.__pendingWebFileDialogs[wfKey];
                            TabHostClient.respondDialog(tid, "file", did, !!(files && files.length > 0), { files: files || [] });
                        });
                        wfDlg.rejected.connect(function() {
                            delete remoteWebview.__pendingWebFileDialogs[wfKey];
                            TabHostClient.respondDialog(tid, "file", did, false);
                        });
                    } else {
                        TabHostClient.respondDialog(tid, "file", did, false);
                    }
                }
            } else if (kind === "permission") {
                if (payload.feature === WebEnginePermission.PermissionType.Geolocation) {
                    var domain = UrlUtils.extractHost(payload.origin || "");
                    var geoDlg = PopupUtils.open(Qt.resolvedUrl("GeolocationPermissionRequest.qml"), remoteWebview, {
                        securityOrigin: payload.origin || "",
                        showRememberDecisionCheckBox: (domain !== "") && !remoteWebview.incognito
                    });
                    geoDlg.allow.connect(function() { TabHostClient.respondDialog(tid, "permission", did, true); });
                    geoDlg.allowPermanently.connect(function() {
                        TabHostClient.respondDialog(tid, "permission", did, true);
                        if (domain !== "") {
                            DomainSettingsModel.setLocationPreference(domain, DomainSettingsModel.AllowLocationAccess);
                        }
                    });
                    geoDlg.reject.connect(function() { TabHostClient.respondDialog(tid, "permission", did, false); });
                    geoDlg.rejectPermanently.connect(function() {
                        TabHostClient.respondDialog(tid, "permission", did, false);
                        if (domain !== "") {
                            DomainSettingsModel.setLocationPreference(domain, DomainSettingsModel.DenyLocationAccess);
                        }
                    });
                } else {
                    var medDlg = PopupUtils.open(Qt.resolvedUrl("MediaAccessDialog.qml"), remoteWebview, {
                        origin: payload.origin || "",
                        feature: payload.feature
                    });
                    medDlg.accept.connect(function() { TabHostClient.respondDialog(tid, "permission", did, true); });
                    medDlg.reject.connect(function() { TabHostClient.respondDialog(tid, "permission", did, false); });
                }
            } else if (kind === "desktopMedia") {
                var dmDlg = PopupUtils.open(Qt.resolvedUrl("DesktopMediaDialog.qml"), remoteWebview, {
                    remoteMode: true,
                    remoteScreens: payload.screens || [],
                    remoteWindows: payload.windows || []
                });
                remoteWebview.__pendingDesktopMediaDialogs[did] = dmDlg;
                dmDlg.screenSelected.connect(function(idx) {
                    delete remoteWebview.__pendingDesktopMediaDialogs[did];
                    TabHostClient.respondDialog(tid, "desktopMedia", did, true, { sourceType: "screen", index: idx });
                });
                dmDlg.windowSelected.connect(function(idx) {
                    delete remoteWebview.__pendingDesktopMediaDialogs[did];
                    TabHostClient.respondDialog(tid, "desktopMedia", did, true, { sourceType: "window", index: idx });
                });
                dmDlg.cancelled.connect(function() {
                    delete remoteWebview.__pendingDesktopMediaDialogs[did];
                    TabHostClient.respondDialog(tid, "desktopMedia", did, false);
                });
            } else if (kind === "desktopMediaUpdate") {
                var activeDm = remoteWebview.__pendingDesktopMediaDialogs[did];
                if (activeDm) {
                    activeDm.remoteScreens = payload.screens || [];
                    activeDm.remoteWindows = payload.windows || [];
                }
            }
        }
    }

    Component.onCompleted: {
        var bt = __btRef();
        var makeActive = bt ? !!bt.current : true;
        var winId = windowIdHint;
        if (!winId && typeof browser !== "undefined" && browser && browser.windowInstanceId) {
            winId = browser.windowInstanceId;
        }
        TabHostClient.ensureConnected(winId, Math.max(1, Math.round(width || 1280)), Math.max(1, Math.round(height || 720)), scaleFactor);

        if (attachTabId > 0) {
            remoteWebview.tabId = attachTabId;
            TabHostClient.attachTab(attachTabId, makeActive);
            __syncedHostUrl = url ? url.toString() : "";
            __initializedTab = true;
        } else {
            var initUrlStr = url ? url.toString() : "";
            if (initUrlStr.length > 0) {
                __pendingNavUrl = initUrlStr;
            }
            var newId = TabHostClient.createTab({
                url: initUrlStr,
                incognito: incognito,
                makeActive: makeActive,
                zoomFactor: initialZoomFactor > 0 ? initialZoomFactor : 1.0,
                sessionStorageByOrigin: initialSessionStorage || {},
                desktopMode: BrowserUtils.desktopMode
            });
            remoteWebview.tabId = newId;
            __syncedHostUrl = initUrlStr;
            __initializedTab = true;
            var curUrlStr = url ? url.toString() : "";
            if (newId > 0 && curUrlStr !== initUrlStr) {
                __syncedHostUrl = curUrlStr;
                __pendingNavUrl = curUrlStr;
                TabHostClient.setTabUrl(newId, url);
            }
        }
    }

    Component.onDestruction: {
        for (var reqKey in __pendingWebFileDialogs) {
            if (Object.prototype.hasOwnProperty.call(__pendingWebFileDialogs, reqKey)) {
                var pending = __pendingWebFileDialogs[reqKey];
                delete __pendingWebFileDialogs[reqKey];
                if (pending && pending.dialog) {
                    pending.dialog.__decisionMade = true;
                    PopupUtils.close(pending.dialog);
                }
                if (pending && pending.tabId > 0 && pending.dialogId > 0) {
                    TabHostClient.respondDialog(pending.tabId, "file", pending.dialogId, false);
                }
            }
        }
        __pendingWebFileDialogs = ({});
        for (var dmDid in __pendingDesktopMediaDialogs) {
            if (Object.prototype.hasOwnProperty.call(__pendingDesktopMediaDialogs, dmDid)) {
                var dmObj = __pendingDesktopMediaDialogs[dmDid];
                delete __pendingDesktopMediaDialogs[dmDid];
                TabHostClient.respondDialog(tabId, "desktopMedia", parseInt(dmDid, 10), false);
                if (dmObj && typeof dmObj.finishCancel === "function") {
                    dmObj.__decisionMade = true;
                    PopupUtils.close(dmObj);
                }
            }
        }
        __pendingDesktopMediaDialogs = ({});
        if (!suppressCloseOnDestroy && tabId > 0) {
            TabHostClient.closeTab(tabId);
        }
    }

    AutofillPopup {
        id: autofillPopup
        zoomScale: remoteWebview.zoomFactor > 0 ? remoteWebview.zoomFactor : 1.0
        onSuggestionSelected: function(kind, entryId, fieldId) {
            if (remoteWebview.tabId > 0) {
                TabHostClient.applyAutofillSuggestion(remoteWebview.tabId, kind, entryId, fieldId);
            }
        }
        onManageRequested: {
            if (typeof browser !== "undefined" && browser && typeof browser.openAutofillSettings === "function") {
                browser.openAutofillSettings();
            }
        }
    }
}

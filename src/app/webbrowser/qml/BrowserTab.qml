/*
 * Copyright 2014-2017 Canonical Ltd.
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
import QtWebEngine
import webbrowserapp.private 0.1
import webbrowsercommon.private 0.1

FocusScope {
    id: tab

    property string uniqueId: this.toString() + "-" + Date.now()
    property url initialUrl
    property string initialTitle
    property url initialIcon
    property var request
    property var restoredBackHistory: []
    property var restoredForwardHistory: []
    property var initialSessionStorage: ({})
    property real initialZoomFactor: 0
    property var attachTabId: 0
    property string windowIdHint: ""
    property real initialScrollX: 0
    property real initialScrollY: 0
    property bool hasInitialScrollPosition: false
    property bool __transferOutPending: false
    property bool suppressHideOnMove: false
    property Component webviewComponent
    readonly property var webview: webviewContainer.webview
    readonly property url url: webview ? webview.url : initialUrl
    readonly property string title: webview ? webview.title : initialTitle
    readonly property url icon: webview ? webview.icon : initialIcon
    readonly property url localIcon: faviconFetcher.localUrl
    property url preview
    property bool current: false
    readonly property real lastCurrent: internal.lastCurrent
    property bool incognito
    readonly property bool empty: !url.toString() && !initialUrl.toString() && !request
    property bool loadingPreview: false
    // Tab previews are only ever shown at small sizes (tab switcher tiles,
    // new-tab-page thumbnails), so grabbing at full native/DPR resolution is
    // wasted GPU readback work. A single, modestly-sized grab is plenty and
    // is far cheaper on GPUs behind a translation layer (e.g. libhybris),
    // where grabToImage()'s FBO render + readback is comparatively expensive.
    readonly property size previewSize: webview ? Qt.size(webview.width/3,
                                                webview.height/3) : Qt.size(0,0)

    visible: false

    // Used as a workaround for https://launchpad.net/bugs/1502675 :
    // invoke this on a tab shortly before it is set current.
    signal aboutToShow()

    //store preview to avoid clearing by garbage collector
    Image {
        source: preview ? preview : ""
        visible: false
    }

    FaviconFetcher {
        id: faviconFetcher
        shouldCache: !tab.incognito
        url: tab.icon
    }

    FocusScope {
        id: webviewContainer
        anchors.fill: parent
        focus: true
        clip: true
        property var webview: null

        Rectangle {
            anchors.fill: parent
            color: "#18181c"
            visible: webview && webview.isMobileEmulation
            z: -2

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.NoButton
                onWheel: function(wheel) {
                    if (webview && typeof webview.forwardWheelDelta === "function") {
                        webview.forwardWheelDelta(wheel.pixelDelta.x, wheel.pixelDelta.y,
                                                  wheel.angleDelta.x, wheel.angleDelta.y,
                                                  wheel.buttons, wheel.modifiers, !!wheel.inverted)
                        wheel.accepted = true
                    }
                }
            }
        }

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: (webview && webview.isMobileEmulation) ? webview.width : 0
            visible: webview && webview.isMobileEmulation
            color: "transparent"
            z: -1
            border.color: "#383840"
            border.width: 1
        }
    }

    function _buildWebviewProperties() {
        var properties = {'tab': tab, 'incognito': incognito, 'url': initialUrl}
        if (typeof TabHostClient !== "undefined" && TabHostClient.enabled) {
            properties['attachTabId'] = attachTabId ? attachTabId : 0
            properties['initialZoomFactor'] = initialZoomFactor > 0 ? initialZoomFactor : 1.0
            properties['initialSessionStorage'] = initialSessionStorage || {}
            properties['windowIdHint'] = windowIdHint || ""
        }
        return properties
    }

    function load() {
        if (!webview && !internal.incubator) {
            var properties = _buildWebviewProperties()
            var incubator = webviewComponent.incubateObject(webviewContainer, properties)
            if (incubator === null) {
                console.warn("Webview incubator failed to initialize")
                return
            }
            if (incubator.status === Component.Ready) {
                webviewContainer.webview = incubator.object
                if (tab.initialUrl.toString().length > 0 && incubator.object.url.toString() !== tab.initialUrl.toString()) {
                    incubator.object.url = tab.initialUrl
                }
                return
            }
            internal.incubator = incubator
            incubator.onStatusChanged = function(status) {
                if (status === Component.Ready) {
                    webviewContainer.webview = incubator.object
                    if (tab.initialUrl.toString().length > 0 && incubator.object.url.toString() !== tab.initialUrl.toString()) {
                        incubator.object.url = tab.initialUrl
                    }
                } else if (status === Component.Error) {
                    console.warn("Webview failed to incubate")
                }
                internal.incubator = null
            }
        }
    }

    function loadSync() {
        if (webview) {
            return webview
        }
        if (internal.incubator) {
            internal.incubator.forceCompletion()
            if (webview) {
                return webview
            }
            if (internal.incubator && internal.incubator.status === Component.Ready && internal.incubator.object) {
                webviewContainer.webview = internal.incubator.object
                if (tab.initialUrl.toString().length > 0 && webviewContainer.webview.url.toString() !== tab.initialUrl.toString()) {
                    webviewContainer.webview.url = tab.initialUrl
                }
                internal.incubator = null
                return webviewContainer.webview
            }
            internal.incubator = null
        }
        var obj = webviewComponent.createObject(webviewContainer, _buildWebviewProperties())
        if (obj) {
            webviewContainer.webview = obj
        } else {
            console.warn("Webview failed to create synchronously")
        }
        return webviewContainer.webview
    }

    function loadExisting(existingTab) {
        if (!webview && !internal.incubator) {
            // Reparent the webview and any other vars
            existingTab.webview.parent = webviewContainer;
            existingTab.webview.tab = tab;

            // Set the webview into this window
            webviewContainer.webview = existingTab.webview;
        }
    }

    property bool isClosing: false

    function unload() {
        if (webview) {
            initialUrl = webview.url
            initialTitle = webview.title
            initialIcon = webview.icon
            if (typeof webview.morphExportHistoryState === "function") {
                var hs = webview.morphExportHistoryState()
                restoredBackHistory = hs.back || []
                restoredForwardHistory = hs.forward || []
            }
            if (webview.__tabSessionStorageByOrigin) {
                initialSessionStorage = webview.__tabSessionStorageByOrigin
            }
            initialZoomFactor = webview.zoomFactor
            if (webview.scrollPosition) {
                initialScrollX = webview.scrollPosition.x
                initialScrollY = webview.scrollPosition.y
                hasInitialScrollPosition = (initialScrollX > 0 || initialScrollY > 0)
            }
            webview.destroy()
        }
    }

    function reload() {
        if (webview) {
            webview.reload()
        } else {
            load()
        }
    }

    function reloadAndBypassCache() {
        if (webview) {
            if (typeof webview.reloadAndBypassCache === "function") {
                webview.reloadAndBypassCache()
            } else {
                webview.reload()
            }
        } else {
            load()
        }
    }

    function close(reparentDestroy) {
        isClosing = true
        visible = false
        z = -1
        var _url = url
        unload()
        if (_url.toString()) PreviewManager.checkDelete(_url)

        if (reparentDestroy || reparentDestroy === undefined) {
            // Destroys context and object
            Reparenter.destroyContextAndObject(tab);
        } else {
            destroy();
        }
    }

    QtObject {
        id: internal
        property bool hiding: false
        property var incubator: null
        property real lastCurrent: 0
    }

    // When current is set to false, delay hiding the tab contents to give it
    // an opportunity to grab an up-to-date capture. This works well if and
    // only if embedders do not set the 'visible' property directly or
    // indirectly on instances of a BrowserTab.
    onCurrentChanged: {
        if (isClosing) {
            visible = false
            return
        }
        if (suppressHideOnMove && !current) {
            return
        }
        internal.lastCurrent = Date.now()
        if (current) {
            internal.hiding = false
            z = 1
            opacity = 1
            visible = true
        } else if (visible && !internal.hiding) {
            z = -1
            if (isClosing || !webview || webview.incognito) {
                // XXX: Do not grab a capture in incognito mode, as we don’t
                // want to write anything to disk. This means tab previews won’t
                // be available. In the future, we’ll want to grab a capture
                // and cache it in memory, but QQuickItem::grabToImage doesn’t
                // allow that.
                visible = false
                return
            }

            if (url.toString().length === 0) {
                visible = false
                return
            }

            if (Window.visibility == Window.Hidden) {
                visible = false
                return
            }

            internal.hiding = true
            // Single grab: reuse the same capture for the in-memory preview
            // and the on-disk thumbnail instead of grabbing the webview twice.
            var grabStarted = webview.grabToImage(function(result) {
                internal.hiding = false
                if (!current && !suppressHideOnMove) {
                    visible = false
                }
                if (!isClosing && result && result.url) {
                    preview = result.url
                    PreviewManager.saveToDisk(result, url)
                }
            }, previewSize);
            if (!grabStarted) {
                internal.hiding = false
                if (!current && !suppressHideOnMove) {
                    visible = false
                }
            }
        }
    }

    Connections {
        target: recentView
        function onVisibleChanged() {
            if (recentView && recentView.visible && tab.visible && current && !empty && webview && !webview.incognito) {
                preview = ""
                loadingPreview = true
                var grabStarted = webview.grabToImage(function(result) {
                    if (!isClosing && result && result.url) {
                        preview = result.url
                        PreviewManager.saveToDisk(result, url)
                    }
                    loadingPreview = false
                }, previewSize);
                if (!grabStarted) {
                    loadingPreview = false
                }
            }
        }
    }

    onAboutToShow: {
        if (!current) {
            opacity = 0
            z = 1
            visible = true
            load()
        }
    }

    Component.onCompleted: {
        if (request) {
            // Instantiating the webview cannot be delayed because the request
            // object is destroyed after exiting the newViewRequested signal handler.
            var properties = {"tab": tab, 'incognito': incognito}
            if (TabHostClient.enabled && request.newTabId !== undefined && request.newTabId > 0) {
                properties['attachTabId'] = request.newTabId
            }
            webviewContainer.webview = webviewComponent.createObject(webviewContainer, properties)
            request.openIn(webviewContainer.webview)
        }
    }
}

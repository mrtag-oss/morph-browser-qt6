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
import Morph.Ui 1.0
import webbrowserapp.private 0.1
import webbrowsercommon.private 0.1
import QtWebEngine
import "../actions" as Actions
import ".."

// FIXME: This component breaks encapsulation: it uses variables not defined in
// itself. However this is an acceptable tradeoff with regards to
// startup time performance. Indeed having this component defined as a separate
// QML file as opposed to inline makes it possible to cache its compiled form.

Component {
    id: tabComponent

    BrowserTab {
        id: browserTab
        anchors.fill: parent
        incognito: browser ? browser.incognito : false
        current: browser ? browser.tabsModel && browser.tabsModel.currentTab === this : false
        focus: current

        property var bottomEdgeHandle
        property var browser
        property var chrome
        property var chromeController
        property var contentHandlerLoader
        property var downloadDialogLoader
        property var downloadsViewLoader
        property var filePickerLoader
        property var internal
        property var recentView
        property var tabsModel
        property bool readerMode: false
        property bool isReaderable: false

        Item {
            id: contextualMenuTarget
            visible: false
        }

        webviewComponent: TabHostClient.enabled ? remoteWebviewComp : localWebviewComp

        Component {
            id: remoteWebviewComp

            RemoteWebView {
                id: remoteWebviewImpl
                readonly property bool current: tab ? tab.current : false
                currentWebview: browser ? browser.currentWebview : null
                isMobileEmulation: (typeof browser !== 'undefined' && browser && browser.settings && !browser.settings.setDesktopMode && parent && parent.width > 770)
                x: isMobileEmulation ? Math.round(((parent ? parent.width : width) - width) / 2) : 0
                y: 0
                width: isMobileEmulation ? Math.min(parent ? parent.width : 480, 480) : (parent ? parent.width : 0)
                height: parent ? parent.height : 0
                focus: true
                enabled: current && !bottomEdgeHandle.dragging && !recentView.visible
            }
        }

        Component {
            id: localWebviewComp

            WebViewImpl {
                id: webviewimpl

                property BrowserTab tab
                readonly property bool current: tab.current

                currentWebview: browser ? browser.currentWebview : null

                readonly property bool isMobileEmulation: (typeof browser !== 'undefined' && browser && browser.settings && !browser.settings.setDesktopMode && parent && parent.width > 770)

                x: isMobileEmulation ? Math.round(((parent ? parent.width : width) - width) / 2) : 0
                y: 0

                width: isMobileEmulation ? Math.min(parent ? parent.width : 480, 480) : (parent ? parent.width : 0)
                height: parent ? parent.height : 0

                focus: true

                enabled: current && !bottomEdgeHandle.dragging && !recentView.visible

                Component.onCompleted: {
                    var readabilityScript = WebEngine.script();
                    readabilityScript.name = "readability";
                    readabilityScript.injectionPoint = WebEngineScript.DocumentReady;
                    readabilityScript.sourceUrl = Qt.resolvedUrl("assets/readability.js")
                    readabilityScript.runsOnSubframes = true;
                    readabilityScript.worldId = WebEngineScript.MainWorld;
                    userScripts.insert(readabilityScript);

                    var readabilityReaderableScript = WebEngine.script();
                    readabilityReaderableScript.injectionPoint = WebEngineScript.DocumentReady;
                    readabilityReaderableScript.sourceUrl = Qt.resolvedUrl("assets/readability-readerable.js");
                    readabilityReaderableScript.runsOnSubframes = true;
                    readabilityReaderableScript.worldId = WebEngineScript.MainWorld;
                    userScripts.insert(readabilityReaderableScript);
                }
            }
        }

        QtObject {
            id: webviewInternal
            property url storedUrl: ""
            property bool titleSet: false
            property string title: ""
            property string lastDiscoveredUrl: ""
            property int navGeneration: 0

            function discoverCurrentPage(targetUrl) {
                var wv = browserTab.webview
                if (!wv || wv.incognito || !targetUrl) {
                    return
                }
                var expectedGeneration = webviewInternal.navGeneration
                wv.runJavaScript(
                    "(function(){var l=document.querySelector('link[rel~=\"search\"][type=\"application/opensearchdescription+xml\"]');return {title:document.title||'',osHref:l?(l.href||''):'',osTitle:l?(l.title||''):''};})()",
                    function(info) {
                        var wvNow = browserTab.webview
                        if (!browser || !browser.recordDiscoveredSearchVisit
                                || !wvNow || wvNow.incognito
                                || expectedGeneration !== webviewInternal.navGeneration) {
                            return
                        }
                        var pageTitle = (info && info.title) ? info.title : wvNow.title
                        var osTitle = (info && info.osTitle) ? info.osTitle : ""
                        browser.recordDiscoveredSearchVisit(targetUrl, pageTitle, osTitle)
                        if (info && info.osHref && browser.fetchAndApplyOpenSearchXml) {
                            browser.fetchAndApplyOpenSearchXml(targetUrl, info.osHref)
                        }
                    }
                );
            }
        }

        Timer {
            id: spaDiscoveryTimer
            interval: 200
            repeat: false
            onTriggered: {
                var wv = browserTab.webview
                if (!wv || wv.incognito || wv.loading) {
                    return
                }
                var curUrl = wv.url.toString()
                if (curUrl !== "" && curUrl !== webviewInternal.lastDiscoveredUrl) {
                    webviewInternal.lastDiscoveredUrl = curUrl
                    webviewInternal.discoverCurrentPage(curUrl)
                }
            }
        }

        Connections {
            target: browserTab.webview

            function onNewWindowRequested(request) {
                var wv = browserTab.webview
                if (browser && browser.handleCustomSchemeUrl(request.requestedUrl, wv ? wv.url : "", false)) {
                    return;
                }

                switch (request.destination) {
                case WebEngineView.NewViewInTab:
                    browser.newViewInNewTabRequested(request, false);
                    break;
                case WebEngineView.NewViewInBackgroundTab:
                    browser.newViewInNewTabRequested(request, true);
                    break;
                case WebEngineView.NewViewInWindow:
                    browser.newViewInNewWindowRequested(request, browser.incognito);
                    break;
                case WebEngineView.NewViewInDialog:
                    browser.newViewInNewTabRequested(request, false);
                    break;
                }
            }

            function onWindowCloseRequested() {
                var i = tabsModel.indexOf(browserTab);
                if (i != -1) {
                    tabsModel.remove(i);
                }

                // tab.close() destroys the context so add new tab before destroy if required
                if ((tabsModel.count === 0) && (!browser.thisWindow || !browser.thisWindow.isClosing)) {
                    if (browser.allowZeroTabs) {
                        chrome.requestedUrl = ""
                        chrome.findInPageMode = false
                        recentView.reset()
                    } else {
                        internal.openUrlInNewTab(internal.homepageUrl(), true, true)
                        recentView.reset()
                    }
                }

                browserTab.close()
            }

            function onUrlChanged() {
                var wv = browserTab.webview
                if (!wv || wv.incognito || wv.loading) {
                    return
                }
                var curUrl = wv.url.toString()
                if (curUrl !== "" && curUrl !== webviewInternal.lastDiscoveredUrl) {
                    webviewInternal.navGeneration += 1
                    spaDiscoveryTimer.restart()
                }
            }

            function onLoadingChanged(loadingInfo) {
                var wv = browserTab.webview
                if (!wv || !loadingInfo) {
                    return
                }
                if (loadingInfo.status === WebEngineView.LoadSucceededStatus) {
                    chrome.findInPageMode = false
                    webviewInternal.titleSet = false
                    webviewInternal.title = wv.title
                    readerMode = false

                    wv.runJavaScript("isProbablyReaderable(document)", function(res) {
                        isReaderable = res
                    });
                }

                if (loadingInfo.status !== WebEngineView.LoadSucceededStatus) {
                    webviewInternal.navGeneration += 1
                    spaDiscoveryTimer.stop()
                }

                if (wv.incognito) {
                    return
                }

                if (loadingInfo.status === WebEngineView.LoadSucceededStatus) {
                    spaDiscoveryTimer.stop()
                    webviewInternal.navGeneration += 1
                    var loadUrl = (typeof loadingInfo.url === "string") ? UrlUtils.urlFromString(loadingInfo.url) : loadingInfo.url
                    webviewInternal.storedUrl = loadUrl
                    HistoryModel.add(loadUrl, wv.title, (UrlUtils.schemeIs(wv.icon, "image") && UrlUtils.hostIs(wv.icon, "favicon")) ? wv.icon.toString().substring(("image://favicon/").length) : wv.icon)

                    var loadedUrl = loadUrl ? loadUrl.toString() : ""
                    webviewInternal.lastDiscoveredUrl = loadedUrl
                    webviewInternal.discoverCurrentPage(loadedUrl)
                }

                if (loadingInfo.status === WebEngineView.LoadFailedStatus) {
                    webviewInternal.titleSet = true
                    webviewInternal.storedUrl = ""
                }
            }

            function onTitleChanged() {
                var wv = browserTab.webview
                if (!wv || wv.incognito) {
                    return
                }
                if (wv.title && wv.title.length > 0 && webviewInternal.storedUrl.toString()
                        && wv.url.toString() === webviewInternal.storedUrl.toString()
                        && wv.title !== webviewInternal.title) {
                    webviewInternal.title = wv.title
                    webviewInternal.titleSet = true
                    HistoryModel.update(webviewInternal.storedUrl, wv.title, (UrlUtils.schemeIs(wv.icon, "image") && UrlUtils.hostIs(wv.icon, "favicon")) ? wv.icon.toString().substring(("image://favicon/").length) : wv.icon)
                }
            }

            function onIconChanged() {
                var wv = browserTab.webview
                if (!wv || wv.incognito) {
                    return
                }

                if ((wv.icon.toString() !== '') && webviewInternal.storedUrl.toString()) {
                    HistoryModel.update(webviewInternal.storedUrl, webviewInternal.title, (UrlUtils.schemeIs(wv.icon, "image") && UrlUtils.hostIs(wv.icon, "favicon")) ? wv.icon.toString().substring(("image://favicon/").length) : wv.icon)
                }
            }
        }
        function toggleReaderMode() {
            if (browserTab.readerMode) {
                browserTab.reload()
                return
            }

            browser.currentWebview.runJavaScript("makeDomReadable()", function(r) {
                browserTab.readerMode = true
            })
        }
    }
}

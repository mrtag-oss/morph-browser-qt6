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
import QtWebChannel
import QtWebEngine
import Morph.Web 0.1
import webbrowsercommon.private 0.1
import "../EditableSelectionHelper.js" as EditableSelectionHelper

WebView {
    id: hostWebView

    property var tabItem: null
    readonly property QtObject rawWebView: hostWebView
    property int nextDialogId: 1
    property var pendingDialogs: ({})
    property var activeCertErrorData: null
    property string lastFindText: ""
    property string __lastSelectionKey: ""
    property string __lastInputMethodKey: ""
    property var __ssPreloadScript: null
    property var __ssOrigin: ""
    property var __lsPreloadScript: null
    property string __lsOrigin: ""
    property string __requestedUrl: (tabItem && tabItem.initialUrl) ? tabItem.initialUrl.toString() : ""

    incognito: tabItem ? tabItem.incognito : false
    context: incognito ? SharedWebContext.sharedIncognitoContext : SharedWebContext.sharedContext
    // RemoteWebView displays MorphSelectOverrideDialog in the UI process via dialogRequested IPC
    enableSelectOverride: false

    settings.pluginsEnabled: true
    settings.webGLEnabled: true
    settings.accelerated2dCanvasEnabled: BrowserUtils.accelerated2dCanvasEnabled
    settings.pdfViewerEnabled: true
    settings.javascriptCanAccessClipboard: true
    settings.localContentCanAccessFileUrls: true
    settings.showScrollBars: BrowserUtils.desktopMode

    webChannel: morphLsChannel
    webChannelWorld: WebEngineScript.ApplicationWorld

    WebChannel {
        id: morphLsChannel
        registeredObjects: [morphLsBridge, morphAutofillBridge]
    }

    QtObject {
        id: morphAutofillBridge
        WebChannel.id: "morphAutofill"

        function requestSuggestions(payloadJson) {
            if (!tabItem || !tabItem.tabId) {
                return;
            }
            var data = null;
            try {
                data = JSON.parse(payloadJson || "{}");
            } catch (e) {
                return;
            }
            if (!data || !data.fieldId) {
                return;
            }
            var pageUrl = hostWebView.url ? hostWebView.url.toString() : (data.url || "");
            var items = [];
            if (data.category === "credential") {
                items = AutofillStore.matchingCredentialSuggestions(pageUrl, data.typedValue || "");
            } else if (data.category === "profile") {
                items = AutofillStore.matchingProfileSuggestions(data.fieldType || "", data.typedValue || "");
            }
            if (!items || items.length === 0) {
                tabHostServer.notifyAutofillSuggestions(tabItem.tabId, { "visible": false });
                return;
            }
            tabHostServer.notifyAutofillSuggestions(tabItem.tabId, {
                "visible": true,
                "fieldId": data.fieldId,
                "category": data.category || "",
                "fieldType": data.fieldType || "",
                "rectX": data.rectX || 0,
                "rectY": data.rectY || 0,
                "rectW": data.rectW || 0,
                "rectH": data.rectH || 0,
                "items": items
            });
        }

        function hideSuggestions() {
            if (tabItem && tabItem.tabId) {
                tabHostServer.notifyAutofillSuggestions(tabItem.tabId, { "visible": false });
            }
        }

        function submitCredentialCandidate(candJson) {
            if (hostWebView.incognito || !tabItem || !tabItem.tabId) {
                return;
            }
            var cand = null;
            try {
                cand = JSON.parse(candJson || "{}");
            } catch (e) {
                return;
            }
            if (!cand || !cand.password) {
                return;
            }
            var targetUrl = cand.url || (hostWebView.url ? hostWebView.url.toString() : "");
            var evalRes = AutofillStore.evaluateSaveCandidate(targetUrl, cand.username || "", cand.password);
            if (!evalRes || (evalRes.action !== "save" && evalRes.action !== "update")) {
                return;
            }
            tabHostServer.notifyAutofillSavePrompt(tabItem.tabId, {
                "action": evalRes.action,
                "origin": evalRes.origin || "",
                "host": evalRes.host || "",
                "existingId": evalRes.existingId || "",
                "username": evalRes.username || "",
                "password": cand.password,
                "title": cand.title || hostWebView.title || ""
            });
        }
    }

    function applyAutofillRpc(kind, entryId, fieldId) {
        if (!entryId || !fieldId) {
            return;
        }
        if (kind === "credential") {
            var cred = AutofillStore.credentialForFill(entryId, hostWebView.url);
            if (cred && cred.ok) {
                var js = "if (typeof window.__morphAutofillApplyCredential === 'function') { window.__morphAutofillApplyCredential("
                         + JSON.stringify(fieldId) + ", "
                         + JSON.stringify(cred.username || "") + ", "
                         + JSON.stringify(cred.password || "") + "); }";
                hostWebView.runJavaScript(js, WebEngineScript.ApplicationWorld);
            }
        } else if (kind === "profile") {
            var prof = AutofillStore.profileForFill(entryId);
            if (prof && prof.ok) {
                var jsProf = "if (typeof window.__morphAutofillApplyProfile === 'function') { window.__morphAutofillApplyProfile("
                             + JSON.stringify(fieldId) + ", "
                             + JSON.stringify(prof) + "); }";
                hostWebView.runJavaScript(jsProf, WebEngineScript.ApplicationWorld);
            }
        }
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyAutofillSuggestions(tabItem.tabId, { "visible": false });
        }
        hostWebView.forceActiveFocus();
    }

    QtObject {
        id: morphLsBridge
        WebChannel.id: "morphLs"
        function syncOriginSnapshot(origin, snapshotJson, wasPreloaded) {
            if (hostWebView.incognito) {
                return "{}";
            }
            hostWebView.__lsOrigin = origin;
            return BrowserUtils.syncLocalStorageOrigin(origin, snapshotJson, !!wasPreloaded, false);
        }
        function commitOriginDelta(origin, upsertsJson, deletedKeysJson) {
            if (hostWebView.incognito) {
                return;
            }
            hostWebView.__lsOrigin = origin;
            BrowserUtils.commitLocalStorageDelta(origin, upsertsJson, deletedKeysJson, false);
        }
        function syncSessionStorageSnapshot(origin, snapshotJson, wasRestoredApplied) {
            if (!origin) {
                return;
            }
            try {
                var parsed = JSON.parse(snapshotJson || "{}");
                if (tabItem) {
                    var ssCopy = Object.assign({}, tabItem.sessionStorageByOrigin || {});
                    ssCopy[origin] = parsed;
                    tabItem.sessionStorageByOrigin = ssCopy;
                }
            } catch (e) {}
        }
    }

    function updateLocalStoragePreload(targetUrl) {
        if (incognito) {
            return;
        }
        if (__lsPreloadScript && userScripts.contains(__lsPreloadScript)) {
            userScripts.remove(__lsPreloadScript);
            __lsPreloadScript = null;
        }
        var nextOrigin = BrowserUtils.urlOrigin(targetUrl);
        if (!nextOrigin) {
            return;
        }
        var code = BrowserUtils.buildLocalStoragePreloadScript(targetUrl, false);
        if (code && code.length > 0) {
            var s = WebEngine.script();
            s.name = "morph://ls-preload/";
            s.injectionPoint = WebEngineScript.DocumentCreation;
            s.worldId = WebEngineScript.ApplicationWorld;
            s.runsOnSubframes = false;
            s.sourceCode = code;
            __lsPreloadScript = s;
            userScripts.insert(s);
        }
    }

    function applyRemoteLocalStorage(origin, upsertsJson, deletedKeysJson, fullClear) {
        if (fullClear || (hostWebView.__lsOrigin && origin === hostWebView.__lsOrigin)) {
            var js = "if(typeof window.__morphLsApplyRemote==='function'){window.__morphLsApplyRemote("
                     + JSON.stringify(upsertsJson) + "," + JSON.stringify(deletedKeysJson) + ","
                     + (fullClear ? "true" : "false") + ");}";
            hostWebView.runJavaScript(js, WebEngineScript.ApplicationWorld);
        }
    }

    function focusView() {
        hostWebView.forceActiveFocus();
    }

    function resetCertificateError() {
        activeCertErrorData = null;
        if (typeof MorphWebView !== "undefined" || true) {
            hostWebView.certificateError = null;
        }
        scheduleStateSync();
    }

    function updateSessionStoragePreload(targetUrl) {
        if (__ssPreloadScript && userScripts.contains(__ssPreloadScript)) {
            userScripts.remove(__ssPreloadScript);
            __ssPreloadScript = null;
        }
        var ss = tabItem ? tabItem.sessionStorageByOrigin : null;
        if (!ss || !targetUrl) {
            return;
        }
        var code = BrowserUtils.buildSessionStoragePreloadScript(targetUrl, ss);
        if (code && code.length > 0) {
            var s = WebEngine.script();
            s.injectionPoint = WebEngineScript.DocumentCreation;
            s.worldId = WebEngineScript.ApplicationWorld;
            s.runsOnSubframes = false;
            s.sourceCode = code;
            __ssPreloadScript = s;
            userScripts.insert(s);
        }
    }

    function scheduleStateSync() {
        stateSyncTimer.restart();
    }

    function pushFullStateSync() {
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyTabState(tabItem.tabId, exportSnapshot());
        }
    }

    Timer {
        id: stateSyncTimer
        interval: 1
        repeat: false
        onTriggered: {
            if (tabItem && tabItem.tabId) {
                tabHostServer.notifyTabState(tabItem.tabId, exportSnapshot());
            }
        }
    }

    function setUrlRpc(targetUrl) {
        var next = targetUrl ? targetUrl.toString() : "";
        __requestedUrl = next;
        hostWebView.url = next;
    }

    function exportSnapshot() {
        var snap = BrowserUtils.captureWebViewState(hostWebView);
        var actualUrl = hostWebView.url ? hostWebView.url.toString() : "";
        snap.url = actualUrl.length > 0 ? actualUrl : hostWebView.__requestedUrl;
        snap.title = hostWebView.title || "";
        snap.icon = hostWebView.icon ? hostWebView.icon.toString() : "";
        snap.loading = !!hostWebView.loading;
        snap.loadProgress = hostWebView.loadProgress || 0;
        snap.canGoBack = !!hostWebView.canGoBack;
        snap.canGoForward = !!hostWebView.canGoForward;
        snap.lastLoadSucceeded = !!hostWebView.lastLoadSucceeded;
        snap.lastLoadStopped = !!hostWebView.lastLoadStopped;
        snap.lastLoadFailed = !!hostWebView.lastLoadFailed;
        snap.lastLoadRequestErrorDomain = hostWebView.lastLoadRequestErrorDomain;
        snap.lastLoadRequestErrorString = hostWebView.lastLoadRequestErrorString || "";
        snap.isFullScreen = !!hostWebView.isFullScreen;
        snap.zoomFactor = hostWebView.zoomFactor > 0 ? hostWebView.zoomFactor : 1.0;
        snap.scrollX = hostWebView.scrollPosition ? hostWebView.scrollPosition.x : 0;
        snap.scrollY = hostWebView.scrollPosition ? hostWebView.scrollPosition.y : 0;
        snap.contentsWidth = hostWebView.contentsSize ? hostWebView.contentsSize.width : 0;
        snap.contentsHeight = hostWebView.contentsSize ? hostWebView.contentsSize.height : 0;
        snap.certificateError = activeCertErrorData;
        return snap;
    }

    function morphGoBack() {
        if (hostWebView.canGoBack) {
            hostWebView.goBack();
        }
    }

    function morphGoForward() {
        if (hostWebView.canGoForward) {
            hostWebView.goForward();
        }
    }

    function morphGoBackOrForward(offset) {
        if (offset !== 0) {
            hostWebView.goBackOrForward(offset);
        }
    }

    function runJsRpc(callbackId, code) {
        hostWebView.runJavaScript(code, function(result) {
            if (tabItem && tabItem.tabId) {
                tabHostServer.notifyJsResult(tabItem.tabId, callbackId, result === undefined ? null : result);
            }
        });
    }

    function findTextRpc(text, flags) {
        lastFindText = text || "";
        hostWebView.findText(lastFindText, flags || 0);
    }

    function triggerWebActionRpc(action) {
        hostWebView.triggerWebAction(action);
        if (action === WebEngineView.Copy
                || action === WebEngineView.Cut) {
            clipboardSyncTimer.restart();
        }
    }

    function printToPdfRpc(filePath, pageSizeId, orientation) {
        if (!filePath || filePath.length === 0) {
            if (tabItem && tabItem.tabId) {
                tabHostServer.notifyPdfPrintingFinished(tabItem.tabId, "", false);
            }
            return;
        }
        if (pageSizeId >= 0 && orientation >= 0) {
            hostWebView.printToPdf(filePath, pageSizeId, orientation);
        } else {
            hostWebView.printToPdf(filePath);
        }
    }

    Timer {
        id: clipboardSyncTimer
        interval: 40
        repeat: false
        onTriggered: {
            if (tabItem && tabItem.tabId) {
                var tid = tabItem.tabId;
                hostWebView.runJavaScript("window.getSelection ? window.getSelection().toString() : ''", function(selText) {
                    if (selText && selText.length > 0) {
                        tabHostServer.notifyClipboardText(tid, selText);
                    }
                });
            }
        }
    }

    Timer {
        id: selectionTrackerTimer
        interval: 60
        repeat: true
        running: !!(tabItem && tabItem.visible)
        onTriggered: hostWebView.syncSelectionGeometry(false)
    }

    function clearPageSelection() {
        __lastSelectionKey = "none";
        hostWebView.runJavaScript(EditableSelectionHelper.buildClearSelectionScript());
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifySelectionState(tabItem.tabId, { hasSelection: false });
        }
    }

    function moveSelectionBoundary(isStart, cssX, cssY) {
        hostWebView.runJavaScript(EditableSelectionHelper.buildMoveBoundaryScript(isStart, cssX, cssY), function() {
            hostWebView.syncSelectionGeometry(true);
        });
    }

    function buildSelectionKey(hasSel, res) {
        if (!hasSel) {
            return "none";
        }
        return [
            res.text,
            res.mouseDown ? 1 : 0,
            Math.round(res.startX * 10), Math.round(res.startY * 10), Math.round(res.startTop * 10),
            Math.round(res.endX * 10), Math.round(res.endY * 10), Math.round(res.endTop * 10),
            Math.round(res.boundsX * 10), Math.round(res.boundsY * 10), Math.round(res.boundsW * 10), Math.round(res.boundsH * 10),
            res.isEditable ? 1 : 0
        ].join("|");
    }

    function syncSelectionGeometry(force) {
        if (!tabItem || !tabItem.tabId) {
            return;
        }
        var tid = tabItem.tabId;
        var combinedJs = "(function() { return { sel: " + EditableSelectionHelper.buildMeasureSelectionScript()
                       + ", im: " + EditableSelectionHelper.buildActiveEditableStateScript() + " }; })()";
        hostWebView.runJavaScript(combinedJs, function(bundle) {
            var res = bundle ? bundle.sel : null;
            var hasSel = !!(res && res.text && res.text.length > 0);
            var key = hostWebView.buildSelectionKey(hasSel, res);
            if (force || key !== hostWebView.__lastSelectionKey) {
                hostWebView.__lastSelectionKey = key;
                if (hasSel) {
                    tabHostServer.notifySelectionState(tid, {
                        hasSelection: true,
                        text: res.text,
                        mouseDown: !!res.mouseDown,
                        startX: res.startX,
                        startY: res.startY,
                        startTop: res.startTop,
                        endX: res.endX,
                        endY: res.endY,
                        endTop: res.endTop,
                        boundsX: res.boundsX,
                        boundsY: res.boundsY,
                        boundsW: res.boundsW,
                        boundsH: res.boundsH,
                        isEditable: !!res.isEditable
                    });
                } else {
                    tabHostServer.notifySelectionState(tid, { hasSelection: false });
                }
            }

            var im = bundle ? bundle.im : null;
            var ed = !!(im && im.editable);
            var imKey = ed
                ? ("1|" + (im.hints || 0) + "|" + Math.round(im.rectX || 0) + "|" + Math.round(im.rectY || 0)
                   + "|" + Math.round(im.rectW || 0) + "|" + Math.round(im.rectH || 0) + "|" + (im.tapSeq || 0))
                : "0";
            if (force || imKey !== hostWebView.__lastInputMethodKey) {
                hostWebView.__lastInputMethodKey = imKey;
                tabHostServer.notifyInputMethodState(tid, {
                    editable: ed,
                    hints: ed ? (im.hints || 0) : 0,
                    rectX: ed ? (im.rectX || 0) : 0,
                    rectY: ed ? (im.rectY || 0) : 0,
                    rectW: ed ? (im.rectW || 0) : 0,
                    rectH: ed ? (im.rectH || 0) : 0,
                    tapSeq: ed ? (im.tapSeq || 0) : 0
                });
            }
        });
    }

    function findOpenSearchRpc(requestId) {
        var tid = tabItem ? tabItem.tabId : 0;
        var js = "(function() {" +
            "var links = document.querySelectorAll('link[rel=\"search\"]');" +
            "var res = [];" +
            "for (var i = 0; i < links.length; ++i) {" +
            "  var t = (links[i].type || '').toLowerCase();" +
            "  if (t.indexOf('opensearchdescription+xml') >= 0 && links[i].href) {" +
            "    res.push({ href: links[i].href, title: links[i].title || '' });" +
            "  }" +
            "}" +
            "return res;" +
            "})()";
        hostWebView.runJavaScript(js, function(res) {
            tabHostServer.notifyFindOpenSearchResult(tid, requestId, res || []);
        });
    }

    function respondDialogRpc(kind, dialogId, accepted, payload) {
        var entry = pendingDialogs[dialogId];
        if (!entry) {
            return;
        }
        delete pendingDialogs[dialogId];

        if (kind === "cert") {
            if (accepted) {
                entry.req.acceptCertificate();
            } else {
                entry.req.rejectCertificate();
            }
            if (activeCertErrorData && activeCertErrorData.dialogId === dialogId) {
                activeCertErrorData = null;
                scheduleStateSync();
            }
        } else if (kind === "js") {
            if (accepted) {
                entry.req.dialogAccept(payload && payload.text !== undefined ? payload.text : "");
            } else {
                entry.req.dialogReject();
            }
        } else if (kind === "auth") {
            if (accepted) {
                entry.req.dialogAccept(payload.user || "", payload.password || "");
            } else {
                entry.req.dialogReject();
            }
        } else if (kind === "permission") {
            if (entry.req) {
                if (accepted) {
                    entry.req.grant();
                } else {
                    entry.req.deny();
                }
            } else {
                hostWebView.grantFeaturePermission(entry.origin, entry.feature, !!accepted);
            }
        } else if (kind === "file") {
            if (accepted && payload && payload.files && payload.files.length > 0) {
                entry.req.dialogAccept(payload.files);
            } else {
                entry.req.dialogReject();
            }
        } else if (kind === "color") {
            if (accepted) {
                entry.req.dialogAccept(payload.color);
            } else {
                entry.req.dialogReject();
            }
        } else if (kind === "desktopMedia") {
            tabHostServer.unwatchDesktopMediaModels(dialogId);
            if (accepted && payload) {
                var srcType = payload.sourceType || "";
                var idx = (payload.index !== undefined) ? payload.index : -1;
                if (srcType === "screen" && idx >= 0 && entry.req.screensModel && idx < entry.req.screensModel.rowCount()) {
                    entry.req.selectScreen(entry.req.screensModel.index(idx, 0));
                } else if (srcType === "window" && idx >= 0 && entry.req.windowsModel && idx < entry.req.windowsModel.rowCount()) {
                    entry.req.selectWindow(entry.req.windowsModel.index(idx, 0));
                } else {
                    entry.req.cancel();
                }
            } else {
                entry.req.cancel();
            }
        }
    }

    Component.onCompleted: {
        var rScript = WebEngine.script();
        rScript.injectionPoint = WebEngineScript.DocumentReady;
        rScript.sourceUrl = Qt.resolvedUrl("../webbrowser/assets/readability.js");
        rScript.runsOnSubframes = true;
        rScript.worldId = WebEngineScript.MainWorld;
        userScripts.insert(rScript);

        var rrScript = WebEngine.script();
        rrScript.injectionPoint = WebEngineScript.DocumentReady;
        rrScript.sourceUrl = Qt.resolvedUrl("../webbrowser/assets/readability-readerable.js");
        rrScript.runsOnSubframes = true;
        rrScript.worldId = WebEngineScript.MainWorld;
        userScripts.insert(rrScript);

        if (tabItem && tabItem.initialUrl) {
            updateSessionStoragePreload(tabItem.initialUrl);
            updateLocalStoragePreload(tabItem.initialUrl);
        }
    }

    function navigationRequestedDelegate(request) {
        if (request && UrlUtils.hasCustomScheme(request.url)) {
            request.reject();
            if (tabItem && tabItem.tabId) {
                tabHostServer.notifyCustomSchemeRequested(tabItem.tabId, {
                    url: request.url ? request.url.toString() : "",
                    sourceUrl: hostWebView.url ? hostWebView.url.toString() : "",
                    isMainFrame: !!request.isMainFrame,
                    navigationType: request.navigationType
                });
            }
            return;
        }
        if (request && request.isMainFrame) {
            updateLocalStoragePreload(request.url);
            updateSessionStoragePreload(request.url);
        }
    }

    Connections {
        target: (!hostWebView.incognito) ? BrowserUtils : null
        function onLocalStorageOriginUpdated(origin, upsertsJson, deletedKeysJson, fullClear) {
            hostWebView.applyRemoteLocalStorage(origin, upsertsJson, deletedKeysJson, fullClear);
        }
    }

    onUrlChanged: {
        if (hostWebView.url && hostWebView.url.toString().length > 0) {
            __requestedUrl = "";
        }
        activeCertErrorData = null;
        scheduleStateSync();
    }
    onTitleChanged: scheduleStateSync()
    onIconChanged: {
        scheduleStateSync();
        if (tabItem && tabItem.tabId) {
            tabHostServer.resolveFavicon(tabItem.tabId, hostWebView.icon);
        }
    }
    onLoadingChanged: function(loadingInfo) {
        if (loadingInfo.status === WebEngineView.LoadStartedStatus) {
            activeCertErrorData = null;
            if (loadingInfo.url && loadingInfo.url.toString().length > 0
                    && (!hostWebView.url || hostWebView.url.toString().length === 0)) {
                __requestedUrl = loadingInfo.url.toString();
            }
        }
        scheduleStateSync();
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyLoadingChanged(tabItem.tabId, {
                url: loadingInfo.url ? loadingInfo.url.toString() : "",
                status: loadingInfo.status,
                errorString: loadingInfo.errorString || "",
                errorDomain: loadingInfo.errorDomain,
                errorCode: loadingInfo.errorCode
            });
        }
    }
    onLoadProgressChanged: scheduleStateSync()
    onCanGoBackChanged: scheduleStateSync()
    onCanGoForwardChanged: scheduleStateSync()
    onIsFullScreenChanged: scheduleStateSync()
    onZoomFactorChanged: scheduleStateSync()
    onScrollPositionChanged: {
        scheduleStateSync();
        hostWebView.syncSelectionGeometry(true);
    }
    onContentsSizeChanged: scheduleStateSync()

    onCertificateError: function(certificateError) {
        if (certificateError.isMainFrame === false) {
            certificateError.rejectCertificate();
            return;
        }
        certificateError.defer();
        var did = nextDialogId++;
        pendingDialogs[did] = { kind: "cert", req: certificateError };
        activeCertErrorData = {
            dialogId: did,
            url: certificateError.url ? certificateError.url.toString() : "",
            description: certificateError.description || "",
            overridable: !!certificateError.overridable,
            isOverridable: !!certificateError.overridable,
            type: certificateError.type
        };
        scheduleStateSync();
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyDialogRequest(tabItem.tabId, "cert", activeCertErrorData);
        }
    }

    onJavaScriptDialogRequested: function(request) {
        request.accepted = true;
        var did = nextDialogId++;
        pendingDialogs[did] = { kind: "js", req: request };
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyDialogRequest(tabItem.tabId, "js", {
                dialogId: did,
                title: request.title || "",
                message: request.message || "",
                type: request.type,
                defaultText: request.defaultText || "",
                securityOrigin: request.securityOrigin ? request.securityOrigin.toString() : ""
            });
        }
    }

    onAuthenticationDialogRequested: function(request) {
        request.accepted = true;
        var did = nextDialogId++;
        pendingDialogs[did] = { kind: "auth", req: request };
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyDialogRequest(tabItem.tabId, "auth", {
                dialogId: did,
                url: request.url ? request.url.toString() : "",
                realm: request.realm || "",
                proxyHost: request.proxyHost || "",
                type: request.type
            });
        }
    }

    onPermissionRequested: function(permissionRequest) {
        var pType = permissionRequest.permissionType;
        var secOrigin = permissionRequest.origin;
        switch (pType) {
            case WebEnginePermission.PermissionType.Geolocation:
                var domain = UrlUtils.extractHost(secOrigin);
                var locationPreference = DomainSettingsModel.getLocationPreference(domain);
                if (locationPreference === DomainSettingsModel.AllowLocationAccess) {
                    permissionRequest.grant();
                    return;
                }
                if (locationPreference === DomainSettingsModel.DenyLocationAccess) {
                    permissionRequest.deny();
                    return;
                }
                break;
            case WebEnginePermission.PermissionType.MediaAudioCapture:
            case WebEnginePermission.PermissionType.MediaVideoCapture:
            case WebEnginePermission.PermissionType.MediaAudioVideoCapture:
            case WebEnginePermission.PermissionType.Notifications:
            case WebEnginePermission.PermissionType.ClipboardReadWrite:
            case WebEnginePermission.PermissionType.LocalFontsAccess:
            case WebEnginePermission.PermissionType.DesktopVideoCapture:
            case WebEnginePermission.PermissionType.DesktopAudioVideoCapture:
            case WebEnginePermission.PermissionType.MouseLock:
                break;
            default:
                permissionRequest.deny();
                return;
        }
        var did = nextDialogId++;
        pendingDialogs[did] = { kind: "permission", req: permissionRequest, origin: secOrigin, feature: pType };
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyDialogRequest(tabItem.tabId, "permission", {
                dialogId: did,
                origin: secOrigin ? secOrigin.toString() : "",
                feature: pType
            });
        }
    }

    onDesktopMediaRequested: function(request) {
        var did = nextDialogId++;
        pendingDialogs[did] = { kind: "desktopMedia", req: request };
        if (tabItem && tabItem.tabId) {
            var lists = tabHostServer.extractDesktopMediaLists(request.screensModel, request.windowsModel);
            tabHostServer.watchDesktopMediaModels(tabItem.tabId, did, request.screensModel, request.windowsModel);
            tabHostServer.notifyDialogRequest(tabItem.tabId, "desktopMedia", {
                dialogId: did,
                screens: lists.screens || [],
                windows: lists.windows || []
            });
        } else {
            delete pendingDialogs[did];
            request.cancel();
        }
    }

    onFileDialogRequested: function(request) {
        request.accepted = true;
        var did = nextDialogId++;
        pendingDialogs[did] = { kind: "file", req: request };
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyDialogRequest(tabItem.tabId, "file", {
                dialogId: did,
                mode: request.mode,
                defaultFileName: request.defaultFileName || "",
                acceptedMimeTypes: request.acceptedMimeTypes || []
            });
        }
    }

    onColorDialogRequested: function(request) {
        request.accepted = true;
        var did = nextDialogId++;
        pendingDialogs[did] = { kind: "color", req: request };
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyDialogRequest(tabItem.tabId, "color", {
                dialogId: did,
                color: request.color ? request.color.toString() : "#ffffff"
            });
        }
    }

    onContextMenuRequested: function(request) {
        request.accepted = true;
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyContextMenu(tabItem.tabId, {
                x: request.position ? request.position.x : (request.x || 0),
                y: request.position ? request.position.y : (request.y || 0),
                linkUrl: request.linkUrl ? request.linkUrl.toString() : "",
                linkText: request.linkText || "",
                mediaUrl: request.mediaUrl ? request.mediaUrl.toString() : "",
                mediaType: request.mediaType,
                isContentEditable: !!request.isContentEditable,
                selectedText: request.selectedText || "",
                mediaFlags: request.mediaFlags,
                editFlags: request.editFlags
            });
        }
    }

    onNewWindowRequested: function(request) {
        if (!tabItem || !tabItem.tabId) {
            return;
        }
        if (request && UrlUtils.hasCustomScheme(request.requestedUrl)) {
            tabHostServer.notifyCustomSchemeRequested(tabItem.tabId, {
                url: request.requestedUrl ? request.requestedUrl.toString() : "",
                sourceUrl: hostWebView.url ? hostWebView.url.toString() : "",
                isMainFrame: true,
                navigationType: WebEngineNavigationRequest.LinkClickedNavigation
            });
            return;
        }
        var targetRaw = tabHostServer.createNewWindowHostTab(tabItem.tabId, {
            url: request.requestedUrl ? request.requestedUrl.toString() : "",
            destination: request.destination,
            userInitiated: !!request.userInitiated
        });
        if (targetRaw) {
            request.openIn(targetRaw);
        }
    }

    onWindowCloseRequested: {
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyWindowCloseRequested(tabItem.tabId);
        }
    }

    onFullScreenRequested: function(request) {
        request.accept();
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyFullscreenRequested(tabItem.tabId, !!request.toggleOn);
        }
    }

    onFindTextFinished: function(result) {
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyFindFinished(tabItem.tabId, lastFindText, result.activeMatch, result.numberOfMatches);
        }
    }

    onPdfPrintingFinished: function(filePath, success) {
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyPdfPrintingFinished(tabItem.tabId, filePath || "", !!success);
        }
    }

    onPrintRequested: {
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyPrintRequested(tabItem.tabId);
        }
    }

    onPrintRequestedByFrame: function(frame) {
        if (frame && !frame.isMainFrame && tabItem && tabItem.tabId) {
            tabHostServer.notifyPrintRequested(tabItem.tabId);
        }
    }

    onLinkHovered: function(hoveredUrl) {
        if (tabItem && tabItem.tabId) {
            tabHostServer.notifyLinkHovered(tabItem.tabId, hoveredUrl ? hoveredUrl.toString() : "");
        }
    }

    onTooltipRequested: function(request) {
        request.accepted = true;
        if (tabItem && tabItem.tabId) {
            var show = (request.type === TooltipRequest.Show) && !!request.text && (request.text.length > 0);
            tabHostServer.notifyTooltipRequested(tabItem.tabId, {
                visible: show,
                text: show ? request.text : "",
                x: request.x || 0,
                y: request.y || 0
            });
        }
    }

    Component.onDestruction: {
        for (var k in pendingDialogs) {
            if (Object.prototype.hasOwnProperty.call(pendingDialogs, k)) {
                var entry = pendingDialogs[k];
                if (entry && entry.kind === "desktopMedia") {
                    tabHostServer.unwatchDesktopMediaModels(parseInt(k, 10));
                    if (entry.req && typeof entry.req.cancel === "function") {
                        entry.req.cancel();
                    }
                }
            }
        }
        pendingDialogs = ({});
    }
}

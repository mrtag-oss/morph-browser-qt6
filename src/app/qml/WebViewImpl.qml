/*
 * Copyright 2013-2016 Canonical Ltd.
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
import Morph.Ui 1.0
import QtWebEngine
import QtWebChannel
import Morph.Web 0.1
import webbrowsercommon.private 0.1
import "actions" as Actions
import "EditableSelectionHelper.js" as EditableSelectionHelper

WebView {
    id: webview

    // ToDo: does not yet take into account browser zoom and pinch (pinch is not connected to zoomFactor property of WebEngineView
    readonly property real scaleFactor: Screen.devicePixelRatio

    property var currentWebview: webview
    property ContextMenuRequest contextMenuRequest: null
    property string __morphLsOrigin: ""
    property var __morphLsPreloadScript: null
    property var __morphSsPreloadScript: null
    property var __tabSessionStorageByOrigin: ({})
    property var __pendingSessionStorageOrigins: ({})
    property int __historyRev: 0
    property bool __navigatingVirtualHistory: false
    property bool __clearNativeHistoryOnCommit: false
    property bool __initialRestoredLoadPending: false
    property real pendingRestoredZoomFactor: 0
    property string __hoveredLinkUrl: ""

    onLinkHovered: function(hoveredUrl) {
        __hoveredLinkUrl = hoveredUrl ? hoveredUrl.toString() : "";
    }

    onUrlChanged: {
        __hoveredLinkUrl = "";
        inProcessAutoscrollOverlay.stop();
        autofillPopup.hide();
    }

    function __btRef() {
        if (typeof browserTab !== 'undefined' && browserTab) {
            return browserTab;
        }
        return (webview && webview.tab) ? webview.tab : null;
    }

    readonly property bool morphCanGoBack: (__historyRev >= 0) && (webview.canGoBack || (!!__btRef() && !!__btRef().restoredBackHistory && __btRef().restoredBackHistory.length > 0))
    readonly property bool morphCanGoForward: (__historyRev >= 0) && (webview.canGoForward || (!!__btRef() && !!__btRef().restoredForwardHistory && __btRef().restoredForwardHistory.length > 0))

    function morphTimeline() {
        var bt = __btRef();
        var rBack = (bt && bt.restoredBackHistory) ? bt.restoredBackHistory.slice() : [];
        var rFwd = (bt && bt.restoredForwardHistory) ? bt.restoredForwardHistory.slice() : [];
        var snap = (!isWebApp && !__clearNativeHistoryOnCommit) ? BrowserUtils.captureWebViewState(webview) : ({});
        var nBack = __clearNativeHistoryOnCommit ? [] : (snap.backItems || []);
        var nFwd = __clearNativeHistoryOnCommit ? [] : (snap.forwardItems || []);
        var curEntry = {
            "url": webview.url.toString(),
            "title": webview.title || webview.url.toString(),
            "icon": webview.icon.toString()
        };
        var full = rBack.concat(nBack, [curEntry], nFwd, rFwd);
        return {
            "full": full,
            "currentIdx": rBack.length + nBack.length,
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
        morphGoBackOrForward(-1);
    }

    function morphGoForward() {
        morphGoBackOrForward(1);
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
        if (targetIdx >= tl.nativeMin && targetIdx <= tl.nativeMax) {
            if (offset === -1 && webview.canGoBack) {
                webview.goBack();
            } else if (offset === 1 && webview.canGoForward) {
                webview.goForward();
            } else {
                webview.goBackOrForward(offset);
            }
            return;
        }
        if (!bt) {
            return;
        }
        bt.restoredBackHistory = tl.full.slice(0, targetIdx);
        bt.restoredForwardHistory = tl.full.slice(targetIdx + 1);
        __navigatingVirtualHistory = true;
        __clearNativeHistoryOnCommit = true;
        __historyRev += 1;
        webview.url = tl.full[targetIdx].url;
    }

    function updateLocalStoragePreload(targetUrl) {
        if (isWebApp) {
            return;
        }
        var nextOrigin = BrowserUtils.urlOrigin(targetUrl);
        if (__morphLsPreloadScript && userScripts.contains(__morphLsPreloadScript)) {
            userScripts.remove(__morphLsPreloadScript);
            __morphLsPreloadScript = null;
        }
        if (!nextOrigin) {
            return;
        }
        var code = BrowserUtils.buildLocalStoragePreloadScript(targetUrl, !!incognito);
        if (code && code.length > 0) {
            var s = WebEngine.script();
            s.name = "morph://ls-preload/";
            s.injectionPoint = WebEngineScript.DocumentCreation;
            s.worldId = WebEngineScript.ApplicationWorld;
            s.runsOnSubframes = false;
            s.sourceCode = code;
            __morphLsPreloadScript = s;
            userScripts.insert(s);
        }
    }

    function updateSessionStoragePreload(targetUrl) {
        if (isWebApp) {
            return;
        }
        if (__morphSsPreloadScript && userScripts.contains(__morphSsPreloadScript)) {
            userScripts.remove(__morphSsPreloadScript);
            __morphSsPreloadScript = null;
        }
        var nextOrigin = BrowserUtils.urlOrigin(targetUrl);
        if (!nextOrigin || !__pendingSessionStorageOrigins || !Object.prototype.hasOwnProperty.call(__pendingSessionStorageOrigins, nextOrigin)) {
            return;
        }
        var code = BrowserUtils.buildSessionStoragePreloadScript(targetUrl, __pendingSessionStorageOrigins);
        if (code && code.length > 0) {
            var s = WebEngine.script();
            s.name = "morph://ss-preload/";
            s.injectionPoint = WebEngineScript.DocumentCreation;
            s.worldId = WebEngineScript.ApplicationWorld;
            s.runsOnSubframes = false;
            s.sourceCode = code;
            __morphSsPreloadScript = s;
            userScripts.insert(s);
        }
    }

    function applyRemoteLocalStorage(origin, upsertsJson, deletedKeysJson, fullClear) {
        if (fullClear || (webview.__morphLsOrigin && origin === webview.__morphLsOrigin)) {
            var js = "if(typeof window.__morphLsApplyRemote==='function'){window.__morphLsApplyRemote("
                     + JSON.stringify(upsertsJson) + "," + JSON.stringify(deletedKeysJson) + ","
                     + (fullClear ? "true" : "false") + ");}";
            webview.runJavaScript(js, WebEngineScript.ApplicationWorld);
        }
    }

    function navigationRequestedDelegate(request) {
        if (!isWebApp && request.isMainFrame) {
            updateLocalStoragePreload(request.url);
            updateSessionStoragePreload(request.url);
        }
    }

    signal autofillSuggestionsChanged(var payload)
    signal autofillSavePromptRequested(var payload)

    function applyAutofillSuggestion(kind, entryId, fieldId) {
        if (!entryId || !fieldId) {
            return;
        }
        if (kind === "credential") {
            var cred = AutofillStore.credentialForFill(entryId, webview.url);
            if (cred && cred.ok) {
                var js = "if (typeof window.__morphAutofillApplyCredential === 'function') { window.__morphAutofillApplyCredential("
                         + JSON.stringify(fieldId) + ", "
                         + JSON.stringify(cred.username || "") + ", "
                         + JSON.stringify(cred.password || "") + "); }";
                webview.runJavaScript(js, WebEngineScript.ApplicationWorld);
            }
        } else if (kind === "profile") {
            var prof = AutofillStore.profileForFill(entryId);
            if (prof && prof.ok) {
                var jsProf = "if (typeof window.__morphAutofillApplyProfile === 'function') { window.__morphAutofillApplyProfile("
                             + JSON.stringify(fieldId) + ", "
                             + JSON.stringify(prof) + "); }";
                webview.runJavaScript(jsProf, WebEngineScript.ApplicationWorld);
            }
        }
        autofillSuggestionsChanged({ "visible": false });
        webview.forceActiveFocus();
    }

    webChannel: (!isWebApp) ? morphLsChannel : null
    webChannelWorld: WebEngineScript.ApplicationWorld

    WebChannel {
        id: morphLsChannel
        registeredObjects: (!webview.isWebApp) ? [morphLsBridge, morphAutofillBridge] : []
    }

    QtObject {
        id: morphAutofillBridge
        WebChannel.id: "morphAutofill"

        function requestSuggestions(payloadJson) {
            if (webview.isWebApp) {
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
            var pageUrl = webview.url ? webview.url.toString() : (data.url || "");
            var items = [];
            if (data.category === "credential") {
                items = AutofillStore.matchingCredentialSuggestions(pageUrl, data.typedValue || "");
            } else if (data.category === "profile") {
                items = AutofillStore.matchingProfileSuggestions(data.fieldType || "", data.typedValue || "");
            }
            if (!items || items.length === 0) {
                webview.autofillSuggestionsChanged({ "visible": false });
                return;
            }
            webview.autofillSuggestionsChanged({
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
            webview.autofillSuggestionsChanged({ "visible": false });
        }

        function submitCredentialCandidate(candJson) {
            if (webview.isWebApp || webview.incognito) {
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
            var targetUrl = cand.url || (webview.url ? webview.url.toString() : "");
            var evalRes = AutofillStore.evaluateSaveCandidate(targetUrl, cand.username || "", cand.password);
            if (!evalRes || (evalRes.action !== "save" && evalRes.action !== "update")) {
                return;
            }
            webview.autofillSavePromptRequested({
                "action": evalRes.action,
                "origin": evalRes.origin || "",
                "host": evalRes.host || "",
                "existingId": evalRes.existingId || "",
                "username": evalRes.username || "",
                "password": cand.password,
                "title": cand.title || webview.title || ""
            });
        }
    }

    QtObject {
        id: morphLsBridge
        WebChannel.id: "morphLs"
        function syncOriginSnapshot(origin, snapshotJson, wasPreloaded) {
            if (webview.isWebApp) {
                return "{}";
            }
            webview.__morphLsOrigin = origin;
            return BrowserUtils.syncLocalStorageOrigin(origin, snapshotJson, !!wasPreloaded, !!webview.incognito);
        }
        function commitOriginDelta(origin, upsertsJson, deletedKeysJson) {
            if (webview.isWebApp) {
                return;
            }
            webview.__morphLsOrigin = origin;
            BrowserUtils.commitLocalStorageDelta(origin, upsertsJson, deletedKeysJson, !!webview.incognito);
        }
        function syncSessionStorageSnapshot(origin, snapshotJson, wasRestoredApplied) {
            if (webview.isWebApp || !origin) {
                return;
            }
            try {
                var parsed = JSON.parse(snapshotJson || "{}");
                var copy = Object.assign({}, webview.__tabSessionStorageByOrigin || {});
                copy[origin] = parsed;
                webview.__tabSessionStorageByOrigin = copy;
                if (wasRestoredApplied && webview.__pendingSessionStorageOrigins && Object.prototype.hasOwnProperty.call(webview.__pendingSessionStorageOrigins, origin)) {
                    var pending = Object.assign({}, webview.__pendingSessionStorageOrigins);
                    delete pending[origin];
                    webview.__pendingSessionStorageOrigins = pending;
                    webview.updateSessionStoragePreload(webview.url);
                }
            } catch (e) {}
        }
    }

    Component.onCompleted: {
        var bt = __btRef();
        if (bt) {
            if (bt.initialSessionStorage) {
                var copy = {};
                var pending = {};
                var ks = Object.keys(bt.initialSessionStorage);
                for (var i = 0; i < ks.length; ++i) {
                    var ok = ks[i];
                    var valCopy = Object.assign({}, bt.initialSessionStorage[ok] || {});
                    copy[ok] = valCopy;
                    pending[ok] = valCopy;
                }
                __tabSessionStorageByOrigin = copy;
                __pendingSessionStorageOrigins = pending;
            }
            if (bt.initialZoomFactor && bt.initialZoomFactor > 0) {
                pendingRestoredZoomFactor = bt.initialZoomFactor;
            }
            __initialRestoredLoadPending =
                (bt.restoredBackHistory && bt.restoredBackHistory.length > 0)
                || (bt.restoredForwardHistory && bt.restoredForwardHistory.length > 0)
                || !!bt.hasInitialScrollPosition
                || (pendingRestoredZoomFactor > 0);
        }
        if (!isWebApp && webview.url && webview.url.toString().length > 0) {
            updateLocalStoragePreload(webview.url);
            updateSessionStoragePreload(webview.url);
        }
    }
    hasTouchScreen: (typeof browser !== 'undefined' && browser && browser.hasTouchScreen) || (typeof webapp !== 'undefined' && webapp && webapp.hasTouchScreen) || false
    activeFocusOnPress: true

    // scroll positions at the moment of the context menu request
    property point contextMenuStartScroll: Qt.point(0,0)

    // better way to detect that, or move context menu items only available for the browser to other files ?
    readonly property bool isWebApp: (typeof browserTab === 'undefined')

    // the property webapp is defined in "webcontainer/WebApp.qml", browser is defined in "webbrowser/Browser.qml"
    readonly property var browserOrWebAppSettings: isWebApp ? webapp.settings : browser.settings
    
    readonly property alias findController: findController
    readonly property alias zoomController: zoomMenu.controller

    enableSelectOverride: true //let Morph.Web handle the dropdowns overlay
    selectOverrideDesktopStyle: BrowserUtils.desktopMode

    //enable using plugins, such as widevine or flash, to be installed separate
    settings.pluginsEnabled: true
    settings.webGLEnabled: true
    settings.accelerated2dCanvasEnabled: BrowserUtils.accelerated2dCanvasEnabled

    settings.unknownUrlSchemePolicy: WebEngineSettings.AllowAllUnknownUrlSchemes

    // Enable Chromium's built-in PDF viewer so local and remote PDFs open in-tab
    settings.pdfViewerEnabled: true

    // allow pasting to clipboard from javascript
    settings.javascriptCanAccessClipboard: true
    
    // automatically load images
    settings.autoLoadImages: browserOrWebAppSettings ? browserOrWebAppSettings.loadImages : true

    // Hide permanent scrollbars in Mobile mode (auto-hiding overlay indicator appears only while scrolling)
    settings.showScrollBars: browserOrWebAppSettings ? browserOrWebAppSettings.setDesktopMode : BrowserUtils.desktopMode

    /*experimental.certificateVerificationDialog: CertificateVerificationDialog {}
    experimental.proxyAuthenticationDialog: ProxyAuthenticationDialog {}*/

      QtObject {
        id: findController

        property bool foundMatch: false
        property string searchText: ""

        function next() {
                webview.findText(searchText, 0, function(success) {foundMatch = success})
        }

        function previous() {
                webview.findText(searchText, WebEngineView.FindBackward, function(success) {foundMatch = success})
        }

        onSearchTextChanged: {
                findController.next()
        }
    }

    onJavaScriptDialogRequested: function(request) {

        if (isASelectRequest(request)) return; //this is a select box , Morph.Web handled it already

        switch (request.type)
        {
            case JavaScriptDialogRequest.DialogTypeAlert:
                request.accepted = true;
                var alertDialog = PopupUtils.open(Qt.resolvedUrl("AlertDialog.qml"), this);
                alertDialog.message = request.message;
                alertDialog.accept.connect(request.dialogAccept);
                break;

            case JavaScriptDialogRequest.DialogTypeConfirm:
                request.accepted = true;
                var confirmDialog = PopupUtils.open(Qt.resolvedUrl("ConfirmDialog.qml"), this);
                confirmDialog.message = request.message;
                confirmDialog.accept.connect(request.dialogAccept);
                confirmDialog.reject.connect(request.dialogReject);
                break;

            case JavaScriptDialogRequest.DialogTypePrompt:
                request.accepted = true;
                var promptDialog = PopupUtils.open(Qt.resolvedUrl("PromptDialog.qml"), this);
                promptDialog.message = request.message;
                promptDialog.defaultValue = request.defaultText;
                promptDialog.accept.connect(request.dialogAccept);
                promptDialog.reject.connect(request.dialogReject);
                break;

            // did not work with JavaScriptDialogRequest.DialogTypeUnload (the default dialog was shown)
            //case JavaScriptDialogRequest.DialogTypeUnload:
            case 3:
                request.accepted = true;
                var beforeUnloadDialog = PopupUtils.open(Qt.resolvedUrl("BeforeUnloadDialog.qml"), this);
                beforeUnloadDialog.message = request.message;
                beforeUnloadDialog.accept.connect(request.dialogAccept);
                beforeUnloadDialog.reject.connect(request.dialogReject);
                break;
        }

    }

    property var __pendingWebFileDialogs: ({})
    property int __webFileDialogSeq: 0

    function __openDesktopWebFileDialog(request) {
        if (typeof BrowserUtils === "undefined" || !BrowserUtils || typeof BrowserUtils.prepareWebFileDialog !== "function") {
            return false;
        }
        var wfDlg = PopupUtils.open(Qt.resolvedUrl("WebFileDialog.qml"), webview, {
            mode: request.mode,
            defaultFileName: request.defaultFileName || "",
            acceptedMimeTypes: request.acceptedMimeTypes || []
        });
        if (!wfDlg) {
            return false;
        }
        request.accepted = true;
        var reqKey = "wf-" + (++webview.__webFileDialogSeq);
        webview.__pendingWebFileDialogs[reqKey] = { req: request, dialog: wfDlg };
        wfDlg.accepted.connect(function(files) {
            delete webview.__pendingWebFileDialogs[reqKey];
            if (files && files.length > 0) {
                request.dialogAccept(files);
            } else {
                request.dialogReject();
            }
        });
        wfDlg.rejected.connect(function() {
            delete webview.__pendingWebFileDialogs[reqKey];
            request.dialogReject();
        });
        return true;
    }

    onFileDialogRequested: function(request) {

        // On desktop or when not confined under AppArmor, use Qt's QFileDialog
        // via BrowserUtils (supporting FileModeOpen, OpenMultiple, UploadFolder,
        // and Save independently of the active QtQuick Controls style) instead
        // of Ubuntu Touch's Content Hub peer picker.
        if (typeof __runningConfined === 'undefined' || !__runningConfined || (typeof screenDiagonal !== 'undefined' && screenDiagonal >= 190)) {
            if (!__openDesktopWebFileDialog(request)) {
                request.accepted = false;
            }
            return;
        }

        switch (request.mode)
        {
            case FileDialogRequest.FileModeOpen:
                request.accepted = true;
                var fileDialogSingle = PopupUtils.open(Qt.resolvedUrl("ContentPickerDialog.qml"), this);
                fileDialogSingle.allowMultipleFiles = false;
                fileDialogSingle.accept.connect(request.dialogAccept);
                fileDialogSingle.reject.connect(request.dialogReject);
                break;

            case FileDialogRequest.FileModeOpenMultiple:
                request.accepted = true;
                var fileDialogMultiple = PopupUtils.open(Qt.resolvedUrl("ContentPickerDialog.qml"), this);
                fileDialogMultiple.allowMultipleFiles = true;
                fileDialogMultiple.accept.connect(request.dialogAccept);
                fileDialogMultiple.reject.connect(request.dialogReject);
                break;

            case FileDialogRequest.FileModeUploadFolder:
            case FileDialogRequest.FileModeSave:
                if (!__openDesktopWebFileDialog(request)) {
                    request.accepted = false;
                }
                break;
        }

    }

    onColorDialogRequested: function(request) {
        request.accepted = true;
        var colorDialog = PopupUtils.open(Qt.resolvedUrl("ColorSelectDialog.qml"), this);
        colorDialog.defaultValue = request.color;
        colorDialog.accept.connect(request.dialogAccept);
        colorDialog.reject.connect(request.dialogReject);
        //myDialog.visible = true;
    }

    onAuthenticationDialogRequested: function(request) {

        switch (request.type)
        {
            //case WebEngineAuthenticationDialogRequest.AuthenticationTypeHTTP:
            case 0:
            request.accepted = true;
            var authDialog = PopupUtils.open(Qt.resolvedUrl("HttpAuthenticationDialog.qml"), this);
            authDialog.host = UrlUtils.extractHost(request.url);
            authDialog.realm = request.realm;
            // for webapps the page did not load after entering the credentials when we directly connect to request.dialogAccept
            authDialog.accept.connect(function(username, password) {request.dialogAccept(username, password);});
            authDialog.reject.connect(request.dialogReject);

            break;

            //case WebEngineAuthenticationDialogRequest.AuthenticationTypeProxy:
            case 1:
            request.accepted = false;
            break;
        }

    }

    property var __sessionOnlyGeoOrigins: ({})

    Component.onDestruction: {
        for (var reqKey in webview.__pendingWebFileDialogs) {
            if (Object.prototype.hasOwnProperty.call(webview.__pendingWebFileDialogs, reqKey)) {
                var entry = webview.__pendingWebFileDialogs[reqKey];
                delete webview.__pendingWebFileDialogs[reqKey];
                if (entry && entry.dialog) {
                    entry.dialog.__decisionMade = true;
                    PopupUtils.close(entry.dialog);
                }
                if (entry && entry.req && typeof entry.req.dialogReject === "function") {
                    entry.req.dialogReject();
                }
            }
        }
        webview.__pendingWebFileDialogs = ({});
        if (!webview.incognito && webview.profile && typeof webview.profile.queryPermission === "function") {
            for (var originKey in webview.__sessionOnlyGeoOrigins) {
                if (Object.prototype.hasOwnProperty.call(webview.__sessionOnlyGeoOrigins, originKey)) {
                    var p = webview.profile.queryPermission(Qt.resolvedUrl(originKey), WebEnginePermission.PermissionType.Geolocation);
                    if (p && p.isValid) {
                        p.reset();
                    }
                }
            }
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
                var geoPermissionDialog = PopupUtils.open(Qt.resolvedUrl("GeolocationPermissionRequest.qml"), this);
                geoPermissionDialog.securityOrigin = secOrigin;
                geoPermissionDialog.showRememberDecisionCheckBox = (domain !== "") && !incognito;
                geoPermissionDialog.allow.connect(function() {
                    if (!webview.incognito) {
                        webview.__sessionOnlyGeoOrigins[secOrigin.toString()] = true;
                    }
                    permissionRequest.grant();
                });
                geoPermissionDialog.allowPermanently.connect(function() {
                    delete webview.__sessionOnlyGeoOrigins[secOrigin.toString()];
                    permissionRequest.grant();
                    DomainSettingsModel.setLocationPreference(domain, DomainSettingsModel.AllowLocationAccess);
                });
                geoPermissionDialog.reject.connect(function() {
                    if (!webview.incognito) {
                        webview.__sessionOnlyGeoOrigins[secOrigin.toString()] = true;
                    }
                    permissionRequest.deny();
                });
                geoPermissionDialog.rejectPermanently.connect(function() {
                    delete webview.__sessionOnlyGeoOrigins[secOrigin.toString()];
                    permissionRequest.deny();
                    DomainSettingsModel.setLocationPreference(domain, DomainSettingsModel.DenyLocationAccess);
                });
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
                var mediaAccessDialog = PopupUtils.open(Qt.resolvedUrl("MediaAccessDialog.qml"), this);
                mediaAccessDialog.origin = secOrigin;
                mediaAccessDialog.feature = pType;
                mediaAccessDialog.accept.connect(function() {
                    permissionRequest.grant();
                });
                mediaAccessDialog.reject.connect(function() {
                    permissionRequest.deny();
                });
                break;

            default:
                permissionRequest.deny();
                break;
        }
    }

    onDesktopMediaRequested: function(request) {
        PopupUtils.open(Qt.resolvedUrl("DesktopMediaDialog.qml"), this, { "desktopMediaRequest": request });
    }

    property var __pendingCertificateDialog: null

    function updateCertificateErrorsMap(host, errorEntry) {
        if (!webview.profile || webview.profile.certificateErrorsMap === undefined || !host) {
            return;
        }
        var nextMap = Object.assign({}, webview.profile.certificateErrorsMap);
        if (errorEntry) {
            nextMap[host] = errorEntry;
        } else {
            if (nextMap[host] === undefined) {
                return;
            }
            delete nextMap[host];
        }
        webview.profile.certificateErrorsMap = nextMap;
    }

    onCertificateError: function(certificateError) {
        // Ignore subresource and third-party iframe certificate errors silently
        // instead of interrupting the main page with a modal warning dialog.
        if (certificateError.isMainFrame === false) {
            certificateError.rejectCertificate();
            return;
        }

        if (webview.__pendingCertificateDialog) {
            PopupUtils.close(webview.__pendingCertificateDialog);
            webview.__pendingCertificateDialog = null;
        }

        certificateError.defer();
        var host = UrlUtils.extractHost(certificateError.url);
        var certDescription = certificateError.description;
        var resolved = false;

        var certificateVerificationDialog = PopupUtils.open(Qt.resolvedUrl("CertificateVerificationDialog.qml"), this);
        webview.__pendingCertificateDialog = certificateVerificationDialog;
        certificateVerificationDialog.host = host;
        certificateVerificationDialog.localizedErrorMessage = certDescription;
        certificateVerificationDialog.errorIsOverridable = certificateError.overridable;

        function clearPendingDialog() {
            if (webview.__pendingCertificateDialog === certificateVerificationDialog) {
                webview.__pendingCertificateDialog = null;
            }
        }

        certificateVerificationDialog.accept.connect(function() {
            if (resolved) {
                return;
            }
            resolved = true;
            clearPendingDialog();
            updateCertificateErrorsMap(host, { description: certDescription });
            certificateError.acceptCertificate();
        });
        certificateVerificationDialog.reject.connect(function() {
            if (resolved) {
                return;
            }
            resolved = true;
            clearPendingDialog();
            updateCertificateErrorsMap(host, null);
            certificateError.rejectCertificate();
        });
    }

    function showMessage(text) {

         var alertDialog = PopupUtils.open(Qt.resolvedUrl("AlertDialog.qml"), webview);
         alertDialog.message = text;
     }

    QtObject {
        id: domElementOfContextMenu

        // true for input and textarea elements that support text selection
        property bool hasSelectMethod: false
        property bool isDocumentElement: false
    }


    readonly property bool mobileSelectionMode: (typeof browser !== 'undefined' && browser)
        ? browser.mobileSelectionMode
        : (Window.contentItem ? (Window.contentItem.width < units.gu(90)) : (width > 0 && width < units.gu(90)))

    function syncMobileSelectionToPage() {
        var ms = webview.mobileSelectionMode;
        webview.runJavaScript(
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

    onLoadProgressChanged: {
        if (loadProgress === 100) {
            syncMobileSelectionToPage();
        }
    }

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

    function clearPageSelection() {
        webview.runJavaScript(EditableSelectionHelper.buildClearSelectionScript());
    }

    readonly property string __editableSelectionHelperJs: EditableSelectionHelper.editableSelectionHelperJs

    function moveSelectionBoundary(isStart, cssX, cssY) {
        webview.runJavaScript(EditableSelectionHelper.buildMoveBoundaryScript(isStart, cssX, cssY), function() {
            webview.syncSelectionGeometry();
        });
    }

    function syncSelectionGeometry() {
        var script = EditableSelectionHelper.buildMeasureSelectionScript();

        webview.runJavaScript(script, function(res) {
            if (res && res.text && res.text.length > 0) {
                var zf = webview.zoomFactor > 0 ? webview.zoomFactor : 1.0;
                if (res.text !== selectionOverlay.selectedText) {
                    quickMenu.dismissed = false;
                    quickMenu.showMoreActions = false;
                }
                selectionOverlay.selectedText = res.text;
                selectionOverlay.mouseDown = !!res.mouseDown && !selectionOverlay.draggingHandle;
                selectionOverlay.startX = res.startX * zf;
                selectionOverlay.startY = res.startY * zf;
                selectionOverlay.startTop = res.startTop * zf;
                selectionOverlay.endX = res.endX * zf;
                selectionOverlay.endY = res.endY * zf;
                selectionOverlay.endTop = res.endTop * zf;
                selectionOverlay.hasSelection = true;

                quickMenu.isContentEditable = !!res.isEditable;
                quickMenu.canSelectAll = true;
                quickMenu.selectedTextLength = res.text.length;
                quickMenu.bounds = Qt.rect(
                    res.boundsX * zf,
                    res.boundsY * zf,
                    res.boundsW * zf,
                    res.boundsH * zf
                );

                if (webview.mobileSelectionMode && !selectionOverlay.mouseDown && !quickMenu.dismissed) {
                    quickMenu.visible = true;
                } else if (!webview.mobileSelectionMode) {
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
        });
    }

    Timer {
        id: selectionTrackerTimer
        interval: 60
        repeat: true
        running: webview.visible
        onTriggered: webview.syncSelectionGeometry()
    }

    onScrollPositionChanged: {
        webview.syncSelectionGeometry();
    }

    onContextMenuRequested: function(request) {
        request.accepted = true;
        zoomMenu.visible = false;

        if (request.linkUrl.toString() || request.mediaType)
        {
            contextMenuRequest = request;
            var contextMenu = PopupUtils.open(Qt.resolvedUrl("ContextMenuMobile.qml"), this);
            contextMenu.actions = contextualactions;
            contextMenu.titleContent = request.linkUrl;
        }
        else if (!webview.mobileSelectionMode)
        {
            quickMenu.manualContextMenu = false;
            quickMenu.visible = false;
            var selTxt = (request.selectedText && request.selectedText.length > 0)
                ? request.selectedText
                : selectionOverlay.selectedText;
            var editable = !!request.isContentEditable;
            if ((selTxt && selTxt.length > 0) || editable) {
                desktopSelectionMenu.selectedText = selTxt || "";
                desktopSelectionMenu.isContentEditable = editable;
                desktopSelectionMenu.canSelectAll = (request.editFlags & ContextMenuRequest.CanSelectAll) !== 0 || true;
                desktopSelectionMenu.canPaste = (request.editFlags & ContextMenuRequest.CanPaste) !== 0
                    || (editable && !!(Clipboard.data && Clipboard.data.text && Clipboard.data.text.length > 0));
                desktopSelectionMenu.popup(Math.round(request.position.x), Math.round(request.position.y));
            } else {
                desktopSelectionMenu.close();
            }
        }
        else if (request.selectedText.length > 0)
        {
            // Desktop right-click on selected text
            quickMenu.manualContextMenu = false;
            quickMenu.dismissed = false;
            quickMenu.showMoreActions = false;
            quickMenu.isContentEditable = request.isContentEditable;
            quickMenu.canSelectAll = (request.editFlags & ContextMenuRequest.CanSelectAll) != 0;
            quickMenu.canPaste = (request.editFlags & ContextMenuRequest.CanPaste) != 0;
            quickMenu.selectedTextLength = request.selectedText.length;
            webview.syncSelectionGeometry();
            quickMenu.visible = true;
        }
        else if (request.isContentEditable)
        {
            // Desktop right-click in an editable field (to paste)
            quickMenu.manualContextMenu = true;
            quickMenu.dismissed = false;
            quickMenu.showMoreActions = false;
            quickMenu.isContentEditable = true;
            quickMenu.canSelectAll = (request.editFlags & ContextMenuRequest.CanSelectAll) != 0;
            quickMenu.canPaste = (request.editFlags & ContextMenuRequest.CanPaste) != 0;
            quickMenu.selectedTextLength = 0;
            quickMenu.bounds = Qt.rect(request.position.x, request.position.y, 0, 0);
            quickMenu.visible = true;
        }
        else
        {
            // Clicked on plain text or empty space - do NOT hijack mouse drag text selection
            quickMenu.manualContextMenu = false;
            quickMenu.visible = false;
        }
    }

    onTouchSelectionMenuRequested: function (request) {
        request.accepted = true;
        zoomMenu.visible = false;

        if (!webview.mobileSelectionMode) {
            quickMenu.manualContextMenu = false;
            quickMenu.visible = false;
            return;
        }

        let flags = request.touchSelectionCommandFlags;

        // If selection was cleared/dismissed
        if (flags === 0 && request.selectionBounds.width === 0 && request.selectionBounds.height === 0) {
            quickMenu.manualContextMenu = false;
            quickMenu.visible = false;
            return;
        }

        quickMenu.manualContextMenu = false;
        quickMenu.dismissed = false;
        quickMenu.isContentEditable =
            (flags & (TouchSelectionMenuRequest.Cut | TouchSelectionMenuRequest.Paste)) != 0;
        quickMenu.canSelectAll = true;
        quickMenu.canPaste = (flags & TouchSelectionMenuRequest.Paste) != 0;

        // Anything > 0 enables Copy/Cut/Share
        quickMenu.selectedTextLength =
            (flags & (TouchSelectionMenuRequest.Cut | TouchSelectionMenuRequest.Copy)) ? 1 : 0;

        quickMenu.bounds = Qt.rect(
            request.selectionBounds.x,
            request.selectionBounds.y,
            request.selectionBounds.width,
            request.selectionBounds.height
        );

        webview.syncSelectionGeometry();
        quickMenu.visible = true;
    }

    ActionList {

        id: contextualactions
        Actions.OpenLinkInNewTab {
            objectName: "OpenLinkInNewTabContextualAction"
            enabled: !isWebApp && contextMenuRequest && contextMenuRequest.linkUrl.toString()
            onTriggered: browser.openLinkInNewTabRequested(contextMenuRequest.linkUrl, false)
        }
        Actions.OpenLinkInNewBackgroundTab {
            objectName: "OpenLinkInNewBackgroundTabContextualAction"
            enabled: !isWebApp && contextMenuRequest && contextMenuRequest.linkUrl.toString()
            onTriggered: browser.openLinkInNewTabRequested(contextMenuRequest.linkUrl, true);
        }
        Actions.OpenLinkInNewWindow {
            objectName: "OpenLinkInNewWindowContextualAction"
            enabled: !isWebApp && !incognito && contextMenuRequest && contextMenuRequest.linkUrl.toString()
            onTriggered: browser.openLinkInNewWindowRequested(contextMenuRequest.linkUrl, false)
        }
        Actions.OpenLinkInNewPrivateWindow {
            objectName: "OpenLinkInNewPrivateWindowContextualAction"
            enabled: !isWebApp && contextMenuRequest && contextMenuRequest.linkUrl.toString()
            onTriggered: browser.openLinkInNewWindowRequested(contextMenuRequest.linkUrl, true)
        }
        Actions.BookmarkLink {
            objectName: "BookmarkLinkContextualAction"
            enabled: contextMenuRequest && contextMenuRequest.linkUrl.toString() && !browser.bookmarksModel.contains(contextMenuRequest.linkUrl)
            onTriggered: showMessage("Actions.BookmarkLink not implemented.");
        }
        Actions.CopyLink {
            objectName: "CopyLinkContextualAction"
            enabled: contextMenuRequest && contextMenuRequest.linkUrl.toString()
            onTriggered: Clipboard.push(["text/plain", contextMenuRequest.linkUrl.toString()])
        }
        Actions.SaveLink {
            objectName: "SaveLinkContextualAction"
            enabled: contextMenuRequest && contextMenuRequest.linkUrl.toString()
            onTriggered: webview.triggerWebAction(WebEngineView.DownloadLinkToDisk)
        }
        Actions.Share {
            objectName: "ShareContextualAction"
            enabled: !isWebApp && browserTab.contentHandlerLoader && browserTab.contentHandlerLoader.status === Loader.Ready &&
                     contextMenuRequest && contextMenuRequest.linkUrl.toString()
            onTriggered: browser.shareLinkRequested(contextMenuRequest.linkUrl.toString(), contextMenuRequest.linkText);
        }
        Actions.OpenImageInNewTab {
            objectName: "OpenImageInNewTabContextualAction"
            enabled: !isWebApp && contextMenuRequest &&
                       (contextMenuRequest.mediaType === ContextMenuRequest.MediaTypeImage) &&
                       contextMenuRequest.mediaUrl.toString()
            onTriggered: browser.openLinkInNewTabRequested(contextMenuRequest.mediaUrl, false);
        }
        Actions.CopyImage {
            objectName: "CopyImageContextualAction"
            enabled:  contextMenuRequest &&
                      ((contextMenuRequest.mediaType === ContextMenuRequest.MediaTypeImage) ||
                       (contextMenuRequest.mediaType === ContextMenuRequest.MediaTypeCanvas )) // && contextModel.hasImageContents
            onTriggered:  webview.triggerWebAction(WebEngineView.CopyImageToClipboard) 
        }
        Actions.CopyImageLink {
            objectName: "CopyImageLinkContextualAction"
            enabled:  contextMenuRequest &&
                      ((contextMenuRequest.mediaType === ContextMenuRequest.MediaTypeImage) ||
                       (contextMenuRequest.mediaType === ContextMenuRequest.MediaTypeCanvas )) // && contextModel.hasImageContents
            onTriggered:  Clipboard.push(["text/plain", contextMenuRequest.mediaUrl.toString()])
        }

        Actions.SaveImage {
            objectName: "SaveImageContextualAction"
            enabled: contextMenuRequest &&
                     ((contextMenuRequest.mediaType === ContextMenuRequest.MediaTypeImage) ||
                      (contextMenuRequest.mediaType === ContextMenuRequest.MediaTypeCanvas)) // && contextModel.hasImageContents

            onTriggered: webview.triggerWebAction(WebEngineView.DownloadImageToDisk)
        }
        Actions.OpenVideoInNewTab {
            objectName: "OpenVideoInNewTabContextualAction"
            enabled: !isWebApp && contextMenuRequest &&
                     (contextMenuRequest.mediaType === ContextMenuRequest.MediaTypeVideo) &&
                     contextMenuRequest.mediaUrl.toString()
            onTriggered: browser.openLinkInNewTabRequested(contextMenuRequest.mediaUrl, false);
        }
        Actions.SaveVideo {
            objectName: "SaveVideoContextualAction"
            enabled: contextMenuRequest &&
                     (contextMenuRequest.mediaType === ContextMenuRequest.MediaTypeVideo) &&
                     contextMenuRequest.mediaUrl.toString()
            onTriggered: webview.triggerWebAction(WebEngineView.DownloadMediaToDisk)
        }
        Actions.Copy {
            objectName: "CopyContextualAction"
            enabled: contextMenuRequest && contextMenuRequest.linkUrl.toString()
            onTriggered: webview.runJavaScript("morphElemContextMenu.innerText", function(result) {Clipboard.push(["text/plain", result])})
        }
    }

    function showZoomMenu() {
        quickMenu.visible = false;
        zoomMenu.visible = true;
    }

    function hideZoomMenu() {
        zoomMenu.visible = false;
    }

    function hideContextMenu() {
        quickMenu.visible = false;
        desktopSelectionMenu.close();
    }

    // Left blue teardrop handle (pointing top-right to the bottom-left of selection start)
    Item {
        id: leftSelectionHandle
        objectName: "leftSelectionHandle"
        z: 3
        width: units.dp(22)
        height: units.dp(22)
        visible: webview.mobileSelectionMode && selectionOverlay.hasSelection && (!selectionOverlay.mouseDown || selectionOverlay.draggingHandle) && !quickMenu.dismissed
        x: Math.round(selectionOverlay.startX - width)
        y: Math.round(selectionOverlay.startY - units.dp(2))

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
            property real offsetX: 0
            property real offsetY: 0
            onPressed: (mouse) => {
                var p = mapToItem(webview, mouse.x, mouse.y);
                offsetX = p.x - selectionOverlay.startX;
                offsetY = p.y - (selectionOverlay.startTop + selectionOverlay.startY) / 2;
            }
            onPositionChanged: (mouse) => {
                if (!pressed) return;
                var p = mapToItem(webview, mouse.x, mouse.y);
                var zf = webview.zoomFactor > 0 ? webview.zoomFactor : 1.0;
                webview.moveSelectionBoundary(true, (p.x - offsetX) / zf, (p.y - offsetY) / zf);
            }
        }
    }

    // Right blue teardrop handle (pointing top-left to the bottom-right of selection end)
    Item {
        id: rightSelectionHandle
        objectName: "rightSelectionHandle"
        z: 3
        width: units.dp(22)
        height: units.dp(22)
        visible: webview.mobileSelectionMode && selectionOverlay.hasSelection && (!selectionOverlay.mouseDown || selectionOverlay.draggingHandle) && !quickMenu.dismissed
        x: Math.round(selectionOverlay.endX)
        y: Math.round(selectionOverlay.endY - units.dp(2))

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
            property real offsetX: 0
            property real offsetY: 0
            onPressed: (mouse) => {
                var p = mapToItem(webview, mouse.x, mouse.y);
                offsetX = p.x - selectionOverlay.endX;
                offsetY = p.y - (selectionOverlay.endTop + selectionOverlay.endY) / 2;
            }
            onPositionChanged: (mouse) => {
                if (!pressed) return;
                var p = mapToItem(webview, mouse.x, mouse.y);
                var zf = webview.zoomFactor > 0 ? webview.zoomFactor : 1.0;
                webview.moveSelectionBoundary(false, (p.x - offsetX) / zf, (p.y - offsetY) / zf);
            }
        }
    }

    // Floating white pill selection toolbar (COPY | SELECT ALL | WEB SEARCH | ⋮)
    Item {
        z: 4
        id: quickMenu
        objectName: "touchSelectionActions"
        visible: false
        readonly property int horizontalPadding: units.dp(10)
        width: touchSelectionActionsRow.width + horizontalPadding * 2
        height: units.dp(42)

        property rect bounds: Qt.rect(10,10,10,10)
        readonly property real spacing: units.dp(10)
        readonly property real touchHandleHeight: units.dp(26)

        readonly property real xCentered: bounds.x + (bounds.width - width) / 2
        readonly property bool fitsAbove: (bounds.y - height - spacing) >= units.dp(6)
        readonly property bool fitsBelow: (bounds.y + bounds.height + touchHandleHeight + height + spacing) <= (webview.height - units.dp(6))

        x: Math.round(Math.max(units.dp(8), Math.min(webview.width - width - units.dp(8), xCentered)))
        y: Math.round(fitsAbove ? (bounds.y - height - spacing)
                      : fitsBelow ? (bounds.y + bounds.height + touchHandleHeight + spacing)
                      : Math.max(units.dp(8), Math.min(webview.height - height - units.dp(8), bounds.y + units.dp(8))))

        property bool isContentEditable: false
        property bool canSelectAll: false
        property bool canPaste: false
        property bool manualContextMenu: false
        property bool dismissed: false
        property bool showMoreActions: false

        property int selectedTextLength: 0
        property var textSelectionLevels: []
        property bool textSelectionIsAtRootLevel: false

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
                    webview.triggerWebAction(WebEngineView.Cut);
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
                    webview.triggerWebAction(WebEngineView.Copy);
                    quickMenu.dismissed = true;
                    quickMenu.manualContextMenu = false;
                    quickMenu.visible = false;
                    webview.clearPageSelection();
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
                    webview.triggerWebAction(WebEngineView.Paste);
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
                    webview.triggerWebAction(WebEngineView.SelectAll);
                    webview.syncSelectionGeometry();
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
                            webview.url = "https://www.google.com/search?q=" + encodeURIComponent(q);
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
                    webview.triggerWebAction(WebEngineView.Undo);
                }
            }
            Action {
                name: "redo"
                text: "REDO"
                iconName: "edit-redo"
                enabled: quickMenu.isContentEditable
                visible: enabled && quickMenu.showMoreActions
                onTriggered: {
                    webview.triggerWebAction(WebEngineView.Redo);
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
                    webview.runJavaScript("window.getSelection().toString()", function(result) { browser.shareTextRequested(result) });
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
                    webview.clearPageSelection();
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
            onTriggered: webview.triggerWebAction(WebEngineView.Cut)
        }
        QQC2.MenuItem {
            text: i18n.tr("Copy")
            focusPolicy: Qt.NoFocus
            enabled: desktopSelectionMenu.selectedText.length > 0
            onTriggered: {
                if (desktopSelectionMenu.selectedText.length > 0) {
                    Clipboard.push(["text/plain", desktopSelectionMenu.selectedText]);
                }
                webview.triggerWebAction(WebEngineView.Copy);
            }
        }
        QQC2.MenuItem {
            text: i18n.tr("Paste")
            focusPolicy: Qt.NoFocus
            visible: desktopSelectionMenu.isContentEditable
            height: visible ? implicitHeight : 0
            enabled: desktopSelectionMenu.isContentEditable && desktopSelectionMenu.canPaste
            onTriggered: webview.triggerWebAction(WebEngineView.Paste)
        }
        QQC2.MenuItem {
            text: i18n.tr("Select All")
            focusPolicy: Qt.NoFocus
            enabled: desktopSelectionMenu.canSelectAll
            onTriggered: webview.triggerWebAction(WebEngineView.SelectAll)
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
                        webview.url = "https://www.google.com/search?q=" + encodeURIComponent(q);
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
            onTriggered: webview.triggerWebAction(WebEngineView.Undo)
        }
        QQC2.MenuItem {
            text: i18n.tr("Redo")
            focusPolicy: Qt.NoFocus
            visible: desktopSelectionMenu.isContentEditable
            height: visible ? implicitHeight : 0
            onTriggered: webview.triggerWebAction(WebEngineView.Redo)
        }
    }

    // Creates and handles zoom menu, control and autofit logic.
    ZoomControls {
        id: zoomMenu
    }

    onZoomFactorChanged: {
        var isMobile = browserOrWebAppSettings ? !browserOrWebAppSettings.setDesktopMode : ((typeof screenDiagonal !== 'undefined' && screenDiagonal > 0 && screenDiagonal < 190) || (width > 0 && width <= 770));
        if (isMobile) {
            if (zoomFactor < 1.0) {
                zoomFactor = 1.0;
                zoomFactor = 1.0;
            } else if (zoomFactor > 3.0) {
                zoomFactor = 3.0;
                zoomFactor = 3.0;
            }
        }
        BrowserUtils.currentZoomFactor = zoomFactor;
    }

    onFullScreenRequested: function(request) {
        if (request.toggleOn) {
          // twice because of QTBUG-84313
          webview.zoomFactor = 1.0;
          webview.zoomFactor = 1.0;
        } else {
          webview.zoomController.refresh();
        }
        request.accept();
    }

    onLoadingChanged: (loadingInfo) => {
        // not about current url (e.g. finished loading of page we have already navigated away from)
        if (loadingInfo.url !== webview.url) {
            return;
        }

        var bt = __btRef();

        if (loadingInfo.status === WebEngineView.LoadStartedStatus) {
            if (!__navigatingVirtualHistory && !__initialRestoredLoadPending && bt && bt.restoredForwardHistory && bt.restoredForwardHistory.length > 0) {
                bt.restoredForwardHistory = [];
                __historyRev += 1;
            }
        }

        if (loadingInfo.status === WebEngineView.LoadFailedStatus) {
            if (__navigatingVirtualHistory) {
                __navigatingVirtualHistory = false;
                __clearNativeHistoryOnCommit = false;
            }
            __initialRestoredLoadPending = false;
            if (loadingInfo.errorCode < 0) { // Positive errorCode means HTTP error
                /*
                 * This intends to remove Chromium's error page. Ideally, we could set
                 * webView.settings.errorPageEnabled = false and we wouldn't have to do
                 * this. However, we can't do that since we need Chromium's error page for
                 * HTTP error, where we can't detect ourselve if the server has served
                 * a custom error page or not. That means we have to leave errorPageEnabled
                 * as true (the default), and instead do this only when we need.
                 */
                webview.runJavaScript("if (document.documentElement) {document.removeChild(document.documentElement);}")
            }
        }

        if (loadingInfo.status === WebEngineView.LoadSucceededStatus) {
            webview.syncMobileSelectionToPage();
            if (__clearNativeHistoryOnCommit) {
                __clearNativeHistoryOnCommit = false;
                __navigatingVirtualHistory = false;
                if (!isWebApp) {
                    BrowserUtils.clearWebViewHistory(webview);
                }
            }
            __initialRestoredLoadPending = false;
            __historyRev += 1;

            if (bt && bt.hasInitialScrollPosition) {
                var sx = bt.initialScrollX || 0;
                var sy = bt.initialScrollY || 0;
                bt.hasInitialScrollPosition = false;
                webview.runJavaScript("(function(){window.scrollTo(" + sx + "," + sy + ");setTimeout(function(){window.scrollTo(" + sx + "," + sy + ");},50);})();");
            }
            if (pendingRestoredZoomFactor > 0) {
                zoomController.applyRestoredZoom(pendingRestoredZoomFactor);
                pendingRestoredZoomFactor = 0;
                if (bt) {
                    bt.initialZoomFactor = 0;
                }
            }
        }

        if ((loadingInfo.status === WebEngineView.LoadSucceededStatus) && ! UrlUtils.isPdfViewerExtensionUrl(webview.url)) {
           webview.runJavaScript("document.contentType", function(docContentType) {
               if (docContentType === "application/pdf") {
                   // ToDo: decide how we handle PDFs:
                   // - ask the user if the file should be viewn / downloaded ?
                   // - both download the PDF and show the preview ?
                   // - create a user setting ?
                   webview.goBack();
                   browser.closeCurrentTab()
               }
           });
        }
    }

    onPrintRequestedByFrame: function(frame) {
        if (frame && !frame.isMainFrame) {
            webview.printRequested();
        }
    }

    // https://github.com/ubports/morph-browser/issues/92
    // this is not perfect, because if the user types very quickly after entering the field, the first typed letter can be missing
    // but without it removing any text (especially for textareas / multiple lines) would remove already typed text and replace it
    // by the last commited word ...
    Timer {
      id: inputMethodTimer
      interval: 500
      onTriggered: {
          Qt.inputMethod.reset()
      }
    }

   // the keyboard is already open, but its type changes
   // e.g. focus is in address bar, then the user clicks in a text field
   onActiveFocusChanged: {
       if (webview.activeFocus && ! inputMethodTimer.running && Qt.inputMethod.visible)
       {
           inputMethodTimer.restart()
       }
   }

    Connections {
        target: (!webview.isWebApp) ? BrowserUtils : null
        function onLocalStorageOriginUpdated(origin, upsertsJson, deletedKeysJson, fullClear) {
            if (!webview.incognito) {
                webview.applyRemoteLocalStorage(origin, upsertsJson, deletedKeysJson, fullClear);
            }
        }
        function onIncognitoLocalStorageOriginUpdated(origin, upsertsJson, deletedKeysJson, fullClear) {
            if (webview.incognito) {
                webview.applyRemoteLocalStorage(origin, upsertsJson, deletedKeysJson, fullClear);
            }
        }
    }

    property real __lastViewportHeight: 0

    Timer {
      id: oskScrollIntoViewTimer
      interval: 260
      repeat: false
      onTriggered: {
          if (webview.activeFocus && Qt.inputMethod.visible) {
              webview.runJavaScript(EditableSelectionHelper.buildScrollActiveEditableIntoViewScript());
          }
      }
    }

    onHeightChanged: {
        var prev = __lastViewportHeight;
        __lastViewportHeight = height;
        if (prev > 0 && height > 0 && height < prev && activeFocus && Qt.inputMethod.visible) {
            oskScrollIntoViewTimer.restart();
        }
    }

   Connections {
       // user clicks in a browser text field, the keyboard is not yet open
       target: Qt.inputMethod
       function onVisibleChanged() {
         if (Qt.inputMethod.visible && ! inputMethodTimer.running) {
           inputMethodTimer.restart()
         }
         if (Qt.inputMethod.visible && webview.activeFocus) {
           oskScrollIntoViewTimer.restart()
         }
       }
    }

    onTooltipRequested: function(request) {
        request.accepted = true;
        if (request.type === TooltipRequest.Show && request.text && request.text.length > 0) {
            inProcessWebTooltip.anchorX = request.x || 0;
            inProcessWebTooltip.anchorY = request.y || 0;
            inProcessWebTooltip.text = request.text;
        } else {
            inProcessWebTooltip.text = "";
        }
    }

    AutoscrollOverlay {
        id: inProcessAutoscrollOverlay
        targetWebview: webview
        hoveredUrl: webview.__hoveredLinkUrl
        eligible: webview.visible && webview.enabled
    }

    Item {
        id: inProcessWebTooltip
        objectName: "webTooltip"
        z: 105
        visible: text.length > 0 && webview.visible

        property string text: ""
        property real anchorX: 0
        property real anchorY: 0

        readonly property real padX: units.dp(8)
        readonly property real padY: units.dp(5)
        readonly property real maxTipWidth: Math.max(units.dp(80), Math.min(units.gu(40), webview.width - units.dp(16)))
        width: Math.min(maxTipWidth, inProcessTipLabel.implicitWidth + padX * 2)
        height: inProcessTipLabel.implicitHeight + padY * 2

        readonly property real desiredX: anchorX + units.dp(12)
        readonly property real desiredYBelow: anchorY + units.dp(20)
        readonly property bool fitsBelow: (desiredYBelow + height + units.dp(6)) <= webview.height

        x: Math.round(Math.max(units.dp(6), Math.min(Math.max(units.dp(6), webview.width - width - units.dp(6)), desiredX)))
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
            id: inProcessTipLabel
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: inProcessWebTooltip.padX
                rightMargin: inProcessWebTooltip.padX
            }
            text: inProcessWebTooltip.text
            color: "#FFFFFF"
            font.pixelSize: units.dp(12)
            wrapMode: Text.Wrap
            maximumLineCount: 6
            elide: Text.ElideRight
        }
    }

    AutofillPopup {
        id: autofillPopup
        zoomScale: webview.zoomFactor > 0 ? webview.zoomFactor : 1.0
        onSuggestionSelected: function(kind, entryId, fieldId) {
            webview.applyAutofillSuggestion(kind, entryId, fieldId);
        }
        onManageRequested: {
            if (typeof browser !== "undefined" && browser && typeof browser.openAutofillSettings === "function") {
                browser.openAutofillSettings();
            }
        }
    }

    onAutofillSuggestionsChanged: function(payload) {
        autofillPopup.showPayload(payload);
    }

    onAutofillSavePromptRequested: function(payload) {
        if (!webview.incognito && typeof browser !== "undefined" && browser && typeof browser.showAutofillSavePrompt === "function") {
            browser.showAutofillSavePrompt(payload);
        }
    }
}

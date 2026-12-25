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
import QtWebEngine
import Morph.Web 0.1
import webbrowsercommon.private 0.1

Item {
    id: hostRoot
    objectName: "hostRoot"
    width: 16
    height: 16

    property int nextDownloadId: 1
    property var pendingDownloads: ({})

    Item {
        id: parkingContainer
        objectName: "parkingContainer"
        width: 16
        height: 16
        visible: false
    }

    function installLocalStorageScripts(targetContext) {
        if (!targetContext) {
            return;
        }
        var lsHook = WebEngine.script();
        lsHook.name = "morph://localstorage-hook/";
        lsHook.injectionPoint = WebEngineScript.DocumentCreation;
        lsHook.worldId = WebEngineScript.MainWorld;
        lsHook.runsOnSubframes = false;
        lsHook.sourceCode = BrowserUtils.localStorageMainWorldHookScript();
        targetContext.userScripts.insert(lsHook);

        var lsBridge = WebEngine.script();
        lsBridge.name = "morph://localstorage-bridge/";
        lsBridge.injectionPoint = WebEngineScript.DocumentCreation;
        lsBridge.worldId = WebEngineScript.ApplicationWorld;
        lsBridge.runsOnSubframes = false;
        lsBridge.sourceCode = BrowserUtils.localStorageAppWorldBridgeScript();
        targetContext.userScripts.insert(lsBridge);
    }

    function installPreferredVideoDeviceScript(targetContext, deviceId) {
        if (!targetContext || !targetContext.userScripts) {
            return;
        }
        var existing = targetContext.userScripts.find("morph://preferred-video-device/");
        if (existing) {
            for (var i = 0; i < existing.length; ++i) {
                targetContext.userScripts.remove(existing[i]);
            }
        }
        var script = WebEngine.script();
        script.name = "morph://preferred-video-device/";
        script.injectionPoint = WebEngineScript.DocumentCreation;
        script.worldId = WebEngineScript.MainWorld;
        script.runsOnSubframes = true;
        script.sourceCode = BrowserUtils.preferredVideoDeviceScript(deviceId || "");
        targetContext.userScripts.insert(script);
    }

    function applyDefaultVideoDevice(deviceId) {
        var dev = deviceId || "";
        BrowserUtils.setDefaultVideoCaptureDevice(dev);
        installPreferredVideoDeviceScript(SharedWebContext.sharedContext, dev);
        installPreferredVideoDeviceScript(SharedWebContext.sharedIncognitoContext, dev);
        tabHostServer.broadcastJavaScript(BrowserUtils.preferredVideoDeviceRuntimeUpdateScript(dev));
    }

    function installAutofillScript(targetContext) {
        if (!targetContext || !targetContext.userScripts) {
            return;
        }
        var existing = targetContext.userScripts.find("morph://autofill-bridge/");
        if (existing && existing.length > 0) {
            return;
        }
        var script = WebEngine.script();
        script.name = "morph://autofill-bridge/";
        script.injectionPoint = WebEngineScript.DocumentCreation;
        script.worldId = WebEngineScript.ApplicationWorld;
        script.runsOnSubframes = false;
        script.sourceCode = AutofillStore.autofillAppWorldScript();
        targetContext.userScripts.insert(script);
    }

    Component.onCompleted: {
        var dataLoc = tabHostServer.appDataLocation();
        if (dataLoc && dataLoc.length > 0) {
            DomainPermissionsModel.databasePath = dataLoc + "/domainpermissions.sqlite";
            DomainSettingsModel.databasePath = dataLoc + "/domainsettings.sqlite";
            UserAgentsModel.databasePath = DomainSettingsModel.databasePath;
            AutofillStore.storagePath = dataLoc + "/autofill-vault.json";
        }
        if (SharedWebContext.sharedContext) {
            BrowserUtils.attachSharedCookieSync(SharedWebContext.sharedContext);
            installLocalStorageScripts(SharedWebContext.sharedContext);
            installAutofillScript(SharedWebContext.sharedContext);
        }
        if (SharedWebContext.sharedIncognitoContext) {
            installAutofillScript(SharedWebContext.sharedIncognitoContext);
        }
        applyDefaultVideoDevice(tabHostServer.defaultVideoDevice());
        applyGlobalDesktopMode(tabHostServer.globalDesktopMode());
        applyGlobalMobileSelection(tabHostServer.globalMobileSelection());
    }

    Connections {
        target: tabHostServer
        function onGlobalDesktopModeChanged() {
            applyGlobalDesktopMode(tabHostServer.globalDesktopMode());
        }
        function onGlobalMobileSelectionChanged() {
            applyGlobalMobileSelection(tabHostServer.globalMobileSelection());
        }
        function onCustomUserAgentChanged() {
            applyCustomUserAgent(tabHostServer.customUserAgent());
        }
        function onDefaultVideoDeviceChanged() {
            applyDefaultVideoDevice(tabHostServer.defaultVideoDevice());
        }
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

    function applyGlobalDesktopMode(dm) {
        BrowserUtils.desktopMode = dm;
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
        installDesktopModeFlagScript(SharedWebContext.sharedContext, dm);
        installDesktopModeFlagScript(SharedWebContext.sharedIncognitoContext, dm);
        tabHostServer.broadcastJavaScript(
            "window.__morphDesktopMode = " + (dm ? "true" : "false") + ";" +
            "if (typeof window.__morphApplyScrollbarMode === 'function') window.__morphApplyScrollbarMode(" + (dm ? "true" : "false") + ");"
        );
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

    function applyGlobalMobileSelection(enabled) {
        var ms = !!enabled;
        installMobileSelectionFlagScript(SharedWebContext.sharedContext, ms);
        installMobileSelectionFlagScript(SharedWebContext.sharedIncognitoContext, ms);
    }

    function applyCustomUserAgent(ua) {
        if (SharedWebContext.sharedContext) {
            SharedWebContext.sharedContext.customUserAgent = ua;
            if (ua === "" && SharedWebContext.sharedContext.__ua) {
                SharedWebContext.sharedContext.httpUserAgent = SharedWebContext.sharedContext.__ua.defaultUA;
            }
        }
        if (SharedWebContext.sharedIncognitoContext) {
            SharedWebContext.sharedIncognitoContext.customUserAgent = ua;
            if (ua === "" && SharedWebContext.sharedIncognitoContext.__ua) {
                SharedWebContext.sharedIncognitoContext.httpUserAgent = SharedWebContext.sharedIncognitoContext.__ua.defaultUA;
            }
        }
    }

    function reloadDomainSettings() {
        var path = DomainSettingsModel.databasePath;
        DomainSettingsModel.databasePath = "";
        DomainSettingsModel.databasePath = path;
        var permPath = DomainPermissionsModel.databasePath;
        DomainPermissionsModel.databasePath = "";
        DomainPermissionsModel.databasePath = permPath;
    }

    function deleteAllCookies() {
        if (SharedWebContext.sharedContext) {
            BrowserUtils.deleteAllCookiesOfProfile(SharedWebContext.sharedContext);
            SharedWebContext.sharedContext.clearHttpCache();
        }
        if (SharedWebContext.sharedIncognitoContext) {
            BrowserUtils.deleteAllCookiesOfProfile(SharedWebContext.sharedIncognitoContext);
            SharedWebContext.sharedIncognitoContext.clearHttpCache();
        }
    }

    function listAllPermissionsList() {
        var out = [];
        if (SharedWebContext.sharedContext && typeof SharedWebContext.sharedContext.listAllPermissions === "function") {
            var perms = SharedWebContext.sharedContext.listAllPermissions();
            for (var i = 0; i < perms.length; ++i) {
                var p = perms[i];
                out.push({
                    origin: p.origin ? p.origin.toString() : "",
                    permissionType: p.permissionType,
                    state: p.state
                });
            }
        }
        return out;
    }

    function resetSitePermission(originStr, permissionType) {
        if (!SharedWebContext.sharedContext) {
            return;
        }
        if (!originStr || originStr === "") {
            var perms = SharedWebContext.sharedContext.listAllPermissions();
            for (var i = 0; i < perms.length; ++i) {
                perms[i].reset();
            }
            return;
        }
        if (typeof SharedWebContext.sharedContext.queryPermission === "function") {
            var p = SharedWebContext.sharedContext.queryPermission(originStr, permissionType);
            if (p) {
                p.reset();
            }
        }
    }

    function resolveDownloadTabId(download) {
        var v = download ? download.view : null;
        while (v) {
            if (v.tabItem && v.tabItem.tabId) {
                return v.tabItem.tabId;
            }
            v = v.parent;
        }
        return 0;
    }

    function emitDownloadUpdate(did, download, incognito) {
        var entry = pendingDownloads[did];
        var accepted = !!(entry && entry.accepted);
        tabHostServer.notifyDownloadUpdated({
            downloadId: did,
            state: download.state,
            isPaused: accepted ? !!download.isPaused : false,
            isFinished: !!download.isFinished,
            interruptReason: download.interruptReason,
            interruptReasonString: download.interruptReasonString || "",
            receivedBytes: download.receivedBytes || 0,
            totalBytes: download.totalBytes || 0,
            downloadDirectory: download.downloadDirectory || "",
            downloadFileName: download.downloadFileName || "",
            incognito: !!incognito
        });
    }

    function handleProfileDownload(download, incognito) {
        if (!download) {
            return;
        }
        var did = nextDownloadId++;
        var sourceTabId = resolveDownloadTabId(download);
        pendingDownloads[did] = { req: download, tabId: sourceTabId, accepted: false, incognito: !!incognito };
        if (DownloadsModel.downloadsDirectory && DownloadsModel.downloadsDirectory !== "") {
            download.downloadDirectory = DownloadsModel.downloadsDirectory;
        }
        download.accept();
        download.pause();

        tabHostServer.notifyDownloadRequested({
            downloadId: did,
            tabId: sourceTabId,
            url: download.url ? download.url.toString() : "",
            mimeType: download.mimeType || "",
            downloadDirectory: download.downloadDirectory || "",
            downloadFileName: download.downloadFileName || "",
            suggestedFileName: download.suggestedFileName || "",
            totalBytes: download.totalBytes || 0,
            isSavePageDownload: !!download.isSavePageDownload,
            incognito: !!incognito
        });

        download.receivedBytesChanged.connect(function() {
            emitDownloadUpdate(did, download, incognito);
        });
        download.totalBytesChanged.connect(function() {
            emitDownloadUpdate(did, download, incognito);
        });
        download.isPausedChanged.connect(function() {
            emitDownloadUpdate(did, download, incognito);
        });
        download.interruptReasonChanged.connect(function() {
            emitDownloadUpdate(did, download, incognito);
        });
        download.stateChanged.connect(function() {
            emitDownloadUpdate(did, download, incognito);
            if (download.state === WebEngineDownloadRequest.DownloadCompleted
                    || download.state === WebEngineDownloadRequest.DownloadCancelled
                    || download.state === WebEngineDownloadRequest.DownloadInterrupted) {
                delete pendingDownloads[did];
            }
        });
    }

    function handleDownloadAction(downloadId, action, directory, fileName) {
        var entry = pendingDownloads[downloadId];
        var dl = entry ? entry.req : null;
        if (!dl) {
            return;
        }
        if (action === "accept") {
            entry.accepted = true;
            dl.resume();
            if (dl.isFinished) {
                emitDownloadUpdate(downloadId, dl, entry.incognito);
                delete pendingDownloads[downloadId];
            }
        } else if (action === "pause") {
            dl.pause();
        } else if (action === "resume") {
            dl.resume();
        } else if (action === "cancel") {
            dl.cancel();
            delete pendingDownloads[downloadId];
        }
    }

    function cancelDownloadsForTab(tabId) {
        if (!tabId) {
            return;
        }
        for (var did in pendingDownloads) {
            var entry = pendingDownloads[did];
            if (entry && entry.tabId === tabId && entry.req) {
                if (!entry.req.isFinished) {
                    entry.req.cancel();
                }
                delete pendingDownloads[did];
            }
        }
    }

    function resetIncognitoSession() {
        if (SharedWebContext.sharedIncognitoContext) {
            BrowserUtils.deleteAllCookiesOfProfile(SharedWebContext.sharedIncognitoContext);
            SharedWebContext.sharedIncognitoContext.clearHttpCache();
        }
        if (typeof SharedWebContext.resetIncognitoContext === "function") {
            SharedWebContext.resetIncognitoContext();
        }
    }

    Connections {
        target: SharedWebContext.sharedContext
        function onDownloadRequested(download) {
            handleProfileDownload(download, false);
        }
    }

    Connections {
        target: SharedWebContext.sharedIncognitoContext
        function onDownloadRequested(download) {
            handleProfileDownload(download, true);
        }
    }
}

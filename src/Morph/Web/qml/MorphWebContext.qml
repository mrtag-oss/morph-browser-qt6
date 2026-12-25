/*
 * Copyright 2014-2015 Canonical Ltd.
 *
 * This file is part of webbrowser-app.
 *
 * webbrowser-app is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * webbrowser-app is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

import QtQuick
import QtWebEngine

WebEngineProfile {
    id: webContext

    property alias userAgent: webContext.httpUserAgent
    property alias dataPath: webContext.persistentStoragePath
    property alias maxCacheSizeHint: webContext.httpCacheMaximumSize
    property alias incognito: webContext.offTheRecord
    property int userAgentId: 0
    property string customUserAgent: ""
    readonly property string defaultUserAgent: __ua.defaultUA
    // remember certificate errors for each domain (for click on symbol in address bar)
    property var certificateErrorsMap: ({})

    offTheRecord: false
    persistentPermissionsPolicy: incognito ? WebEngineProfile.StoreInMemory : WebEngineProfile.StoreOnDisk

    dataPath: webEngineDataLocation

    cachePath: webEngineCacheLocation
    maxCacheSizeHint: cacheSizeHint

    userAgent: (customUserAgent !== "") ? customUserAgent : defaultUserAgent
    httpAcceptLanguage: Qt.locale().uiLanguages.join(",")

    onDefaultUserAgentChanged: {
        if (customUserAgent === "") {
            webContext.httpUserAgent = defaultUserAgent;
        }
    }
    onCustomUserAgentChanged: {
        webContext.httpUserAgent = (customUserAgent !== "") ? customUserAgent : defaultUserAgent;
    }

    persistentCookiesPolicy: WebEngineProfile.ForcePersistentCookies

    property QtObject __ua: UserAgent02 {
    }

    Component.onCompleted: {
        webContext.httpUserAgent = (customUserAgent !== "") ? customUserAgent : defaultUserAgent;

        var smartbannersScript = WebEngine.script();
        smartbannersScript.name = "morph://smartbanners/";
        smartbannersScript.sourceUrl = Qt.resolvedUrl("assets/smartbanners.js");
        smartbannersScript.runsOnSubframes = true;
        userScripts.insert(smartbannersScript);

        var scrollbarScript = WebEngine.script();
        scrollbarScript.name = "morph://scrollbar-theme/";
        scrollbarScript.injectionPoint = WebEngineScript.DocumentReady;
        scrollbarScript.worldId = WebEngineScript.MainWorld;
        scrollbarScript.sourceUrl = Qt.resolvedUrl("assets/scrollbar-theme.js");
        scrollbarScript.runsOnSubframes = true;
        userScripts.insert(scrollbarScript);

        var desktopModeScript = WebEngine.script();
        desktopModeScript.name = "morph://desktop-mode/";
        desktopModeScript.injectionPoint = WebEngineScript.DocumentCreation;
        desktopModeScript.worldId = WebEngineScript.MainWorld;
        desktopModeScript.sourceUrl = Qt.resolvedUrl("assets/desktop-mode.js");
        desktopModeScript.runsOnSubframes = true;
        userScripts.insert(desktopModeScript);

        var wordSelectionScript = WebEngine.script();
        wordSelectionScript.name = "morph://word-selection/";
        wordSelectionScript.injectionPoint = WebEngineScript.DocumentCreation;
        wordSelectionScript.worldId = WebEngineScript.MainWorld;
        wordSelectionScript.sourceUrl = Qt.resolvedUrl("assets/word-selection.js");
        wordSelectionScript.runsOnSubframes = true;
        userScripts.insert(wordSelectionScript);

        var selectOverrideScript = WebEngine.script();
        selectOverrideScript.name = "morph://select-overrides/";
        selectOverrideScript.injectionPoint = WebEngineScript.DocumentCreation;
        selectOverrideScript.worldId = WebEngineScript.MainWorld;
        selectOverrideScript.sourceUrl = Qt.resolvedUrl("assets/select_overrides.js");
        selectOverrideScript.runsOnSubframes = true;
        userScripts.insert(selectOverrideScript);
    }
}

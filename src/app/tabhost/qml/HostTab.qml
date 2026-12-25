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

Item {
    id: hostTab
    objectName: "hostTab_" + tabId

    property var tabId: 0
    property bool incognito: false
    property string initialUrl: ""
    property real initialZoomFactor: 1.0
    property var sessionStorageByOrigin: ({})
    property bool desktopMode: false
    property int targetWidth: 1280
    property int targetHeight: 720

    readonly property alias webview: hostWebView

    width: targetWidth > 0 ? targetWidth : (parent ? parent.width : 1280)
    height: targetHeight > 0 ? targetHeight : (parent ? parent.height : 720)

    Rectangle {
        anchors.fill: parent
        color: "white"
    }

    HostWebView {
        id: hostWebView
        anchors.fill: parent
        tabItem: hostTab
        incognito: hostTab.incognito
        url: hostTab.initialUrl
        zoomFactor: hostTab.initialZoomFactor > 0 ? hostTab.initialZoomFactor : 1.0
    }
}

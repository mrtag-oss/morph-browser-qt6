/*
 * Copyright 2015-2016 Canonical Ltd.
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

Item {
    visible: false

    property var webview
    property bool forceHide: false
    property bool forceShow: false
    property int defaultMode: internal.modeAuto
    onWebviewChanged: internal.updateVisibility()
    onForceHideChanged: internal.updateVisibility()
    onForceShowChanged: internal.updateVisibility()

    QtObject {
        id: internal

        readonly property int modeAuto: 0
        readonly property int modeShown: 1
        readonly property int modeHidden: 2

        function updateVisibility() {
            if (!webview || !webview.locationBarController) {
                return
            }

            webview.locationBarController.animated = false
            if (forceHide) {
                webview.locationBarController.mode = internal.modeHidden
            } else if (forceShow) {
                webview.locationBarController.mode = internal.modeShown
            } else if (!webview.isFullScreen) {
                webview.locationBarController.mode = defaultMode
                if (webview.locationBarController.mode === internal.modeAuto) {
                    webview.locationBarController.show(false)
                }
            }
            webview.locationBarController.animated = true
        }
    }

    Connections {
        target: webview

        function onIsFullScreenChanged() {
            if (webview.isFullScreen) {
                webview.locationBarController.mode = internal.modeHidden
            } else if (!forceHide) {
                if (forceShow) {
                    webview.locationBarController.mode = internal.modeShown
                } else {
                    webview.locationBarController.mode = defaultMode
                    if (webview.locationBarController.mode === internal.modeAuto) {
                        webview.locationBarController.show(true)
                    }
                }
            }
        }

        function onLoadingChanged(loadingInfo) {
            // When loading, force ModeShown until the load is committed or stopped,
            // to work around https://launchpad.net/bugs/1453908.
            if (forceHide || forceShow) return
            if (loadingInfo.status === WebEngineView.LoadStartedStatus) {
                if (!webview.isFullScreen && (webview.locationBarController.mode === internal.modeAuto)) {
                    webview.locationBarController.show(true)
                }
                webview.locationBarController.mode = internal.modeShown
            } else if ((loadingInfo.status === WebEngineView.LoadSucceededStatus) ||
                       (loadingInfo.status === WebEngineView.LoadFailedStatus)) {
                webview.locationBarController.mode = defaultMode
            }
        }
    }
}

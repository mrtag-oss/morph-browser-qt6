/*
 * Copyright 2014-2016 Canonical Ltd.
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

Window {
    id: window

    color: "#FF111111"

    property bool developerExtrasEnabled: false
    property bool forceFullscreen: false
    property var currentWebview: null
    property bool hasTouchScreen: false

    minimumWidth: units.gu(40)
    minimumHeight: units.gu(20)

    width: units.gu(100)
    height: units.gu(75)

    QtObject {
        id: internal
        property int currentWindowState: Window.Windowed
        property int lastNonMinimizedVisibility: Window.Windowed
        property bool appFullScreen: false
        property bool webviewFullScreen: false
        property int normalWidth: window.width
        property int normalHeight: window.height
    }

    readonly property int preferredNormalWidth: internal.normalWidth
    readonly property int preferredNormalHeight: internal.normalHeight

    onVisibilityChanged: {
        if (window.visibility === Window.Windowed || window.visibility === Window.Maximized) {
            internal.currentWindowState = window.visibility
            if (!deferredVisibilityTimer.running) {
                internal.lastNonMinimizedVisibility = window.visibility
                internal.appFullScreen = false
                internal.webviewFullScreen = false
            }
            if (window.visibility === Window.Windowed && window.width > 0 && window.height > 0) {
                internal.normalWidth = window.width
                internal.normalHeight = window.height
            }
        } else if (window.visibility === Window.FullScreen) {
            internal.lastNonMinimizedVisibility = Window.FullScreen
        }
    }

    onWidthChanged: {
        if (window.visibility === Window.Windowed && window.width > 0) {
            internal.normalWidth = window.width
        }
    }

    onHeightChanged: {
        if (window.visibility === Window.Windowed && window.height > 0) {
            internal.normalHeight = window.height
        }
    }

    ScreenSaver {
        id: screenSaver
        screenSaverEnabled: ! ( window.active && window.currentWebview && (window.currentWebview.isFullScreen || window.currentWebview.recentlyAudible) )
    }

    Connections {
        target: window.currentWebview
        function onIsFullScreenChanged() {
            if (!window.currentWebview) {
                return
            }
            if (window.currentWebview.isFullScreen) {
                internal.webviewFullScreen = true
                window.setFullscreen(true)
            } else if (internal.webviewFullScreen) {
                internal.webviewFullScreen = false
                if (!internal.appFullScreen) {
                    window.setFullscreen(false)
                }
            }
        }
    }

    function setApplicationFullscreen(fullscreen) {
        internal.appFullScreen = !!fullscreen
        setFullscreen(fullscreen)
    }

    function setFullscreen(fullscreen) {
        if (!window.forceFullscreen) {
            if (fullscreen) {
                if (window.visibility !== Window.FullScreen) {
                    if (window.visibility === Window.Maximized || window.visibility === Window.Windowed) {
                        internal.currentWindowState = window.visibility
                    }
                    window.visibility = Window.FullScreen
                }
            } else {
                deferredVisibilityTimer.stop()
                internal.appFullScreen = false
                internal.webviewFullScreen = false
                if (window.visibility === Window.FullScreen) {
                    window.visibility = (internal.currentWindowState === Window.Maximized)
                        ? Window.Maximized
                        : Window.Windowed
                }
            }
        }
    }

    function presentPreservingState() {
        if (!window.visible || window.visibility === Window.Hidden) {
            if (internal.lastNonMinimizedVisibility === Window.FullScreen) {
                window.showFullScreen()
            } else if (internal.lastNonMinimizedVisibility === Window.Maximized) {
                window.showMaximized()
            } else {
                window.show()
            }
        } else if (window.visibility === Window.Minimized) {
            if (internal.lastNonMinimizedVisibility === Window.FullScreen) {
                window.showFullScreen()
            } else if (internal.lastNonMinimizedVisibility === Window.Maximized) {
                window.showMaximized()
            } else {
                window.showNormal()
            }
        }
        window.raise()
        window.requestActivate()
    }

    Timer {
        id: deferredVisibilityTimer
        interval: 80
        repeat: false
        property int pendingVisibility: Window.AutomaticVisibility
        onTriggered: {
            var targetVis = pendingVisibility
            pendingVisibility = Window.AutomaticVisibility
            if (targetVis === Window.FullScreen) {
                internal.appFullScreen = true
                internal.lastNonMinimizedVisibility = Window.FullScreen
                window.showFullScreen()
            } else if (targetVis === Window.Maximized) {
                internal.currentWindowState = Window.Maximized
                internal.lastNonMinimizedVisibility = Window.Maximized
                window.showMaximized()
            }
            window.raise()
            window.requestActivate()
        }
    }

    function showWithVisibility(targetVisibility) {
        if (targetVisibility === Window.FullScreen || targetVisibility === Window.Maximized) {
            if (!window.visible || window.visibility === Window.Hidden) {
                // On Wayland/Mir (Lomiri), xdg_toplevel.set_fullscreen / set_maximized
                // sent before initial surface map can be ignored by the compositor.
                // Map the surface first, then apply the target visibility state.
                if (targetVisibility === Window.FullScreen) {
                    internal.appFullScreen = true
                    internal.lastNonMinimizedVisibility = Window.FullScreen
                } else {
                    internal.currentWindowState = Window.Maximized
                    internal.lastNonMinimizedVisibility = Window.Maximized
                }
                window.show()
                deferredVisibilityTimer.pendingVisibility = targetVisibility
                deferredVisibilityTimer.restart()
            } else if (targetVisibility === Window.FullScreen) {
                internal.appFullScreen = true
                internal.lastNonMinimizedVisibility = Window.FullScreen
                if (window.visibility !== Window.FullScreen) {
                    window.showFullScreen()
                }
            } else {
                internal.currentWindowState = Window.Maximized
                internal.lastNonMinimizedVisibility = Window.Maximized
                if (window.visibility !== Window.Maximized) {
                    window.showMaximized()
                }
            }
        } else {
            window.show()
        }
        window.raise()
        window.requestActivate()
    }
}

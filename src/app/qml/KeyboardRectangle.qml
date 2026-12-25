/*
 * Copyright 2013-2015 Canonical Ltd.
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

// This file was originally part of the telephony application.
// It is a workaround required to handle interaction with the OSK,
// until the shell/WM takes care of that on behalf of the applications.

import QtQuick
import QtQuick.Window
import Morph.Ui 1.0

Item {
    id: keyboardRect
    objectName: "keyboardRectangle"
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    opacity: 1

    property bool keyboardVisible: Qt.inputMethod.visible
    readonly property var hostWindow: Window.window
    // We need to get the values of keyboardRectangle without HIDPI applied.
    // To do this we take gridUnit and divide by DEFAULT_GRID_UNIT_PX (8).
    readonly property real _scale: Math.max(1, units.gridUnit / 8)
    readonly property real _rawKbHeight: keyboardVisible
            ? Math.max(0, Qt.inputMethod.keyboardRectangle.height / _scale) : 0
    readonly property real _rawKbY: keyboardVisible
            ? (Qt.inputMethod.keyboardRectangle.y / _scale) : 0
    property real targetHeight: {
        if (!keyboardVisible || _rawKbHeight <= 0) {
            return 0;
        }
        var h = _rawKbHeight;
        var win = hostWindow;
        if (win && win.height > 0) {
            // In Lomiri Desktop / Windowed mode, Stage.qml already shifts floating
            // (Window.Windowed) windows upward above the OSK, stopping at the top panel
            // (y = 0 in OSK/availableDesktopArea coordinates). Account for the window
            // decoration height (units.gu(3)) and reserve only the actual remaining bottom
            // overlap instead of crushing the window by the full screen-bottom OSK height.
            var stageBottom = _rawKbY + _rawKbHeight;
            if (win.visibility === Window.Windowed
                    && _rawKbY > 0
                    && stageBottom > (win.height + units.gu(4))) {
                var decoratedHeight = win.height + units.gu(3);
                h = Math.max(0, Math.min(_rawKbHeight, decoratedHeight - _rawKbY));
            }
            var minRemaining = units.gu(12);
            if (win.height > minRemaining) {
                h = Math.min(h, win.height - minRemaining);
            }
        }
        return Math.max(0, h);
    }

    height: targetHeight

    Behavior on height {
        MorphNumberAnimation {}
    }

    states: [
        State {
            name: "hidden"
            when: keyboardRect.height <= 0
        },
        State {
            name: "shown"
            when: keyboardRect.keyboardVisible && keyboardRect.height > 0 &&
                  keyboardRect.height == keyboardRect.targetHeight
        }
    ]

    function recursiveFindFocusedItem(parent) {
        if (parent.activeFocus) {
            return parent;
        }

        for (var i in parent.children) {
            var child = parent.children[i];
            if (child.activeFocus) {
                return child;
            }

            var item = recursiveFindFocusedItem(child);

            if (item != null) {
                return item;
            }
        }

        return null;
    }

    Connections {
        target: Qt.inputMethod

        function onVisibleChanged() {
            if (!Qt.inputMethod.visible) {
                var focusedItem = recursiveFindFocusedItem(keyboardRect.parent);
                if (focusedItem != null) {
                    if (focusedItem.contextMenuVisible === true
                            || focusedItem.objectName === "addressBarActions"
                            || focusedItem.objectName === "recentView"
                            || focusedItem.objectName === "contentsContainer") {
                        return;
                    }
                    focusedItem.focus = false;
                }
            }
        }
    }
}

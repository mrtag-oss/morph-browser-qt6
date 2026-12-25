/*
 * Copyright 2014-2015 Canonical Ltd.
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

AbstractButton {
    id: chromeBtn
    property real iconSize: width
    property alias iconName: icon.name
    property alias iconColor: icon.color
    property bool enableContextMenu: false
    property var contextMenu: null
    property bool pressedState: false

    defaultBackground: false

    signal showContextMenu

    onShowContextMenu: pressedState = true

    Connections {
        target: contextMenu
        function onVisibleChanged() { if (!target.visible) pressedState = false }
    }

    Rectangle {
        anchors.fill: parent
        radius: units.dp(4)
        color: (chromeBtn.pressed || chromeBtn.pressedState)
            ? theme.palette.selected.background
            : (chromeBtn.hovered
                ? (theme.dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.07))
                : "transparent")
        visible: chromeBtn.enabled && (chromeBtn.pressed || chromeBtn.pressedState || chromeBtn.hovered)
    }

    Icon {
        id: icon
        anchors.centerIn: parent
        width: parent.iconSize
        height: width
        asynchronous: true
    }

    opacity: enabled ? 1.0 : 0.3

    Behavior on width {
        MorphNumberAnimation {}
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        onClicked: if (enableContextMenu) showContextMenu()
    }

    onPressAndHold: if (enableContextMenu) showContextMenu()
}

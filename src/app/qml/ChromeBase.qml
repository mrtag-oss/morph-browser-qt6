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
import Morph.Ui 1.0

// use styled item otherwise Drawer button will steal focus from the AddressBar
StyledItem {
    id: chrome

    property bool bottomPosition: false
    property real bottomOffset: 0
    property bool suppressed: false
    property bool _skipYAnimation: false

    readonly property bool effectivelyShown: (state == "shown") && !suppressed

    onBottomPositionChanged: {
        _skipYAnimation = true
        Qt.callLater(function() {
            chrome._skipYAnimation = false
        })
    }

    // Animate only the chrome show/hide slide distance. bottomOffset (OSK height)
    // is applied directly to y so bottom chrome tracks KeyboardRectangle 1:1
    // without restarting SmoothedAnimation every frame.
    property real _hideSlide: effectivelyShown ? 0 : height
    Behavior on _hideSlide {
        enabled: !chrome._skipYAnimation
        SmoothedAnimation {
            duration: MorphAnimation.BriskDuration
        }
    }

    readonly property real shownY: bottomPosition
                                   ? (parent ? Math.max(0, parent.height - height - bottomOffset) : 0)
                                   : 0
    readonly property real hiddenY: bottomPosition
                                    ? (parent ? parent.height : 0)
                                    : -height

    readonly property real visibleHeight: bottomPosition
                                          ? (parent ? Math.max(0, parent.height - bottomOffset - y) : height)
                                          : Math.max(0, y + height)
    readonly property bool moving: (_hideSlide > 0.5) && (_hideSlide < (height - 0.5))

    objectName: "chromeBase"

    property alias backgroundColor: backgroundRect.color

    property bool loading: false
    property real loadProgress: 0.0

    states: [
        State {
            name: "shown"
        },
        State {
            name: "hidden"
        }
    ]

    state: "shown"

    y: bottomPosition
       ? (parent ? Math.min(parent.height, Math.max(0, parent.height - height - bottomOffset) + _hideSlide) : 0)
       : -_hideSlide

    Rectangle {
        id: backgroundRect

        anchors.fill: parent
        color: theme.palette.normal.background

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
            }
            y: chrome.bottomPosition ? 0 : (parent.height - height)
            height: units.dp(1)
            color: theme.palette.normal.base
        }
    }

    ThinProgressBar {
        id: progressBar

        visible: chrome.loading
        value: chrome.loadProgress

        anchors {
            left: parent.left
            right: parent.right
        }
        y: chrome.bottomPosition ? 0 : (parent.height - height)
        height: units.dp(2)
        objectName: "chromeProgressBar"

        z: 2
    }
}

/*
 * Copyright 2014 Canonical Ltd.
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
    id: scrollTracker

    property var webview
    property var header

    readonly property real scrollY: webview ? (typeof webview.scrollPosition !== 'undefined' ? webview.scrollPosition.y : (webview.contentY || 0)) : 0
    readonly property real pageHeight: webview ? (typeof webview.contentsSize !== 'undefined' ? webview.contentsSize.height : (webview.contentHeight || 0)) : 0
    readonly property real viewHeight: webview ? (typeof webview.viewportHeight !== 'undefined' ? webview.viewportHeight : (webview.height || 0)) : 0

    readonly property bool nearTop: webview ? scrollY < (internal.headerHeight / internal.contentRatio) : false
    readonly property bool nearBottom: webview ? (scrollY + internal.viewportHeight + internal.headerHeight / internal.contentRatio) > internal.contentHeight : false

    property bool active: true

    signal scrolledUp()
    signal scrolledDown()

    enabled: false
    visible: false

    QtObject {
        id: internal

        readonly property real headerHeight: scrollTracker.header ? scrollTracker.header.height : 0
        readonly property real headerVisibleHeight: scrollTracker.header ? scrollTracker.header.visibleHeight : 0

        readonly property real contentHeight: scrollTracker.webview ? scrollTracker.pageHeight + headerVisibleHeight : 0.0
        readonly property real viewportHeight: scrollTracker.webview ? scrollTracker.viewHeight + headerVisibleHeight : 0.0
        readonly property real maxContentY: scrollTracker.webview ? Math.max(0.0, scrollTracker.pageHeight - scrollTracker.viewHeight) : 0.0

        readonly property real contentRatio: (scrollTracker.webview && internal.contentHeight > 0) ? (internal.viewportHeight / internal.contentHeight) : 1.0

        readonly property real currentScrollFraction: (maxContentY == 0.0) ? 0.0 : (scrollTracker.scrollY / maxContentY)
        property real previousScrollFraction: 0.0

        function handleScrollChange() {
            var old = internal.previousScrollFraction
            internal.previousScrollFraction = internal.currentScrollFraction
            if (internal.currentScrollFraction < old) {
                scrollTracker.scrolledUp()
            } else if (internal.currentScrollFraction > old) {
                scrollTracker.scrolledDown()
            }
        }
    }

    Connections {
        target: scrollTracker.active ? scrollTracker.webview : null
        ignoreUnknownSignals: true
        function onScrollPositionChanged() {
            internal.handleScrollChange()
        }
        function onContentYChanged() {
            internal.handleScrollChange()
        }
    }
}


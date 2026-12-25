/*
 * Copyright 2020-2026 UBports Foundation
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
import QtQuick.Layouts
import Morph.Ui 1.0

PopupBase {
    id: selectOverlay
    objectName: "selectOverrideDialog"

    z: 21000
    autoClose: false
    grabDismissAreaEvents: true
    __foreground: card

    property string options: ""
    property Item anchorItem: null
    property real zoomFactor: 1.0
    property bool desktopStyle: true

    property int selectedIndex: -1
    property var selectItems: []
    property var anchorRect: ({ x: 0, y: 0, w: 0, h: 0 })
    property int highlightedRow: -1
    property bool __decided: false

    readonly property bool darkTheme: theme.dark
    readonly property color surfaceBg: theme.palette.normal.foreground
    readonly property color borderColor: darkTheme ? "#4A5058" : "#B8C0CA"
    readonly property color dividerColor: darkTheme ? "#353A40" : "#E3E7EC"
    readonly property color hoverBg: darkTheme ? "#3A444F" : "#E8F2FC"
    readonly property color selectedBg: darkTheme ? "#2B4D69" : "#D6EAF8"
    readonly property color accentColor: theme.palette.normal.focus
    readonly property color textPrimary: theme.palette.normal.backgroundText
    readonly property color textSecondary: theme.palette.normal.backgroundSecondaryText
    readonly property color textDisabled: theme.palette.disabled.backgroundText

    readonly property bool useAnchoredMenu: desktopStyle
        && anchorItem !== null
        && anchorRect
        && Number(anchorRect.w) > 0
        && Number(anchorRect.h) > 0

    __dimBackground: !useAnchoredMenu
    __dimBackgroundColor: Qt.rgba(0, 0, 0, 0.42)

    readonly property real rowHeight: useAnchoredMenu ? units.dp(32) : units.dp(44)
    readonly property real groupRowHeight: useAnchoredMenu ? units.dp(26) : units.dp(34)

    readonly property real totalContentHeight: {
        var h = 0;
        var arr = selectItems || [];
        for (var i = 0; i < arr.length; ++i) {
            h += (arr[i] && arr[i].kind === "group") ? groupRowHeight : rowHeight;
        }
        return Math.max(rowHeight, h);
    }

    signal accept(string text)
    signal reject()

    function restoreWebViewFocus() {
        var target = anchorItem;
        if (target && typeof target.forceActiveFocus === "function") {
            Qt.callLater(function() {
                if (target) {
                    target.forceActiveFocus();
                }
            });
        }
    }

    function commitAccept(optionIndex) {
        if (__decided) {
            return;
        }
        __decided = true;
        accept(String(optionIndex));
        PopupUtils.close(selectOverlay);
        restoreWebViewFocus();
    }

    function commitReject() {
        if (__decided) {
            return;
        }
        __decided = true;
        reject();
        PopupUtils.close(selectOverlay);
        restoreWebViewFocus();
    }

    function rowIndexForOptionIndex(optIdx) {
        var arr = selectItems || [];
        for (var i = 0; i < arr.length; ++i) {
            if (arr[i] && arr[i].kind === "option" && Number(arr[i].index) === Number(optIdx)) {
                return i;
            }
        }
        return -1;
    }

    function moveHighlight(step) {
        var arr = selectItems || [];
        if (arr.length === 0) {
            return;
        }
        var cur = highlightedRow;
        if (cur < 0 || cur >= arr.length) {
            cur = (step > 0) ? -1 : arr.length;
        }
        for (var tries = 0; tries < arr.length; ++tries) {
            cur += step;
            if (cur < 0) cur = arr.length - 1;
            if (cur >= arr.length) cur = 0;
            var item = arr[cur];
            if (item && item.kind === "option" && !item.disabled) {
                highlightedRow = cur;
                optionsListView.positionViewAtIndex(cur, ListView.Contain);
                return;
            }
        }
    }

    function jumpByPrefix(ch) {
        var needle = (ch || "").toLowerCase();
        if (!needle) {
            return;
        }
        var arr = selectItems || [];
        if (arr.length === 0) {
            return;
        }
        var start = (highlightedRow >= 0 && highlightedRow < arr.length) ? (highlightedRow + 1) : 0;
        for (var offset = 0; offset < arr.length; ++offset) {
            var idx = (start + offset) % arr.length;
            var it = arr[idx];
            if (it && it.kind === "option" && !it.disabled && it.label
                    && String(it.label).toLowerCase().indexOf(needle) === 0) {
                highlightedRow = idx;
                optionsListView.positionViewAtIndex(idx, ListView.Contain);
                return;
            }
        }
    }

    function parseOptionsJson(raw) {
        if (!raw || raw.length === 0) {
            return;
        }
        try {
            var props = JSON.parse(raw);
            selectedIndex = (props && props.selectedIndex !== undefined) ? Number(props.selectedIndex) : -1;
            if (props && props.rect && typeof props.rect === "object") {
                anchorRect = {
                    x: Number(props.rect.x || 0),
                    y: Number(props.rect.y || 0),
                    w: Number(props.rect.w || 0),
                    h: Number(props.rect.h || 0)
                };
            } else {
                anchorRect = { x: 0, y: 0, w: 0, h: 0 };
            }
            var parsedItems = [];
            if (props && Array.isArray(props.items)) {
                parsedItems = props.items;
            } else if (props && Array.isArray(props.options)) {
                // Backwards compatibility with legacy flat options array
                for (var i = 0; i < props.options.length; ++i) {
                    parsedItems.push({
                        kind: "option",
                        index: i,
                        label: String(props.options[i] || ""),
                        disabled: false,
                        indented: false
                    });
                }
            }
            selectItems = parsedItems;
            highlightedRow = rowIndexForOptionIndex(selectedIndex);
            Qt.callLater(function() {
                if (optionsListView && highlightedRow >= 0) {
                    optionsListView.positionViewAtIndex(highlightedRow, ListView.Center);
                }
            });
        } catch (e) {
            selectItems = [];
        }
    }

    onOptionsChanged: parseOptionsJson(options)

    Component.onCompleted: {
        if (options && options.length > 0) {
            parseOptionsJson(options);
        }
    }

    Component.onDestruction: {
        if (!__decided) {
            __decided = true;
            reject();
        }
    }

    // Clicking anywhere outside the popup card dismisses cleanly
    MouseArea {
        anchors.fill: parent
        z: 0
        acceptedButtons: Qt.AllButtons
        onPressed: selectOverlay.commitReject()
    }

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape) {
            commitReject();
            event.accepted = true;
        } else if (event.key === Qt.Key_Down) {
            moveHighlight(1);
            event.accepted = true;
        } else if (event.key === Qt.Key_Up) {
            moveHighlight(-1);
            event.accepted = true;
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            var arr = selectItems || [];
            if (highlightedRow >= 0 && highlightedRow < arr.length) {
                var item = arr[highlightedRow];
                if (item && item.kind === "option" && !item.disabled) {
                    commitAccept(item.index);
                }
            } else {
                commitReject();
            }
            event.accepted = true;
        } else if (event.text && event.text.length === 1 && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
            jumpByPrefix(event.text);
            event.accepted = true;
        }
    }

    // Geometry helper for desktop anchored dropdown vs mobile centered sheet
    Item {
        id: layoutCalc
        readonly property real parentW: selectOverlay.width > 0 ? selectOverlay.width : 800
        readonly property real parentH: selectOverlay.height > 0 ? selectOverlay.height : 600
        readonly property real zf: selectOverlay.zoomFactor > 0 ? selectOverlay.zoomFactor : 1.0
        readonly property point viewOrigin: (selectOverlay.anchorItem && selectOverlay.parent)
            ? selectOverlay.anchorItem.mapToItem(selectOverlay, 0, 0)
            : Qt.point(0, 0)
        readonly property real ancX: viewOrigin.x + (selectOverlay.anchorRect ? selectOverlay.anchorRect.x * zf : 0)
        readonly property real ancY: viewOrigin.y + (selectOverlay.anchorRect ? selectOverlay.anchorRect.y * zf : 0)
        readonly property real ancW: selectOverlay.anchorRect ? selectOverlay.anchorRect.w * zf : 0
        readonly property real ancH: selectOverlay.anchorRect ? selectOverlay.anchorRect.h * zf : 0

        readonly property real cardPadding: units.dp(4)
        readonly property real desktopMaxH: Math.min(units.dp(360), Math.max(units.dp(140), parentH - units.dp(24)))
        readonly property real spaceBelow: Math.max(0, parentH - (ancY + ancH + units.dp(2)) - units.dp(8))
        readonly property real spaceAbove: Math.max(0, ancY - units.dp(2) - units.dp(8))
        readonly property real desiredH: selectOverlay.totalContentHeight + cardPadding * 2
        readonly property bool openAbove: selectOverlay.useAnchoredMenu
            && (spaceBelow < Math.min(desiredH, units.dp(160)))
            && (spaceAbove > spaceBelow)

        readonly property real cardWidth: selectOverlay.useAnchoredMenu
            ? Math.min(Math.max(ancW, units.dp(180)), Math.min(units.dp(420), parentW - units.dp(16)))
            : Math.min(parentW - units.dp(32), units.dp(360))

        readonly property real cardHeight: {
            if (selectOverlay.useAnchoredMenu) {
                var avail = openAbove ? spaceAbove : spaceBelow;
                return Math.max(selectOverlay.rowHeight + cardPadding * 2, Math.min(desiredH, Math.min(desktopMaxH, Math.max(units.dp(96), avail))));
            }
            return Math.min(desiredH + units.dp(8), Math.max(units.dp(140), parentH - units.dp(48)));
        }

        readonly property real cardX: selectOverlay.useAnchoredMenu
            ? Math.max(units.dp(8), Math.min(parentW - cardWidth - units.dp(8), ancX))
            : Math.round((parentW - cardWidth) / 2)

        readonly property real cardY: {
            if (!selectOverlay.useAnchoredMenu) {
                return Math.round((parentH - cardHeight) / 2);
            }
            if (openAbove) {
                return Math.max(units.dp(8), ancY - cardHeight - units.dp(2));
            }
            return Math.min(parentH - cardHeight - units.dp(8), Math.max(units.dp(8), ancY + ancH + units.dp(2)));
        }
    }

    // Soft elevation drop shadow
    Rectangle {
        x: card.x + units.dp(1)
        y: card.y + units.dp(3)
        width: card.width
        height: card.height
        radius: card.radius
        z: 1
        color: selectOverlay.darkTheme ? Qt.rgba(0, 0, 0, 0.50) : Qt.rgba(0, 0, 0, 0.18)
    }

    // Dropdown / Sheet Card
    Rectangle {
        id: card
        objectName: "selectOverrideDialog.card"
        x: layoutCalc.cardX
        y: layoutCalc.cardY
        width: layoutCalc.cardWidth
        height: layoutCalc.cardHeight
        z: 2
        radius: selectOverlay.useAnchoredMenu ? units.dp(6) : units.dp(8)
        color: selectOverlay.surfaceBg
        border.width: 1
        border.color: selectOverlay.borderColor
        clip: true

        // Absorb presses inside card so backdrop MouseArea does not dismiss
        MouseArea {
            anchors.fill: parent
            z: -1
        }

        ListView {
            id: optionsListView
            objectName: "selectOverrideDialog.listView"
            anchors.fill: parent
            anchors.margins: layoutCalc.cardPadding
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: selectOverlay.selectItems

            delegate: Rectangle {
                id: optionRow
                objectName: (modelData && modelData.kind === "option")
                    ? ("selectOverrideDialog.option_" + modelData.index)
                    : ("selectOverrideDialog.group_" + index)
                readonly property bool isGroup: !!(modelData && modelData.kind === "group")
                readonly property bool isDisabled: !!(modelData && modelData.disabled)
                readonly property bool isSelected: !isGroup && modelData && (Number(modelData.index) === selectOverlay.selectedIndex)
                readonly property bool isHighlighted: !isGroup && (index === selectOverlay.highlightedRow)

                width: optionsListView.width
                height: isGroup ? selectOverlay.groupRowHeight : selectOverlay.rowHeight
                radius: selectOverlay.useAnchoredMenu ? units.dp(4) : 0
                color: {
                    if (isGroup || isDisabled) return "transparent";
                    if (rowMa.pressed) return selectOverlay.selectedBg;
                    if (isHighlighted || rowMa.containsMouse) return isSelected ? selectOverlay.selectedBg : selectOverlay.hoverBg;
                    if (isSelected) return selectOverlay.selectedBg;
                    return "transparent";
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: units.dp(isGroup ? 10 : ((modelData && modelData.indented) ? 20 : 12))
                    anchors.rightMargin: units.dp(10)
                    spacing: units.dp(8)

                    Label {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignVCenter
                        text: (modelData && modelData.label) ? String(modelData.label) : ""
                        textSize: isGroup ? Label.XSmall : (selectOverlay.useAnchoredMenu ? Label.Small : Label.Medium)
                        font.bold: isGroup || isSelected
                        elide: Text.ElideRight
                        color: {
                            if (isGroup) return selectOverlay.textSecondary;
                            if (isDisabled) return selectOverlay.textDisabled;
                            return selectOverlay.textPrimary;
                        }
                    }

                    Icon {
                        visible: optionRow.isSelected
                        Layout.preferredWidth: units.dp(14)
                        Layout.preferredHeight: units.dp(14)
                        Layout.alignment: Qt.AlignVCenter
                        name: "tick"
                        color: selectOverlay.accentColor
                    }
                }

                // Hairline divider in mobile dialog style
                Rectangle {
                    visible: !selectOverlay.useAnchoredMenu && index < (optionsListView.count - 1)
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: selectOverlay.dividerColor
                }

                MouseArea {
                    id: rowMa
                    anchors.fill: parent
                    enabled: !optionRow.isGroup && !optionRow.isDisabled
                    hoverEnabled: selectOverlay.useAnchoredMenu
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onEntered: {
                        if (enabled) {
                            selectOverlay.highlightedRow = index;
                        }
                    }
                    onClicked: {
                        if (enabled && modelData) {
                            selectOverlay.commitAccept(modelData.index);
                        }
                    }
                }
            }
        }
    }
}

/*
 * Copyright 2015 Canonical Ltd.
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
import Morph.Ui 1.0

Popover {
    id: popover
    objectName: "text_input_contextmenu"
    property Item target
    property bool canCopy: target && target.selectedText !== "" && !popover.password
    property bool password: target && target.hasOwnProperty('echoMode') && target.echoMode == TextInput.Password
    property list<Action> actions: [
        Action {
            objectName: "selectAllAction"
            text: i18n.tr("Select all")
            iconName: "edit-select-all"
            enabled: target && target.text !== "" && target.selectedText !== target.text
            visible: target && (target.selectedText === "" || target.selectedText !== target.text || popover.password)
            onTriggered: target.selectAll()
        },
        Action {
            objectName: "cutAction"
            text: i18n.tr("Cut")
            iconName: "edit-cut"
            enabled: target && !target.readOnly
            visible: popover.canCopy
            onTriggered: {
                PopupUtils.close(popover);
                target.cut();
            }
        },
        Action {
            objectName: "copyAction"
            text: i18n.tr("Copy")
            iconName: "edit-copy"
            visible: popover.canCopy
            onTriggered: {
                PopupUtils.close(popover);
                target.copy();
            }
        },
        Action {
            objectName: "pasteAction"
            text: i18n.tr("Paste")
            iconName: "edit-paste"
            enabled: target && target.canPaste
            onTriggered: {
                PopupUtils.close(popover);
                target.paste();
            }
        }
    ]

    function show() {
        visible = true;
        __foreground.show();
        // No input focus on the context menu!
    }

    // removes hide animation
    function hide() {
        popover.visible = false;
    }

    autoClose: false
    contentHeight: row.height + padding * 2
    contentWidth: row.width + padding * 2
    property int padding: units.gu(1)
    Row {
        id: row
        height: units.gu(6)
        x: popover.padding
        y: popover.padding

        Repeater {
            model: actions.length
            AbstractButton {
                id: button
                objectName: action && action.objectName ? (action.objectName + "_button") : ""
                width: visible ? (Math.max(units.gu(5), implicitWidth) + units.gu(2)) : 0
                height: units.gu(6)
                action: actions[modelData]
                styleName: "ToolbarButtonStyle"
                activeFocusOnPress: false
            }
        }
    }
}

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

Dialog {
    id: dialog

    property string securityOrigin
    property bool showRememberDecisionCheckBox
    property bool __decisionMade: false
    property bool __shown: false

    title: i18n.tr("Permission Request")
    text: securityOrigin + "<br>" + i18n.tr("This page wants to know your device’s location.")
    
    signal allow()
    signal allowPermanently()
    signal reject()
    signal rejectPermanently()
    
    onAllow: { __decisionMade = true; PopupUtils.close(dialog); }
    onAllowPermanently: { __decisionMade = true; PopupUtils.close(dialog); }
    onReject: { __decisionMade = true; PopupUtils.close(dialog); }
    onRejectPermanently: { __decisionMade = true; PopupUtils.close(dialog); }
    onVisibleChanged: {
        if (visible) {
            __shown = true;
        } else if (__shown && !__decisionMade) {
            reject();
        }
    }
    Component.onDestruction: {
        if (!__decisionMade) {
            __decisionMade = true;
            reject();
        }
    }

    ListItemLayout {
        visible: showRememberDecisionCheckBox
        title.text: i18n.tr("Remember decision")
        CheckBox {
            id: rememberDecisionCheckBox
         }
    }
    Button {
        objectName: "allow"
        text: i18n.tr("Allow")
        color: theme.palette.normal.positive
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: rememberDecisionCheckBox.checked ? allowPermanently() : allow()
        onClicked: rememberDecisionCheckBox.checked ? allowPermanently() : allow()
    }
    Button {
        objectName: "deny"
        text: i18n.tr("Deny")
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: rememberDecisionCheckBox.checked ? rejectPermanently() : reject()
        onClicked: rememberDecisionCheckBox.checked ? rejectPermanently() : reject()
    }
}

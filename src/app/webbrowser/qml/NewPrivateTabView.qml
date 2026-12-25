/*
 * Copyright 2015 Canonical Ltd.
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

Item {
    id: newPrivateTabView
    objectName: "newPrivateTabView"

    Rectangle {
        anchors.fill: parent
        color: theme.palette.normal.background
    }

    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - units.gu(6), units.gu(42))
        spacing: units.gu(2)

        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            width: units.gu(8)
            height: width
            name: "private-browsing"
            color: theme.palette.normal.backgroundSecondaryText
        }

        Label {
            id: titleLabel
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: i18n.tr("This is a private tab")
            color: theme.palette.normal.backgroundText
            textSize: Label.Large
            font.weight: Font.DemiBold
        }

        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: i18n.tr("Pages that you view in this tab won't appear in your browser history.\nBookmarks you create will be preserved, however.")
            color: theme.palette.normal.backgroundSecondaryText
            textSize: Label.Small
        }
    }
}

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
import webbrowsercommon.private 0.1

Item {
    id: deviceSelector
    property bool isAudio
    readonly property int devicesCount: internal.devices.length
    property string defaultDevice
    signal deviceSelected(string id)

    implicitHeight: selector.height + units.gu(1)

    function refresh() {
        internal.loadDevices();
    }

    OptionSelector {
        id: selector

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: units.gu(1)
        containerHeight: itemHeight * model.length
        enabled: deviceSelector.enabled

        model: internal.devices
        delegate: OptionSelectorDelegate {
            text: modelData.displayName || i18n.tr("Default")
        }
        onDelegateClicked: {
            if (index >= 0 && index < model.length) {
                deviceSelected(model[index].id);
            }
        }
    }

    QtObject {
        id: internal

        property var devices: []

        function loadDevices() {
            devices = deviceSelector.isAudio
                    ? BrowserUtils.availableAudioCaptureDevices()
                    : BrowserUtils.availableVideoCaptureDevices();
            updateDefaultDevice();
        }

        function updateDefaultDevice() {
            var targetId = deviceSelector.defaultDevice;
            if (!targetId && deviceSelector.isAudio) {
                targetId = BrowserUtils.defaultAudioCaptureDevice();
            }
            for (var i = 0; i < devices.length; i++) {
                if (targetId === devices[i].id) {
                    selector.selectedIndex = i;
                    return;
                }
            }
            if (devices.length > 0 && selector.selectedIndex < 0) {
                selector.selectedIndex = 0;
            }
        }
    }

    onDefaultDeviceChanged: internal.updateDefaultDevice()
    onIsAudioChanged: internal.loadDevices()
    Component.onCompleted: internal.loadDevices()
}

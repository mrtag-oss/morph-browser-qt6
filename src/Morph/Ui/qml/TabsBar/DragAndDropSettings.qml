import QtQuick

QtObject {
    property bool enabled: false
    property var expectedAction: Qt.IgnoreAction | Qt.CopyAction | Qt.MoveAction
    property int maxYDiff: parent ? parent.height / 16 : 2
    property string mimeType: "x-tabsbar/tab"
    property real previewBorderWidth: units.gu(1)
    property var previewSize: Qt.size(units.gu(35), units.gu(22.5))
    property real previewTopCrop: 0
    property var previewUrlFromIndex: function(index) {
        return "";
    }
    property var thisWindow: null
    property int currentPid: 0
    property string windowInstanceId: ""
    property var payloadForIndex: null
    property var execDragHandler: null
    property var detachTabHandler: null
    property var extractPayloadFromDrop: null
    property var handleExternalDrop: null
}

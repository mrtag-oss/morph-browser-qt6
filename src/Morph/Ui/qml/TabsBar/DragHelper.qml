import QtQuick

QtObject {
    id: dragHelper

    property bool active: false
    property bool dragging: false
    property var expectedAction: Qt.IgnoreAction | Qt.CopyAction | Qt.MoveAction
    property string mimeType: ""
    property real previewBorderWidth: 0
    property var previewSize: Qt.size(240, 160)
    property real previewTopCrop: 0
    property string previewUrl: ""
    property var source: null

    function execDrag(data) {
        return Qt.IgnoreAction;
    }
}

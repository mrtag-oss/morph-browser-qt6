import QtQuick

FocusScope {
    id: popupBase

    property Item caller: null
    property bool autoClose: true
    property bool grabDismissAreaEvents: true
    property Item __foreground: null
    property bool __dimBackground: false
    property color __dimBackgroundColor: Qt.rgba(0, 0, 0, 0.35)
    property bool __closeOnDismissAreaPress: false

    anchors.fill: parent ? parent : undefined
    visible: false
    z: 20000

    function show() {
        visible = true;
        forceActiveFocus();
    }

    function hide() {
        visible = false;
    }

    function open() { show(); }
    function close() { hide(); }

    Rectangle {
        anchors.fill: parent
        z: -1
        color: popupBase.__dimBackground ? popupBase.__dimBackgroundColor : "transparent"

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onPressed: function(mouse) {
                if (popupBase.__closeOnDismissAreaPress || popupBase.autoClose) {
                    PopupUtils.close(popupBase);
                }
                mouse.accepted = popupBase.grabDismissAreaEvents;
            }
        }
    }
}

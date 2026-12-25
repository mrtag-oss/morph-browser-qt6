import QtQuick
import QtQuick.Controls as QQC2

FocusScope {
    id: dlgRoot

    property string title: ""
    property string text: ""
    property Item caller: null
    property bool modal: true
    property bool grabDismissAreaEvents: true
    property bool autoClose: false
    property bool __closeOnDismissAreaPress: false
    property real contentWidth: 380

    default property alias contents: bodyCol.data
    readonly property alias __foreground: card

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

    // Modal backdrop
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.42)
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onPressed: {
                if (dlgRoot.__closeOnDismissAreaPress || dlgRoot.autoClose) {
                    PopupUtils.close(dlgRoot);
                }
            }
        }
    }

    // Qt 6 Fusion Dialog Card
    Rectangle {
        id: card
        width: Math.min(Math.max(300, dlgRoot.contentWidth), Math.max(280, (dlgRoot.parent ? dlgRoot.parent.width : 600) - 32))
        height: Math.min(cardCol.implicitHeight + 32, Math.max(200, (dlgRoot.parent ? dlgRoot.parent.height : 500) - 32))
        anchors.centerIn: parent
        radius: 5
        color: theme.palette.normal.background
        border.width: 1
        border.color: theme.dark ? "#585858" : "#A8A8A8"

        Flickable {
            anchors.fill: parent
            anchors.margins: 16
            contentWidth: width
            contentHeight: cardCol.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: cardCol
                width: parent.width
                spacing: 10

                Label {
                    visible: dlgRoot.title.length > 0
                    width: parent.width
                    text: dlgRoot.title
                    textSize: Label.Large
                    font.weight: Font.DemiBold
                    wrapMode: Text.WordWrap
                    color: theme.palette.normal.backgroundText
                }

                Label {
                    visible: dlgRoot.text.length > 0
                    width: parent.width
                    text: dlgRoot.text
                    textSize: Label.Small
                    wrapMode: Text.WordWrap
                    color: theme.palette.normal.backgroundSecondaryText
                }

                Column {
                    id: bodyCol
                    width: parent.width
                    spacing: 8
                }
            }
        }
    }
}

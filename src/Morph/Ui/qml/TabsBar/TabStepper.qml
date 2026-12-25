import QtQuick
import Morph.Ui 1.0

AbstractButton {
    id: stepper

    property color backgroundColor
    property color foregroundColor
    property color contourColor
    property color highlightColor
    property int counter
    property int layoutDirection: Qt.LeftToRight
    property bool active

    enabled: counter > 0
    opacity: active ? 1.0 : 0.0
    width: active ? row.width + 16 : 0
    Behavior on opacity { MorphNumberAnimation { duration: 120 } }
    Behavior on width { MorphNumberAnimation { duration: 120 } }
    activeFocusOnPress: false

    Timer {
        interval: 100
        running: stepper.pressed
        repeat: true
        onTriggered: stepper.clicked()
    }

    Rectangle {
        anchors.fill: parent
        color: stepper.pressed ? stepper.highlightColor : "transparent"
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 4
        LayoutMirroring.enabled: stepper.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: stepper.layoutDirection === Qt.RightToLeft ? "next" : "back"
            color: enabled ? stepper.foregroundColor : stepper.contourColor
            width: 12
            height: 12
        }

        Label {
            anchors.verticalCenter: parent.verticalCenter
            textSize: Label.XSmall
            text: stepper.counter
            color: enabled ? stepper.foregroundColor : stepper.contourColor
        }
    }
}

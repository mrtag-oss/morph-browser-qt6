import QtQuick

Item {
    id: invRoot
    property bool sensingArea: true
    property var acceptedButtons: Qt.AllButtons

    signal pressed(var mouse)
    signal clicked(var mouse)

    // Overlay MouseArea attached to root item so clicks outside invRoot dismiss drawers/popups
    Item {
        id: overlayCatcher
        parent: invRoot.enabled ? QuickUtils.rootItem(invRoot) : invRoot
        anchors.fill: parent
        visible: invRoot.enabled && invRoot.visible
        z: 500

        MouseArea {
            anchors.fill: parent
            acceptedButtons: invRoot.acceptedButtons
            propagateComposedEvents: true
            onPressed: function(mouse) {
                var local = invRoot.mapFromItem(overlayCatcher, mouse.x, mouse.y);
                var inside = (local.x >= 0 && local.y >= 0 && local.x <= invRoot.width && local.y <= invRoot.height);
                if (inside) {
                    mouse.accepted = false;
                } else {
                    invRoot.pressed(mouse);
                    mouse.accepted = false;
                }
            }
            onClicked: function(mouse) {
                var local = invRoot.mapFromItem(overlayCatcher, mouse.x, mouse.y);
                var inside = (local.x >= 0 && local.y >= 0 && local.x <= invRoot.width && local.y <= invRoot.height);
                if (!inside) {
                    invRoot.clicked(mouse);
                }
                mouse.accepted = false;
            }
        }
    }
}

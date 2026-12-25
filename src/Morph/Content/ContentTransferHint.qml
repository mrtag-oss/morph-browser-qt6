import QtQuick
import Morph.Ui 1.0
import Morph.Content 1.0

Item {
    id: root

    property var activeTransfer: null

    opacity: internal.isTransferRunning ? 1.0 : 0.0

    Component {
        id: dialogComponent
        Dialog {
            id: dialogue
            title: i18n.tr("Transfer in progress")

            ActivityIndicator {
                id: indicator
                running: internal.isTransferRunning
            }

            Button {
                id: cancelTransfer
                text: i18n.tr("Cancel")
                onClicked: {
                    if (root.activeTransfer) {
                        root.activeTransfer.state = ContentTransfer.Aborted
                    }
                }
            }
        }
    }

    QtObject {
        id: internal
        // Skip blocking overlay for in-process native file dialog (__filepicker__),
        // which already opens modally on Wayland.
        readonly property bool isExternalTransfer: root.activeTransfer
            && root.activeTransfer.source !== "__filepicker__"
        readonly property bool isTransferRunning: isExternalTransfer
            && (root.activeTransfer.state === ContentTransfer.InProgress
                || root.activeTransfer.state === ContentTransfer.Initiated)
        property var dialogue: null

        onIsTransferRunningChanged: {
            if (isTransferRunning) {
                dialogue = PopupUtils.open(dialogComponent, root)
            } else if (dialogue) {
                PopupUtils.close(dialogue)
                dialogue = null
            }
        }
    }
}

import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls as QQC2

T.TextArea {
    id: ta
    property bool autoSize: false
    property int maxLineCount: 0

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            Math.max(contentWidth, placeholderLabel.implicitWidth) + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             Math.max(contentHeight, placeholderLabel.implicitHeight) + topPadding + bottomPadding)
    padding: 6
    leftPadding: 10
    selectByMouse: true
    wrapMode: TextEdit.Wrap
    color: theme.palette.normal.fieldText
    selectionColor: theme.palette.normal.focus
    selectedTextColor: "#FFFFFF"
    placeholderTextColor: theme.palette.normal.backgroundTertiaryText
    Accessible.ignored: !visible

    // Custom right-click menu without window-level Action shortcuts
    QQC2.ContextMenu.menu: QQC2.Menu {
        popupType: Qt.platform.pluginName !== "wayland" ? QQC2.Popup.Window : QQC2.Popup.Item

        QQC2.MenuItem {
            text: i18n.tr("Undo")
            enabled: !ta.readOnly && ta.canUndo
            onTriggered: ta.undo()
        }
        QQC2.MenuItem {
            text: i18n.tr("Redo")
            enabled: !ta.readOnly && ta.canRedo
            onTriggered: ta.redo()
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: i18n.tr("Cut")
            enabled: !ta.readOnly && ta.selectedText.length > 0
            onTriggered: ta.cut()
        }
        QQC2.MenuItem {
            text: i18n.tr("Copy")
            enabled: ta.selectedText.length > 0
            onTriggered: ta.copy()
        }
        QQC2.MenuItem {
            text: i18n.tr("Paste")
            enabled: !ta.readOnly && ta.canPaste
            onTriggered: ta.paste()
        }
        QQC2.MenuItem {
            text: i18n.tr("Delete")
            enabled: !ta.readOnly && ta.selectedText.length > 0
            onTriggered: ta.remove(ta.selectionStart, ta.selectionEnd)
        }
        QQC2.MenuSeparator {}
        QQC2.MenuItem {
            text: i18n.tr("Select All")
            enabled: ta.length > 0 && ta.selectedText.length < ta.length
            onTriggered: ta.selectAll()
        }
    }

    Text {
        id: placeholderLabel
        x: ta.leftPadding
        y: ta.topPadding
        width: Math.max(0, ta.width - ta.leftPadding - ta.rightPadding)
        height: Math.max(0, ta.height - ta.topPadding - ta.bottomPadding)
        text: ta.placeholderText
        font: ta.font
        color: ta.placeholderTextColor
        verticalAlignment: ta.verticalAlignment
        wrapMode: ta.wrapMode
        elide: Text.ElideRight
        visible: !ta.length && !ta.preeditText && (!ta.activeFocus || ta.horizontalAlignment !== Qt.AlignHCenter)
    }

    background: Rectangle {
        radius: 3
        color: theme.palette.normal.field
        border.width: ta.activeFocus ? 2 : 1
        border.color: ta.activeFocus ? theme.palette.normal.focus : (theme.dark ? "#525252" : "#B8B8B8")
    }
}

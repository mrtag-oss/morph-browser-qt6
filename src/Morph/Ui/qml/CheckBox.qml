import QtQuick
import QtQuick.Controls as QQC2

QQC2.CheckBox {
    id: cb
    Accessible.ignored: !visible
    signal triggered()
    onToggled: triggered()
}

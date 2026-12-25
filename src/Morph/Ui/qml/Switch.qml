import QtQuick
import QtQuick.Controls as QQC2

QQC2.Switch {
    id: sw
    Accessible.ignored: !visible
    signal triggered()
    onToggled: triggered()
}

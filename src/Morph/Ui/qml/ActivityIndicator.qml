import QtQuick
import QtQuick.Controls as QQC2

QQC2.BusyIndicator {
    id: busy
    implicitWidth: 28
    implicitHeight: 28
    Accessible.ignored: !visible
}

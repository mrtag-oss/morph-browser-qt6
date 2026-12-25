import QtQuick
import QtQuick.Controls as QQC2

QQC2.ProgressBar {
    id: pb
    property real minimumValue: 0.0
    property real maximumValue: 1.0
    from: minimumValue
    to: maximumValue
    Accessible.ignored: !visible
}

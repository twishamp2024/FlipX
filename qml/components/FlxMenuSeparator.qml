import QtQuick
import QtQuick.Controls.Basic

MenuSeparator {
    id: sep
    height: visible ? implicitHeight : 0
    topPadding: 4
    bottomPadding: 4
    leftPadding: 8
    rightPadding: 8
    contentItem: Rectangle {
        implicitHeight: 1
        implicitWidth: 160
        color: Theme.border
    }
}

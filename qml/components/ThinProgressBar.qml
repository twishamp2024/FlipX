import QtQuick

// 3 px rounded progress bar (book reading progress, import progress).
Item {
    id: bar

    property real progress: 0
    property color trackColor: Theme.alpha(Theme.textMuted, 0.2)
    property color fillColor: Theme.accent
    property bool indeterminate: false

    implicitHeight: 3
    implicitWidth: 100
    clip: true

    Accessible.role: Accessible.ProgressBar
    Accessible.name: indeterminate ? qsTr("In progress") : UiState.percentText(progress)

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: bar.trackColor
    }
    Rectangle {
        visible: !bar.indeterminate
        width: Math.max(bar.progress > 0 ? height : 0, parent.width * Math.max(0, Math.min(1, bar.progress)))
        height: parent.height
        radius: height / 2
        color: bar.fillColor
        Behavior on width { NumberAnimation { duration: Theme.durationNormal } }
    }
    Rectangle {
        id: runner
        visible: bar.indeterminate
        width: parent.width * 0.3
        height: parent.height
        radius: height / 2
        color: bar.fillColor
        NumberAnimation on x {
            running: bar.indeterminate && bar.visible
            from: -runner.width
            to: bar.width
            duration: 1100
            loops: Animation.Infinite
            easing.type: Easing.InOutQuad
        }
    }
}

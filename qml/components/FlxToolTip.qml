import QtQuick
import QtQuick.Controls.Basic

// Styled tooltip: small dark-ink pill with a soft fade.
ToolTip {
    id: tip

    delay: 550
    timeout: 6000
    padding: 0
    topPadding: 5
    bottomPadding: 5
    leftPadding: 9
    rightPadding: 9
    font.family: Theme.uiFamily
    font.pixelSize: Theme.fontS

    contentItem: Text {
        text: tip.text
        font: tip.font
        color: Theme.dark ? "#1F1B16" : "#F6F1E7"
        wrapMode: Text.Wrap
    }

    background: Rectangle {
        radius: Theme.radiusS
        color: Theme.dark ? "#EDE6D9" : "#2A241D"
        opacity: 0.96
    }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durationFast }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.durationFast }
    }
}

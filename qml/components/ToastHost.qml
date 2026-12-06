pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects

// Stack of transient notices at the bottom centre of the window. Listens to
// UiState.toastRequested; identical consecutive messages are coalesced.
Item {
    id: host

    property int maxToasts: 3
    property int bottomOffset: 0
    property int nextId: 1

    function show(message, kind) {
        if (!message || message.length === 0)
            return
        if (toastModel.count > 0 && toastModel.get(toastModel.count - 1).message === message) {
            toastModel.setProperty(toastModel.count - 1, "stamp", Date.now())
            return
        }
        toastModel.append({ toastId: nextId++, message: message, kind: kind || "info", stamp: Date.now() })
        while (toastModel.count > maxToasts)
            toastModel.remove(0)
    }

    function dismiss(toastId) {
        for (let i = 0; i < toastModel.count; ++i) {
            if (toastModel.get(i).toastId === toastId) {
                toastModel.remove(i)
                return
            }
        }
    }

    Connections {
        target: UiState
        function onToastRequested(message, kind) { host.show(message, kind) }
    }

    ListModel { id: toastModel }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.spacingXL + host.bottomOffset
        spacing: Theme.spacingS
        Behavior on anchors.bottomMargin { NumberAnimation { duration: Theme.durationNormal } }

        move: Transition {
            NumberAnimation { properties: "y"; duration: Theme.durationNormal; easing.type: Easing.OutCubic }
        }
        add: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durationNormal }
                NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: Theme.durationNormal; easing.type: Easing.OutBack }
            }
        }

        Repeater {
            model: toastModel
            delegate: Item {
                id: toast
                required property int toastId
                required property string message
                required property string kind
                required property double stamp

                anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
                width: Math.min(label.implicitWidth + 60, host.width - 48)
                height: Math.max(40, label.implicitHeight + 20)

                readonly property color kindColor: kind === "error" ? Theme.danger
                                                 : kind === "warning" ? Theme.warning
                                                 : kind === "success" ? Theme.success : Theme.accentInk

                Accessible.role: Accessible.AlertMessage
                Accessible.name: message

                onStampChanged: timer.restart()

                Timer {
                    id: timer
                    interval: toast.kind === "error" ? 6000 : 3400
                    running: !hover.hovered
                    onTriggered: host.dismiss(toast.toastId)
                }
                HoverHandler { id: hover }
                TapHandler { onTapped: host.dismiss(toast.toastId) }

                Rectangle {
                    id: pill
                    anchors.fill: parent
                    radius: height / 2
                    color: Theme.dark ? "#ECE5D8" : "#2A241D"
                    visible: false
                }
                MultiEffect {
                    anchors.fill: pill
                    source: pill
                    shadowEnabled: true
                    shadowColor: Theme.shadow
                    shadowOpacity: Theme.shadowOpacity * 1.3
                    shadowBlur: 0.8
                    shadowVerticalOffset: 6
                    autoPaddingEnabled: true
                }
                Rectangle {
                    width: 8
                    height: 8
                    radius: 4
                    color: toast.kindColor
                    anchors.left: parent.left
                    anchors.leftMargin: 18
                    anchors.verticalCenter: parent.verticalCenter
                }
                Text {
                    id: label
                    text: toast.message
                    anchors.left: parent.left
                    anchors.leftMargin: 36
                    anchors.right: parent.right
                    anchors.rightMargin: 20
                    anchors.verticalCenter: parent.verticalCenter
                    font.family: Theme.uiFamily
                    font.pixelSize: Theme.fontM
                    color: Theme.dark ? "#1F1B16" : "#F6F1E7"
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }
        }
    }
}

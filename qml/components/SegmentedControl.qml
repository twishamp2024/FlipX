pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// Segmented choice with a sliding "thumb".
// options: [{ value, label?, icon?, toolTip? }]. Emits activated(value);
// the owner writes the setting (the control never mutates currentValue
// itself, so it always mirrors the backend).
FocusScope {
    id: root

    property var options: []
    property var currentValue
    property bool iconOnly: false
    property int segmentWidth: 0           // 0 = fit content
    property string accessibleName

    signal activated(var value)

    readonly property int currentIndex: {
        for (let i = 0; i < options.length; ++i) {
            if (options[i].value === currentValue)
                return i
        }
        return -1
    }

    implicitHeight: Theme.controlHeight
    implicitWidth: row.implicitWidth + 6
    activeFocusOnTab: true

    Accessible.role: Accessible.PageTabList
    Accessible.name: accessibleName

    function step(delta) {
        if (options.length === 0)
            return
        const start = currentIndex < 0 ? 0 : currentIndex
        const next = Math.max(0, Math.min(options.length - 1, start + delta))
        if (next !== currentIndex)
            activated(options[next].value)
    }

    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)

    Rectangle {
        id: track
        anchors.fill: parent
        radius: Theme.radiusS + 2
        color: Theme.surfaceSunken
        border.width: 1
        border.color: Theme.border

        FocusRing {
            shown: root.activeFocus
            parentRadius: parent.radius
        }
    }

    Rectangle {
        id: thumb
        readonly property Item target: repeater.count > 0 && root.currentIndex >= 0
                                       && root.currentIndex < repeater.count
                                       ? repeater.itemAt(root.currentIndex) : null
        visible: target !== null
        x: target ? row.x + target.x : 0
        y: 3
        width: target ? target.width : 0
        height: root.height - 6
        radius: Theme.radiusS
        color: Theme.surfaceRaised
        border.width: 1
        border.color: Theme.border
        Behavior on x { NumberAnimation { duration: Theme.durationNormal; easing.type: Easing.OutCubic } }
        Behavior on width { NumberAnimation { duration: Theme.durationNormal; easing.type: Easing.OutCubic } }
    }

    Row {
        id: row
        x: 3
        anchors.verticalCenter: parent.verticalCenter
        height: root.height - 6

        Repeater {
            id: repeater
            model: root.options

            delegate: AbstractButton {
                id: seg
                required property var modelData
                required property int index

                readonly property bool selected: index === root.currentIndex
                readonly property string label: modelData.label !== undefined ? modelData.label : ""
                readonly property string iconName: modelData.icon !== undefined ? modelData.icon : ""

                height: row.height
                width: root.segmentWidth > 0 ? root.segmentWidth
                                             : Math.max(height + 4, content.implicitWidth + (root.iconOnly ? 16 : 24))
                hoverEnabled: true
                focusPolicy: Qt.NoFocus
                onClicked: root.activated(modelData.value)

                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.toolTip !== undefined ? modelData.toolTip : label
                Accessible.checkable: true
                Accessible.checked: selected

                contentItem: Item {
                    Row {
                        id: content
                        anchors.centerIn: parent
                        spacing: 6
                        Icon {
                            visible: seg.iconName.length > 0
                            name: seg.iconName
                            size: 16
                            anchors.verticalCenter: parent.verticalCenter
                            color: seg.selected ? Theme.accentInk : seg.hovered ? Theme.textPrimary : Theme.textSecondary
                        }
                        Text {
                            visible: !root.iconOnly && seg.label.length > 0
                            text: seg.label
                            anchors.verticalCenter: parent.verticalCenter
                            font.family: Theme.uiFamily
                            font.pixelSize: Theme.fontM
                            font.weight: seg.selected ? Font.DemiBold : Font.Normal
                            color: seg.selected ? Theme.textPrimary : Theme.textSecondary
                        }
                    }
                }
                background: Rectangle {
                    radius: Theme.radiusS
                    color: !seg.selected && seg.hovered ? Theme.hoverOverlay : "transparent"
                }

                FlxToolTip {
                    visible: seg.hovered && seg.modelData.toolTip !== undefined
                    text: seg.modelData.toolTip !== undefined ? seg.modelData.toolTip : ""
                }
            }
        }
    }
}

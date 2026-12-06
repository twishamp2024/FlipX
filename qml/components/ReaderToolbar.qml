import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FlipX.Backend

// Slim top toolbar of the reader. Owns no state: it shows what the reader
// screen tells it and emits requests. Narrow windows move rotate / select
// into the "more" menu.
FocusScope {
    id: bar

    property bool selectionMode: false
    property bool leftPanelOpen: false
    property bool searchOpen: false
    property bool fullscreen: false
    property int zoomPercent: 100

    signal backRequested()
    signal selectionToggled()
    signal leftPanelToggled()
    signal searchToggled()
    signal fullscreenToggled()
    signal settingsRequested()
    signal zoomInRequested()
    signal zoomOutRequested()
    signal percentRequested(int percent)
    signal fitPageRequested()
    signal fitWidthRequested()

    readonly property bool compact: width < 1060
    readonly property bool veryCompact: width < 900
    readonly property bool hasDocument: Reader.documentOpen

    implicitHeight: Theme.toolbarHeight

    Rectangle {
        anchors.fill: parent
        color: Theme.surface
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Theme.border
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingM
        anchors.rightMargin: Theme.spacingM
        spacing: Theme.spacingXS

        IconButton {
            iconName: "back"
            toolTip: qsTr("Back to library")
            onClicked: bar.backRequested()
        }

        // History (appears after link jumps / big jumps)
        Row {
            visible: Reader.canGoBack || Reader.canGoForward
            spacing: 0
            Layout.alignment: Qt.AlignVCenter
            IconButton {
                iconName: "chevron-left"
                iconSize: 16
                buttonSize: Theme.iconButtonSize - 6
                toolTip: qsTr("Go back to where you were")
                enabled: Reader.canGoBack
                onClicked: Reader.goBack()
            }
            IconButton {
                iconName: "chevron-right"
                iconSize: 16
                buttonSize: Theme.iconButtonSize - 6
                toolTip: qsTr("Go forward again")
                enabled: Reader.canGoForward
                onClicked: Reader.goForward()
            }
        }

        Rectangle {
            implicitWidth: 1
            implicitHeight: 22
            color: Theme.border
            Layout.leftMargin: Theme.spacingXS
            Layout.rightMargin: Theme.spacingS
            Layout.alignment: Qt.AlignVCenter
        }

        // Title + author
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 40
            Layout.alignment: Qt.AlignVCenter
            spacing: 0
            Text {
                Layout.fillWidth: true
                text: bar.hasDocument ? (Reader.title.length > 0 ? Reader.title : qsTr("Untitled")) : qsTr("No book open")
                font.family: Theme.serifFamily
                font.pixelSize: Theme.fontL
                font.weight: Font.DemiBold
                color: Theme.textPrimary
                elide: Text.ElideRight
                textFormat: Text.PlainText
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Text {
                Layout.fillWidth: true
                visible: bar.hasDocument && Reader.author.length > 0 && !bar.veryCompact
                text: Reader.author
                font.family: Theme.uiFamily
                font.pixelSize: Theme.fontS
                color: Theme.textMuted
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
        }

        SegmentedControl {
            Layout.alignment: Qt.AlignVCenter
            Layout.rightMargin: Theme.spacingS
            enabled: bar.hasDocument
            iconOnly: true
            accessibleName: qsTr("Page layout")
            currentValue: Reader.layoutMode
            options: [
                { value: "single", icon: "page-single", toolTip: qsTr("Single page") },
                { value: "double", icon: "page-double", toolTip: UiState.withShortcut(qsTr("Two pages"), UiState.shortcutFor("toggleLayout")) },
                { value: "continuous", icon: "page-scroll", toolTip: qsTr("Continuous scroll") }
            ]
            onActivated: (value) => Reader.layoutMode = value
        }

        // Zoom
        IconButton {
            visible: !bar.veryCompact
            iconName: "zoom-out"
            toolTip: qsTr("Zoom out")
            shortcutAction: "zoomOut"
            enabled: bar.hasDocument
            onClicked: bar.zoomOutRequested()
        }
        AbstractButton {
            id: zoomButton
            implicitWidth: 58
            implicitHeight: Theme.iconButtonSize
            enabled: bar.hasDocument
            hoverEnabled: true
            focusPolicy: Qt.TabFocus
            Accessible.role: Accessible.ButtonMenu
            Accessible.name: qsTr("Zoom %1%, choose a zoom level").arg(bar.zoomPercent)
            onClicked: zoomMenu.popup(zoomButton, 0, zoomButton.height + 4)

            contentItem: Text {
                text: bar.zoomPercent + "%"
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                font.family: Theme.uiFamily
                font.pixelSize: Theme.fontM
                font.weight: Font.DemiBold
                font.features: { "tnum": 1 }
                color: zoomButton.enabled ? Theme.textPrimary : Theme.textMuted
            }
            background: Rectangle {
                radius: Theme.radiusS
                color: zoomButton.down ? Theme.pressOverlay : zoomButton.hovered ? Theme.hoverOverlay : "transparent"
                FocusRing {
                    shown: zoomButton.visualFocus
                    parentRadius: parent.radius
                }
            }
            FlxToolTip {
                visible: zoomButton.hovered
                text: qsTr("Zoom level")
            }

            FlxMenu {
                id: zoomMenu
                FlxMenuItem {
                    text: qsTr("Fit page")
                    iconName: "fit-page"
                    selectable: true
                    selected: Reader.zoom.mode === "fitPage"
                    onTriggered: bar.fitPageRequested()
                }
                FlxMenuItem {
                    text: qsTr("Fit width")
                    iconName: "fit-width"
                    selectable: true
                    selected: Reader.zoom.mode === "fitWidth"
                    onTriggered: bar.fitWidthRequested()
                }
                FlxMenuSeparator {}
                Instantiator {
                    model: [50, 75, 100, 125, 150, 200, 300, 400]
                    delegate: FlxMenuItem {
                        required property int modelData
                        text: modelData + "%"
                        selectable: true
                        selected: Reader.zoom.mode === "custom" && Math.abs(bar.zoomPercent - modelData) <= 1
                        onTriggered: bar.percentRequested(modelData)
                    }
                    // Fixed entries above: Fit page, Fit width, separator.
                    onObjectAdded: (index, object) => zoomMenu.insertItem(index + 3, object)
                    onObjectRemoved: (index, object) => zoomMenu.removeItem(object)
                }
            }
        }
        IconButton {
            visible: !bar.veryCompact
            iconName: "zoom-in"
            toolTip: qsTr("Zoom in")
            shortcutAction: "zoomIn"
            enabled: bar.hasDocument
            onClicked: bar.zoomInRequested()
        }

        Rectangle {
            implicitWidth: 1
            implicitHeight: 22
            color: Theme.border
            Layout.leftMargin: Theme.spacingXS
            Layout.rightMargin: Theme.spacingXS
            Layout.alignment: Qt.AlignVCenter
        }

        IconButton {
            visible: !bar.compact
            iconName: "rotate"
            toolTip: qsTr("Rotate pages")
            enabled: bar.hasDocument
            onClicked: Reader.rotateClockwise()
        }
        IconButton {
            visible: !bar.compact
            iconName: "text-select"
            toolTip: qsTr("Select text")
            toggle: true
            checked: bar.selectionMode
            enabled: bar.hasDocument
            onClicked: bar.selectionToggled()
        }
        IconButton {
            iconName: Reader.currentPageBookmarked ? "bookmark-filled" : "bookmark"
            toolTip: Reader.currentPageBookmarked ? qsTr("Remove bookmark") : qsTr("Bookmark this page")
            shortcutAction: "bookmark"
            toggle: true
            checked: Reader.currentPageBookmarked
            enabled: bar.hasDocument
            onClicked: Reader.toggleBookmark()
        }
        IconButton {
            iconName: "search"
            toolTip: qsTr("Search in book")
            shortcutAction: "search"
            toggle: true
            checked: bar.searchOpen
            enabled: bar.hasDocument
            onClicked: bar.searchToggled()
        }
        IconButton {
            iconName: "contents"
            toolTip: qsTr("Contents, thumbnails and bookmarks")
            shortcutAction: "contents"
            toggle: true
            checked: bar.leftPanelOpen
            enabled: bar.hasDocument
            onClicked: bar.leftPanelToggled()
        }
        IconButton {
            iconName: bar.fullscreen ? "fullscreen-exit" : "fullscreen"
            toolTip: bar.fullscreen ? qsTr("Leave full screen") : qsTr("Full screen")
            shortcutAction: "fullscreen"
            onClicked: bar.fullscreenToggled()
        }
        IconButton {
            id: moreButton
            visible: bar.compact
            iconName: "more"
            toolTip: qsTr("More")
            enabled: bar.hasDocument
            onClicked: moreMenu.popup(moreButton, 0, moreButton.height + 4)

            FlxMenu {
                id: moreMenu
                FlxMenuItem {
                    text: qsTr("Rotate pages")
                    iconName: "rotate"
                    onTriggered: Reader.rotateClockwise()
                }
                FlxMenuItem {
                    text: bar.selectionMode ? qsTr("Stop selecting text") : qsTr("Select text")
                    iconName: "text-select"
                    onTriggered: bar.selectionToggled()
                }
                FlxMenuSeparator { visible: bar.veryCompact }
                FlxMenuItem {
                    visible: bar.veryCompact
                    text: qsTr("Zoom in")
                    iconName: "zoom-in"
                    onTriggered: bar.zoomInRequested()
                }
                FlxMenuItem {
                    visible: bar.veryCompact
                    text: qsTr("Zoom out")
                    iconName: "zoom-out"
                    onTriggered: bar.zoomOutRequested()
                }
            }
        }
        IconButton {
            iconName: "settings"
            toolTip: qsTr("Settings")
            onClicked: bar.settingsRequested()
        }
    }
}

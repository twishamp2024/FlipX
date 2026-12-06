pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects
import FlipX.Backend

// Page thumbnails in a two-column grid. The visible page(s) are outlined in
// the accent colour; clicking navigates. Keeps the current page in view.
FocusScope {
    id: pane

    property bool active: false

    function thumb(page, rotation) {
        return rotation >= 0 && page >= 0 ? Reader.thumbnailUrl(page, 160) : ""
    }
    function aspectOf(page, rotation) {
        if (rotation < 0 || page < 0)
            return 1.41
        const a = Reader.pageAspect(page)
        return a > 0 && isFinite(a) ? Math.max(0.4, Math.min(2.5, a)) : 1.41
    }
    function revealCurrent() {
        if (grid.count > 0 && Reader.currentPage >= 0)
            grid.positionViewAtIndex(Reader.currentPage, GridView.Contain)
    }

    onActiveChanged: if (active) Qt.callLater(revealCurrent)
    Connections {
        target: Reader
        function onCurrentPageChanged() {
            if (pane.active)
                pane.revealCurrent()
        }
    }

    GridView {
        id: grid
        anchors.fill: parent
        anchors.leftMargin: Theme.spacingS
        anchors.rightMargin: Theme.spacingS
        anchors.topMargin: Theme.spacingS
        model: Reader.documentOpen ? Reader.pageCount : 0
        clip: true
        cellWidth: Math.floor(width / 2)
        cellHeight: Math.round((cellWidth - 24) * 1.42) + 34
        cacheBuffer: cellHeight * 4
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: true
        reuseItems: true

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Page thumbnails")

        ScrollBar.vertical: FlxScrollBar {}

        delegate: AbstractButton {
            id: cell
            required property int index

            readonly property bool current: index === Reader.firstVisiblePage || index === Reader.secondVisiblePage
            readonly property real aspect: pane.aspectOf(index, Reader.rotation)

            width: GridView.view.cellWidth
            height: GridView.view.cellHeight
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus

            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("Page %1").arg(index + 1)
            Accessible.selected: current

            onClicked: Reader.goToPage(index, true)

            background: Item {}
            contentItem: Item {
                Item {
                    id: frameArea
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 8
                    width: parent.width - 24
                    height: parent.height - 34

                    Rectangle {
                        id: paperThumb
                        readonly property real fitW: Math.min(frameArea.width, frameArea.height / cell.aspect)
                        width: Math.round(fitW)
                        height: Math.round(fitW * cell.aspect)
                        anchors.centerIn: parent
                        color: Theme.paper
                        border.width: cell.current ? 2 : 1
                        border.color: cell.current ? Theme.accent : (cell.hovered ? Theme.borderStrong : Theme.border)
                        scale: cell.hovered ? 1.02 : 1
                        Behavior on scale { NumberAnimation { duration: Theme.durationFast } }

                        Image {
                            anchors.fill: parent
                            anchors.margins: cell.current ? 2 : 1
                            source: pane.thumb(cell.index, Reader.rotation)
                            sourceSize.width: 160
                            asynchronous: true
                            retainWhileLoading: true
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }

                        Rectangle {
                            visible: Reader.bookmarks.count >= 0 && Reader.isBookmarked(cell.index)
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.rightMargin: 6
                            width: 10
                            height: 16
                            color: Theme.accent
                        }

                        FocusRing {
                            shown: cell.visualFocus
                            parentRadius: 2
                        }
                    }
                    RectangularShadow {
                        z: -1
                        anchors.fill: paperThumb
                        blur: 8
                        offset: Qt.vector2d(0, 2)
                        color: Theme.alpha(Theme.shadow, Theme.shadowOpacity * 0.7)
                    }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 6
                    text: cell.index + 1
                    font.family: Theme.uiFamily
                    font.pixelSize: Theme.fontS
                    font.weight: cell.current ? Font.DemiBold : Font.Normal
                    font.features: { "tnum": 1 }
                    color: cell.current ? Theme.accentInk : Theme.textMuted
                }
            }
        }
    }
}

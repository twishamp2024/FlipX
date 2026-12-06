pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FlipX.Backend

// Table of contents (Reader.outline): indented rows with expand arrows; the
// section containing the current page is marked with the accent colour.
FocusScope {
    id: pane

    // OutlineModel::PageRole (Qt::UserRole + 2), see src/reader/ReaderModels.h.
    readonly property int pageRole: 0x0100 + 2

    // Last visible entry (pre-order) whose page is <= the current page: the
    // section being read. Re-evaluated when rows expand/collapse (count).
    function currentRow(page, count) {
        let best = -1
        if (count <= 0 || page < 0)
            return best
        const model = Reader.outline
        for (let i = 0; i < count; ++i) {
            const p = model.data(model.index(i, 0), pane.pageRole)
            if (p !== undefined && p >= 0 && p <= page)
                best = i
        }
        return best
    }

    ListView {
        id: list
        anchors.fill: parent
        anchors.margins: Theme.spacingS
        model: Reader.outline
        clip: true
        spacing: 1
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: true
        activeFocusOnTab: true
        currentIndex: -1
        reuseItems: false

        readonly property int markedRow: pane.currentRow(Reader.currentPage, count)

        Accessible.role: Accessible.Tree
        Accessible.name: qsTr("Table of contents")

        ScrollBar.vertical: FlxScrollBar {}

        delegate: AbstractButton {
            id: entry
            required property int index
            required property string title
            required property int page
            required property int level
            required property bool hasChildren
            required property bool expanded

            readonly property int entryPage: page
            readonly property bool marked: index === list.markedRow

            width: ListView.view.width
            implicitHeight: Math.max(Theme.controlHeight, label.implicitHeight + 12)
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus
            leftPadding: 6 + Math.min(level, 6) * 16
            rightPadding: Theme.spacingS

            Accessible.role: Accessible.TreeItem
            Accessible.name: title + (page >= 0 ? qsTr(", page %1").arg(page + 1) : "")
            Accessible.description: hasChildren ? (expanded ? qsTr("Expanded") : qsTr("Collapsed")) : ""

            onClicked: {
                if (page >= 0)
                    Reader.goToPage(page, true)
                else if (hasChildren)
                    Reader.outline.toggle(index)
            }
            Keys.onRightPressed: if (hasChildren && !expanded) Reader.outline.toggle(index)
            Keys.onLeftPressed: if (hasChildren && expanded) Reader.outline.toggle(index)

            background: Rectangle {
                radius: Theme.radiusS
                color: entry.marked ? Theme.accentSoft
                     : entry.down ? Theme.pressOverlay
                     : entry.hovered ? Theme.hoverOverlay : "transparent"
                FocusRing {
                    shown: entry.visualFocus
                    parentRadius: parent.radius
                }
            }

            contentItem: RowLayout {
                spacing: 4
                IconButton {
                    visible: entry.hasChildren
                    iconName: "chevron-right"
                    iconSize: 14
                    buttonSize: 22
                    toolTip: entry.expanded ? qsTr("Collapse") : qsTr("Expand")
                    rotation: entry.expanded ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: Theme.durationFast } }
                    onClicked: Reader.outline.toggle(entry.index)
                }
                Item {
                    visible: !entry.hasChildren
                    implicitWidth: 22
                    implicitHeight: 22
                }
                Text {
                    id: label
                    Layout.fillWidth: true
                    text: entry.title
                    font.family: entry.level === 0 ? Theme.serifFamily : Theme.uiFamily
                    font.pixelSize: entry.level === 0 ? Theme.fontBase + 1 : Theme.fontM
                    font.weight: entry.marked ? Font.DemiBold : Font.Normal
                    color: entry.marked ? Theme.accentInk : entry.level === 0 ? Theme.textPrimary : Theme.textSecondary
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                Text {
                    visible: entry.page >= 0
                    text: entry.page + 1
                    font.family: Theme.uiFamily
                    font.pixelSize: Theme.fontS
                    font.features: { "tnum": 1 }
                    color: Theme.textMuted
                    Layout.alignment: Qt.AlignVCenter
                }
            }
        }
    }

    EmptyState {
        anchors.fill: parent
        visible: Reader.outline.empty
        iconName: "contents"
        headline: qsTr("No contents")
        hint: qsTr("This book does not include a table of contents. Thumbnails and search still help you find your way.")
        scale: 0.8
    }
}

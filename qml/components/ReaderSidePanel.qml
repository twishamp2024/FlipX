import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FlipX.Backend

// Left navigation panel of the reader: Contents | Thumbnails | Bookmarks.
// `tab` selects the page; the panes are created lazily on first use.
FloatingPanel {
    id: panel

    property string tab: "contents"
    signal closeRequested()
    signal tabRequested(string tab)

    // Panes stay alive once visited so scroll positions survive tab switches.
    property bool visitedThumbnails: tab === "thumbnails"
    property bool visitedBookmarks: tab === "bookmarks"
    onTabChanged: {
        if (tab === "thumbnails")
            visitedThumbnails = true
        else if (tab === "bookmarks")
            visitedBookmarks = true
    }

    edge: "left"

    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Navigation panel")

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: Theme.spacingM
        spacing: Theme.spacingS

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.spacingM
            Layout.rightMargin: Theme.spacingS
            spacing: Theme.spacingS

            SegmentedControl {
                Layout.fillWidth: true
                accessibleName: qsTr("Panel")
                currentValue: panel.tab
                segmentWidth: Math.floor((width - 6) / 3)
                options: [
                    { value: "contents", icon: "contents", label: qsTr("Contents") },
                    { value: "thumbnails", icon: "thumbnails", label: qsTr("Pages") },
                    { value: "bookmarks", icon: "bookmark", label: qsTr("Marks") }
                ]
                onActivated: (value) => panel.tabRequested(value)
            }
            IconButton {
                iconName: "close"
                iconSize: 15
                buttonSize: 30
                toolTip: qsTr("Close panel")
                onClicked: panel.closeRequested()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.border
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: panel.tab === "thumbnails" ? 1 : panel.tab === "bookmarks" ? 2 : 0

            Loader {
                active: true
                sourceComponent: OutlinePane {}
            }
            Loader {
                id: thumbLoader
                active: panel.visitedThumbnails
                sourceComponent: ThumbnailPane {
                    active: panel.open && panel.tab === "thumbnails"
                }
            }
            Loader {
                active: panel.visitedBookmarks
                sourceComponent: BookmarkPane {}
            }
        }
    }
}

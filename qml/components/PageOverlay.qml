pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import FlipX.Backend

// Interactive layer drawn exactly over one rendered page. Everything the
// backend reports in normalized page coordinates (0..1) is mapped onto this
// item's size:
//   * search highlights (all hits) and the current hit, refreshed on
//     Reader.highlightRevision;
//   * text selection rectangles, refreshed on Reader.selectionRevision;
//   * link hotspots (pointing cursor, tooltip, click -> Reader.activateLink);
//   * text selection by dragging while `selectionMode` is on;
//   * a context menu (right click) with Copy / Select page / Bookmark.
// The owner positions and sizes the overlay to the page rectangle.
Item {
    id: overlay

    property int page: -1
    property bool selectionMode: false
    property bool linksEnabled: !selectionMode

    signal selectionModeRequested(bool on)

    readonly property bool active: page >= 0 && width > 1 && height > 1 && Reader.documentOpen

    // Fetch helpers take the revision counters as arguments so the bindings
    // below depend on them and re-evaluate when the backend bumps them.
    function fetchHighlights(revision, p) {
        return revision >= 0 && p >= 0 ? Reader.searchHighlights(p) : []
    }
    function fetchCurrent(revision, p) {
        return revision >= 0 && p >= 0 ? Reader.currentResultRects(p) : []
    }
    function fetchSelection(revision, p) {
        return revision >= 0 && p >= 0 ? Reader.selectionRects(p) : []
    }
    function fetchLinks(p, rotation, open) {
        return open && p >= 0 && rotation >= 0 ? Reader.links(p) : []
    }

    readonly property var highlightRects: active ? fetchHighlights(Reader.highlightRevision, page) : []
    readonly property var currentRects: active ? fetchCurrent(Reader.highlightRevision, page) : []
    readonly property var selectionRects: active ? fetchSelection(Reader.selectionRevision, page) : []
    readonly property var pageLinks: active ? fetchLinks(page, Reader.rotation, Reader.documentOpen) : []

    function clamp01(v) { return Math.max(0, Math.min(1, v)) }
    function normalized(x, y) {
        return Qt.point(clamp01(x / Math.max(1, width)), clamp01(y / Math.max(1, height)))
    }

    // Hidden while a page turn is animating (the rectangles would not match
    // the moving page) or when the owner wants the page untouched.
    property bool suppressed: false

    visible: active && !suppressed

    // ---- search highlights ------------------------------------------------
    Repeater {
        model: overlay.highlightRects
        delegate: Rectangle {
            required property var modelData
            x: modelData.x * overlay.width - 1
            y: modelData.y * overlay.height - 1
            width: modelData.width * overlay.width + 2
            height: modelData.height * overlay.height + 2
            radius: 2
            color: Theme.alpha(Theme.searchHighlight, 0.38)
        }
    }
    Repeater {
        model: overlay.currentRects
        delegate: Rectangle {
            required property var modelData
            x: modelData.x * overlay.width - 2
            y: modelData.y * overlay.height - 2
            width: modelData.width * overlay.width + 4
            height: modelData.height * overlay.height + 4
            radius: 3
            color: Theme.alpha(Theme.accent, 0.30)
            border.width: 2
            border.color: Theme.accent
        }
    }

    // ---- selection ---------------------------------------------------------
    Repeater {
        model: overlay.selectionRects
        delegate: Rectangle {
            required property var modelData
            x: modelData.x * overlay.width
            y: modelData.y * overlay.height
            width: modelData.width * overlay.width
            height: modelData.height * overlay.height
            color: Theme.alpha(Theme.selectionColor, 0.30)
        }
    }

    MouseArea {
        id: selectArea
        anchors.fill: parent
        enabled: overlay.selectionMode
        visible: enabled
        acceptedButtons: Qt.LeftButton
        cursorShape: Qt.IBeamCursor
        preventStealing: true

        onPressed: (mouse) => {
            Reader.beginSelection(overlay.page, overlay.normalized(mouse.x, mouse.y))
        }
        onPositionChanged: (mouse) => {
            if (pressed)
                Reader.updateSelection(overlay.page, overlay.normalized(mouse.x, mouse.y))
        }
        onDoubleClicked: Reader.selectAllOnPage(overlay.page)
    }

    // ---- links -------------------------------------------------------------
    Repeater {
        model: overlay.linksEnabled ? overlay.pageLinks : []
        delegate: MouseArea {
            id: link
            required property var modelData
            required property int index

            readonly property bool external: !!modelData.external
            readonly property string tip: external
                                          ? String(modelData.uri || "")
                                          : (modelData.targetPage >= 0
                                             ? qsTr("Go to page %1").arg(modelData.targetPage + 1) : "")

            x: modelData.x * overlay.width
            y: modelData.y * overlay.height
            width: Math.max(6, modelData.width * overlay.width)
            height: Math.max(6, modelData.height * overlay.height)
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            acceptedButtons: Qt.LeftButton

            Accessible.role: Accessible.Link
            Accessible.name: tip.length > 0 ? tip : qsTr("Link")
            onClicked: Reader.activateLink(overlay.page, index)

            Rectangle {
                anchors.fill: parent
                radius: 2
                color: Theme.alpha(Theme.accent, 0.10)
                border.width: 1
                border.color: Theme.alpha(Theme.accent, 0.45)
                opacity: link.containsMouse ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }
            }

            FlxToolTip {
                visible: link.containsMouse && link.tip.length > 0
                text: link.external ? qsTr("External link: %1").arg(link.tip) : link.tip
                delay: 350
            }
        }
    }

    // ---- context menu ------------------------------------------------------
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (eventPoint) => contextMenu.popup(overlay, eventPoint.position.x, eventPoint.position.y)
    }

    function bookmarked(p, count) {
        return count >= 0 && p >= 0 && Reader.isBookmarked(p)
    }
    readonly property bool pageBookmarked: active && bookmarked(page, Reader.bookmarks.count)

    FlxMenu {
        id: contextMenu
        FlxMenuItem {
            text: qsTr("Copy")
            iconName: "copy"
            hint: qsTr("Ctrl+C")
            enabled: Reader.hasSelection
            onTriggered: Reader.copySelection()
        }
        FlxMenuItem {
            text: qsTr("Select all text on this page")
            iconName: "text-select"
            onTriggered: Reader.selectAllOnPage(overlay.page)
        }
        FlxMenuItem {
            text: overlay.selectionMode ? qsTr("Stop selecting text") : qsTr("Select text")
            iconName: "text-select"
            onTriggered: overlay.selectionModeRequested(!overlay.selectionMode)
        }
        FlxMenuSeparator {}
        FlxMenuItem {
            // Bookmarks of other pages are removed from the Bookmarks panel;
            // the current page toggles directly.
            readonly property bool removable: overlay.pageBookmarked && overlay.page === Reader.currentPage
            text: !overlay.pageBookmarked ? qsTr("Bookmark page %1").arg(overlay.page + 1)
                : removable ? qsTr("Remove bookmark")
                : qsTr("Page %1 is bookmarked").arg(overlay.page + 1)
            iconName: overlay.pageBookmarked ? "bookmark-filled" : "bookmark"
            enabled: !overlay.pageBookmarked || removable
            onTriggered: {
                if (!overlay.pageBookmarked)
                    Reader.addBookmark(overlay.page, "")
                else if (removable)
                    Reader.toggleBookmark()
            }
        }
    }
}

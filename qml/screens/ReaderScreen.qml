pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FlipX.Backend

// The reading screen — the book is the hero. Reading background, the book
// (BookView for single/double pages, ContinuousView for scrolling), side
// chevrons, the top toolbar and bottom bar (auto-hiding), the navigation
// panel on the left and the search panel on the right, plus loading and
// error states.
FocusScope {
    id: screen

    property bool fullscreen: false
    property bool selectionMode: false
    property bool leftPanelOpen: false
    property string leftTab: "contents"
    property bool searchOpen: false

    signal backRequested()
    signal settingsRequested()
    signal fullscreenToggled()

    readonly property bool continuous: Reader.layoutMode === "continuous"
    readonly property bool hasDocument: Reader.documentOpen && !Reader.loading
    readonly property var activeView: continuous ? continuousLoader.item : bookView
    readonly property int zoomPercent: activeView ? activeView.zoomPercent : 100

    // ---- commands (toolbar, shortcuts) -----------------------------------
    function zoomIn() { if (activeView) activeView.zoomIn() }
    function zoomOut() { if (activeView) activeView.zoomOut() }
    function setPercent(p) { if (activeView) activeView.setPercent(p) }
    function fitPage() { Reader.zoom.fitPage() }
    function fitWidth() { Reader.zoom.fitWidth() }

    function openSearch() {
        if (!hasDocument)
            return
        searchOpen = true
        Qt.callLater(searchPanel.focusField)
    }
    function toggleSearch() {
        if (searchOpen)
            closeSearch()
        else
            openSearch()
    }
    function closeSearch() {
        searchOpen = false
        screen.forceActiveFocus()
    }
    function showLeftPanel(tab) {
        if (!hasDocument)
            return
        if (leftPanelOpen && leftTab === tab) {
            leftPanelOpen = false
            return
        }
        leftTab = tab
        leftPanelOpen = true
    }
    function toggleSelection() {
        selectionMode = !selectionMode
        if (!selectionMode)
            Reader.clearSelection()
    }

    // Escape: innermost first. Returns true when something was closed.
    function handleEscape() {
        if (searchOpen) {
            closeSearch()
            return true
        }
        if (leftPanelOpen) {
            leftPanelOpen = false
            return true
        }
        if (Reader.hasSelection) {
            Reader.clearSelection()
            return true
        }
        if (selectionMode) {
            selectionMode = false
            return true
        }
        return false
    }

    Connections {
        target: Reader
        function onDocumentClosed() {
            screen.searchOpen = false
            screen.leftPanelOpen = false
            screen.selectionMode = false
        }
        function onDocumentOpened() {
            screen.selectionMode = false
            chrome.poke()
        }
    }

    // ---- chrome visibility -------------------------------------------------
    // Fullscreen + "hideControls": the bars float over the book and hide
    // until the pointer nears the top/bottom edge. Windowed: the bars keep
    // their space (no relayout) and fade out after 2.5 s without activity.
    readonly property bool overlayChrome: fullscreen && Settings.fullscreenBehavior === "hideControls"
    readonly property bool autoHide: hasDocument && !App.captureMode
                                     && (overlayChrome || !fullscreen)

    QtObject {
        id: chrome
        property bool active: true
        readonly property bool pinned: !screen.autoHide || screen.leftPanelOpen || screen.searchOpen
                                       || UiState.popupOpen || toolbar.hovering || bottomBar.hovering
                                       || toolbarArea.activeFocus || bottomBarArea.activeFocus
        readonly property bool shown: pinned || active
        function poke() {
            active = true
            idleTimer.restart()
        }
    }
    Timer {
        id: idleTimer
        interval: 2500
        running: true
        onTriggered: chrome.active = false
    }

    // Pointer tracking for the chrome and the side chevrons. A passive
    // HoverHandler on a transparent top layer never blocks the page below.
    Item {
        id: pointerLayer
        anchors.fill: parent
        z: 1000
        HoverHandler {
            id: pointer
            onPointChanged: {
                const y = point.position.y
                if (!screen.overlayChrome || y < 90 || y > pointerLayer.height - 90)
                    chrome.poke()
            }
        }
    }
    Keys.onPressed: (event) => {
        chrome.poke()
        event.accepted = false
    }

    // ---- reading background ---------------------------------------------------
    Rectangle {
        anchors.fill: parent
        color: Theme.readingBackground
        Behavior on color { ColorAnimation { duration: Theme.durationSlow } }
    }

    readonly property bool dockPanels: width >= 1180
    readonly property real panelWidth: Math.min(340, Math.max(280, width * 0.26))

    // ---- book area -------------------------------------------------------------
    Item {
        id: bookArea
        anchors.fill: parent
        anchors.topMargin: screen.overlayChrome ? 0 : toolbarArea.height
        anchors.bottomMargin: screen.overlayChrome ? 0 : bottomBarArea.height
        anchors.leftMargin: screen.dockPanels && screen.leftPanelOpen ? screen.panelWidth + Theme.spacingM : 0
        anchors.rightMargin: screen.dockPanels && screen.searchOpen ? screen.panelWidth + Theme.spacingM : 0

        BookView {
            id: bookView
            anchors.fill: parent
            visible: screen.hasDocument && !screen.continuous
            enabled: visible
            selectionMode: screen.selectionMode
            onSelectionModeRequested: (on) => {
                screen.selectionMode = on
                if (!on)
                    Reader.clearSelection()
            }
        }

        Loader {
            id: continuousLoader
            anchors.fill: parent
            active: screen.hasDocument && screen.continuous
            visible: active
            sourceComponent: ContinuousView {
                selectionMode: screen.selectionMode
                onSelectionModeRequested: (on) => {
                    screen.selectionMode = on
                    if (!on)
                        Reader.clearSelection()
                }
            }
        }

        SideChevron {
            anchors.left: parent.left
            anchors.leftMargin: Theme.spacingM
            anchors.verticalCenter: parent.verticalCenter
            forward: false
            toolTip: UiState.withShortcut(qsTr("Previous page"), UiState.shortcutFor("previousPage"))
            enabled: screen.hasDocument && !screen.continuous && Reader.canGoPrevious
            revealed: pointer.hovered && pointer.point.position.x - bookArea.x < 140
            onClicked: Reader.previous()
        }
        SideChevron {
            anchors.right: parent.right
            anchors.rightMargin: Theme.spacingM
            anchors.verticalCenter: parent.verticalCenter
            forward: true
            toolTip: UiState.withShortcut(qsTr("Next page"), UiState.shortcutFor("nextPage"))
            enabled: screen.hasDocument && !screen.continuous && Reader.canGoNext
            revealed: pointer.hovered && pointer.point.position.x > bookArea.x + bookArea.width - 140
            onClicked: Reader.next()
        }

        // Selection mode hint
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: Theme.spacingM
            visible: screen.selectionMode && screen.hasDocument
            width: hintRow.implicitWidth + 28
            height: 32
            radius: 16
            color: Theme.alpha(Theme.surfaceRaised, 0.95)
            border.width: 1
            border.color: Theme.border
            RowLayout {
                id: hintRow
                anchors.centerIn: parent
                spacing: 8
                Icon {
                    name: "text-select"
                    size: 14
                    color: Theme.accentInk
                }
                Text {
                    text: Reader.hasSelection ? qsTr("Ctrl+C copies the selection · Esc to finish")
                                              : qsTr("Drag across text to select it · Esc to finish")
                    font.family: Theme.uiFamily
                    font.pixelSize: Theme.fontS
                    color: Theme.textSecondary
                }
            }
        }

        // ---- loading ---------------------------------------------------------
        Column {
            anchors.centerIn: parent
            visible: Reader.loading
            spacing: Theme.spacingL
            LoadingIndicator {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 44
                height: 44
                running: Reader.loading
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Opening your book…")
                font.family: Theme.serifFamily
                font.pixelSize: Theme.fontXL
                color: Theme.readingInk
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
        }

        // ---- no document / error --------------------------------------------
        Rectangle {
            anchors.centerIn: parent
            visible: !Reader.documentOpen && !Reader.loading
            width: Math.min(520, parent.width - 48)
            height: emptyState.implicitHeight + 2 * Theme.spacingXXL
            radius: Theme.radiusXL
            color: Theme.surface
            border.width: 1
            border.color: Theme.border

            EmptyState {
                id: emptyState
                anchors.fill: parent
                iconName: Reader.errorMessage.length > 0 ? "warning" : "book"
                headline: Reader.errorMessage.length > 0 ? qsTr("This book couldn’t be opened")
                                                         : qsTr("No book is open")
                hint: Reader.errorMessage.length > 0 ? Reader.errorMessage
                                                     : qsTr("Choose a book from your library to start reading.")
                actionText: qsTr("Back to library")
                actionIcon: "library"
                onActionTriggered: screen.backRequested()
            }
        }
    }

    // ---- panels ---------------------------------------------------------------
    ReaderSidePanel {
        id: sidePanel
        x: Theme.spacingM
        y: bookArea.y + Theme.spacingM
        width: screen.panelWidth
        height: bookArea.height - 2 * Theme.spacingM
        z: 5
        open: screen.leftPanelOpen && screen.hasDocument
        tab: screen.leftTab
        onTabRequested: (tab) => screen.leftTab = tab
        onCloseRequested: screen.leftPanelOpen = false
    }

    SearchPanel {
        id: searchPanel
        x: screen.width - width - Theme.spacingM
        y: bookArea.y + Theme.spacingM
        width: screen.panelWidth
        height: bookArea.height - 2 * Theme.spacingM
        z: 5
        open: screen.searchOpen && screen.hasDocument
        onCloseRequested: screen.closeSearch()
    }

    // ---- chrome ---------------------------------------------------------------
    FocusScope {
        id: toolbarArea
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: toolbar.implicitHeight
        z: 10
        opacity: chrome.shown ? 1 : 0
        visible: opacity > 0.01
        Behavior on opacity { NumberAnimation { duration: Theme.durationSlow } }
        transform: Translate {
            y: chrome.shown || !screen.overlayChrome ? 0 : -toolbarArea.height / 2
            Behavior on y { NumberAnimation { duration: Theme.durationSlow; easing.type: Easing.OutCubic } }
        }

        ReaderToolbar {
            id: toolbar
            anchors.fill: parent
            readonly property bool hovering: toolbarHover.hovered
            selectionMode: screen.selectionMode
            leftPanelOpen: screen.leftPanelOpen
            searchOpen: screen.searchOpen
            fullscreen: screen.fullscreen
            zoomPercent: screen.zoomPercent
            onBackRequested: screen.backRequested()
            onSelectionToggled: screen.toggleSelection()
            onLeftPanelToggled: {
                if (screen.leftPanelOpen)
                    screen.leftPanelOpen = false
                else
                    screen.showLeftPanel(screen.leftTab)
            }
            onSearchToggled: screen.toggleSearch()
            onFullscreenToggled: screen.fullscreenToggled()
            onSettingsRequested: screen.settingsRequested()
            onZoomInRequested: screen.zoomIn()
            onZoomOutRequested: screen.zoomOut()
            onPercentRequested: (percent) => screen.setPercent(percent)
            onFitPageRequested: screen.fitPage()
            onFitWidthRequested: screen.fitWidth()
            HoverHandler { id: toolbarHover }
        }
    }

    FocusScope {
        id: bottomBarArea
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: bottomBar.implicitHeight
        z: 10
        visible: opacity > 0.01 && Reader.documentOpen
        opacity: chrome.shown ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durationSlow } }
        transform: Translate {
            y: chrome.shown || !screen.overlayChrome ? 0 : bottomBarArea.height / 2
            Behavior on y { NumberAnimation { duration: Theme.durationSlow; easing.type: Easing.OutCubic } }
        }

        ReaderBottomBar {
            id: bottomBar
            anchors.fill: parent
            readonly property bool hovering: bottomHover.hovered
            floating: screen.overlayChrome
            HoverHandler { id: bottomHover }
        }
    }
}

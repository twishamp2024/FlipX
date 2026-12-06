pragma Singleton
import QtQuick
import FlipX.Backend

// Cross-screen UI state that does not belong to the backend: how many
// popups are open (so global shortcuts such as Escape step aside while a
// dialog or menu handles the key itself) and a toast channel any component
// can use without knowing where the toast host lives.
QtObject {
    id: state

    property int openPopups: 0
    readonly property bool popupOpen: openPopups > 0

    function popupOpened() { openPopups += 1 }
    function popupClosed() { openPopups = Math.max(0, openPopups - 1) }

    // kind: "info" | "success" | "warning" | "error"
    signal toastRequested(string message, string kind)
    function toast(message, kind) {
        if (message && message.length > 0)
            toastRequested(message, kind ? kind : "info")
    }

    // Formats a 0..1 progress value as "42%".
    function percentText(progress) {
        return Math.round(Math.max(0, Math.min(1, progress || 0)) * 100) + "%"
    }

    function pagesText(count) {
        return count === 1 ? qsTr("1 page") : qsTr("%1 pages").arg(count)
    }
    function booksText(count) {
        return count === 1 ? qsTr("1 book") : qsTr("%1 books").arg(count)
    }

    // Human readable label for a shortcut action id (AppSettings).
    readonly property var actionLabels: ({
        "open": qsTr("Open a PDF"),
        "search": qsTr("Search in book"),
        "bookmark": qsTr("Toggle bookmark"),
        "zoomIn": qsTr("Zoom in"),
        "zoomOut": qsTr("Zoom out"),
        "previousPage": qsTr("Previous page"),
        "nextPage": qsTr("Next page"),
        "firstPage": qsTr("First page"),
        "lastPage": qsTr("Last page"),
        "fullscreen": qsTr("Full screen"),
        "escape": qsTr("Close panel / leave full screen"),
        "toggleLayout": qsTr("Single / double page"),
        "thumbnails": qsTr("Page thumbnails"),
        "contents": qsTr("Table of contents")
    })
    function actionLabel(action) {
        return actionLabels[action] !== undefined ? actionLabels[action] : action
    }

    // Bumped whenever the user edits shortcuts; read it inside bindings that
    // call Settings.shortcut() so they re-evaluate.
    property int shortcutRevision: 0
    readonly property Connections settingsWatcher: Connections {
        target: Settings
        function onShortcutsChanged() { state.shortcutRevision += 1 }
    }
    function shortcutFor(action) {
        const dependency = state.shortcutRevision
        return dependency >= 0 ? Settings.shortcut(action) : ""
    }

    // Shortcut text suitable for tooltips: "Search (Ctrl+F)".
    function withShortcut(text, sequence) {
        return sequence && sequence.length > 0 ? text + "  (" + sequence + ")" : text
    }
}

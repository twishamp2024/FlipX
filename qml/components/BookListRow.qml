import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Library list-mode row: cover thumbnail, title/author, pages, size,
// progress and last-opened columns.
AbstractButton {
    id: row

    property var book: ({})
    // The delegate's model object can turn null (or be destroyed) while the
    // view tears the delegate down; every read below goes through `?.`.
    readonly property var info: book
    property bool alternate: false
    // Column widths shared with the header (LibraryScreen).
    property int pagesWidth: 70
    property int sizeWidth: 80
    property int progressWidth: 130
    property int openedWidth: 110
    property bool compactColumns: false

    signal openRequested()
    signal menuRequested(Item anchorItem, real x, real y)

    readonly property string bookTitle: info?.title || info?.fileName || qsTr("Untitled")
    readonly property string bookAuthor: info?.author || ""
    readonly property bool fileExists: info?.fileExists === undefined ? true : !!info?.fileExists
    readonly property real progressValue: info?.progress || 0

    implicitHeight: 64
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    padding: 0
    leftPadding: Theme.spacingM
    rightPadding: Theme.spacingS

    Accessible.role: Accessible.Button
    Accessible.name: bookTitle + (bookAuthor.length > 0 ? qsTr(" by %1").arg(bookAuthor) : "")
    Accessible.description: fileExists ? qsTr("%1 read").arg(UiState.percentText(progressValue)) : qsTr("File missing")

    onClicked: openRequested()
    Keys.onMenuPressed: menuRequested(row, 40, height / 2)

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (eventPoint) => row.menuRequested(row, eventPoint.position.x, eventPoint.position.y)
    }

    background: Rectangle {
        radius: Theme.radiusM
        color: row.down ? Theme.pressOverlay : row.hovered ? Theme.hoverOverlay
             : row.alternate ? Theme.alpha(Theme.surfaceSunken, 0.45) : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }
        FocusRing {
            shown: row.visualFocus
            parentRadius: parent.radius
        }
    }

    contentItem: RowLayout {
        spacing: Theme.spacingL

        BookCover {
            Layout.preferredWidth: 34
            Layout.preferredHeight: 48
            Layout.alignment: Qt.AlignVCenter
            title: row.bookTitle
            author: ""
            source: row.info?.coverUrl ? String(row.info?.coverUrl) : ""
            elevation: 0
            dimmed: !row.fileExists
            coverRadius: 2
        }

        ColumnLayout {
            spacing: 2
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            RowLayout {
                spacing: 6
                Layout.fillWidth: true
                Text {
                    text: row.bookTitle
                    font.family: Theme.serifFamily
                    font.pixelSize: Theme.fontL
                    font.weight: Font.DemiBold
                    color: Theme.textPrimary
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                }
                Rectangle {
                    visible: !row.fileExists
                    implicitWidth: missingRow.implicitWidth + 14
                    implicitHeight: 20
                    radius: 10
                    color: Theme.alpha(Theme.danger, 0.12)
                    Row {
                        id: missingRow
                        anchors.centerIn: parent
                        spacing: 4
                        Icon {
                            name: "file-missing"
                            size: 12
                            color: Theme.danger
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Text {
                            text: qsTr("Missing")
                            font.family: Theme.uiFamily
                            font.pixelSize: Theme.fontXS
                            font.weight: Font.DemiBold
                            color: Theme.danger
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
            }
            Text {
                text: row.bookAuthor.length > 0 ? row.bookAuthor : (row.info?.fileName || "")
                font.family: Theme.uiFamily
                font.pixelSize: Theme.fontM
                color: Theme.textSecondary
                elide: Text.ElideRight
                textFormat: Text.PlainText
                Layout.fillWidth: true
            }
        }

        Text {
            Layout.preferredWidth: row.pagesWidth
            text: (row.info?.pageCount || 0) > 0 ? String(row.info?.pageCount) : "—"
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontM
            color: Theme.textSecondary
            horizontalAlignment: Text.AlignRight
        }
        Text {
            visible: !row.compactColumns
            Layout.preferredWidth: row.sizeWidth
            text: row.info?.fileSizeText || ""
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontM
            color: Theme.textSecondary
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideRight
        }
        RowLayout {
            Layout.preferredWidth: row.progressWidth
            spacing: Theme.spacingS
            ThinProgressBar {
                progress: row.progressValue
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }
            Text {
                text: UiState.percentText(row.progressValue)
                font.family: Theme.uiFamily
                font.pixelSize: Theme.fontS
                color: Theme.textMuted
                Layout.preferredWidth: 34
                horizontalAlignment: Text.AlignRight
            }
        }
        Text {
            visible: !row.compactColumns
            Layout.preferredWidth: row.openedWidth
            text: row.info?.lastOpenedText || qsTr("Never")
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontM
            color: Theme.textMuted
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignRight
        }

        IconButton {
            id: moreButton
            iconName: "more"
            toolTip: qsTr("More actions")
            buttonSize: 30
            iconSize: 16
            opacity: row.hovered || moreButton.hovered || moreButton.visualFocus ? 1 : 0.0
            Layout.alignment: Qt.AlignVCenter
            Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }
            onClicked: row.menuRequested(moreButton, moreButton.width, moreButton.height)
        }
    }
}

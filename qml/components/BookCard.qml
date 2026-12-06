import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Grid tile for one library book: cover (lifts on hover), serif title,
// author, progress and metadata. Emits openRequested / menuRequested; the
// library screen owns the actions.
AbstractButton {
    id: card

    property var book: ({})              // model row (roles of LibraryManager)
    // The delegate's model object can turn null (or be destroyed) while the
    // view tears the delegate down; every read below goes through `?.`.
    readonly property var info: book

    signal openRequested()
    signal menuRequested(Item anchorItem, real x, real y)

    readonly property string bookTitle: info?.title || info?.fileName || qsTr("Untitled")
    readonly property string bookAuthor: info?.author || ""
    readonly property bool fileExists: info?.fileExists === undefined ? true : !!info?.fileExists
    readonly property real progressValue: info?.progress || 0
    readonly property int pages: info?.pageCount || 0
    readonly property bool started: progressValue > 0 || (info?.currentPage || 0) > 0

    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    padding: 0

    Accessible.role: Accessible.Button
    Accessible.name: bookTitle + (bookAuthor.length > 0 ? qsTr(" by %1").arg(bookAuthor) : "")
    Accessible.description: !fileExists ? qsTr("File missing")
                                        : started ? qsTr("%1 read").arg(UiState.percentText(progressValue))
                                                  : qsTr("Not started")

    onClicked: openRequested()
    Keys.onMenuPressed: menuRequested(card, coverHolder.width / 2, coverHolder.height / 2)

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (eventPoint) => card.menuRequested(card, eventPoint.position.x, eventPoint.position.y)
    }

    background: Item {}

    contentItem: ColumnLayout {
        spacing: 0

        Item {
            id: coverHolder
            Layout.fillWidth: true
            Layout.preferredHeight: width * 1.42

            BookCover {
                id: cover
                width: parent.width
                height: parent.height
                y: card.hovered || card.visualFocus ? -5 : 0
                title: card.bookTitle
                author: card.bookAuthor
                source: card.info?.coverUrl ? String(card.info?.coverUrl) : ""
                elevation: card.hovered || card.visualFocus ? 2 : 1
                dimmed: !card.fileExists
                scale: card.pressed ? 0.985 : 1
                Behavior on y { NumberAnimation { duration: Theme.durationNormal; easing.type: Easing.OutCubic } }
                Behavior on scale { NumberAnimation { duration: Theme.durationFast } }

                FocusRing {
                    shown: card.visualFocus
                    parentRadius: 3
                }

                // missing-file badge
                Rectangle {
                    visible: !card.fileExists
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 8
                    height: 28
                    radius: 14
                    color: Theme.alpha(Theme.surfaceRaised, 0.94)
                    border.width: 1
                    border.color: Theme.alpha(Theme.danger, 0.5)
                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        Icon {
                            name: "file-missing"
                            size: 14
                            color: Theme.danger
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Text {
                            text: qsTr("File missing")
                            font.family: Theme.uiFamily
                            font.pixelSize: Theme.fontS
                            font.weight: Font.DemiBold
                            color: Theme.danger
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }

                IconButton {
                    id: moreButton
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: 6
                    buttonSize: 28
                    iconSize: 16
                    round: true
                    filled: true
                    fillColor: Theme.alpha(Theme.surfaceRaised, 0.92)
                    iconName: "more"
                    toolTip: qsTr("More actions")
                    opacity: card.hovered || moreButton.hovered || moreButton.visualFocus ? 1 : 0
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }
                    onClicked: card.menuRequested(moreButton, moreButton.width, moreButton.height)
                }
            }
        }

        Text {
            text: card.bookTitle
            Layout.fillWidth: true
            Layout.topMargin: Theme.spacingM
            font.family: Theme.serifFamily
            font.pixelSize: Theme.fontL
            font.weight: Font.DemiBold
            color: Theme.textPrimary
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            lineHeight: 1.05
            textFormat: Text.PlainText
        }

        Text {
            visible: card.bookAuthor.length > 0
            text: card.bookAuthor
            Layout.fillWidth: true
            Layout.topMargin: 2
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontM
            color: Theme.textSecondary
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }

        ThinProgressBar {
            visible: card.started
            progress: card.progressValue
            Layout.fillWidth: true
            Layout.topMargin: Theme.spacingS
        }

        Text {
            Layout.fillWidth: true
            Layout.topMargin: Theme.spacingXS + 2
            text: {
                const parts = []
                if (card.started)
                    parts.push(UiState.percentText(card.progressValue))
                if (card.pages > 0)
                    parts.push(UiState.pagesText(card.pages))
                if (card.info?.lastOpenedText)
                    parts.push(card.info?.lastOpenedText)
                return parts.join("  ·  ")
            }
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontS
            color: Theme.textMuted
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }
    }
}

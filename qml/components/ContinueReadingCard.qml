import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects
import QtQuick.Layouts

// "Continue reading" card: large cover, title, author, progress ring and
// "Page x of y".
AbstractButton {
    id: card

    property var book: ({})
    // The delegate's model object can turn null (or be destroyed) while the
    // view tears the delegate down; every read below goes through `?.`.
    readonly property var info: book

    signal openRequested()
    signal menuRequested(Item anchorItem, real x, real y)

    readonly property string bookTitle: info?.title || info?.fileName || qsTr("Untitled")
    readonly property string bookAuthor: info?.author || ""
    readonly property int pages: info?.pageCount || 0
    readonly property int page: (info?.currentPage || 0) + 1

    implicitWidth: 340
    implicitHeight: 164
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    padding: Theme.spacingM

    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Continue reading %1").arg(bookTitle)
    Accessible.description: pages > 0 ? qsTr("Page %1 of %2").arg(page).arg(pages) : ""

    onClicked: openRequested()
    Keys.onMenuPressed: menuRequested(card, width / 2, height / 2)

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (eventPoint) => card.menuRequested(card, eventPoint.position.x, eventPoint.position.y)
    }

    background: Item {
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusL
            color: card.hovered ? Theme.surfaceRaised : Theme.surface
            border.width: 1
            border.color: card.hovered ? Theme.borderStrong : Theme.border
            visible: false
            Behavior on color { ColorAnimation { duration: Theme.durationFast } }
        }
        MultiEffect {
            anchors.fill: panel
            source: panel
            shadowEnabled: true
            shadowColor: Theme.shadow
            shadowOpacity: Theme.shadowOpacity * (card.hovered ? 0.8 : 0.4)
            shadowBlur: card.hovered ? 0.8 : 0.5
            shadowVerticalOffset: card.hovered ? 6 : 2
            autoPaddingEnabled: true
            Behavior on shadowVerticalOffset { NumberAnimation { duration: Theme.durationNormal } }
        }
        FocusRing {
            shown: card.visualFocus
            parentRadius: Theme.radiusL
        }
    }

    contentItem: RowLayout {
        spacing: Theme.spacingL

        BookCover {
            Layout.preferredHeight: card.availableHeight
            Layout.preferredWidth: card.availableHeight / 1.42
            title: card.bookTitle
            author: card.bookAuthor
            source: card.info?.coverUrl ? String(card.info?.coverUrl) : ""
            elevation: card.hovered ? 1.6 : 0.8
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 4

            Text {
                text: card.bookTitle
                Layout.fillWidth: true
                font.family: Theme.serifFamily
                font.pixelSize: Theme.fontL + 1
                font.weight: Font.DemiBold
                color: Theme.textPrimary
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            Text {
                visible: card.bookAuthor.length > 0
                text: card.bookAuthor
                Layout.fillWidth: true
                font.family: Theme.uiFamily
                font.pixelSize: Theme.fontM
                color: Theme.textSecondary
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            Item { Layout.fillHeight: true }
            RowLayout {
                spacing: Theme.spacingM
                Layout.fillWidth: true
                ProgressRing {
                    progress: card.info?.progress || 0
                    implicitWidth: 40
                    implicitHeight: 40
                }
                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true
                    Text {
                        text: card.pages > 0 ? qsTr("Page %1 of %2").arg(card.page).arg(card.pages) : qsTr("Not started")
                        font.family: Theme.uiFamily
                        font.pixelSize: Theme.fontM
                        font.weight: Font.DemiBold
                        color: Theme.textPrimary
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Text {
                        text: card.info?.lastOpenedText || ""
                        visible: text.length > 0
                        font.family: Theme.uiFamily
                        font.pixelSize: Theme.fontS
                        color: Theme.textMuted
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
                Icon {
                    name: "play"
                    size: 16
                    color: Theme.accentInk
                    opacity: card.hovered ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }
                }
            }
        }
    }
}

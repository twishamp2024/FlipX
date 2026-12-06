import QtQuick
import QtQuick.Effects

// A book cover with a soft shadow. Shows the rendered cover image when the
// library has one, otherwise a generated cloth binding: colour derived from
// the title hash, serif title, author and a subtle spine.
Item {
    id: cover

    property string title
    property string author
    property string source               // file:// URL or ""
    property real elevation: 1           // 0..2, raises the shadow (hover lift)
    property bool dimmed: false          // e.g. missing file
    property real coverRadius: 3

    readonly property bool hasImage: source.length > 0 && image.status === Image.Ready
    readonly property color cloth: Theme.clothColor(title)

    implicitWidth: 120
    implicitHeight: 174

    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Cover of %1").arg(title)

    // Shadow caster: a plain shape behind the face. The face itself is drawn
    // directly (not through an effect layer), so an asynchronously loaded
    // cover image shows up as soon as it is ready.
    Rectangle {
        id: shadowShape
        anchors.fill: parent
        radius: cover.coverRadius
        color: cover.hasImage ? Theme.paper : cover.cloth
        visible: false
    }

    MultiEffect {
        anchors.fill: shadowShape
        source: shadowShape
        shadowEnabled: true
        shadowColor: Theme.shadow
        shadowOpacity: Theme.shadowOpacity * (0.9 + 0.35 * cover.elevation)
        shadowBlur: 0.45 + 0.2 * cover.elevation
        shadowVerticalOffset: 3 + 4 * cover.elevation
        shadowHorizontalOffset: 1
        autoPaddingEnabled: true
        Behavior on shadowVerticalOffset { NumberAnimation { duration: Theme.durationNormal } }
        Behavior on shadowBlur { NumberAnimation { duration: Theme.durationNormal } }
    }

    Item {
        id: face
        anchors.fill: parent
        // Missing file: desaturate through a layer (only then).
        layer.enabled: cover.dimmed
        layer.effect: MultiEffect {
            saturation: -0.8
            brightness: Theme.dark ? -0.15 : 0.08
        }

        // Generated cloth cover
        Rectangle {
            anchors.fill: parent
            visible: !cover.hasImage
            radius: cover.coverRadius
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.lighter(cover.cloth, 1.12) }
                GradientStop { position: 1.0; color: Qt.darker(cover.cloth, 1.12) }
            }

            // spine: darker band + highlight line
            Rectangle {
                x: 0
                width: Math.max(4, parent.width * 0.06)
                height: parent.height
                radius: cover.coverRadius
                color: Qt.darker(cover.cloth, 1.35)
                opacity: 0.55
            }
            Rectangle {
                x: Math.max(4, parent.width * 0.06) + 1
                width: 1
                height: parent.height
                color: Qt.lighter(cover.cloth, 1.6)
                opacity: 0.35
            }

            // gilt frame
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: parent.width * 0.14
                anchors.rightMargin: parent.width * 0.08
                anchors.topMargin: parent.height * 0.07
                anchors.bottomMargin: parent.height * 0.07
                color: "transparent"
                border.width: 1
                border.color: "#E9D8B0"
                opacity: 0.45
                radius: 1
            }

            Column {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: parent.width * 0.2
                anchors.rightMargin: parent.width * 0.13
                anchors.top: parent.top
                anchors.topMargin: parent.height * 0.18
                spacing: Math.max(4, cover.height * 0.04)

                Rectangle {
                    width: parent.width * 0.3
                    height: 1
                    color: "#E9D8B0"
                    opacity: 0.7
                    anchors.horizontalCenter: parent.horizontalCenter
                }
                Text {
                    width: parent.width
                    text: cover.title
                    font.family: Theme.serifFamily
                    font.pixelSize: Math.max(9, Math.min(26, cover.width * 0.115))
                    font.weight: Font.DemiBold
                    color: "#F6EFE0"
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    maximumLineCount: 4
                    elide: Text.ElideRight
                    lineHeight: 1.08
                    textFormat: Text.PlainText
                }
                Rectangle {
                    width: parent.width * 0.3
                    height: 1
                    color: "#E9D8B0"
                    opacity: 0.7
                    anchors.horizontalCenter: parent.horizontalCenter
                }
            }

            Text {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: parent.width * 0.2
                anchors.rightMargin: parent.width * 0.13
                anchors.bottom: parent.bottom
                anchors.bottomMargin: parent.height * 0.12
                visible: cover.author.length > 0 && cover.height > 70
                text: cover.author.toUpperCase()
                font.family: Theme.uiFamily
                font.pixelSize: Math.max(7, Math.min(12, cover.width * 0.06))
                font.letterSpacing: 1.2
                color: "#EADFC8"
                opacity: 0.85
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
        }

        // Rendered cover
        Rectangle {
            anchors.fill: parent
            visible: cover.hasImage
            radius: cover.coverRadius
            color: Theme.paper
            clip: true
            Image {
                id: image
                anchors.fill: parent
                source: cover.source
                asynchronous: true
                cache: true
                fillMode: Image.PreserveAspectCrop
                sourceSize.width: Math.ceil(cover.width * 2)
                smooth: true
            }
            // fake spine hinge on real covers too
            Rectangle {
                x: parent.width * 0.04
                width: 1
                height: parent.height
                color: "#000000"
                opacity: 0.12
            }
            Rectangle {
                x: parent.width * 0.04 + 1
                width: 1
                height: parent.height
                color: "#FFFFFF"
                opacity: 0.18
            }
        }

        // page-edge sheen
        Rectangle {
            anchors.fill: parent
            radius: cover.coverRadius
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, 0.10) }
                GradientStop { position: 0.08; color: Qt.rgba(1, 1, 1, 0.05) }
                GradientStop { position: 0.2; color: Qt.rgba(1, 1, 1, 0.0) }
                GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.05) }
            }
        }
    }

}

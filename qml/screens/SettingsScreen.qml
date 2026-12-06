pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import FlipX.Backend

// Preferences: category navigation on the left, one page per category on
// the right. Every control mirrors the Settings singleton and writes back
// through its validated setters (no local copies of preference values).
FocusScope {
    id: screen

    property string category: "appearance"
    signal backRequested()

    readonly property var categories: [
        { id: "appearance", label: qsTr("Appearance"), icon: "sun" },
        { id: "reading", label: qsTr("Reading"), icon: "book" },
        { id: "animation", label: qsTr("Animation"), icon: "page-double" },
        { id: "audio", label: qsTr("Audio"), icon: "volume" },
        { id: "performance", label: qsTr("Performance"), icon: "thumbnails" },
        { id: "shortcuts", label: qsTr("Shortcuts"), icon: "edit" },
        { id: "about", label: qsTr("About"), icon: "info" }
    ]

    function handleEscape() {
        backRequested()
        return true
    }

    readonly property var accentChoices: [
        { color: "#B46A3C", label: qsTr("Copper") },
        { color: "#8E3B46", label: qsTr("Oxblood") },
        { color: "#3F6E4E", label: qsTr("Forest") },
        { color: "#2F5D8A", label: qsTr("Ink blue") },
        { color: "#6B4C7A", label: qsTr("Plum") },
        { color: "#2E7A78", label: qsTr("Teal") },
        { color: "#A47E22", label: qsTr("Ochre") },
        { color: "#5A5F66", label: qsTr("Graphite") }
    ]
    function sameColor(a, b) {
        const ca = Qt.color(a)
        const cb = Qt.color(b)
        return Math.abs(ca.r - cb.r) < 0.004 && Math.abs(ca.g - cb.g) < 0.004 && Math.abs(ca.b - cb.b) < 0.004
    }
    readonly property bool accentIsCurated: {
        for (let i = 0; i < accentChoices.length; ++i) {
            if (sameColor(accentChoices[i].color, Settings.accentColor))
                return true
        }
        return false
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.background
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- navigation ----------------------------------------------------------
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 236
            color: Theme.surface

            Rectangle {
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: Theme.border
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.spacingL
                spacing: Theme.spacingXS

                RowLayout {
                    spacing: Theme.spacingS
                    Layout.bottomMargin: Theme.spacingL
                    IconButton {
                        iconName: "back"
                        toolTip: qsTr("Back")
                        shortcutAction: "escape"
                        onClicked: screen.backRequested()
                    }
                    Text {
                        text: qsTr("Settings")
                        font.family: Theme.serifFamily
                        font.pixelSize: Theme.fontXL + 2
                        font.weight: Font.DemiBold
                        color: Theme.textPrimary
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                }

                Repeater {
                    model: screen.categories
                    delegate: AbstractButton {
                        id: navItem
                        required property var modelData
                        readonly property bool selected: screen.category === modelData.id

                        Layout.fillWidth: true
                        implicitHeight: Theme.controlHeight + 4
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus
                        leftPadding: Theme.spacingM
                        rightPadding: Theme.spacingM

                        Accessible.role: Accessible.PageTab
                        Accessible.name: modelData.label
                        Accessible.checkable: true
                        Accessible.checked: selected

                        onClicked: screen.category = modelData.id

                        background: Rectangle {
                            radius: Theme.radiusS + 2
                            color: navItem.selected ? Theme.accentSoft
                                 : navItem.hovered ? Theme.hoverOverlay : "transparent"
                            FocusRing {
                                shown: navItem.visualFocus
                                parentRadius: parent.radius
                            }
                        }
                        contentItem: RowLayout {
                            spacing: Theme.spacingM
                            Icon {
                                name: navItem.modelData.icon
                                size: 17
                                color: navItem.selected ? Theme.accentInk : Theme.textSecondary
                            }
                            Text {
                                Layout.fillWidth: true
                                text: navItem.modelData.label
                                font.family: Theme.uiFamily
                                font.pixelSize: Theme.fontBase
                                font.weight: navItem.selected ? Font.DemiBold : Font.Normal
                                color: navItem.selected ? Theme.textPrimary : Theme.textSecondary
                            }
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                FlxButton {
                    Layout.fillWidth: true
                    text: qsTr("Reset to defaults")
                    iconName: "rotate"
                    variant: "ghost"
                    onClicked: resetDialog.open()
                }
            }
        }

        // ---- pages --------------------------------------------------------------------
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: {
                for (let i = 0; i < screen.categories.length; ++i) {
                    if (screen.categories[i].id === screen.category)
                        return i
                }
                return 0
            }

            // ============================== Appearance
            SettingsPage {
                title: qsTr("Appearance")
                subtitle: qsTr("Colours, themes and how roomy the interface feels.")

                SettingsGroup {
                    title: qsTr("Theme")
                    SettingRow {
                        first: true
                        stacked: true
                        title: qsTr("Colour theme")
                        description: qsTr("System follows your operating system's light or dark mode.")
                        Flow {
                            Layout.fillWidth: true
                            spacing: Theme.spacingM
                            ThemeCard {
                                value: "light"; label: qsTr("Light")
                                scheme: Theme.palettes.light
                                selected: Settings.theme === value
                                onClicked: Settings.theme = value
                            }
                            ThemeCard {
                                value: "sepia"; label: qsTr("Sepia")
                                scheme: Theme.palettes.sepia
                                selected: Settings.theme === value
                                onClicked: Settings.theme = value
                            }
                            ThemeCard {
                                value: "dark"; label: qsTr("Dark")
                                scheme: Theme.palettes.dark
                                selected: Settings.theme === value
                                onClicked: Settings.theme = value
                            }
                            ThemeCard {
                                value: "system"; label: qsTr("System")
                                scheme: Theme.palettes.light
                                altPalette: Theme.palettes.dark
                                selected: Settings.theme === value
                                onClicked: Settings.theme = value
                            }
                        }
                    }
                    SettingRow {
                        stacked: true
                        title: qsTr("Accent colour")
                        description: qsTr("Used for progress, selection and highlights.")
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            Repeater {
                                model: screen.accentChoices
                                delegate: ColorSwatch {
                                    required property var modelData
                                    swatchColor: modelData.color
                                    label: modelData.label
                                    selected: screen.sameColor(modelData.color, Settings.accentColor)
                                    onClicked: Settings.accentColor = modelData.color
                                }
                            }
                            ColorSwatch {
                                visible: !screen.accentIsCurated
                                swatchColor: Settings.accentColor
                                label: qsTr("Current colour")
                                selected: true
                            }
                            ColorSwatch {
                                iconName: "plus"
                                label: qsTr("Choose a custom colour…")
                                onClicked: {
                                    colorDialog.target = "accent"
                                    colorDialog.selectedColor = Settings.accentColor
                                    colorDialog.open()
                                }
                            }
                        }
                    }
                    SettingRow {
                        stacked: true
                        title: qsTr("Reading background")
                        description: qsTr("The surface around the book while reading.")
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            ColorSwatch {
                                label: qsTr("Follow theme")
                                swatchColor: Theme.palettes.light.readingBackground
                                secondColor: Theme.palettes.dark.readingBackground
                                split: true
                                selected: Settings.readingBackground === "theme"
                                onClicked: Settings.readingBackground = "theme"
                            }
                            Repeater {
                                model: [
                                    { value: "paper", label: qsTr("Paper") },
                                    { value: "linen", label: qsTr("Linen") },
                                    { value: "slate", label: qsTr("Slate") },
                                    { value: "night", label: qsTr("Night") }
                                ]
                                delegate: ColorSwatch {
                                    required property var modelData
                                    swatchColor: Theme.readingBackgrounds[modelData.value]
                                    label: modelData.label
                                    selected: Settings.readingBackground === modelData.value
                                    onClicked: Settings.readingBackground = modelData.value
                                }
                            }
                            ColorSwatch {
                                label: qsTr("Custom colour…")
                                swatchColor: Settings.customBackground
                                selected: Settings.readingBackground === "custom"
                                onClicked: {
                                    colorDialog.target = "background"
                                    colorDialog.selectedColor = Settings.customBackground
                                    colorDialog.open()
                                }
                            }
                        }
                    }
                }

                SettingsGroup {
                    title: qsTr("Layout")
                    SettingRow {
                        first: true
                        title: qsTr("Interface density")
                        description: qsTr("Spacing and control sizes throughout FlipX.")
                        SegmentedControl {
                            accessibleName: qsTr("Interface density")
                            currentValue: Settings.uiDensity
                            options: [
                                { value: "compact", label: qsTr("Compact") },
                                { value: "comfortable", label: qsTr("Comfortable") },
                                { value: "spacious", label: qsTr("Spacious") }
                            ]
                            onActivated: (value) => Settings.uiDensity = value
                        }
                    }
                }
            }

            // ============================== Reading
            SettingsPage {
                title: qsTr("Reading")
                subtitle: qsTr("How books open and how pages are laid out.")

                SettingsGroup {
                    title: qsTr("Opening books")
                    SettingRow {
                        first: true
                        title: qsTr("Default layout")
                        description: qsTr("Used for books you open for the first time.")
                        SegmentedControl {
                            accessibleName: qsTr("Default layout")
                            currentValue: Settings.defaultLayout
                            options: [
                                { value: "single", label: qsTr("Single"), icon: "page-single" },
                                { value: "double", label: qsTr("Two pages"), icon: "page-double" },
                                { value: "continuous", label: qsTr("Scroll"), icon: "page-scroll" }
                            ]
                            onActivated: (value) => Settings.defaultLayout = value
                        }
                    }
                    SettingRow {
                        title: qsTr("Default zoom")
                        SegmentedControl {
                            accessibleName: qsTr("Default zoom")
                            currentValue: Settings.defaultZoom
                            options: [
                                { value: "fitPage", label: qsTr("Fit page") },
                                { value: "fitWidth", label: qsTr("Fit width") },
                                { value: "100", label: "100%" }
                            ]
                            onActivated: (value) => Settings.defaultZoom = value
                        }
                    }
                    SettingRow {
                        title: qsTr("Remember last position")
                        description: qsTr("Reopen every book where you left off.")
                        FlxSwitch {
                            accessibleName: qsTr("Remember last position")
                            checked: Settings.rememberLastPosition
                            onToggled: Settings.rememberLastPosition = checked
                        }
                    }
                    SettingRow {
                        title: qsTr("Cover page")
                        description: qsTr("How the first page is placed in the two-page layout.")
                        SegmentedControl {
                            accessibleName: qsTr("Cover page")
                            currentValue: Settings.coverMode
                            options: [
                                { value: "auto", label: qsTr("Automatic") },
                                { value: "coverAlone", label: qsTr("Cover alone") },
                                { value: "noCover", label: qsTr("No cover") }
                            ]
                            onActivated: (value) => Settings.coverMode = value
                        }
                    }
                }

                SettingsGroup {
                    title: qsTr("Pages")
                    SettingRow {
                        first: true
                        title: qsTr("Page spacing")
                        description: qsTr("Gap between pages in the scrolling layout.")
                        LabeledSlider {
                            from: 0; to: 64; stepSize: 2
                            value: Settings.pageSpacing
                            label: Math.round(value) + " px"
                            accessibleName: qsTr("Page spacing")
                            onMoved: (v) => Settings.pageSpacing = Math.round(v)
                        }
                    }
                    SettingRow {
                        title: qsTr("Page shadows")
                        description: qsTr("Soft shadows under pages and along the spine.")
                        FlxSwitch {
                            accessibleName: qsTr("Page shadows")
                            checked: Settings.pageShadows
                            onToggled: Settings.pageShadows = checked
                        }
                    }
                    SettingRow {
                        title: qsTr("In full screen")
                        description: qsTr("Hide the toolbars until you move the pointer to an edge, or keep them visible.")
                        SegmentedControl {
                            accessibleName: qsTr("Full screen behaviour")
                            currentValue: Settings.fullscreenBehavior
                            options: [
                                { value: "hideControls", label: qsTr("Hide controls") },
                                { value: "keepControls", label: qsTr("Keep controls") }
                            ]
                            onActivated: (value) => Settings.fullscreenBehavior = value
                        }
                    }
                }
            }

            // ============================== Animation
            SettingsPage {
                title: qsTr("Animation")
                subtitle: qsTr("The page turn: how it moves and how you can grab it.")

                SettingsGroup {
                    title: qsTr("Page turn")
                    SettingRow {
                        first: true
                        title: qsTr("Animated page turns")
                        description: Settings.smoothAnimation ? qsTr("Pages curl over like paper.")
                                                              : qsTr("Instant navigation: pages change without animation.")
                        note: Platform.hardwareAccelerated ? "" : qsTr("Not available with software rendering")
                        FlxSwitch {
                            accessibleName: qsTr("Animated page turns")
                            checked: Settings.smoothAnimation
                            onToggled: Settings.smoothAnimation = checked
                        }
                    }
                    SettingRow {
                        title: qsTr("Speed")
                        description: qsTr("How quickly a page turns.")
                        LabeledSlider {
                            enabled: Settings.smoothAnimation
                            from: 0.25; to: 3.0; stepSize: 0.05
                            value: Settings.animationSpeed
                            label: value.toFixed(2).replace(/0$/, "") + "×"
                            accessibleName: qsTr("Animation speed")
                            onMoved: (v) => Settings.animationSpeed = v
                        }
                    }
                    SettingRow {
                        title: qsTr("Quality")
                        description: qsTr("Mesh detail and shadow quality of the turning page.")
                        note: qsTr("Antialiasing (MSAA) changes apply after a restart.")
                        SegmentedControl {
                            accessibleName: qsTr("Animation quality")
                            currentValue: Settings.animationQuality
                            options: [
                                { value: "low", label: qsTr("Low") },
                                { value: "medium", label: qsTr("Medium") },
                                { value: "high", label: qsTr("High") }
                            ]
                            onActivated: (value) => Settings.animationQuality = value
                        }
                    }
                }

                SettingsGroup {
                    title: qsTr("Interaction")
                    SettingRow {
                        first: true
                        title: qsTr("Drag to turn")
                        description: qsTr("Grab a page with the mouse or a finger and pull it over.")
                        FlxSwitch {
                            accessibleName: qsTr("Drag to turn")
                            checked: Settings.dragToTurn
                            onToggled: Settings.dragToTurn = checked
                        }
                    }
                    SettingRow {
                        title: qsTr("Corner interaction")
                        description: qsTr("Page corners lift slightly when the pointer is near them.")
                        FlxSwitch {
                            accessibleName: qsTr("Corner interaction")
                            checked: Settings.cornerInteraction
                            onToggled: Settings.cornerInteraction = checked
                        }
                    }
                    SettingRow {
                        title: qsTr("Corner size")
                        description: qsTr("How much of the page edge counts as a grabbable corner.")
                        LabeledSlider {
                            enabled: Settings.cornerInteraction || Settings.dragToTurn
                            from: 0.05; to: 0.4; stepSize: 0.01
                            value: Settings.cornerSize
                            label: Math.round(value * 100) + "%"
                            accessibleName: qsTr("Corner size")
                            onMoved: (v) => Settings.cornerSize = v
                        }
                    }
                    SettingRow {
                        title: qsTr("Turn threshold")
                        description: qsTr("How far you need to pull a page before letting go turns it.")
                        LabeledSlider {
                            enabled: Settings.dragToTurn
                            from: 0.1; to: 0.9; stepSize: 0.05
                            value: Settings.turnThreshold
                            label: Math.round(value * 100) + "%"
                            accessibleName: qsTr("Turn threshold")
                            onMoved: (v) => Settings.turnThreshold = v
                        }
                    }
                }
            }

            // ============================== Audio
            SettingsPage {
                title: qsTr("Audio")
                subtitle: qsTr("A soft paper sound when pages turn.")

                SettingsGroup {
                    title: qsTr("Page-turn sound")
                    SettingRow {
                        first: true
                        title: qsTr("Play a sound when turning pages")
                        note: Sound.available ? "" : qsTr("No audio output is available right now.")
                        FlxSwitch {
                            accessibleName: qsTr("Page-turn sound")
                            checked: Settings.soundEnabled
                            onToggled: Settings.soundEnabled = checked
                        }
                    }
                    SettingRow {
                        title: qsTr("Volume")
                        LabeledSlider {
                            enabled: Settings.soundEnabled
                            from: 0; to: 1; stepSize: 0.05
                            value: Settings.soundVolume
                            label: Math.round(value * 100) + "%"
                            accessibleName: qsTr("Volume")
                            onMoved: (v) => Settings.soundVolume = v
                        }
                    }
                    SettingRow {
                        title: qsTr("Sound")
                        description: qsTr("Synthesised on this computer; no audio files are downloaded.")
                        SegmentedControl {
                            accessibleName: qsTr("Sound")
                            currentValue: Settings.soundName
                            options: {
                                const list = Sound.availableSounds
                                const out = []
                                for (let i = 0; i < list.length; ++i)
                                    out.push({ value: list[i], label: list[i].charAt(0).toUpperCase() + list[i].slice(1) })
                                return out
                            }
                            onActivated: (value) => Settings.soundName = value
                        }
                        FlxButton {
                            text: qsTr("Preview")
                            iconName: "play"
                            compact: true
                            enabled: Sound.available
                            onClicked: Sound.preview()
                        }
                    }
                }
            }

            // ============================== Performance
            SettingsPage {
                title: qsTr("Performance")
                subtitle: qsTr("Memory, rendering threads and graphics.")

                SettingsGroup {
                    title: qsTr("Rendering")
                    SettingRow {
                        first: true
                        title: qsTr("Page cache")
                        description: qsTr("Memory kept for rendered pages. More memory means fewer re-renders.")
                        LabeledSlider {
                            from: 64; to: 2048; stepSize: 64
                            value: Settings.textureCacheMB
                            label: value >= 1024 ? (value / 1024).toFixed(value % 1024 === 0 ? 0 : 2) + " GB" : Math.round(value) + " MB"
                            accessibleName: qsTr("Page cache size")
                            onMoved: (v) => Settings.textureCacheMB = Math.round(v)
                        }
                    }
                    SettingRow {
                        title: qsTr("Render threads")
                        description: qsTr("Pages rendered in parallel.")
                        LabeledSlider {
                            from: 1; to: 8; stepSize: 1
                            value: Settings.renderThreads
                            label: Math.round(value)
                            accessibleName: qsTr("Render threads")
                            onMoved: (v) => Settings.renderThreads = Math.round(v)
                        }
                    }
                    SettingRow {
                        title: qsTr("Prepare pages ahead")
                        description: qsTr("Render upcoming pages in the background so turns are instant.")
                        FlxSwitch {
                            accessibleName: qsTr("Prepare pages ahead")
                            checked: Settings.backgroundPrerender
                            onToggled: Settings.backgroundPrerender = checked
                        }
                    }
                    SettingRow {
                        title: qsTr("Look-ahead distance")
                        description: qsTr("Spreads prepared on each side of the current one.")
                        LabeledSlider {
                            enabled: Settings.backgroundPrerender
                            from: 0; to: 4; stepSize: 1
                            value: Settings.prerenderDistance
                            label: Math.round(value)
                            accessibleName: qsTr("Look-ahead distance")
                            onMoved: (v) => Settings.prerenderDistance = Math.round(v)
                        }
                    }
                }

                SettingsGroup {
                    title: qsTr("Graphics")
                    SettingRow {
                        first: true
                        title: qsTr("Graphics status")
                        description: Platform.graphicsError.length > 0 ? Platform.graphicsError
                                     : Platform.hardwareAccelerated ? qsTr("Hardware accelerated · page curl available")
                                                                    : qsTr("Software rendering · pages change without the curl animation")
                        Rectangle {
                            implicitWidth: apiLabel.implicitWidth + 24
                            implicitHeight: 28
                            radius: 14
                            color: Platform.hardwareAccelerated ? Theme.alpha(Theme.success, 0.14) : Theme.alpha(Theme.warning, 0.14)
                            Text {
                                id: apiLabel
                                anchors.centerIn: parent
                                text: Platform.graphicsApi
                                font.family: Theme.uiFamily
                                font.pixelSize: Theme.fontM
                                font.weight: Font.DemiBold
                                color: Platform.hardwareAccelerated ? Theme.success : Theme.warning
                            }
                        }
                    }
                    SettingRow {
                        title: qsTr("Use software rendering")
                        description: qsTr("A fallback for graphics drivers that misbehave. Disables the page-curl animation.")
                        note: Settings.forceSoftwareRendering !== !Platform.hardwareAccelerated
                              ? qsTr("Restart FlipX to apply this change.") : ""
                        FlxSwitch {
                            accessibleName: qsTr("Use software rendering")
                            checked: Settings.forceSoftwareRendering
                            onToggled: Settings.forceSoftwareRendering = checked
                        }
                    }
                }
            }

            // ============================== Shortcuts
            SettingsPage {
                title: qsTr("Keyboard shortcuts")
                subtitle: qsTr("Click a shortcut, press the new keys and confirm with Enter. Escape cancels.")

                SettingsGroup {
                    Repeater {
                        model: Settings.shortcutActions()
                        delegate: SettingRow {
                            required property string modelData
                            required property int index
                            first: index === 0
                            title: UiState.actionLabel(modelData)
                            description: qsTr("Default: %1").arg(Settings.defaultShortcut(modelData))
                            ShortcutField {
                                action: parent.parent ? modelData : modelData
                                Layout.preferredWidth: 280
                            }
                        }
                    }
                }
                FlxButton {
                    text: qsTr("Reset all shortcuts")
                    iconName: "rotate"
                    variant: "secondary"
                    onClicked: Settings.resetShortcuts()
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Also always available: Page Down / Space for the next page, Page Up / Backspace for the previous page, Ctrl+C to copy selected text.")
                    font.family: Theme.uiFamily
                    font.pixelSize: Theme.fontM
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                }
            }

            // ============================== About
            SettingsPage {
                title: qsTr("About FlipX")
                subtitle: ""

                RowLayout {
                    spacing: Theme.spacingL
                    Layout.fillWidth: true
                    Rectangle {
                        implicitWidth: 72
                        implicitHeight: 72
                        radius: 20
                        color: Theme.accentSoft
                        Icon {
                            anchors.centerIn: parent
                            name: "logo"
                            size: 40
                            color: Theme.accentInk
                        }
                    }
                    ColumnLayout {
                        spacing: 2
                        Text {
                            text: "FlipX"
                            font.family: Theme.serifFamily
                            font.pixelSize: Theme.fontHero
                            color: Theme.textPrimary
                        }
                        Text {
                            text: qsTr("Version %1 · a quiet place to read PDF books").arg(Platform.appVersion)
                            font.family: Theme.uiFamily
                            font.pixelSize: Theme.fontBase
                            color: Theme.textSecondary
                        }
                    }
                }

                SettingsGroup {
                    title: qsTr("System")
                    SettingRow {
                        first: true
                        title: qsTr("Qt")
                        InfoText { text: Platform.qtVersion }
                    }
                    SettingRow {
                        title: qsTr("PDFium")
                        InfoText { text: Platform.pdfiumVersion }
                    }
                    SettingRow {
                        title: qsTr("Graphics")
                        InfoText {
                            text: Platform.graphicsApi + (Platform.hardwareAccelerated ? "" : qsTr(" (software)"))
                        }
                    }
                    SettingRow {
                        stacked: true
                        title: qsTr("Log file")
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.spacingS
                            TextEdit {
                                Layout.fillWidth: true
                                text: Platform.logFilePath
                                readOnly: true
                                selectByMouse: true
                                wrapMode: TextEdit.WrapAnywhere
                                font.family: Theme.monoFamily
                                font.pixelSize: Theme.fontS
                                color: Theme.textSecondary
                                selectionColor: Theme.alpha(Theme.accent, 0.35)
                                Accessible.role: Accessible.StaticText
                                Accessible.name: qsTr("Log file: %1").arg(text)
                            }
                            FlxButton {
                                text: qsTr("Show in folder")
                                iconName: "folder"
                                compact: true
                                onClicked: Platform.revealInFileManager(Platform.logFilePath)
                            }
                        }
                    }
                }

                SettingsGroup {
                    title: qsTr("Privacy")
                    SettingRow {
                        first: true
                        title: qsTr("Works fully offline")
                        description: qsTr("FlipX never loads remote content and never runs JavaScript embedded in PDFs. Links in books open only after you confirm them.")
                    }
                }

                SettingsGroup {
                    title: qsTr("Licenses")
                    SettingRow {
                        first: true
                        title: qsTr("FlipX")
                        description: qsTr("See the LICENSE file shipped with the application.")
                    }
                    SettingRow {
                        title: qsTr("Qt")
                        description: qsTr("Used under the GNU Lesser General Public License v3 (LGPLv3).")
                    }
                    SettingRow {
                        title: qsTr("PDFium")
                        description: qsTr("BSD-3-Clause and Apache-2.0. Details in THIRD_PARTY_LICENSES.md.")
                    }
                }
            }
        }
    }

    // ---- helpers ---------------------------------------------------------------
    component SettingsPage: Flickable {
        id: page
        property string title
        property string subtitle
        default property alias content: pageColumn.data

        clip: true
        contentWidth: width
        contentHeight: pageColumn.implicitHeight + 2 * Theme.spacingXXL
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: FlxScrollBar {}

        ColumnLayout {
            id: pageColumn
            x: Math.max(Theme.spacingXL, (page.width - width) / 2)
            y: Theme.spacingXXL
            width: Math.min(760, page.width - 2 * Theme.spacingXL)
            spacing: Theme.spacingXL

            ColumnLayout {
                spacing: 4
                Layout.fillWidth: true
                Text {
                    text: page.title
                    font.family: Theme.serifFamily
                    font.pixelSize: Theme.fontDisplay
                    color: Theme.textPrimary
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Text {
                    visible: page.subtitle.length > 0
                    text: page.subtitle
                    Layout.fillWidth: true
                    font.family: Theme.uiFamily
                    font.pixelSize: Theme.fontBase
                    color: Theme.textSecondary
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    component LabeledSlider: RowLayout {
        id: labeled
        property alias from: slider.from
        property alias to: slider.to
        property alias stepSize: slider.stepSize
        property real value: 0
        property string label
        property string accessibleName
        signal moved(real value)

        spacing: Theme.spacingM
        FlxSlider {
            id: slider
            Layout.preferredWidth: 200
            snapMode: Slider.SnapAlways
            accessibleName: labeled.accessibleName
            value: labeled.value
            onMoved: {
                labeled.value = value
                labeled.moved(value)
            }
        }
        Text {
            Layout.preferredWidth: 58
            text: labeled.label
            horizontalAlignment: Text.AlignRight
            font.family: Theme.uiFamily
            font.pixelSize: Theme.fontM
            font.features: { "tnum": 1 }
            color: labeled.enabled ? Theme.textSecondary : Theme.textMuted
        }
    }

    component InfoText: Text {
        font.family: Theme.uiFamily
        font.pixelSize: Theme.fontM
        color: Theme.textSecondary
        textFormat: Text.PlainText
    }

    ColorDialog {
        id: colorDialog
        property string target: "accent"
        title: target === "accent" ? qsTr("Accent colour") : qsTr("Reading background")
        onAccepted: {
            if (target === "accent") {
                Settings.accentColor = selectedColor
            } else {
                Settings.customBackground = selectedColor
                Settings.readingBackground = "custom"
            }
        }
    }

    ConfirmDialog {
        id: resetDialog
        title: qsTr("Reset all settings?")
        message: qsTr("Appearance, reading, animation, audio and performance preferences return to their defaults. Your library, bookmarks and keyboard shortcuts are kept.")
        iconName: "rotate"
        confirmText: qsTr("Reset")
        destructive: true
        onConfirmed: {
            Settings.resetToDefaults()
            UiState.toast(qsTr("Settings restored to their defaults"), "success")
        }
    }
}

pragma Singleton
import QtQuick
import FlipX.Backend

// Design tokens for the whole UI. Every colour, size, radius, font and
// duration used by FlipX comes from here so the three themes (light, dark,
// sepia; "system" follows the OS) and the density setting stay consistent.
QtObject {
    id: theme

    // ------------------------------------------------------------------
    // Mode
    // ------------------------------------------------------------------
    readonly property string setting: Settings.theme
    readonly property string mode: setting === "system"
                                   ? (Platform.systemDarkMode ? "dark" : "light")
                                   : (setting === "dark" || setting === "sepia" ? setting : "light")
    readonly property bool dark: mode === "dark"
    readonly property bool sepia: mode === "sepia"

    // ------------------------------------------------------------------
    // Palettes. Text colours meet WCAG AA (>= 4.5:1) on surface and
    // background in every palette; "muted" is reserved for secondary
    // metadata and still reaches ~4.5:1 on surface.
    // ------------------------------------------------------------------
    readonly property var palettes: ({
        "light": {
            background: "#F4EFE6",
            surface: "#FBF8F1",
            surfaceRaised: "#FFFDF9",
            surfaceSunken: "#EDE6D9",
            border: "#E2D9C9",
            borderStrong: "#CBBEA8",
            textPrimary: "#1F1B16",
            textSecondary: "#4F463C",
            textMuted: "#6F6558",
            paper: "#FFFDF8",
            readingBackground: "#E8E2D6",
            shadow: "#5A3E22",
            shadowOpacity: 0.22,
            scrim: "#2A2118",
            scrimOpacity: 0.32,
            danger: "#A8402C",
            success: "#3F7343",
            warning: "#9A6A1E",
            highlight: "#F2C94C",
            selection: "#4D8FD6"
        },
        "dark": {
            background: "#1A1815",
            surface: "#221F1B",
            surfaceRaised: "#2B2722",
            surfaceSunken: "#161412",
            border: "#38332C",
            borderStrong: "#4D463C",
            textPrimary: "#EEE7DB",
            textSecondary: "#C2B8A8",
            textMuted: "#9C9283",
            paper: "#ECE5D8",
            readingBackground: "#141210",
            shadow: "#000000",
            shadowOpacity: 0.55,
            scrim: "#000000",
            scrimOpacity: 0.5,
            danger: "#E3826D",
            success: "#93C48A",
            warning: "#E0B064",
            highlight: "#E8B93A",
            selection: "#5B9BE0"
        },
        "sepia": {
            background: "#EDE2C9",
            surface: "#F4ECD8",
            surfaceRaised: "#F9F3E5",
            surfaceSunken: "#E6D9BC",
            border: "#DCCDAE",
            borderStrong: "#C6B391",
            textPrimary: "#33281C",
            textSecondary: "#56462F",
            textMuted: "#73614A",
            paper: "#F8F0DD",
            readingBackground: "#E2D3B3",
            shadow: "#5B4220",
            shadowOpacity: 0.26,
            scrim: "#3A2C18",
            scrimOpacity: 0.32,
            danger: "#9E3D27",
            success: "#4A6E35",
            warning: "#8E6418",
            highlight: "#E9BE45",
            selection: "#5185BE"
        }
    })
    readonly property var p: palettes[mode] || palettes["light"]

    readonly property color background: p.background
    readonly property color surface: p.surface
    readonly property color surfaceRaised: p.surfaceRaised
    readonly property color surfaceSunken: p.surfaceSunken
    readonly property color border: p.border
    readonly property color borderStrong: p.borderStrong
    readonly property color textPrimary: p.textPrimary
    readonly property color textSecondary: p.textSecondary
    readonly property color textMuted: p.textMuted
    readonly property color paper: p.paper
    readonly property color shadow: p.shadow
    readonly property real shadowOpacity: p.shadowOpacity
    readonly property color scrim: p.scrim
    readonly property real scrimOpacity: p.scrimOpacity
    readonly property color danger: p.danger
    readonly property color success: p.success
    readonly property color warning: p.warning
    readonly property color searchHighlight: p.highlight
    readonly property color selectionColor: p.selection

    // Interaction overlays (drawn on top of a surface).
    readonly property color hoverOverlay: dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0.12, 0.09, 0.05, 0.05)
    readonly property color pressOverlay: dark ? Qt.rgba(1, 1, 1, 0.11) : Qt.rgba(0.12, 0.09, 0.05, 0.10)

    // ------------------------------------------------------------------
    // Accent
    // ------------------------------------------------------------------
    readonly property color accent: Settings.accentColor
    readonly property color accentHover: dark ? Qt.lighter(accent, 1.12) : Qt.darker(accent, 1.08)
    readonly property color accentPressed: dark ? Qt.lighter(accent, 1.22) : Qt.darker(accent, 1.18)
    readonly property color accentText: luminance(accent) > 0.5 ? "#1F1B16" : "#FFFFFF"
    readonly property color accentSoft: Qt.rgba(accent.r, accent.g, accent.b, dark ? 0.22 : 0.14)
    // Accent tuned for text/icons drawn directly on the surface.
    readonly property color accentInk: contrastRatio(accent, surface) >= 3.0
                                       ? accent
                                       : (dark ? Qt.lighter(accent, 1.45) : Qt.darker(accent, 1.45))
    readonly property color focusRing: accentInk

    // ------------------------------------------------------------------
    // Reading background
    // ------------------------------------------------------------------
    readonly property var readingBackgrounds: ({
        "paper": "#F1EBDF",
        "linen": "#E4DCCB",
        "slate": "#3B4048",
        "night": "#121110"
    })
    readonly property color readingBackground: {
        const rb = Settings.readingBackground
        if (rb === "custom")
            return Settings.customBackground
        if (readingBackgrounds[rb] !== undefined)
            return readingBackgrounds[rb]
        return p.readingBackground
    }
    readonly property bool readingBackgroundDark: luminance(readingBackground) < 0.25
    // Ink drawn straight onto the reading background (chevrons, hints).
    readonly property color readingInk: readingBackgroundDark ? "#E9E2D5" : "#2A241D"

    // ------------------------------------------------------------------
    // Density & metrics
    // ------------------------------------------------------------------
    readonly property real density: Settings.uiDensity === "compact" ? 0.8
                                  : Settings.uiDensity === "spacious" ? 1.2 : 1.0
    function space(n) { return Math.round(n * density) }
    readonly property int spacingXS: space(4)
    readonly property int spacingS: space(8)
    readonly property int spacingM: space(12)
    readonly property int spacingL: space(16)
    readonly property int spacingXL: space(24)
    readonly property int spacingXXL: space(36)

    readonly property int controlHeight: Settings.uiDensity === "compact" ? 30
                                       : Settings.uiDensity === "spacious" ? 38 : 34
    readonly property int iconButtonSize: controlHeight + 2
    readonly property int iconSize: 18
    readonly property int toolbarHeight: controlHeight + space(18)

    readonly property int radiusS: 6
    readonly property int radiusM: 10
    readonly property int radiusL: 14
    readonly property int radiusXL: 20

    // ------------------------------------------------------------------
    // Typography (first installed family of each list wins)
    // ------------------------------------------------------------------
    readonly property var installedFamilies: Qt.fontFamilies()
    function pickFamily(candidates) {
        for (let i = 0; i < candidates.length; ++i) {
            if (installedFamilies.indexOf(candidates[i]) >= 0)
                return candidates[i]
        }
        return candidates[candidates.length - 1]
    }
    readonly property string serifFamily: pickFamily(["Iowan Old Style", "Palatino Linotype", "Georgia", "Cambria", "serif"])
    readonly property string uiFamily: pickFamily(["Segoe UI Variable Text", "Segoe UI", "SF Pro Text", "Inter", "Noto Sans", "sans-serif"])
    readonly property string monoFamily: pickFamily(["Cascadia Mono", "Consolas", "SF Mono", "Menlo", "DejaVu Sans Mono", "monospace"])

    readonly property int fontXS: 11
    readonly property int fontS: 12
    readonly property int fontM: 13
    readonly property int fontBase: 14
    readonly property int fontL: 16
    readonly property int fontXL: 20
    readonly property int fontDisplay: 28
    readonly property int fontHero: 36

    // ------------------------------------------------------------------
    // Motion
    // ------------------------------------------------------------------
    readonly property int durationFast: 150
    readonly property int durationNormal: 200
    readonly property int durationSlow: 250
    readonly property int easing: Easing.OutCubic

    // ------------------------------------------------------------------
    // Book cloth colours for generated covers
    // ------------------------------------------------------------------
    readonly property var clothColors: ["#6E2B2B", "#2F4A3A", "#2C3A57", "#9A6B2A", "#2D5A5D",
                                        "#523552", "#4B5661", "#5D6334", "#87452A", "#3B3733",
                                        "#7A5A3A", "#34505F"]
    function hashString(s) {
        let h = 2166136261
        const str = String(s || "")
        for (let i = 0; i < str.length; ++i) {
            h ^= str.charCodeAt(i)
            h = Math.imul(h, 16777619) >>> 0
        }
        return h >>> 0
    }
    function clothColor(title) {
        return clothColors[hashString(title) % clothColors.length]
    }

    // ------------------------------------------------------------------
    // Colour helpers
    // ------------------------------------------------------------------
    function channel(c) {
        return c <= 0.03928 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4)
    }
    function luminance(c) {
        const col = Qt.color(c)
        return 0.2126 * channel(col.r) + 0.7152 * channel(col.g) + 0.0722 * channel(col.b)
    }
    function contrastRatio(a, b) {
        const la = luminance(a)
        const lb = luminance(b)
        return (Math.max(la, lb) + 0.05) / (Math.min(la, lb) + 0.05)
    }
    function alpha(c, a) {
        const col = Qt.color(c)
        return Qt.rgba(col.r, col.g, col.b, a)
    }
    function mix(a, b, t) {
        const ca = Qt.color(a)
        const cb = Qt.color(b)
        return Qt.rgba(ca.r + (cb.r - ca.r) * t, ca.g + (cb.g - ca.g) * t,
                       ca.b + (cb.b - ca.b) * t, ca.a + (cb.a - ca.a) * t)
    }

    function icon(name) { return "qrc:/flipx/icons/" + name + ".svg" }
}

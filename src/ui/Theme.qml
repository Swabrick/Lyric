pragma Singleton
import QtQuick

// Every colour, size and font the UI uses lives here, measured from the five
// design mockups (docs/ui-design). Screens never hard-code a value, so a
// design tweak is one edit in one place.
//
// Sizes are in device-independent pixels at the mockups' scale (the mockup
// screens are ~1220 px wide).
QtObject {
    id: theme

    // True while the window uses a translucent material (Mica / Acrylic): the
    // surfaces below then become see-through so the backdrop shows.
    property bool glass: false

    // ---- Surfaces (darkest to lightest) ----
    readonly property color windowBg: glass ? "transparent" : "#090C0F"      // behind everything
    readonly property color sidebarBg: glass ? Qt.rgba(0.043, 0.059, 0.067, 0.45) : "#0B0F11"
    readonly property color panelBg: glass ? Qt.rgba(0.055, 0.071, 0.082, 0.72) : "#0E1215"       // main content panels
    readonly property color sidePanelBg: glass ? Qt.rgba(0.063, 0.078, 0.082, 0.72) : "#101415"   // right-hand column panels
    readonly property color panelBorder: "#151A1C"
    readonly property color pill: "#1B1E1F"          // search field, inactive chips
    readonly property color pillHover: "#242729"
    readonly property color navActive: "#232424"     // selected sidebar row
    readonly property color navHover: "#161A1C"
    readonly property color hairline: "#1A1F21"      // dividers

    // ---- Accent (the warm peach of the mockups) ----
    readonly property color accent: "#E9D2C1"        // chip fill, icons, logo
    readonly property color accentBright: "#F8E3CF"  // active indicator
    readonly property color accentText: "#1B1716"      // text drawn on top of accent fills

    // ---- Text ----
    readonly property color textPrimary: "#F4F1EC"
    readonly property color textSecondary: "#B4B1AC"
    readonly property color textTertiary: "#8F9290"
    readonly property color textPlaceholder: "#8C8F90"

    // ---- Geometry ----
    readonly property int sidebarWidth: 211
    readonly property int topBarHeight: 63
    readonly property int searchHeight: 36
    readonly property int sidePanelWidth: 262
    readonly property int gutter: 14                 // gap between panels
    readonly property int windowMarginRight: 15
    readonly property int windowMarginBottom: 10
    readonly property int panelRadius: 14
    readonly property int rowRadius: 12
    readonly property int thumbRadius: 6
    readonly property int navItemWidth: 186
    readonly property int navItemHeight: 41
    readonly property int navItemSpacing: 3

    // ---- Typography ----
    readonly property string fontFamily: "Inter"
    readonly property int fontTitle: 24              // "Your Library"
    readonly property int fontSection: 16            // "Recently Played"
    readonly property int fontBody: 14                // nav labels
    readonly property int fontSmall: 12
    readonly property int fontCaption: 11

    // ---- Motion ----
    readonly property int hoverMs: 120
    readonly property int pageFadeMs: 160

    // Inter is bundled (fonts/, SIL OFL licence) so the type matches the
    // mockups on every machine instead of falling back to whatever is installed.
    property list<FontLoader> fontLoaders: [
        FontLoader { source: "fonts/Inter-Light.ttf" },
        FontLoader { source: "fonts/Inter-Regular.ttf" },
        FontLoader { source: "fonts/Inter-Medium.ttf" },
        FontLoader { source: "fonts/Inter-SemiBold.ttf" }
    ]
}

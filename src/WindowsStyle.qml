import QtQuick
// qmllint disable unused-imports
import QtQuick.Controls.FluentWinUI3
// qmllint enable unused-imports

// Loaded only on Windows. The import selects the Windows 11 look and makes
// windeployqt include the FluentWinUI3 plugin in the installer.
Item {
    id: root
    property var target
    property var theme

    // The shared window calls apply() after creating its controls. Palette
    // bindings keep the native colors live when the Windows theme changes.
    function apply() {}

    Binding {
        target: root.target
        property: "palette.window"
        value: root.theme ? root.theme.background : "#202020"
    }
    Binding {
        target: root.target
        property: "palette.windowText"
        value: root.theme ? root.theme.foreground : "#ffffff"
    }
    Binding {
        target: root.target
        property: "palette.highlight"
        value: root.theme ? root.theme.accent : "#0078d4"
    }
    Binding {
        target: root.target
        property: "palette.highlightedText"
        value: root.theme ? root.theme.accentForeground : "#ffffff"
    }
}

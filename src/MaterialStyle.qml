import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// Loaded only outside Windows. The shared UI uses runtime style selection;
// this component applies Omarchy's Material colors and rounding without
// forcing Material on the Windows build.
Item {
    id: root
    property var target
    property var theme

    function applyRounding(item, visited) {
        if (!item || visited.indexOf(item) >= 0)
            return;
        visited.push(item);
        if (item instanceof Button || item instanceof CheckBox)
            item.Material.roundedScale = theme.radius;
        if (item.contentItem !== undefined)
            applyRounding(item.contentItem, visited);
        const children = item.children !== undefined ? item.children : [];
        for (let i = 0; i < children.length; ++i)
            applyRounding(children[i], visited);
    }

    function apply() {
        if (!target || !theme)
            return;
        applyRounding(target, []);
    }

    Binding {
        target: root.target
        property: "Material.theme"
        value: root.theme ? (root.theme.light ? Material.Light : Material.Dark) : Material.Light
    }
    Binding {
        target: root.target
        property: "Material.accent"
        value: root.theme ? root.theme.accent : "#FFD60A"
    }
    Binding {
        target: root.target
        property: "Material.background"
        value: root.theme ? root.theme.background : "#0e0e10"
    }
    Binding {
        target: root.target
        property: "Material.foreground"
        value: root.theme ? root.theme.foreground : "#e6e6e9"
    }

    onTargetChanged: apply()
    onThemeChanged: {
        if (theme)
            theme.changed.connect(root.apply);
        apply();
    }
    Component.onCompleted: apply()
}

import QtQuick
import QtQuick.Controls

// A small mouse-driven nudge button. Shift divides the step by ten, so the
// same control covers coarse and fine adjustments without another mode.
MouseArea {
    id: root
    implicitWidth: 42
    implicitHeight: 34
    hoverEnabled: true
    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor

    property string text: ""
    property double amount: 0.1
    property string toolTip: qsTr("Click: 0.1 s; Shift+click: 0.01 s")

    signal triggered(double amount)

    onClicked: function(mouse) {
        if (!enabled)
            return;
        const divisor = (mouse.modifiers & Qt.ShiftModifier) !== 0 ? 10 : 1;
        triggered(amount / divisor);
    }

    Rectangle {
        anchors.fill: parent
        radius: Math.min(4, theme.radius)
        color: root.containsMouse ? theme.colors.selection : theme.background
        border.color: theme.colors.selection
        border.width: 1
        opacity: root.enabled ? 1 : 0.45
    }

    Label {
        anchors.centerIn: parent
        text: root.text
        color: root.enabled ? theme.foreground : theme.colors.muted
        font.bold: true
        font.pixelSize: 12
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    ToolTip.visible: root.containsMouse && root.enabled && root.toolTip !== ""
    ToolTip.text: root.toolTip
}

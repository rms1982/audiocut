import QtQuick

// A deliberately left-to-right timeline, including in right-to-left locales.
Item {
    id: root
    implicitHeight: 180
    LayoutMirroring.enabled: false

    property var peaks: []
    property double duration: 0
    property double viewStart: 0
    property double viewEnd: duration
    property double selectionStart: 0
    property double selectionEnd: 0
    property double position: 0
    property color accent: "#FFD60A"
    property color accentForeground: "black"
    property color foreground: "#e6e6e9"
    property color surface: "#0e0e10"
    property color muted: "#5c5c66"
    property color selectionColor: "#3a3a40"
    property int handleRadius: 0
    readonly property int handleWidth: 28

    signal seekRequested(double seconds)
    signal selectionRequested(double start, double end)
    signal gestureStarted()
    signal gestureEnded()

    function timeAt(x) {
        let span = Math.max(0.000001, viewEnd - viewStart);
        let fraction = width > 0 ? Math.max(0, Math.min(1, x / width)) : 0;
        return viewStart + fraction * span;
    }

    function xFor(seconds) {
        let span = Math.max(0.000001, viewEnd - viewStart);
        return (seconds - viewStart) / span * width;
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: {
            let ctx = getContext("2d");
            let w = width;
            let h = height;
            ctx.clearRect(0, 0, w, h);
            ctx.fillStyle = root.surface;
            ctx.fillRect(0, 0, w, h);
            if (w <= 0 || h <= 0 || root.duration <= 0)
                return;

            let span = Math.max(0.000001, root.viewEnd - root.viewStart);
            let startX = root.xFor(root.selectionStart);
            let endX = root.xFor(root.selectionEnd);
            ctx.globalAlpha = 0.45;
            ctx.fillStyle = root.selectionColor;
            ctx.fillRect(startX, 0, endX - startX, h);
            ctx.globalAlpha = 1;

            ctx.strokeStyle = root.muted;
            ctx.globalAlpha = 0.45;
            ctx.beginPath();
            ctx.moveTo(0, h / 2);
            ctx.lineTo(w, h / 2);
            ctx.stroke();
            ctx.globalAlpha = 1;

            let count = root.peaks.length;
            if (count > 0) {
                let bars = Math.max(1, Math.floor(w / 3));
                let barWidth = w / bars;
                for (let i = 0; i < bars; ++i) {
                    let t = root.viewStart + (i + 0.5) / bars * span;
                    let peakIndex = Math.max(0, Math.min(count - 1,
                        Math.floor(t / root.duration * count)));
                    let amplitude = Number(root.peaks[peakIndex]);
                    if (!isFinite(amplitude))
                        amplitude = 0;
                    let barHeight = Math.max(1, amplitude * (h - 20));
                    ctx.fillStyle = t >= root.selectionStart && t <= root.selectionEnd
                        ? root.accent : root.muted;
                    ctx.fillRect(i * barWidth, h / 2 - barHeight / 2,
                                 Math.max(1, barWidth - 1), barHeight);
                }
            }

            ctx.fillStyle = root.accent;
            ctx.fillRect(startX - 1, 0, 3, h);
            ctx.fillRect(endX - 2, 0, 3, h);
            ctx.fillStyle = root.foreground;
            ctx.fillRect(root.xFor(root.position) - 1, 0, 2, h);
        }
    }

    // These are visual handles below the single input area. Keeping input in
    // one MouseArea means the handle rectangles never interrupt a drag.
    Rectangle {
        id: startHandle
        objectName: "startHandle"
        z: 2
        width: root.handleWidth
        height: 30
        x: Math.max(0, Math.min(root.width - width, root.xFor(root.selectionStart) - width / 2))
        y: 6
        radius: Math.min(4, root.handleRadius)
        color: root.accent
        border.color: root.accentForeground
        border.width: 1
        opacity: root.enabled ? 1 : 0.45
        visible: root.duration > 0 && root.selectionStart >= root.viewStart && root.selectionStart <= root.viewEnd

        Text {
            anchors.centerIn: parent
            text: "IN"
            color: root.accentForeground
            font.bold: true
            font.pixelSize: 9
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    Rectangle {
        id: endHandle
        objectName: "endHandle"
        z: 2
        width: root.handleWidth
        height: 30
        x: Math.max(0, Math.min(root.width - width, root.xFor(root.selectionEnd) - width / 2))
        y: 6
        radius: Math.min(4, root.handleRadius)
        color: root.accent
        border.color: root.accentForeground
        border.width: 1
        opacity: root.enabled ? 1 : 0.45
        visible: root.duration > 0 && root.selectionEnd >= root.viewStart && root.selectionEnd <= root.viewEnd

        Text {
            anchors.centerIn: parent
            text: "OUT"
            color: root.accentForeground
            font.bold: true
            font.pixelSize: 9
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    MouseArea {
        id: mouseArea
        z: 10
        anchors.fill: parent
        enabled: root.enabled
        hoverEnabled: true
        cursorShape: {
            if (dragMode === "start" || dragMode === "end")
                return Qt.SizeHorCursor;
            if (containsMouse && root.duration > 0) {
                let startX = root.xFor(root.selectionStart);
                let endX = root.xFor(root.selectionEnd);
                if (Math.abs(mouseX - startX) <= 14 || Math.abs(mouseX - endX) <= 14)
                    return Qt.SizeHorCursor;
            }
            return Qt.PointingHandCursor;
        }

        property string dragMode: ""
        property double pressTime: 0
        property double pressX: 0
        property bool moved: false

        onPressed: function(mouse) {
            if (root.duration <= 0)
                return;
            pressX = mouse.x;
            pressTime = root.timeAt(mouse.x);
            moved = false;
            let startX = root.xFor(root.selectionStart);
            let endX = root.xFor(root.selectionEnd);
            if (Math.abs(mouse.x - startX) <= 14)
                dragMode = "start";
            else if (Math.abs(mouse.x - endX) <= 14)
                dragMode = "end";
            else
                dragMode = "";
            root.gestureStarted();
        }

        onPositionChanged: function(mouse) {
            // Hover only drives the cursor. Without this guard, merely moving
            // over the waveform would create or alter a selection.
            if (!pressed || root.duration <= 0)
                return;
            if (dragMode === "" && Math.abs(mouse.x - pressX) < 4)
                return;
            if (dragMode === "")
                dragMode = "new";
            moved = true;
            let t = root.timeAt(mouse.x);
            if (dragMode === "start")
                root.selectionRequested(t, root.selectionEnd);
            else if (dragMode === "end")
                root.selectionRequested(root.selectionStart, t);
            else
                root.selectionRequested(Math.min(pressTime, t), Math.max(pressTime, t));
        }

        onReleased: function(mouse) {
            if (!moved && dragMode === "")
                root.seekRequested(root.timeAt(mouse.x));
            dragMode = "";
            moved = false;
            root.gestureEnded();
        }

        onCanceled: {
            dragMode = "";
            moved = false;
            root.gestureEnded();
        }
    }

    onPeaksChanged: canvas.requestPaint()
    onDurationChanged: canvas.requestPaint()
    onViewStartChanged: canvas.requestPaint()
    onViewEndChanged: canvas.requestPaint()
    onSelectionStartChanged: canvas.requestPaint()
    onSelectionEndChanged: canvas.requestPaint()
    onPositionChanged: canvas.requestPaint()
    onAccentChanged: canvas.requestPaint()
    onForegroundChanged: canvas.requestPaint()
    onSurfaceChanged: canvas.requestPaint()
    onMutedChanged: canvas.requestPaint()
    onSelectionColorChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()
}

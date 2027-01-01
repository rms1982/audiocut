import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "Format.js" as Format

ApplicationWindow {
    id: win
    width: 1100
    height: 680
    minimumWidth: 800
    minimumHeight: 560
    visible: true
    title: backend.hasAudio ? "audiocut — " + backend.fileName : "audiocut"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool hasAudio: backend.hasAudio
    // Material popups stay visible during their close animation. Keep the
    // window's shortcuts disabled until that animation has completely finished.
    readonly property bool overlayOpen: help.visible || quitDialog.visible || openConfirm.visible
    readonly property bool editing: hasAudio && !backend.busy && !overlayOpen
    readonly property string statusText: noticeText !== "" ? noticeText : backend.status
    readonly property double selectionLength: Math.max(0, backend.selectionEnd - backend.selectionStart)
    readonly property double zoomPadding: Math.max(0.1, selectionLength * 0.15)
    readonly property double viewStart: zoomed && hasAudio ? Math.max(0, backend.selectionStart - zoomPadding) : 0
    readonly property double viewEnd: zoomed && hasAudio ? Math.min(backend.duration, backend.selectionEnd + zoomPadding) : backend.duration

    property bool zoomed: false
    property string noticeText: ""
    property bool quitting: false

    function showNotice(text) {
        noticeText = text;
        noticeTimer.restart();
    }

    function openAudio() {
        if (backend.busy)
            return;
        if (backend.dirty)
            openConfirm.open();
        else
            backend.openDialog();
    }

    function exportAudio() {
        if (backend.canExport && !backend.busy)
            backend.exportDialog();
    }

    function seekBy(seconds) {
        if (editing)
            backend.seek(backend.position + seconds);
    }

    function jumpPlayhead(seconds) {
        if (!editing)
            return;
        const target = Math.max(backend.selectionStart,
            Math.min(backend.selectionEnd, backend.position + seconds));
        backend.seek(target);
    }

    function nudgeStart(seconds) {
        if (!editing)
            return;
        backend.setSelectionStart(backend.selectionStart + seconds);
        backend.seek(backend.selectionStart);
    }

    function nudgeEnd(seconds) {
        if (!editing)
            return;
        backend.setSelectionEnd(backend.selectionEnd + seconds);
        backend.seek(backend.selectionEnd);
    }

    function requestQuit() {
        if (backend.dirty || backend.busy)
            quitDialog.open();
        else
            forceQuit();
    }

    function forceQuit() {
        quitting = true;
        win.close();
        Qt.quit();
    }

    function dialogButton(dialog, accept) {
        return dialog.standardButton(accept ? Dialog.Yes : Dialog.No);
    }

    function updateDialogButtons(dialog) {
        const yes = dialogButton(dialog, true);
        const no = dialogButton(dialog, false);
        if (yes)
            yes.highlighted = yes.activeFocus;
        if (no)
            no.highlighted = no.activeFocus;
    }

    function focusDialogButton(dialog, accept) {
        const button = dialogButton(dialog, accept);
        if (button) {
            button.forceActiveFocus();
            updateDialogButtons(dialog);
        }
    }

    function toggleDialogButton(dialog) {
        const yes = dialogButton(dialog, true);
        focusDialogButton(dialog, !(yes && yes.activeFocus));
    }

    function activateDialogButton(dialog) {
        const yes = dialogButton(dialog, true);
        if (yes && yes.activeFocus)
            dialog.accept();
        else
            dialog.reject();
    }

    function prepareDialog(dialog, acceptText, cancelText) {
        const yes = dialogButton(dialog, true);
        const no = dialogButton(dialog, false);
        if (yes) {
            yes.text = acceptText;
            yes.objectName = dialog.objectName + "Accept";
        }
        if (no) {
            no.text = cancelText;
            no.objectName = dialog.objectName + "Cancel";
        }
        // Escape and an accidental Enter must never discard work by default.
        focusDialogButton(dialog, false);
    }

    onClosing: (close) => {
        if (quitting)
            return;
        if (backend.dirty || backend.busy) {
            close.accepted = false;
            quitDialog.open();
        }
    }

    Shortcut { sequence: "Ctrl+O"; enabled: !overlayOpen && !backend.busy; onActivated: win.openAudio() }
    Shortcut { sequence: "Ctrl+S"; enabled: win.editing; onActivated: win.exportAudio() }
    Shortcut { sequence: "Space"; enabled: win.editing; onActivated: backend.togglePlay() }
    Shortcut { sequence: "I"; enabled: win.editing; onActivated: backend.setSelectionStart(backend.position) }
    Shortcut { sequence: "O"; enabled: win.editing; onActivated: backend.setSelectionEnd(backend.position) }
    Shortcut { sequence: "Left"; enabled: win.editing; onActivated: win.seekBy(-1) }
    Shortcut { sequence: "Right"; enabled: win.editing; onActivated: win.seekBy(1) }
    Shortcut { sequence: "Shift+Left"; enabled: win.editing; onActivated: win.seekBy(-5) }
    Shortcut { sequence: "Shift+Right"; enabled: win.editing; onActivated: win.seekBy(5) }
    Shortcut { sequence: "Home"; enabled: win.editing; onActivated: backend.seek(backend.selectionStart) }
    Shortcut { sequence: "End"; enabled: win.editing; onActivated: backend.seek(backend.selectionEnd) }
    Shortcut { sequence: "Z"; enabled: win.editing; autoRepeat: false; onActivated: win.zoomed = !win.zoomed }
    Shortcut { sequence: "Ctrl+Z"; enabled: win.editing && backend.canUndo; onActivated: backend.undo() }
    Shortcut { sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]; enabled: win.editing && backend.canRedo; onActivated: backend.redo() }
    Shortcut { sequence: "Q"; enabled: !overlayOpen; onActivated: win.requestQuit() }
    Shortcut {
        sequence: "?"
        enabled: !quitDialog.visible && !openConfirm.visible
        onActivated: help.opened ? help.close() : help.open()
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Button {
                    id: openButton
                    objectName: "openButton"
                    text: qsTr("Open audio")
                    enabled: !backend.busy && !win.overlayOpen
                    Material.roundedScale: theme.radius
                    onClicked: win.openAudio()
                }

                Label {
                    Layout.fillWidth: true
                    text: win.hasAudio ? backend.fileName : qsTr("No audio loaded")
                    elide: Text.ElideMiddle
                    color: win.hasAudio ? theme.foreground : theme.colors.muted
                }

                CheckBox {
                    id: preciseCheck
                    objectName: "preciseCheck"
                    text: qsTr("Precise cut (re-encode)")
                    checked: backend.precise
                    enabled: !backend.exporting
                    Material.roundedScale: theme.radius
                    onClicked: backend.precise = checked
                }

                Button {
                    id: exportButton
                    objectName: "exportButton"
                    text: qsTr("Export")
                    highlighted: true
                    enabled: backend.canExport && !win.overlayOpen
                    Material.roundedScale: theme.radius
                    onClicked: win.exportAudio()
                    contentItem: Label {
                        text: exportButton.text
                        font: exportButton.font
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: backend.precise
                    ? qsTr("Advanced mode: decoded and re-encoded for a sample-accurate cut.")
                    : qsTr("Fast mode: stream copy without re-encoding; the cut may snap to the nearest packet.")
                color: theme.colors.muted
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: theme.background
                border.color: theme.colors.selection
                border.width: 1
                radius: theme.radius
                clip: true

                Waveform {
                    id: waveform
                    objectName: "waveform"
                    anchors.fill: parent
                    visible: win.hasAudio
                    enabled: win.editing
                    handleRadius: theme.radius
                    peaks: backend.peaks
                    duration: backend.duration
                    viewStart: win.viewStart
                    viewEnd: win.viewEnd
                    selectionStart: backend.selectionStart
                    selectionEnd: backend.selectionEnd
                    position: backend.position
                    accent: theme.accent
                    accentForeground: theme.accentForeground
                    foreground: theme.foreground
                    surface: theme.background
                    muted: theme.colors.muted
                    selectionColor: theme.colors.selection
                    onSeekRequested: (seconds) => backend.seek(seconds)
                    onSelectionRequested: (start, end) => backend.setSelection(start, end)
                    onGestureStarted: backend.beginSelectionGesture()
                    onGestureEnded: backend.endSelectionGesture()
                }

                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 14
                    visible: !win.hasAudio && !backend.busy

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("Open an audio file to start trimming")
                        color: theme.colors.muted
                        font.pixelSize: 18
                    }
                    Button {
                        id: emptyOpenButton
                        Layout.alignment: Qt.AlignHCenter
                        objectName: "emptyOpenButton"
                        text: qsTr("Open audio")
                        highlighted: true
                        Material.roundedScale: theme.radius
                        onClicked: win.openAudio()
                        contentItem: Label {
                            text: emptyOpenButton.text
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                BusyIndicator {
                    anchors.centerIn: parent
                    running: backend.busy
                    visible: backend.busy
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Button {
                    id: goStartButton
                    objectName: "goStartButton"
                    text: "|←"
                    enabled: win.editing
                    Material.roundedScale: theme.radius
                    onClicked: backend.seek(backend.selectionStart)
                    HoverHandler { id: goStartHover }
                    ToolTip.visible: goStartHover.hovered && enabled
                    ToolTip.text: qsTr("Go to selection start")
                }

                Button {
                    id: stepBackButton
                    objectName: "stepBackButton"
                    Layout.preferredWidth: 64
                    leftPadding: 12
                    rightPadding: 12
                    text: "−1 s"
                    enabled: win.editing
                    Material.roundedScale: theme.radius
                    onClicked: win.jumpPlayhead(-1)
                }

                Button {
                    id: playButton
                    objectName: "playButton"
                    text: backend.playing ? qsTr("Pause") : qsTr("Play")
                    enabled: win.editing
                    Material.roundedScale: theme.radius
                    onClicked: backend.togglePlay()
                }

                Button {
                    id: stepForwardButton
                    objectName: "stepForwardButton"
                    Layout.preferredWidth: 64
                    leftPadding: 12
                    rightPadding: 12
                    text: "+1 s"
                    enabled: win.editing
                    Material.roundedScale: theme.radius
                    onClicked: win.jumpPlayhead(1)
                }

                Button {
                    id: goEndButton
                    objectName: "goEndButton"
                    text: "→|"
                    enabled: win.editing
                    Material.roundedScale: theme.radius
                    onClicked: backend.seek(backend.selectionEnd)
                    HoverHandler { id: goEndHover }
                    ToolTip.visible: goEndHover.hovered && enabled
                    ToolTip.text: qsTr("Go to selection end")
                }

                Label {
                    objectName: "positionLabel"
                    Layout.preferredWidth: 150
                    text: Format.precise(backend.position) + " / " + Format.time(backend.duration)
                    font.family: "monospace"
                    font.pixelSize: 13
                }

                Item { Layout.fillWidth: true }

                Label {
                    visible: win.zoomed
                    text: qsTr("Zoomed")
                    color: theme.accent
                    font.pixelSize: 12
                }
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 5
                columnSpacing: 8
                rowSpacing: 6

                Label {
                    text: qsTr("Start")
                    color: theme.colors.muted
                }
                NudgeButton {
                    id: startDownButton
                    objectName: "startDownButton"
                    text: "−"
                    amount: -0.1
                    enabled: win.editing
                    onTriggered: (delta) => win.nudgeStart(delta)
                }
                Label {
                    objectName: "startValueLabel"
                    Layout.preferredWidth: 90
                    text: Format.precise(backend.selectionStart)
                    horizontalAlignment: Text.AlignHCenter
                    font.family: "monospace"
                    font.pixelSize: 13
                }
                NudgeButton {
                    id: startUpButton
                    objectName: "startUpButton"
                    text: "+"
                    amount: 0.1
                    enabled: win.editing
                    onTriggered: (delta) => win.nudgeStart(delta)
                }
                Button {
                    id: markStartButton
                    objectName: "markStartButton"
                    Layout.fillWidth: true
                    text: qsTr("Mark start")
                    enabled: win.editing
                    Material.roundedScale: theme.radius
                    onClicked: backend.setSelectionStart(backend.position)
                }

                Label {
                    text: qsTr("End")
                    color: theme.colors.muted
                }
                NudgeButton {
                    id: endDownButton
                    objectName: "endDownButton"
                    text: "−"
                    amount: -0.1
                    enabled: win.editing
                    onTriggered: (delta) => win.nudgeEnd(delta)
                }
                Label {
                    objectName: "endValueLabel"
                    Layout.preferredWidth: 90
                    text: Format.precise(backend.selectionEnd)
                    horizontalAlignment: Text.AlignHCenter
                    font.family: "monospace"
                    font.pixelSize: 13
                }
                NudgeButton {
                    id: endUpButton
                    objectName: "endUpButton"
                    text: "+"
                    amount: 0.1
                    enabled: win.editing
                    onTriggered: (delta) => win.nudgeEnd(delta)
                }
                Button {
                    id: markEndButton
                    objectName: "markEndButton"
                    Layout.fillWidth: true
                    text: qsTr("Mark end")
                    enabled: win.editing
                    Material.roundedScale: theme.radius
                    onClicked: backend.setSelectionEnd(backend.position)
                }
            }

            Label {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                visible: text !== ""
                text: win.statusText
                color: win.noticeText !== "" ? theme.accent : theme.colors.muted
                font.pixelSize: 12
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            implicitWidth: 520
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Keyboard shortcuts")
                font.bold: true
                font.pixelSize: 17
                bottomPadding: 8
            }

            Repeater {
                model: [
                    { keys: "Space", action: qsTr("Play / pause the selection") },
                    { keys: "I / O", action: qsTr("Set selection start / end at the playhead") },
                    { keys: "← / →", action: qsTr("Move the playhead one second") },
                    { keys: "Shift + ← / →", action: qsTr("Move the playhead five seconds") },
                    { keys: "Home / End", action: qsTr("Jump to selection start / end") },
                    { keys: "Tab / Enter / Esc", action: qsTr("Navigate, confirm or cancel dialogs") },
                    { keys: "Q / K · O / K", action: qsTr("Confirm or keep editing in confirmation dialogs") },
                    { keys: "Z", action: qsTr("Zoom to the selection") },
                    { keys: "Ctrl+Z", action: qsTr("Undo (Ctrl+Shift+Z to redo)") },
                    { keys: "Ctrl+O", action: qsTr("Open an audio file") },
                    { keys: "Ctrl+S", action: qsTr("Export the selection") },
                    { keys: "Q", action: qsTr("Quit") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 18
                    Label {
                        Layout.preferredWidth: 140
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                        font.family: "monospace"
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.action
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }

    Dialog {
        id: quitDialog
        objectName: "quitDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: backend.exporting ? qsTr("Exporting") : backend.loading ? qsTr("Reading audio…") : qsTr("Unexported selection")
        standardButtons: Dialog.Yes | Dialog.No
        focus: true
        onOpened: win.prepareDialog(quitDialog, qsTr("Quit"), qsTr("Keep editing"))
        onAccepted: win.forceQuit()
        Connections {
            target: quitDialog.standardButton(Dialog.Yes)
            function onActiveFocusChanged() { win.updateDialogButtons(quitDialog); }
        }
        Connections {
            target: quitDialog.standardButton(Dialog.No)
            function onActiveFocusChanged() { win.updateDialogButtons(quitDialog); }
        }
        Shortcut { sequence: "Q"; enabled: quitDialog.opened; onActivated: quitDialog.accept() }
        Shortcut { sequence: "K"; enabled: quitDialog.opened; onActivated: quitDialog.reject() }
        Shortcut { sequence: "Escape"; enabled: quitDialog.opened; onActivated: quitDialog.reject() }
        Shortcut { sequence: "Left"; enabled: quitDialog.opened; onActivated: win.focusDialogButton(quitDialog, false) }
        Shortcut { sequence: "Right"; enabled: quitDialog.opened; onActivated: win.focusDialogButton(quitDialog, true) }
        Shortcut { sequences: ["Tab", "Shift+Tab"]; enabled: quitDialog.opened; onActivated: win.toggleDialogButton(quitDialog) }
        Shortcut { sequences: ["Return", "Enter", "Space"]; enabled: quitDialog.opened; autoRepeat: false; onActivated: win.activateDialogButton(quitDialog) }
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        ColumnLayout {
            implicitWidth: 380
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: backend.exporting
                    ? qsTr("The export is still running. The window will close while audiocut finishes it in the background. Continue?")
                    : backend.loading
                        ? qsTr("Audiocut is still reading the audio. Quit anyway?")
                        : qsTr("The selection has not been exported. Quit anyway?")
            }
        }
    }

    Dialog {
        id: openConfirm
        objectName: "openConfirm"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Unexported selection")
        standardButtons: Dialog.Yes | Dialog.No
        focus: true
        onOpened: win.prepareDialog(openConfirm, qsTr("Open audio"), qsTr("Keep editing"))
        onAccepted: backend.openDialog()
        Connections {
            target: openConfirm.standardButton(Dialog.Yes)
            function onActiveFocusChanged() { win.updateDialogButtons(openConfirm); }
        }
        Connections {
            target: openConfirm.standardButton(Dialog.No)
            function onActiveFocusChanged() { win.updateDialogButtons(openConfirm); }
        }
        Shortcut { sequence: "O"; enabled: openConfirm.opened; onActivated: openConfirm.accept() }
        Shortcut { sequence: "K"; enabled: openConfirm.opened; onActivated: openConfirm.reject() }
        Shortcut { sequence: "Escape"; enabled: openConfirm.opened; onActivated: openConfirm.reject() }
        Shortcut { sequence: "Left"; enabled: openConfirm.opened; onActivated: win.focusDialogButton(openConfirm, false) }
        Shortcut { sequence: "Right"; enabled: openConfirm.opened; onActivated: win.focusDialogButton(openConfirm, true) }
        Shortcut { sequences: ["Tab", "Shift+Tab"]; enabled: openConfirm.opened; onActivated: win.toggleDialogButton(openConfirm) }
        Shortcut { sequences: ["Return", "Enter", "Space"]; enabled: openConfirm.opened; autoRepeat: false; onActivated: win.activateDialogButton(openConfirm) }
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        ColumnLayout {
            implicitWidth: 380
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Open another file and discard this selection?")
            }
        }
    }

    Timer {
        id: noticeTimer
        interval: 6000
        repeat: false
        onTriggered: win.noticeText = ""
    }

    Connections {
        target: backend
        function onLoadError(message) {
            win.showNotice(qsTr("Cannot open audio: %1").arg(message));
        }
        function onExportDone(path) {
            win.showNotice(qsTr("Saved %1").arg(path));
        }
        function onExportFailed(message) {
            win.showNotice(qsTr("Export failed: %1").arg(message));
        }
        function onDialogError(message) {
            win.showNotice(message);
        }
        function onChanged() {
            if (!backend.hasAudio)
                win.zoomed = false;
        }
    }
}

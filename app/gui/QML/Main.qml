import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1440
    height: 900
    minimumWidth: 1050
    minimumHeight: 700
    visible: true
    title: (emu.assemblyFilePath.length > 0
            ? emu.assemblyFilePath.slice(Math.max(emu.assemblyFilePath.lastIndexOf("/"),
                                                   emu.assemblyFilePath.lastIndexOf("\\")) + 1)
            : "Untitled") +
           ((sourceDirty || emu.assemblyFilePath.length === 0) ? " *" : "") +
           " | AETHER-16"
    color: theme.background

    QtObject {
        id: theme
        readonly property color background: "#0b1120"
        readonly property color panel: "#111a2b"
        readonly property color panelRaised: "#17243a"
        readonly property color editor: "#0c1424"
        readonly property color border: "#293750"
        readonly property color text: "#e6edf7"
        readonly property color muted: "#98a8bf"
        readonly property color accent: "#38bdf8"
        readonly property color accentPressed: "#0284c7"
        readonly property color green: "#34d399"
        readonly property color red: "#fb7185"
    }

    readonly property var presets: [
        {
            name: "Fibonacci loop",
            code: "; Fibonacci sequence in AETHER-16\n" +
                  ".equ COUNT, 6\n\n" +
                  "MOV R0, 0       ; previous value\n" +
                  "MOV R1, 1       ; current value\n" +
                  "MOV R2, COUNT   ; loop counter\n\n" +
                  "loop:\n" +
                  "    MOV R3, R0\n" +
                  "    ADD R3, R1\n" +
                  "    MOV R0, R1\n" +
                  "    MOV R1, R3\n" +
                  "    DEC R2\n" +
                  "    JNZ loop\n" +
                  "    HALT\n"
        },
        {
            name: "RAM read and write",
            code: "; Store and load values in RAM (0x8000-0xEFFF)\n" +
                  ".equ RAM_BASE, 0x8000\n\n" +
                  "MOV R0, RAM_BASE\n" +
                  "MOV R1, 0x1234\n" +
                  "STORE [R0], R1\n" +
                  "LOAD R2, [R0]\n" +
                  "ADD R2, 10\n" +
                  "HALT\n"
        },
        {
            name: "Stack and subroutine",
            code: "; Push/Pop and CALL/RET demonstration\n" +
                  "MOV R0, 25\n" +
                  "MOV R1, 17\n" +
                  "CALL add_pair\n" +
                  "HALT\n\n" +
                  "add_pair:\n" +
                  "    PUSH R1\n" +
                  "    ADD R0, R1\n" +
                  "    POP R1\n" +
                  "    RET\n"
        },
        {
            name: "Flash write protection",
            code: "; A write to Flash should raise a bus fault\n" +
                  "MOV R0, 0x0100\n" +
                  "MOV R1, 0xABCD\n" +
                  "STORE [R0], R1\n" +
                  "HALT\n"
        }
    ]

    property int memStartAddr: 0x0000
    property int memLength: 256
    property string memoryDumpText: ""
    property bool assembleAfterSave: false
    property bool sourceSyncing: false
    property bool sourceDirty: false
    property string pendingAction: ""
    property string actionAfterSave: ""
    property int pendingPresetIndex: -1
    property int editorFontSize: 17

    function refreshMemoryView() {
        memoryDumpText = emu.readMemoryHex(memStartAddr, memLength)
    }

    function setEditorSource(source) {
        sourceSyncing = true
        editor.text = source
        sourceSyncing = false
        sourceDirty = false
    }

    function applyPreset(index) {
        const source = presets[index].code
        emu.newAssemblySource(source)
        setEditorSource(emu.assemblySource)
        presetBox.currentIndex = index
    }

    function requestPendingAction(action) {
        pendingAction = action
        if (sourceDirty)
            unsavedChangesDialog.open()
        else
            performPendingAction(action)
    }

    function performPendingAction(action) {
        pendingAction = ""
        if (action === "new") {
            emu.newAssemblySource("")
            setEditorSource("")
            presetBox.currentIndex = -1
        } else if (action === "openAssembly") {
            if (emu.openAssemblyFileDialog()) {
                setEditorSource(emu.assemblySource)
                presetBox.currentIndex = -1
            }
        } else if (action === "preset" && pendingPresetIndex >= 0) {
            applyPreset(pendingPresetIndex)
            pendingPresetIndex = -1
        }
    }

    function saveThroughDialog() {
        const shouldAssemble = assembleAfterSave
        const action = actionAfterSave
        assembleAfterSave = false
        actionAfterSave = ""
        if (!emu.saveAssemblyFileDialog(editor.text)) {
            pendingPresetIndex = -1
            return
        }
        sourceDirty = false
        if (shouldAssemble)
            assembleProgram()
        else if (action.length > 0)
            performPendingAction(action)
    }

    function saveAndContinue() {
        const action = pendingAction
        if (emu.assemblyFilePath.length === 0) {
            actionAfterSave = action
            pendingAction = ""
            unsavedChangesDialog.close()
            saveThroughDialog()
            return
        }
        if (emu.saveAssemblyFile(editor.text)) {
            sourceDirty = false
            unsavedChangesDialog.close()
            performPendingAction(action)
        }
    }

    function assembleProgram() {
        if (emu.assemblyFilePath.length === 0) {
            assembleAfterSave = true
            saveThroughDialog()
            return
        }
        if (!emu.saveAssemblyFile(editor.text))
            return
        sourceDirty = false
        if (emu.assembleAndLoad(editor.text))
            refreshMemoryView()
    }

    function saveSource() {
        if (emu.assemblyFilePath.length === 0) {
            assembleAfterSave = false
            saveThroughDialog()
            return
        }
        if (emu.saveAssemblyFile(editor.text))
            sourceDirty = false
    }

    function saveSourceAs() {
        assembleAfterSave = false
        actionAfterSave = ""
        saveThroughDialog()
    }

    function parseNumber(text) {
        const value = text.trim()
        return value.length === 0 ? NaN : Number(value)
    }

    function adjustEditorFont(delta) {
        editorFontSize = Math.max(12, Math.min(26, editorFontSize + delta))
    }

    Component.onCompleted: {
        applyPreset(0)
        refreshMemoryView()
    }

    Connections {
        target: emu
        function onStateChanged() {
            refreshMemoryView()
        }
    }

    Shortcut {
        sequence: "Ctrl+N"
        context: Qt.WindowShortcut
        onActivated: win.requestPendingAction("new")
    }
    Shortcut {
        sequence: "Ctrl+O"
        context: Qt.WindowShortcut
        onActivated: win.requestPendingAction("openAssembly")
    }
    Shortcut {
        sequence: "Ctrl+S"
        context: Qt.WindowShortcut
        onActivated: win.saveSource()
    }
    Shortcut {
        sequence: "Ctrl+Shift+S"
        context: Qt.WindowShortcut
        onActivated: win.saveSourceAs()
    }
    Shortcut {
        sequence: "Ctrl+Return"
        context: Qt.WindowShortcut
        onActivated: win.assembleProgram()
    }
    Shortcut {
        sequence: "F5"
        context: Qt.WindowShortcut
        onActivated: emu.runProgram(100000)
    }
    Shortcut {
        sequence: "F10"
        context: Qt.WindowShortcut
        onActivated: emu.stepInstruction()
    }

    Dialog {
        id: unsavedChangesDialog
        title: "Unsaved changes"
        modal: true
        width: 420
        padding: 18
        background: Rectangle {
            color: theme.panel
            border.color: theme.border
            radius: 10
        }
        contentItem: Text {
            text: "Save your changes before continuing?"
            color: theme.text
            font.pixelSize: 14
            wrapMode: Text.WordWrap
        }
        footer: RowLayout {
            spacing: 8
            Item { Layout.fillWidth: true }
            Button {
                text: "Cancel"
                onClicked: {
                    win.pendingAction = ""
                    win.pendingPresetIndex = -1
                    unsavedChangesDialog.close()
                }
            }
            Button {
                text: "Discard"
                onClicked: {
                    const action = win.pendingAction
                    win.pendingAction = ""
                    unsavedChangesDialog.close()
                    win.performPendingAction(action)
                }
            }
            Button {
                text: "Save"
                highlighted: true
                onClicked: win.saveAndContinue()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 66
            radius: 10
            color: theme.panel
            border.color: theme.border

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12

                Rectangle {
                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 40
                    radius: 9
                    color: "#12344a"
                    border.color: "#1c6685"

                    Text {
                        anchors.centerIn: parent
                        text: "A16"
                        color: theme.accent
                        font.bold: true
                        font.pixelSize: 15
                    }
                }

                Column {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: "AETHER-16"
                        color: theme.text
                        font.bold: true
                        font.pixelSize: 18
                    }
                    Text {
                        text: "Assembly editor  /  CPU debugger  /  memory playground"
                        color: theme.muted
                        font.pixelSize: 11
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 100
                    Layout.preferredHeight: 30
                    radius: 15
                    color: emu.hasFault ? "#3d1c2a" : (emu.halted ? "#12352f" : "#142b48")
                    border.color: emu.hasFault ? "#7f3347" : (emu.halted ? "#276653" : "#285477")

                    Row {
                        anchors.centerIn: parent
                        spacing: 7
                        Rectangle {
                            width: 7
                            height: 7
                            radius: 4
                            anchors.verticalCenter: parent.verticalCenter
                            color: emu.hasFault ? theme.red : (emu.halted ? theme.green : theme.accent)
                        }
                        Text {
                            text: emu.hasFault ? "FAULT" : (emu.halted ? "HALTED" : "READY")
                            color: emu.hasFault ? theme.red : (emu.halted ? theme.green : theme.accent)
                            font.bold: true
                            font.pixelSize: 11
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 94
            radius: 10
            color: theme.panel
            border.color: theme.border

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: "START"
                        color: theme.muted
                        font.bold: true
                        font.pixelSize: 10
                    }

                    ComboBox {
                        id: presetBox
                        Layout.preferredWidth: 220
                        model: win.presets.map(preset => preset.name)
                        onActivated: index => {
                            win.pendingPresetIndex = index
                            win.requestPendingAction("preset")
                        }

                        contentItem: Text {
                            leftPadding: 10
                            rightPadding: 26
                            text: presetBox.displayText
                            color: theme.text
                            font.pixelSize: 12
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                        indicator: Text {
                            x: presetBox.width - width - 10
                            y: (presetBox.height - height) / 2
                            text: "v"
                            color: theme.muted
                            font.pixelSize: 12
                        }
                        background: Rectangle {
                            radius: 6
                            color: theme.panelRaised
                            border.color: presetBox.activeFocus ? theme.accent : theme.border
                        }
                        delegate: ItemDelegate {
                            width: presetBox.width
                            contentItem: Text {
                                text: modelData
                                color: theme.text
                                font.pixelSize: 12
                                verticalAlignment: Text.AlignVCenter
                            }
                            background: Rectangle {
                                color: highlighted ? "#20334e" : theme.panel
                            }
                        }
                        popup: Popup {
                            y: presetBox.height
                            width: presetBox.width
                            padding: 4
                            contentItem: ListView {
                                clip: true
                                implicitHeight: contentHeight
                                model: presetBox.popup.visible ? presetBox.delegateModel : null
                                currentIndex: presetBox.highlightedIndex
                            }
                            background: Rectangle {
                                color: theme.panel
                                border.color: theme.border
                                radius: 7
                            }
                        }
                    }

                    Button {
                        text: "New"
                        onClicked: win.requestPendingAction("new")
                        contentItem: Text {
                            text: parent.text
                            color: theme.text
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                            border.color: theme.border
                        }
                    }

                    Button {
                        text: "Open .asm"
                        onClicked: win.requestPendingAction("openAssembly")
                        contentItem: Text {
                            text: parent.text
                            color: theme.text
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                            border.color: theme.border
                        }
                    }

                    Button {
                        text: "Save"
                        onClicked: win.saveSource()
                        contentItem: Text {
                            text: parent.text
                            color: theme.text
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                            border.color: theme.border
                        }
                    }

                    Button {
                        text: "Save As"
                        onClicked: win.saveSourceAs()
                        contentItem: Text {
                            text: parent.text
                            color: theme.text
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                            border.color: theme.border
                        }
                    }

                    Button {
                        text: "Open .aex"
                        onClicked: emu.openAexFileDialog()
                        contentItem: Text {
                            text: parent.text
                            color: theme.text
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                            border.color: theme.border
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Text {
                        text: "Ctrl+S save   Ctrl+Enter build   F10 step   F5 run"
                        color: theme.muted
                        font.family: "Monospace"
                        font.pixelSize: 9
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 7

                    Button {
                        text: "Assemble & Load"
                        highlighted: true
                        onClicked: win.assembleProgram()
                        contentItem: Text {
                            text: parent.text
                            color: "#071522"
                            font.bold: true
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? theme.accentPressed : (parent.hovered ? "#7dd3fc" : theme.accent)
                        }
                    }
                    Button {
                        text: "Step"
                        onClicked: emu.stepInstruction()
                        contentItem: Text {
                            text: parent.text
                            color: theme.text
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                            border.color: theme.border
                        }
                    }
                    Button {
                        text: "Run"
                        onClicked: emu.runProgram(100000)
                        contentItem: Text {
                            text: parent.text
                            color: theme.text
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                            border.color: theme.border
                        }
                    }
                    Button {
                        text: "Reset CPU"
                        onClicked: emu.resetCpu()
                        contentItem: Text {
                            text: parent.text
                            color: theme.text
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                            border.color: theme.border
                        }
                    }
                    Button {
                        text: "Reset All"
                        onClicked: emu.resetAll()
                        contentItem: Text {
                            text: parent.text
                            color: theme.muted
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                            border.color: theme.border
                        }
                    }

                    Item { Layout.fillWidth: true }
                }
            }
        }

        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            handle: Rectangle {
                implicitWidth: 8
                color: "transparent"
            }

            Rectangle {
                SplitView.preferredWidth: 600
                SplitView.minimumWidth: 380
                color: "transparent"

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 10

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 10
                        color: theme.panel
                        border.color: theme.border
                        clip: true

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 10

                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    text: "Assembly editor"
                                    color: theme.text
                                    font.bold: true
                                    font.pixelSize: 15
                                }
                                Text {
                                    Layout.preferredWidth: 300
                                    text: (emu.assemblyFilePath.length > 0
                                          ? emu.assemblyFilePath : "UNSAVED SOURCE") +
                                          (editor.text !== emu.assemblySource ? "  •  MODIFIED" : "")
                                    color: editor.text !== emu.assemblySource ? theme.accent : theme.muted
                                    font.family: "Monospace"
                                    font.bold: true
                                    font.pixelSize: 10
                                    elide: Text.ElideMiddle
                                }
                                Button {
                                    text: "A-"
                                    onClicked: win.adjustEditorFont(-1)
                                    contentItem: Text {
                                        text: parent.text
                                        color: theme.text
                                        font.pixelSize: 11
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    background: Rectangle {
                                        radius: 5
                                        color: parent.hovered ? "#1c2b43" : theme.panelRaised
                                        border.color: theme.border
                                    }
                                }
                                Button {
                                    text: "A+"
                                    onClicked: win.adjustEditorFont(1)
                                    contentItem: Text {
                                        text: parent.text
                                        color: theme.text
                                        font.pixelSize: 11
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    background: Rectangle {
                                        radius: 5
                                        color: parent.hovered ? "#1c2b43" : theme.panelRaised
                                        border.color: theme.border
                                    }
                                }
                            }
                            Text {
                                text: "Edit a sample or write a program, then assemble it into Flash."
                                color: theme.muted
                                font.pixelSize: 11
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                radius: 7
                                color: theme.editor
                                border.color: "#26354d"
                                clip: true

                                ScrollView {
                                    id: editorScroll
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    clip: true
                                    ScrollBar.horizontal.policy: ScrollBar.AsNeeded
                                    ScrollBar.vertical.policy: ScrollBar.AsNeeded

                                    TextArea {
                                        id: editor
                                        text: ""
                                        width: editorScroll.availableWidth
                                        height: Math.max(editorScroll.availableHeight,
                                                         contentHeight + topPadding + bottomPadding)
                                        placeholderText: "; Write AETHER-16 assembly here..."
                                        font.family: "Monospace"
                                        font.pixelSize: win.editorFontSize
                                        color: "#dce8f8"
                                        selectionColor: "#245477"
                                        selectedTextColor: "#ffffff"
                                        placeholderTextColor: "#64748b"
                                        wrapMode: TextEdit.NoWrap
                                        selectByMouse: true
                                        persistentSelection: true
                                        tabStopDistance: 32
                                        padding: 10
                                        background: Rectangle { color: "transparent" }

                                        onTextChanged: {
                                            if (!win.sourceSyncing)
                                                win.sourceDirty = text !== emu.assemblySource
                                        }

                                        Keys.onPressed: function(event) {
                                            if (event.key === Qt.Key_Tab && !event.modifiers) {
                                                insert(cursorPosition, "    ")
                                                event.accepted = true
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 142
                        radius: 10
                        color: theme.panel
                        border.color: theme.border

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    text: "Assembler diagnostics"
                                    color: theme.text
                                    font.bold: true
                                    font.pixelSize: 13
                                }
                                Text {
                                    text: emu.diagnostics.length.toString()
                                    color: emu.diagnostics.length > 0 ? theme.red : theme.green
                                    font.bold: true
                                    font.family: "Monospace"
                                    font.pixelSize: 12
                                }
                            }

                            ListView {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                model: emu.diagnostics
                                delegate: Text {
                                    width: ListView.view.width
                                    text: modelData.file + ":" + modelData.line + ":" +
                                          modelData.column + "  " + modelData.message
                                    color: theme.red
                                    font.family: "Monospace"
                                    font.pixelSize: 11
                                    wrapMode: Text.Wrap
                                }
                                Text {
                                    anchors.centerIn: parent
                                    visible: emu.diagnostics.length === 0
                                    text: "No diagnostics. Your source is ready to assemble."
                                    color: theme.muted
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                SplitView.preferredWidth: 610
                SplitView.minimumWidth: 400
                SplitView.fillWidth: true
                color: "transparent"

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 10

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 110
                        radius: 10
                        color: theme.panel
                        border.color: theme.border

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            Text {
                                text: "CPU state"
                                color: theme.text
                                font.bold: true
                                font.pixelSize: 13
                            }

                            GridLayout {
                                Layout.fillWidth: true
                                columns: 4
                                columnSpacing: 8
                                rowSpacing: 5

                                Text { text: "PC"; color: theme.muted; font.pixelSize: 11 }
                                Text { text: emu.pcHex; color: theme.accent; font.family: "Monospace"; font.bold: true; font.pixelSize: 12 }
                                Text { text: "SP"; color: theme.muted; font.pixelSize: 11 }
                                Text { text: emu.spHex; color: theme.text; font.family: "Monospace"; font.pixelSize: 12 }

                                Text { text: "FLAGS"; color: theme.muted; font.pixelSize: 11 }
                                Text { text: emu.flagsSummary; color: theme.text; font.family: "Monospace"; font.pixelSize: 11 }
                                Text { text: "CYCLES"; color: theme.muted; font.pixelSize: 11 }
                                Text { text: emu.cycles.toString(); color: theme.text; font.family: "Monospace"; font.pixelSize: 11 }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 190
                        radius: 10
                        color: theme.panel
                        border.color: theme.border

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    text: "Registers"
                                    color: theme.text
                                    font.bold: true
                                    font.pixelSize: 13
                                }
                                Text {
                                    text: "R00-R15"
                                    color: theme.muted
                                    font.family: "Monospace"
                                    font.pixelSize: 10
                                }
                            }

                            GridView {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                cellWidth: Math.floor(width / 4)
                                cellHeight: 38
                                model: emu.registers

                                delegate: Rectangle {
                                    width: GridView.view.cellWidth - 6
                                    height: 33
                                    radius: 6
                                    color: theme.panelRaised
                                    border.color: "#263750"

                                    Row {
                                        anchors.centerIn: parent
                                        spacing: 6
                                        Text {
                                            text: modelData.name
                                            color: theme.muted
                                            font.bold: true
                                            font.family: "Monospace"
                                            font.pixelSize: 10
                                        }
                                        Text {
                                            text: modelData.hex
                                            color: theme.text
                                            font.family: "Monospace"
                                            font.pixelSize: 10
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 10
                        color: theme.panel
                        border.color: theme.border

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    text: "Memory"
                                    color: theme.text
                                    font.bold: true
                                    font.pixelSize: 13
                                }
                                Text {
                                    text: "64 KiB address space"
                                    color: theme.muted
                                    font.pixelSize: 10
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                Repeater {
                                    model: [
                                        { label: "Flash", address: 0x0000 },
                                        { label: "RAM", address: 0x8000 },
                                        { label: "Stack", address: 0xEF80 },
                                        { label: "MMIO", address: 0xF000 }
                                    ]
                                    delegate: Button {
                                        Layout.fillWidth: true
                                        text: modelData.label
                                        onClicked: {
                                            win.memStartAddr = modelData.address
                                            win.refreshMemoryView()
                                        }
                                        contentItem: Text {
                                            text: parent.text
                                            color: theme.text
                                            font.pixelSize: 10
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                        background: Rectangle {
                                            radius: 5
                                            color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                                            border.color: theme.border
                                        }
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                TextField {
                                    id: pokeAddrField
                                    Layout.fillWidth: true
                                    placeholderText: "RAM address (e.g. 0x8000)"
                                    font.family: "Monospace"
                                    font.pixelSize: 11
                                    color: theme.text
                                    placeholderTextColor: theme.muted
                                    selectByMouse: true
                                    background: Rectangle {
                                        radius: 5
                                        color: theme.editor
                                        border.color: pokeAddrField.activeFocus ? theme.accent : theme.border
                                    }
                                }
                                TextField {
                                    id: pokeValField
                                    Layout.preferredWidth: 120
                                    placeholderText: "Byte (0x42)"
                                    font.family: "Monospace"
                                    font.pixelSize: 11
                                    color: theme.text
                                    placeholderTextColor: theme.muted
                                    selectByMouse: true
                                    background: Rectangle {
                                        radius: 5
                                        color: theme.editor
                                        border.color: pokeValField.activeFocus ? theme.accent : theme.border
                                    }
                                }
                                Button {
                                    text: "Write"
                                    onClicked: {
                                        const address = win.parseNumber(pokeAddrField.text)
                                        const value = win.parseNumber(pokeValField.text)
                                        if (!isNaN(address) && !isNaN(value))
                                            emu.writeRamByte(address, value)
                                    }
                                    contentItem: Text {
                                        text: parent.text
                                        color: theme.text
                                        font.pixelSize: 11
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    background: Rectangle {
                                        radius: 5
                                        color: parent.down ? "#253650" : (parent.hovered ? "#1c2b43" : theme.panelRaised)
                                        border.color: theme.border
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                radius: 6
                                color: theme.editor
                                border.color: "#26354d"
                                clip: true

                                ScrollView {
                                    id: memoryScroll
                                    anchors.fill: parent
                                    anchors.margins: 7
                                    clip: true
                                    ScrollBar.horizontal.policy: ScrollBar.AsNeeded
                                    ScrollBar.vertical.policy: ScrollBar.AsNeeded

                                    TextArea {
                                        width: memoryScroll.availableWidth
                                        height: Math.max(memoryScroll.availableHeight,
                                                         contentHeight + topPadding + bottomPadding)
                                        text: win.memoryDumpText
                                        readOnly: true
                                        selectByMouse: true
                                        font.family: "Monospace"
                                        font.pixelSize: 11
                                        color: "#b9d7f5"
                                        selectedTextColor: "#ffffff"
                                        selectionColor: "#245477"
                                        wrapMode: TextEdit.NoWrap
                                        padding: 4
                                        background: Rectangle { color: "transparent" }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            radius: 7
            color: theme.panel
            border.color: theme.border

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 8

                Rectangle {
                    width: 6
                    height: 6
                    radius: 3
                    color: emu.hasFault ? theme.red : (emu.halted ? theme.green : theme.accent)
                }
                Text {
                    Layout.fillWidth: true
                    text: emu.statusText
                    color: emu.hasFault ? theme.red : theme.muted
                    font.family: "Monospace"
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
                Text {
                    text: "AETHER-16"
                    color: "#64748b"
                    font.bold: true
                    font.pixelSize: 9
                }
            }
        }
    }
}

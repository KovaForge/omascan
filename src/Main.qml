import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1180
    height: 760
    minimumWidth: 820
    minimumHeight: 540
    visible: true
    title: "OmaScan"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool typing: l1Field.activeFocus || l2Field.activeFocus || l3Field.activeFocus
                                   || l4Field.activeFocus || titleField.activeFocus
                                   || priceField.activeFocus || folderField.activeFocus

    Shortcut { sequence: "F1"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Space"; enabled: !win.typing && !backend.busy; onActivated: backend.scanPage() }
    Shortcut { sequence: "R"; enabled: !win.typing && backend.pageCount > 0; onActivated: backend.rotateCurrent(90) }
    Shortcut { sequence: "Shift+R"; enabled: !win.typing && backend.pageCount > 0; onActivated: backend.rotateCurrent(-90) }
    Shortcut { sequence: "C"; enabled: !win.typing && backend.pageCount > 0; onActivated: backend.autoCropCurrent() }
    Shortcut { sequence: "A"; enabled: !win.typing && backend.pageCount > 0 && !backend.busy; onActivated: backend.runAiTriage() }
    Shortcut { sequence: "Delete"; enabled: !win.typing && backend.pageCount > 0; onActivated: backend.removeCurrentPage() }
    Shortcut { sequence: "Ctrl+S"; enabled: backend.pageCount > 0 && !backend.busy; onActivated: backend.approveAndSave() }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // Left rail: page strip + scanner controls.
            Rectangle {
                Layout.preferredWidth: 196
                Layout.fillHeight: true
                color: theme.colors.lighter_background || theme.background

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("%Ln pages", "", backend.pageCount)
                            font.pixelSize: 15
                            font.bold: true
                        }
                        Label {
                            text: backend.dpi + " DPI"
                            font.pixelSize: 11
                            color: theme.colors.muted || theme.foreground
                        }
                    }

                    Button {
                        id: scanButton
                        objectName: "scanButton"
                        Layout.fillWidth: true
                        text: backend.busy ? qsTr("Working...") : qsTr("Scan Page")
                        enabled: !backend.busy
                        highlighted: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.scanPage()
                        contentItem: Label {
                            text: scanButton.text
                            font: scanButton.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: backend.scannerDevice.length > 0 ? backend.scannerDevice : qsTr("No scanner detected")
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                        color: theme.colors.muted || theme.foreground
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: theme.colors.selection || theme.foreground
                        opacity: 0.35
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ListView {
                            id: pageList
                            objectName: "pageList"
                            anchors.fill: parent
                            clip: true
                            spacing: 8
                            model: backend.pages
                            currentIndex: backend.currentIndex

                            delegate: Rectangle {
                                required property int index
                                required property var modelData
                                width: ListView.view.width
                                height: 116
                                radius: Math.min(4, theme.radius)
                                color: index === backend.currentIndex
                                       ? (theme.colors.selection || theme.accent)
                                       : "transparent"
                                border.color: index === backend.currentIndex
                                              ? theme.accent
                                              : (theme.colors.selection || "transparent")
                                border.width: 1

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 6
                                    spacing: 4

                                    Image {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        source: modelData.previewUrl
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                        cache: false
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        font.pixelSize: 11
                                        text: qsTr("Page %1").arg(index + 1)
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: backend.currentIndex = index
                                }
                            }
                        }

                        Label {
                            anchors.centerIn: parent
                            width: parent.width - 16
                            visible: backend.pageCount === 0
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: qsTr("No pages yet")
                            color: theme.colors.muted || theme.foreground
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: theme.colors.selection || theme.foreground
                        opacity: 0.35
                    }

                    CheckBox {
                        Layout.fillWidth: true
                        text: qsTr("Auto-crop")
                        checked: backend.autoCropEnabled
                        focusPolicy: Qt.NoFocus
                        onToggled: backend.autoCropEnabled = checked
                    }
                    CheckBox {
                        Layout.fillWidth: true
                        text: qsTr("Auto-rotate")
                        checked: backend.autoRotateEnabled
                        focusPolicy: Qt.NoFocus
                        onToggled: backend.autoRotateEnabled = checked
                    }
                    CheckBox {
                        Layout.fillWidth: true
                        text: qsTr("OCR PDF")
                        checked: backend.ocrEnabled
                        focusPolicy: Qt.NoFocus
                        onToggled: backend.ocrEnabled = checked
                    }
                }
            }

            // Center pane: page preview + quick cleanup actions.
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Button {
                            text: qsTr("Rotate Left")
                            leftPadding: 10
                            rightPadding: 10
                            enabled: backend.pageCount > 0 && !backend.busy
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.rotateCurrent(-90)
                        }
                        Button {
                            text: qsTr("Rotate Right")
                            leftPadding: 10
                            rightPadding: 10
                            enabled: backend.pageCount > 0 && !backend.busy
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.rotateCurrent(90)
                        }
                        Button {
                            text: qsTr("Auto-Crop")
                            leftPadding: 10
                            rightPadding: 10
                            enabled: backend.pageCount > 0 && !backend.busy
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.autoCropCurrent()
                        }
                        Button {
                            text: qsTr("Reset")
                            leftPadding: 10
                            rightPadding: 10
                            enabled: backend.pageCount > 0 && !backend.busy
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.resetCurrentPage()
                        }
                        Item { Layout.fillWidth: true }
                        Button {
                            text: qsTr("Remove")
                            leftPadding: 10
                            rightPadding: 10
                            enabled: backend.pageCount > 0 && !backend.busy
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.removeCurrentPage()
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: theme.radius
                        color: theme.colors.lighter_background || theme.background
                        border.color: theme.colors.selection || theme.foreground
                        border.width: 1

                        Image {
                            id: previewImage
                            objectName: "previewImage"
                            anchors.fill: parent
                            anchors.margins: 12
                            visible: backend.currentPreviewUrl.length > 0
                            source: backend.currentPreviewUrl
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            cache: false
                        }

                        ColumnLayout {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 48, 380)
                            visible: backend.pageCount === 0
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: "OmaScan"
                                font.pixelSize: 26
                                font.bold: true
                            }
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                text: qsTr("Press Space or your ScanSnap button to scan a page, or pass a PDF on the command line.")
                                color: theme.colors.muted || theme.foreground
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        BusyIndicator {
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 20
                            running: backend.busy
                            visible: backend.busy
                        }
                        Label {
                            objectName: "statusLabel"
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: backend.errorText.length > 0 ? backend.errorText : backend.statusText
                            color: backend.errorText.length > 0
                                   ? (theme.colors.red || theme.accent)
                                   : (theme.colors.muted || theme.foreground)
                        }
                    }
                }
            }

            // Right rail: AI triage & DocControl filing.
            Rectangle {
                Layout.preferredWidth: 320
                Layout.fillHeight: true
                color: theme.colors.lighter_background || theme.background

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("AI & DocControl")
                            font.pixelSize: 15
                            font.bold: true
                        }
                        Button {
                            text: qsTr("AI Suggest")
                            enabled: backend.pageCount > 0 && !backend.busy
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.runAiTriage()
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        visible: backend.piiWarning.length > 0
                        radius: Math.min(4, theme.radius)
                        color: theme.colors.red || "#8b1e1e"
                        implicitHeight: piiLabel.implicitHeight + 16

                        Label {
                            id: piiLabel
                            anchors.fill: parent
                            anchors.margins: 8
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                            color: "white"
                            text: backend.piiWarning
                        }
                    }

                    Switch {
                        Layout.fillWidth: true
                        text: backend.docControlConnected
                              ? qsTr("File with DocControl (connected)")
                              : qsTr("Use DocControl naming")
                        checked: backend.docControlEnabled
                        focusPolicy: Qt.NoFocus
                        onToggled: backend.docControlEnabled = checked
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 6
                        visible: backend.docControlEnabled

                        TextField {
                            id: l1Field
                            Layout.fillWidth: true
                            placeholderText: qsTr("Entity")
                            text: backend.level1
                            onTextEdited: backend.level1 = text
                        }
                        TextField {
                            id: l2Field
                            Layout.fillWidth: true
                            placeholderText: qsTr("Owner")
                            text: backend.level2
                            onTextEdited: backend.level2 = text
                        }
                        TextField {
                            id: l3Field
                            Layout.fillWidth: true
                            placeholderText: qsTr("Disc.")
                            text: backend.level3
                            onTextEdited: backend.level3 = text
                        }
                        TextField {
                            id: l4Field
                            Layout.fillWidth: true
                            placeholderText: qsTr("Type")
                            text: backend.level4
                            onTextEdited: backend.level4 = text
                        }
                    }

                    TextField {
                        id: titleField
                        objectName: "titleField"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Document Title")
                        text: backend.suggestedTitle
                        onTextEdited: backend.suggestedTitle = text
                    }

                    TextField {
                        id: priceField
                        Layout.fillWidth: true
                        visible: backend.docControlEnabled && (backend.level4 === "INV" || backend.level4 === "QTE")
                        placeholderText: qsTr("Total incl. GST (e.g. 125.00)")
                        text: backend.priceSuffix
                        onTextEdited: backend.priceSuffix = text
                    }

                    TextField {
                        id: folderField
                        objectName: "folderField"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Save Folder")
                        text: backend.docControlEnabled ? backend.destinationFolder : backend.saveDirectory
                        onTextEdited: {
                            if (backend.docControlEnabled)
                                backend.destinationFolder = text
                            else
                                backend.saveDirectory = text
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        radius: Math.min(4, theme.radius)
                        color: theme.background
                        border.color: theme.colors.selection || theme.foreground
                        border.width: 1
                        implicitHeight: filePreviewCol.implicitHeight + 16

                        ColumnLayout {
                            id: filePreviewCol
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 4

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Output filename")
                                font.pixelSize: 11
                                color: theme.colors.muted || theme.foreground
                            }
                            Label {
                                objectName: "filenamePreview"
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAnywhere
                                font.family: "monospace"
                                font.pixelSize: 12
                                text: backend.previewFileName
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: backend.aiNotes.length > 0
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                        color: theme.colors.muted || theme.foreground
                        text: backend.aiNotes
                    }

                    Item { Layout.fillHeight: true }

                    Button {
                        id: saveButton
                        objectName: "saveButton"
                        Layout.fillWidth: true
                        text: backend.docControlEnabled && backend.docControlConnected
                              ? qsTr("Approve & Save")
                              : qsTr("Save PDF")
                        enabled: backend.pageCount > 0 && !backend.busy
                        highlighted: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.approveAndSave()
                        contentItem: Label {
                            text: saveButton.text
                            font: saveButton.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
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
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "Space", action: qsTr("Scan a new page") },
                    { keys: "R / Shift+R", action: qsTr("Rotate page right or left") },
                    { keys: "C", action: qsTr("Auto-crop scanner margins") },
                    { keys: "A", action: qsTr("Run AI triage and filename suggestion") },
                    { keys: "Ctrl+S", action: qsTr("Approve and save PDF") },
                    { keys: "Delete", action: qsTr("Remove current page") },
                    { keys: "? / F1", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q / Ctrl+Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 96
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}

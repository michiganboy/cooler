import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 720
    height: 620
    minimumWidth: 580
    minimumHeight: 460
    visible: true
    title: "Cooler"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    property int selected: 0
    readonly property var channels: backend.channels
    readonly property var aio: channels.find(channel => channel.lcd) || ({})
    readonly property var channel: channels[Math.min(selected, channels.length - 1)] || ({})

    function temperature(value) {
        return value >= 0 ? value.toLocaleString(Qt.locale(translator.language), "f", 1) + " °C" : "—"
    }

    function chooseLedColor() {
        ledHex.text = win.channel.color || "#ffffff"
        ledColor.open()
    }

    Component.onCompleted: backend.refresh()
    Timer {
        interval: 4000
        repeat: true
        running: win.active && win.visible && !ledColor.opened
        onTriggered: backend.refresh()
    }
    Shortcut { sequence: "Space"; enabled: !help.opened && !ledColor.opened && !backend.busy; onActivated: backend.refresh() }
    Shortcut { sequence: "?"; enabled: !ledColor.opened; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !help.opened && !ledColor.opened; onActivated: win.close() }

    Shortcut {
        sequence: "L"
        enabled: !!win.channel.rgb && !backend.busy && !help.opened && !ledColor.opened
        onActivated: win.chooseLedColor()
    }

    component Action: Button {
        Material.roundedScale: theme.radius
    }
    component Heading: Label {
        font.bold: true
        font.pixelSize: 17
        textFormat: Text.PlainText
    }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            width: parent.width
            spacing: 14

            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 24
                spacing: 16

                Label {
                    text: "Corsair iCUE LINK"
                    font.pixelSize: 26
                    font.bold: true
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Repeater {
                        model: [
                            { title: qsTr("CPU temperature"), reading: win.temperature(backend.cpu) },
                            { title: qsTr("Coolant temperature"), reading: win.temperature(win.aio.temperature) },
                            { title: qsTr("Speed"), reading: win.channel.rpm > 0
                                ? win.channel.rpm.toLocaleString(Qt.locale(translator.language), "f", 0) + " RPM" : "—" }
                        ]
                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: 86
                            radius: theme.radius
                            color: Qt.alpha(theme.foreground, 0.08)
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                Label { text: modelData.title; Layout.fillWidth: true; wrapMode: Text.Wrap }
                                Label { text: modelData.reading; font.pixelSize: 23; font.bold: true }
                            }
                        }
                    }
                }

                Heading { text: qsTr("Cooler channel") }
                ComboBox {
                    id: selector
                    Layout.fillWidth: true
                    Material.roundedScale: theme.radius
                    enabled: count > 0
                    model: win.channels.map(channel => qsTr("Hub %1 · Channel %2 · %3").arg(channel.hub).arg(channel.id).arg(channel.name))
                    currentIndex: count > 0 ? Math.min(win.selected, count - 1) : -1
                    displayText: count > 0 ? currentText : qsTr("No channels available")
                    delegate: ItemDelegate {
                        id: channelOption
                        required property string modelData
                        width: selector.width
                        text: modelData
                        contentItem: Label { text: channelOption.text; textFormat: Text.PlainText; elide: Text.ElideRight }
                    }
                    contentItem: Label {
                        text: selector.displayText
                        textFormat: Text.PlainText
                        leftPadding: 12
                        rightPadding: 28
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                    onActivated: index => win.selected = index
                }

                Label {
                    objectName: "status"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: {
                        switch (backend.status) {
                        case "checking": return qsTr("Connecting to OpenLinkHub…")
                        case "offline": return qsTr("OpenLinkHub is offline. CPU temperature comes from the system sensor.")
                        case "empty": return qsTr("OpenLinkHub did not find a controllable iCUE LINK channel.")
                        case "applying": return qsTr("Applying setting…")
                        case "applied": return qsTr("Setting applied.")
                        case "failed": return qsTr("OpenLinkHub rejected the setting or did not respond.")
                        }
                        return ""
                    }
                    visible: text.length > 0
                }

                Heading { text: qsTr("Fan curve") }
                RowLayout {
                    Layout.fillWidth: true
                    enabled: !!win.channel.fan && !backend.busy
                    Repeater {
                        model: [qsTr("Quiet"), qsTr("Balanced"), qsTr("Performance")]
                        delegate: Action {
                            required property int index
                            required property string modelData
                            text: modelData
                            flat: win.channel.profile !== ["Quiet", "Normal", "Performance"][index]
                            onClicked: backend.preset(selector.currentIndex, index)
                        }
                    }
                }

                Heading { text: qsTr("Lighting and LCD") }
                RowLayout {
                    Layout.fillWidth: true
                    ComboBox {
                        Material.roundedScale: theme.radius
                        enabled: !!win.channel.rgb && !backend.busy
                        displayText: qsTr("LED effect")
                        Layout.preferredWidth: 190
                        implicitContentWidthPolicy: ComboBox.WidestText
                        model: [qsTr("Off"), qsTr("Solid"), qsTr("Rainbow")]
                        onActivated: index => backend.lighting(selector.currentIndex, index)
                    }
                    ComboBox {
                        Material.roundedScale: theme.radius
                        enabled: !!win.channel.lcd && !backend.busy
                        displayText: qsTr("LCD display")
                        Layout.preferredWidth: 230
                        implicitContentWidthPolicy: ComboBox.WidestText
                        model: [qsTr("Coolant temperature"), qsTr("CPU temperature"), qsTr("GPU temperature"), qsTr("Combined"), qsTr("Clock")]
                        onActivated: index => backend.display(selector.currentIndex, [0, 2, 3, 4, 9][index])
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    enabled: win.channels.length > 0
                    Action { text: qsTr("Fixed speed and custom curves"); onClicked: backend.dashboard("/temperatureGraphs") }
                    Action { text: qsTr("LED colors"); enabled: !!win.channel.rgb && !backend.busy; onClicked: win.chooseLedColor() }
                    Action { text: qsTr("LCD images"); enabled: !!win.channel.lcd; onClicked: backend.deviceDashboard(selector.currentIndex) }
                }
            }
        }
    }

    Popup {
        id: ledColor
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        onOpened: { ledHex.forceActiveFocus(); ledHex.selectAll() }
        background: Rectangle {
            color: theme.background
            border.color: theme.accent
            radius: theme.radius
        }
        contentItem: ColumnLayout {
            implicitWidth: 340
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Heading { text: qsTr("LED colors") }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Set a solid color for the selected channel.")
            }
            RowLayout {
                Layout.fillWidth: true
                TextField {
                    id: ledHex
                    Layout.fillWidth: true
                    placeholderText: qsTr("Hex color")
                    Material.roundedScale: theme.radius
                    validator: RegularExpressionValidator { regularExpression: /#[0-9a-fA-F]{6}/ }
                    selectByMouse: true
                    onAccepted: applyColor.clicked()
                }
                Rectangle {
                    Layout.preferredWidth: 42
                    Layout.preferredHeight: 36
                    color: ledHex.acceptableInput ? ledHex.text : theme.background
                    border.color: theme.foreground
                    radius: Math.min(4, theme.radius)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Repeater {
                    model: ["#ffffff", "#ef4444", "#f59e0b", "#22c55e", "#06b6d4", "#3b82f6", "#a855f7"]
                    delegate: Action {
                        id: swatch
                        required property string modelData
                        Layout.fillWidth: true
                        Layout.preferredWidth: 38
                        Layout.preferredHeight: 36
                        Accessible.name: qsTr("Color %1").arg(modelData)
                        onClicked: ledHex.text = modelData
                        background: Rectangle {
                            color: swatch.modelData
                            radius: Math.min(4, theme.radius)
                            border.width: swatch.activeFocus || swatch.modelData === ledHex.text.toLowerCase() ? 3 : 1
                            border.color: theme.foreground
                        }
                    }
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignTrailing
                Action { text: qsTr("Cancel"); onClicked: ledColor.close() }
                Action {
                    id: applyColor
                    text: qsTr("Apply")
                    enabled: ledHex.acceptableInput && !backend.busy
                    onClicked: {
                        if (enabled) {
                            backend.solidColor(selector.currentIndex, ledHex.text)
                            ledColor.close()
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
            border.color: theme.accent
            radius: theme.radius
        }
        ColumnLayout {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Heading { text: qsTr("Keyboard shortcuts") }
            Label { text: qsTr("%1 · LED colors").arg("L") }
            Label { text: qsTr("%1 · Refresh").arg("Space") }
            Label { text: qsTr("%1 · Show shortcuts").arg("?") }
            Label { text: qsTr("%1 · Close window").arg("Q") }
        }
    }
}

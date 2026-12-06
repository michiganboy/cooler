import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "LightingPreview.js" as LightingPreview

ApplicationWindow {
    id: win
    width: 910
    height: 540
    minimumWidth: 720
    minimumHeight: 510
    visible: true
    title: "Cooler"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color panelColor: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.035))
    readonly property color lineColor: Qt.alpha(theme.foreground, 0.15)
    readonly property color mutedColor: Qt.alpha(theme.foreground, 0.70)
    property int section: 0
    property string fanTarget: "all"
    property string lcdKey: ""
    property string lightingTarget: "all"
    property string effectId: "static"
    property color draftColor: "#ffffff"
    readonly property bool themeAccentEffect: effectId === "theme-accent"
    readonly property string hardwareEffect: themeAccentEffect ? "static" : effectId
    readonly property color previewColor: themeAccentEffect ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 1) : draftColor
    readonly property var channels: backend.channels
    readonly property var fans: channels.filter(channel => channel.fan)
    readonly property var fanHubs: channelsByHub(fans)
    readonly property var displays: channels.filter(channel => channel.lcd)
    readonly property var lightingChannels: channels.filter(channel => channel.rgb)
    readonly property var gpuLighting: lightingChannels.filter(channel => channel.gpu)
    readonly property var lightingGroups: groupedChannels(lightingChannels, qsTr("All lighting"), qsTr("Hub %1 · All lighting"))
    readonly property var fanGroups: groupedChannels(fans, qsTr("All fans"), qsTr("Hub %1 · All fans"))
    readonly property var selectedFans: fans.filter(channel => fanTarget === "all"
        || fanTarget === "hub/" + channel.device || fanTarget === channel.key)
    readonly property bool mixedFanProfiles: selectedFans.length > 1
        && selectedFans.some(channel => channel.profile !== selectedFans[0].profile)
    readonly property string fanProfile: selectedFans.length > 0 && !mixedFanProfiles ? selectedFans[0].profile : ""
    readonly property string visibleFanProfile: section === 1 ? fanProfile : ""
    onVisibleFanProfileChanged: backend.loadFanCurve(visibleFanProfile)
    readonly property var lcd: displays.find(channel => channel.key === lcdKey) || displays[0] || ({})
    readonly property int lcdIndex: channels.findIndex(channel => channel.key === lcd.key)
    property int lcdDraftMode: -1
    readonly property int lcdMode: lcdDraftMode >= 0 ? lcdDraftMode : lcd.lcdMode === undefined ? 0 : lcd.lcdMode
    readonly property var lcdGauge: lcdMode === 100
        ? (lcdDraftMode === 100 && backend.lcdDesign.start ? backend.lcdDesign : lcd.lcdArc || ({})) : ({})
    readonly property real gaugeTemperature: lcdGauge.sensor === 0 ? backend.cpu
        : lcdGauge.sensor === 1 ? backend.gpu : (lcd.temperature ?? -1)
    readonly property bool roomyLcdLayout: width >= 820 && height >= 535
    readonly property bool lcdShowsImage: lcdMode === 10 || lcdMode === 102
    readonly property bool editingLcdImage: lcdShowsImage && backend.lcdMediaSize.width > 0
    readonly property bool hasOverlayImage: lcdShowsImage && (editingLcdImage
        ? !backend.lcdMediaAnimated : !!lcd.lcdImage && lcd.lcdImage.toString().length > 0 && !lcd.lcdImageAnimated)
    property int lcdOverlayChoice: -2
    property int lcdOverlayMarginDraft: -1
    readonly property int defaultLcdOverlayMargin: 60
    readonly property int lcdOverlayMargin: lcdOverlayMarginDraft >= 0 ? lcdOverlayMarginDraft
        : (lcd.lcdOverlayMargin ?? defaultLcdOverlayMargin)
    readonly property int lcdOverlay: lcdOverlayChoice === -2 ? (lcd.lcdOverlay ?? -1) : lcdOverlayChoice
    readonly property var lcdOverlayModes: [{ id: -1, name: qsTr("No overlay") }].concat(
        lcdModes.filter(mode => [0, 1, 2, 3, 4, 6, 9].includes(mode.id)))
    readonly property var lcdModes: [
        { id: 0, name: qsTr("Coolant temperature") }, { id: 1, name: qsTr("Pump speed") },
        { id: 2, name: qsTr("CPU temperature") }, { id: 3, name: qsTr("GPU temperature") },
        { id: 4, name: qsTr("Combined") }, { id: 6, name: qsTr("CPU and GPU temperature") },
        { id: 9, name: qsTr("Clock") }, { id: 10, name: qsTr("Image or GIF") },
        { id: 100, name: qsTr("Live temperature gauge") },
        { id: 102, name: qsTr("Image with readings") }
    ]
    onLcdIndexChanged: {
        lcdDraftMode = -1
        lcdOverlayChoice = -2
        lcdOverlayMarginDraft = -1
    }
    readonly property var supportedEffects: channels.length ? backend.lightingEffects(lightingTarget) : []
    readonly property var selectedLighting: lightingChannels.filter(channel => matchesLightingTarget(channel))
    readonly property int compatibleLights: selectedLighting.filter(
        channel => channel.effects.includes(hardwareEffect)).length
    readonly property var namedEffects: [
        { id: "static", name: qsTr("Solid color") },
        { id: "theme-accent", hardwareId: "static", name: qsTr("Theme accent") },
        { id: "off", name: qsTr("Off") },
        { id: "rainbow", name: qsTr("Rainbow") },
        { id: "gpu-runway", name: qsTr("Runway") }, { id: "gpu-spectrum", name: qsTr("Spectrum cycle") },
        { id: "gpu-serial", name: qsTr("Serial") }, { id: "gpu-blue", name: qsTr("Sapphire blue") },
        { id: "gpu-external", name: qsTr("External lighting control") }, { id: "pastelrainbow", name: qsTr("Pastel rainbow") },
        { id: "wave", name: qsTr("Wave") }, { id: "colorpulse", name: qsTr("Color pulse") },
        { id: "colorshift", name: qsTr("Color shift") }, { id: "colorwarp", name: qsTr("Color warp") },
        { id: "marquee", name: qsTr("Marquee") }, { id: "spinner", name: qsTr("Spinner") },
        { id: "spiralrainbow", name: qsTr("Spiral rainbow") },
        { id: "pastelspiralrainbow", name: qsTr("Pastel spiral rainbow") },
        { id: "arc", name: qsTr("Arc") }, { id: "circle", name: qsTr("Circle") },
        { id: "circleshift", name: qsTr("Circle shift") }, { id: "flickering", name: qsTr("Flicker") },
        { id: "gradient", name: qsTr("Gradient") }, { id: "nebula", name: qsTr("Nebula") },
        { id: "rain", name: qsTr("Rain") }, { id: "rotarystack", name: qsTr("Rotary stack") },
        { id: "rotator", name: qsTr("Rotator") }, { id: "sequential", name: qsTr("Sequential") },
        { id: "storm", name: qsTr("Storm") }, { id: "watercolor", name: qsTr("Watercolor") },
        { id: "cpu-temperature", name: qsTr("CPU temperature") },
        { id: "gpu-temperature", name: qsTr("GPU temperature") },
        { id: "liquid-temperature", name: qsTr("Coolant temperature") }
    ]
    readonly property var effectOptions: namedEffects.filter(effect => supportedEffects.includes(effect.hardwareId || effect.id))
        .concat(supportedEffects.filter(id => !namedEffects.some(effect => effect.id === id))
            .map(id => ({ id: id, name: id.replace(/[-_]/g, " ").replace(/^./, letter => letter.toUpperCase()) })))
    readonly property bool typing: settingsKey.activeFocus || confirmUninstall.opened || aiDialog.opened || giphyDialog.opened || savedGifsDialog.opened || hexField.activeFocus || redField.activeFocus || greenField.activeFocus || blueField.activeFocus
    // Refresh replaces picker models. The shared Picker pauses it while its popup is visible.
    property var openPickers: []
    readonly property bool menuOpen: openPickers.length > 0

    function trackPicker(picker, shown) {
        if (shown && !openPickers.includes(picker))
            openPickers = openPickers.concat(picker)
        else if (!shown && openPickers.includes(picker))
            openPickers = openPickers.filter(item => item !== picker)
    }

    function temperature(value) {
        return value >= 0 ? value.toLocaleString(Qt.locale(translator.language), "f", 1) + " °C" : "—"
    }

    function channelsByHub(channels) {
        const hubs = new Map()
        for (const channel of channels) {
            if (!hubs.has(channel.device))
                hubs.set(channel.device, [])
            hubs.get(channel.device).push(channel)
        }
        return Array.from(hubs.values(), members => members.sort((left, right) => left.id - right.id))
    }

    function groupedChannels(channels, allLabel, hubLabel) {
        const entries = [{ key: "all", name: allLabel, kind: "group" }]
        for (const members of channelsByHub(channels)) {
            const first = members[0]
            if (first.gpu) {
                entries.push({ key: first.key, name: first.name, kind: "group" })
                continue
            }
            entries.push({ key: "hub/" + first.device, name: hubLabel.arg(first.hub), kind: "group" })
            for (const channel of members) {
                entries.push({
                    key: channel.key,
                    name: win.channelName(channel),
                    menuName: qsTr("Channel %1 · %2").arg(channel.id).arg(channel.name),
                    kind: "child"
                })
            }
        }
        return entries
    }

    function matchesLightingTarget(channel) {
        return channel && channel.rgb && (lightingTarget === "all" || lightingTarget === channel.key
            || (!channel.gpu && lightingTarget === "hub/" + channel.device))
    }

    function showsLightingPreview(channel) {
        return matchesLightingTarget(channel) && channel.effects.includes(hardwareEffect)
    }

    function channelName(channel) {
        return qsTr("Hub %1 · Channel %2 · %3").arg(channel.hub).arg(channel.id).arg(channel.name)
    }

    function setColor(hex, source) {
        draftColor = hex
        if (source !== "hex")
            hexField.text = hex
        if (source !== "rgb") {
            redField.text = parseInt(hex.slice(1, 3), 16).toString()
            greenField.text = parseInt(hex.slice(3, 5), 16).toString()
            blueField.text = parseInt(hex.slice(5, 7), 16).toString()
        }
    }

    function updateRgb() {
        if (redField.acceptableInput && greenField.acceptableInput && blueField.acceptableInput)
            setColor("#" + [redField, greenField, blueField].map(field => Number(field.text).toString(16).padStart(2, "0")).join(""), "rgb")
    }

    function selectTarget(key) {
        lightingTarget = key
        const selected = lightingChannels.filter(channel => matchesLightingTarget(channel))
        const first = selected[0]
        const sharedEffect = first && selected.every(channel => channel.effect === first.effect)
            && supportedEffects.includes(first.effect) ? first.effect : "static"
        const sharedColor = first && selected.every(channel => channel.color === first.color) ? first.color : "#ffffff"
        effectId = sharedEffect
        setColor(sharedColor, "")
    }

    function applyLighting() {
        if (applyButton.enabled)
            backend.lighting(lightingTarget, hardwareEffect, previewColor.toString())
    }
    function fanProfileName(profile) {
        switch (profile) {
        case "Quiet": return qsTr("Quiet")
        case "Normal": return qsTr("Balanced")
        case "Performance": return qsTr("Performance")
        default:
            const fixed = /^CoolerFixed(\d+)$/.exec(profile)
            if (fixed) return qsTr("Fixed speed · %1%").arg(fixed[1])
            if (/^CoolerCurve/.test(profile)) return qsTr("Custom curve")
            return profile || "—"
        }
    }

    function fanSpeedText() {
        const speeds = selectedFans.map(channel => channel.rpm).filter(rpm => rpm >= 0)
        if (speeds.length === 0)
            return "—"
        const locale = Qt.locale(translator.language)
        const low = Math.min(...speeds)
        const high = Math.max(...speeds)
        const formattedLow = low.toLocaleString(locale, "f", 0)
        return low === high ? qsTr("%1 RPM").arg(formattedLow)
            : qsTr("%1–%2 RPM").arg(formattedLow).arg(high.toLocaleString(locale, "f", 0))
    }

    function editFan(fixed) {
        fanEditor.fixed = fixed
        fanEditor.target = win.fanTarget
        const profile = win.fanProfile
        const fixedProfile = /^CoolerFixed(\d+)$/.exec(profile)
        const customProfile = /^CoolerCurve(\d+)X(\d+)X(\d+)$/.exec(profile)
        slowSpeed.value = fixed ? (fixedProfile ? Number(fixedProfile[1]) : 70)
                                : (customProfile ? Number(customProfile[1]) : 30)
        mediumSpeed.value = customProfile ? Number(customProfile[2]) : 50
        highSpeed.value = customProfile ? Number(customProfile[3]) : 75
        fanEditor.open()
    }

    function generationMessage(status) {
        switch (status) {
        case "aiGenerating": return qsTr("Generating with your Omarchy agent…")
        case "aiNoAgent": return qsTr("Select a default agent in Omarchy first.")
        case "aiUnsupported": return qsTr("Cooler cannot run this Omarchy agent in the background.")
        case "aiMissingSandbox": return qsTr("Bubblewrap is required to run an agent in Cooler.")
        case "aiMissingCli": return qsTr("The selected agent’s command could not be started.")
        case "aiFailed": return qsTr("The agent stopped before finishing. Check its sign-in and available tools.")
        case "aiNoOutput": return qsTr("The agent did not return a usable result. Check that it has the tools for this output.")
        case "aiImageLimit": return qsTr("The agent reported a usage limit. Try again after it resets.")
        case "aiImageUnavailable": return qsTr("The selected agent reported that its image tool is unavailable for this session.")
        case "aiNoImage": return qsTr("The agent did not produce an image. Check that image generation is available.")
        case "aiReady": return qsTr("Preview ready. Select Apply to LCD to use it.")
        default: return ""
        }
    }

    Connections {
        target: backend
        function onLcdGenerationFinished(success) {
            if (success)
                aiDialog.close()
        }

        function onLcdDesignChanged() {
            win.lcdDraftMode = 100
        }

        function onLcdMediaChanged() {
            win.lcdDraftMode = 10
            win.lcdOverlayChoice = -1
            win.lcdOverlayMarginDraft = win.defaultLcdOverlayMargin
            lcdPreview.resetFraming()
            const framing = backend.lcdFraming
            if (framing.name) {
                lcdPreview.changeZoom(framing.zoom)
                lcdPreview.panX = framing.x
                lcdPreview.panY = framing.y
            }
        }

        function onChanged() {
            if (!backend.busy && !lightingTargetPicker.initialized && win.lightingChannels.length > 0) {
                lightingTargetPicker.initialized = true
                win.selectTarget("all")
            } else if (!backend.busy && win.supportedEffects.length > 0
                       && !win.supportedEffects.includes(win.hardwareEffect)) {
                win.selectTarget(win.lightingTarget)
            }
        }
    }
    Component.onCompleted: backend.refresh()
    Timer {
        objectName: "hardwareRefresh"
        interval: 4000
        repeat: true
        running: win.active && win.visible && !fanEditor.opened && !win.menuOpen
        onTriggered: if (!win.menuOpen) backend.refresh()
    }
    Shortcut { sequence: "Space"; enabled: !win.menuOpen && !win.typing && !help.opened && !fanEditor.opened && !backend.busy; onActivated: backend.refresh() }
    Shortcut { sequence: "?"; enabled: !win.typing && !fanEditor.opened; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing && !help.opened && !fanEditor.opened; onActivated: win.close() }
    Shortcut { sequence: "L"; enabled: !win.typing && !help.opened && !fanEditor.opened; onActivated: win.section = 0 }
    Shortcut { sequence: "A"; enabled: win.section === 2 && !win.typing && !win.menuOpen && !help.opened; onActivated: aiDialog.open() }
    Shortcut { sequence: "G"; enabled: win.section === 2 && !win.typing && !help.opened && win.lcdIndex >= 0 && !backend.busy; onActivated: giphyDialog.open() }
    Shortcut { sequence: "S"; enabled: !win.typing && !help.opened && !fanEditor.opened && !win.menuOpen; onActivated: win.section = 3 }
    Shortcut { sequence: "D"; enabled: !win.typing && !help.opened && !fanEditor.opened && !win.menuOpen; onActivated: win.section = 2 }
    Shortcut { sequence: "F"; enabled: !win.typing && !help.opened && !fanEditor.opened && !win.menuOpen; onActivated: win.section = 1 }
    Shortcut {
        sequence: "C"
        enabled: !win.typing && win.selectedFans.length > 0 && !help.opened && !fanEditor.opened && !backend.busy
        onActivated: { win.section = 1; win.editFan(false) }
    }

    component Action: Button {
        Material.roundedScale: theme.radius
    }
    component LcdAction: Action {
        id: lcdAction
        property bool primary: false
        readonly property bool labelTruncated: lcdActionLabel.truncated
        contentItem: Label {
            id: lcdActionLabel
            text: lcdAction.text
            textFormat: Text.PlainText
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: !lcdAction.enabled ? win.mutedColor : lcdAction.primary ? theme.accentForeground : theme.accent
            font.bold: lcdAction.primary
        }
        background: Rectangle {
            implicitWidth: 96
            implicitHeight: 40
            radius: theme.radius
            color: lcdAction.enabled && lcdAction.primary ? theme.accent
                : lcdAction.enabled && (lcdAction.hovered || lcdAction.visualFocus) ? win.panelColor : "transparent"
            border.color: lcdAction.enabled ? theme.accent : win.lineColor
            opacity: lcdAction.down ? 0.8 : 1
        }
    }
    component CompactLcdAction: LcdAction {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        Layout.preferredHeight: win.roomyLcdLayout ? 37 : 34
        topInset: 0
        bottomInset: 0
        leftPadding: 6
        rightPadding: 6
        ToolTip.visible: hovered && labelTruncated
        ToolTip.text: text
    }
    component Heading: Label {
        font.bold: true
        font.pixelSize: 19
        textFormat: Text.PlainText
    }
    component Caption: Label {
        color: win.mutedColor
        textFormat: Text.PlainText
        font.pixelSize: 13
    }
    component Picker: ComboBox {
        id: control
        readonly property bool menuVisible: !!popup && popup.visible
        onMenuVisibleChanged: win.trackPicker(control, menuVisible)
        Component.onDestruction: if (win) win.trackPicker(control, false)
        Layout.fillWidth: true
        Material.roundedScale: theme.radius
        contentItem: Label {
            text: control.displayText
            color: control.enabled ? theme.foreground : win.mutedColor
            textFormat: Text.PlainText
            elide: Text.ElideRight
            leftPadding: win.rightToLeft ? 35 : 14
            rightPadding: win.rightToLeft ? 14 : 35
            verticalAlignment: Text.AlignVCenter
        }
        delegate: ItemDelegate {
            id: option
            required property var modelData
            width: control.width
            highlighted: control.highlightedIndex === index
            required property int index
            objectName: control.objectName + "/row/" + index
            contentItem: Label {
                text: option.modelData.menuName || option.modelData.name
                font.bold: option.modelData.kind === "group"
                leftPadding: !win.rightToLeft && option.modelData.kind === "child" ? 18 : 0
                rightPadding: win.rightToLeft && option.modelData.kind === "child" ? 18 : 0
                textFormat: Text.PlainText
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
    component ColorField: TextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 64
        Material.roundedScale: theme.radius
        selectByMouse: true
        onAccepted: win.applyLighting()
    }
    component RgbField: ColorField {
        inputMethodHints: Qt.ImhDigitsOnly
        maximumLength: 3
        validator: IntValidator { bottom: 0; top: 255 }
        text: "255"
        onTextEdited: {
            if (text.length === 0) {
                text = "0"
                selectAll()
            }
            win.updateRgb()
        }
    }

    component FanTile: ColumnLayout {
        id: tile
        required property var channel
        property bool lightingPreview: false
        property real previewTime: 0
        property int previewIndex: 0
        objectName: channel ? (lightingPreview ? "lightingMonitor/" : "fanMonitor/") + channel.key : ""
        readonly property int rpm: channel ? channel.rpm : -1
        readonly property bool running: visible && win.visible && win.visibility !== Window.Minimized && rpm > 0
        readonly property real spinSpeed: Math.min(1200, Math.max(0, rpm) * 0.5)
        readonly property string reading: rpm >= 0
            ? rpm.toLocaleString(Qt.locale(translator.language), "f", 0) : "—"
        readonly property string speedText: rpm >= 0 ? qsTr("%1 RPM").arg(reading) : "—"
        readonly property bool targeted: lightingPreview && win.showsLightingPreview(channel)
        readonly property string previewEffect: targeted ? win.hardwareEffect : "off"
        readonly property var effectPalette: channel ? channel.palettes[previewEffect] || ({}) : ({})
        readonly property color first: previewEffect === "static" ? win.previewColor : effectPalette.first || theme.accent
        readonly property color last: effectPalette.last || theme.foreground
        readonly property color middle: effectPalette.middle || Qt.tint(first, Qt.alpha(last, 0.5))
        spacing: 5

        Accessible.role: Accessible.StaticText
        Accessible.name: channel ? win.channelName(channel) + (lightingPreview ? "" : ", " + speedText) : ""

        Rectangle {
            Layout.preferredWidth: 72
            Layout.preferredHeight: 72
            Layout.alignment: Qt.AlignHCenter
            radius: width / 2
            color: Qt.alpha(theme.accent, tile.rpm > 0 ? 0.08 : 0.025)
            border.color: tile.lightingPreview ? win.lineColor
                : tile.rpm > 0 ? Qt.alpha(theme.accent, 0.40) : win.lineColor

            Repeater {
                model: tile.lightingPreview ? 18 : 0
                delegate: Rectangle {
                    required property int index
                    objectName: index === 0 ? tile.objectName + "/led" : ""
                    readonly property real position: index / 18
                    readonly property real angle: 2 * Math.PI * position - Math.PI / 2
                    readonly property real distance: 31
                    width: 6
                    height: 6
                    radius: 3
                    x: parent.width / 2 + Math.cos(angle) * distance - width / 2
                    y: parent.height / 2 + Math.sin(angle) * distance - height / 2
                    color: tile.previewEffect === "off" ? Qt.alpha(theme.foreground, 0.12)
                        : LightingPreview.ledColor(tile.previewEffect, position, tile.previewTime, tile.previewIndex,
                                                   { first: tile.first, middle: tile.middle, last: tile.last })
                }
            }

            Canvas {
                id: rotor
                objectName: tile.objectName + "/rotor"
                anchors.centerIn: parent
                width: tile.lightingPreview ? 47 : 60
                height: width
                readonly property color blades: tile.rpm > 0 ? theme.accent : win.mutedColor
                onBladesChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    ctx.translate(width / 2, height / 2)
                    ctx.scale(width / 34, height / 34)
                    ctx.fillStyle = blades
                    for (let blade = 0; blade < 5; ++blade) {
                        ctx.beginPath()
                        ctx.moveTo(-2, -3)
                        ctx.bezierCurveTo(-8, -6, -8, -12, -3, -15)
                        ctx.bezierCurveTo(1, -17, 5, -13, 4, -10)
                        ctx.bezierCurveTo(3, -7, 0, -5, 1, -3)
                        ctx.closePath()
                        ctx.fill()
                        ctx.rotate(2 * Math.PI / 5)
                    }
                    ctx.beginPath()
                    ctx.arc(0, 0, 2.8, 0, 2 * Math.PI)
                    ctx.fill()
                }

                FrameAnimation {
                    running: tile.running
                    // Integrate the latest RPM without restarting the blade position at each refresh.
                    onTriggered: rotor.rotation = (rotor.rotation + tile.spinSpeed * Math.min(frameTime, 0.05)) % 360
                }
            }
        }

        Caption {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 11
            text: tile.channel ? qsTr("Channel %1").arg(tile.channel.id) : ""
        }

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            font.pixelSize: 17
            font.bold: true
            visible: !tile.lightingPreview
            text: tile.reading
        }
    }

    component FanMonitor: Rectangle {
        id: monitor
        property bool lightingPreview: false
        property real previewTime: 0
        readonly property var selectedGpu: lightingPreview
            ? win.gpuLighting.find(channel => channel.key === win.lightingTarget) : null
        Timer {
            interval: 45
            repeat: true
            running: monitor.visible && monitor.lightingPreview && win.visible
                && win.visibility !== Window.Minimized && LightingPreview.isAnimated(win.hardwareEffect)
                && win.lightingChannels.some(channel => win.showsLightingPreview(channel))
            onTriggered: monitor.previewTime += interval / 1000
        }
        Layout.fillWidth: true
        implicitHeight: monitorContents.implicitHeight + 24
        color: win.panelColor
        border.color: win.lineColor
        radius: theme.radius
        visible: win.fans.length > 0 || (monitor.lightingPreview && win.gpuLighting.length > 0)

        ColumnLayout {
            id: monitorContents
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Heading {
                    Layout.fillWidth: true
                    text: monitor.lightingPreview ? qsTr("Lighting preview") : qsTr("Fan speeds")
                }
                Caption {
                    text: monitor.lightingPreview ? (win.effectOptions.find(effect => effect.id === win.effectId) || {}).name || "" : "RPM"
                }
            }

            Item {
                objectName: "gpuCardPreview"
                Layout.fillWidth: true
                implicitHeight: Math.min(width, 680) * 278 / 760
                visible: !!monitor.selectedGpu
                Accessible.role: Accessible.Graphic
                Accessible.name: monitor.selectedGpu?.name || ""

                Item {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, 680)
                    height: width * 278 / 760

                    Canvas {
                        id: lightBar
                        x: parent.width * 71 / 760
                        y: parent.height * 183 / 278
                        width: parent.width * 628 / 760
                        height: parent.height * 18 / 278
                        readonly property color tint: win.previewColor
                        readonly property string effect: win.hardwareEffect
                        readonly property real phase: monitor.previewTime
                        onTintChanged: requestPaint()
                        onEffectChanged: requestPaint()
                        onPhaseChanged: requestPaint()
                        onVisibleChanged: if (visible) requestPaint()

                        onPaint: {
                            const ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            ctx.fillStyle = "#26221f"
                            ctx.fillRect(0, 0, width, height)
                            if (effect === "off" || effect === "gpu-external")
                                return
                            const gradient = ctx.createLinearGradient(0, 0, width, 0)
                            for (let index = 0; index <= 24; index++) {
                                const position = index / 24
                                gradient.addColorStop(position, LightingPreview.ledColor(effect, position,
                                    phase, 0, { first: tint }))
                            }
                            ctx.fillStyle = gradient
                            ctx.fillRect(0, 0, width, height)
                            ctx.fillStyle = "#44ffffff"
                            ctx.fillRect(0, height * 0.16, width, Math.max(1, height * 0.13))
                        }
                    }

                    Image {
                        anchors.fill: parent
                        source: "qrc:/sapphire-nitro-rx9070xt.svg"
                        sourceSize.width: width * Screen.devicePixelRatio
                        sourceSize.height: height * Screen.devicePixelRatio
                    }
                }
            }

            Repeater {
                model: monitor.lightingPreview && !monitor.selectedGpu ? win.gpuLighting.length : 0
                delegate: RowLayout {
                    id: gpuPreview
                    required property int index
                    readonly property var channel: win.gpuLighting[index]
                    readonly property bool targeted: win.showsLightingPreview(channel)
                    readonly property string effect: targeted ? win.hardwareEffect : channel?.effect || "off"
                    readonly property color tint: targeted ? win.previewColor : channel?.color || "transparent"
                    Layout.fillWidth: true
                    Caption {
                        Layout.fillWidth: true
                        text: "GPU"
                        wrapMode: Text.Wrap
                    }
                    RowLayout {
                        spacing: 2
                        Repeater {
                            model: 14
                            delegate: Rectangle {
                                required property int index
                                implicitWidth: 6
                                implicitHeight: 12
                                radius: Math.min(2, theme.radius)
                                border.color: win.lineColor
                                color: LightingPreview.ledColor(gpuPreview.effect, index / 14,
                                    monitor.previewTime, 0, { first: gpuPreview.tint })
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !monitor.selectedGpu && win.fanHubs.length > 0
                spacing: 10

                Repeater {
                    // Use counts so RPM refreshes don't recreate the tiles.
                    model: monitor.selectedGpu ? 0 : win.fanHubs.length
                    delegate: Rectangle {
                        id: hubMonitor
                        required property int index
                        readonly property var members: win.fanHubs[index] || []
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.alignment: Qt.AlignTop
                        implicitHeight: hubContents.implicitHeight + 16
                        radius: theme.radius
                        border.color: win.lineColor
                        color: win.color

                        GridLayout {
                            id: hubContents
                            anchors.fill: parent
                            anchors.margins: 8
                            columns: width >= 530 ? 2 : 1
                            columnSpacing: 8
                            rowSpacing: 6
                            Caption {
                                Layout.preferredWidth: hubContents.columns === 2 ? 56 : implicitWidth
                                Layout.alignment: Qt.AlignVCenter
                                text: hubMonitor.members.length > 0 ? qsTr("Hub %1").arg(hubMonitor.members[0].hub) : ""
                            }
                            GridLayout {
                                Layout.fillWidth: true
                                columns: Math.max(1, Math.min(hubMonitor.members.length, Math.floor((width + 8) / 84)))
                                columnSpacing: 8
                                rowSpacing: 12
                                Repeater {
                                    model: hubMonitor.members.length
                                    delegate: FanTile {
                                        required property int index
                                        channel: hubMonitor.members[index]
                                        lightingPreview: monitor.lightingPreview
                                        previewTime: monitor.previewTime
                                        previewIndex: index
                                        Layout.fillWidth: true
                                        Layout.preferredWidth: 76
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 194
            color: win.panelColor
            border.color: win.lineColor

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 19
                spacing: 11

                Image {
                    source: "qrc:/cooler-wordmark.svg"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    fillMode: Image.PreserveAspectFit
                    horizontalAlignment: Image.AlignLeft
                    Accessible.role: Accessible.Graphic
                    Accessible.name: "Cooler"
                }

                Item { Layout.preferredHeight: 10 }

                Repeater {
                    model: [qsTr("Lighting"), qsTr("Cooling"), qsTr("LCD")]
                    delegate: Button {
                        id: navigation
                        required property int index
                        required property string modelData
                        Layout.fillWidth: true
                        implicitHeight: 42
                        text: modelData
                        onClicked: win.section = index
                        background: Rectangle {
                            radius: theme.radius
                            color: win.section === navigation.index ? Qt.alpha(theme.accent, 0.15)
                                : navigation.hovered ? Qt.alpha(theme.foreground, 0.06) : "transparent"
                            border.color: navigation.visualFocus ? theme.accent : "transparent"
                        }
                        contentItem: Label {
                            text: navigation.text
                            textFormat: Text.PlainText
                            color: win.section === navigation.index ? theme.accent : theme.foreground
                            font.bold: win.section === navigation.index
                            verticalAlignment: Text.AlignVCenter
                            horizontalAlignment: Text.AlignLeft
                            padding: 10
                        }
                    }
                }

                Item { Layout.fillHeight: true }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: win.lineColor }
                Caption { text: qsTr("CPU temperature") }
                Heading { text: win.temperature(backend.cpu); font.pixelSize: 23 }
                Caption { text: qsTr("GPU temperature") }
                Heading { text: win.temperature(backend.gpu); font.pixelSize: 23 }
                Caption { text: qsTr("Coolant temperature") }
                Heading { text: win.temperature(backend.coolant); font.pixelSize: 23 }
                LcdAction {
                    objectName: "settingsButton"
                    text: qsTr("Settings")
                    primary: win.section === 3
                    onClicked: win.section = 3
                }
            }
        }

        ScrollView {
            id: content
            objectName: "mainContent"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true

            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical: ScrollBar {
                id: tabScrollBar
                objectName: "tabScrollBar"
                parent: content
                anchors.top: content.top
                anchors.bottom: content.bottom
                anchors.right: content.right
                anchors.margins: 4
                width: 12
                z: 1
                policy: content.contentHeight > content.availableHeight + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                interactive: true
                hoverEnabled: true
                minimumSize: 0.08
                padding: 2
                contentItem: Rectangle {
                    implicitWidth: 8
                    radius: width / 2
                    color: tabScrollBar.pressed || tabScrollBar.hovered ? theme.accent : Qt.alpha(theme.accent, 0.65)
                }
                background: Rectangle {
                    radius: width / 2
                    color: win.panelColor
                }
            }

            ColumnLayout {
                width: content.availableWidth
                spacing: 0

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: 26
                    Layout.topMargin: win.section === 2 ? (win.roomyLcdLayout ? 20 : 18) : 26
                    Layout.bottomMargin: win.section === 2 ? 14 : 26
                    spacing: win.section === 2 ? (win.roomyLcdLayout ? 11 : 10) : 14

                    Heading {
                        font.pixelSize: 30
                        text: [qsTr("Lighting"), qsTr("Cooling"), qsTr("LCD display"), qsTr("Settings")][win.section]
                    }

                    Label {
                        objectName: "status"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        color: win.mutedColor
                        text: {
                            switch (backend.status) {
                            case "checking": return qsTr("Connecting to the cooler hardware service…")
                            case "offline": return qsTr("The hardware service is offline. CPU temperature comes from the system sensor.")
                            case "empty": return qsTr("The hardware service found no controllable iCUE LINK channels.")
                            case "applying": return qsTr("Applying setting…")
                            case "partial": return qsTr("Some channels updated. Apply again to retry.")
                            case "gpuLightingFailed": return qsTr("Could not update the GPU lighting.")
                            case "failed": return qsTr("The hardware service rejected the setting or did not respond.")
                            case "picker": return qsTr("The system file picker could not open.")
                            case "image": return qsTr("Choose a GIF, JPEG, PNG, WebP, or BMP file up to 16 MB and 4096 × 4096 pixels.")
                            case "giphy": return qsTr("Could not download that GIPHY GIF. Try another GIF.")
                            case "downloading": return qsTr("Downloading GIPHY GIF…")
                            case "rendering": return qsTr("Preparing LCD image…")
                            case "imageSize": return qsTr("The framed GIF exceeds the LCD’s 5 MB upload limit. Try a shorter GIF.")
                            case "ffmpeg": return qsTr("FFmpeg is needed to prepare images for the LCD.")
                            case "render": return qsTr("Could not prepare this image for the LCD.")
                            default: return win.generationMessage(backend.status)
                            }
                        }
                        visible: text.length > 0 && !(aiDialog.opened && backend.status.startsWith("ai"))
                    }

                    ColumnLayout {
                        visible: win.section === 3
                        Layout.fillWidth: true
                        spacing: 12

                        Heading { text: qsTr("GIPHY API key") }
                        Caption {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: backend.giphyReady ? qsTr("A GIPHY API key is saved.")
                                : qsTr("Enter a GIPHY API key to enable search.")
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            TextField {
                                id: settingsKey
                                objectName: "settingsGiphyKey"
                                Layout.fillWidth: true
                                echoMode: TextInput.Password
                                placeholderText: qsTr("GIPHY API key")
                                maximumLength: 256
                                onAccepted: if (saveSettingsKey.enabled) saveSettingsKey.clicked()
                                Connections {
                                    target: win
                                    function onSectionChanged() { if (win.section !== 3) settingsKey.clear() }
                                }
                            }
                            LcdAction {
                                text: qsTr("Get a key")
                                onClicked: backend.giphyDeveloper()
                            }
                            LcdAction {
                                id: saveSettingsKey
                                primary: true
                                text: qsTr("Save key")
                                enabled: settingsKey.text.trim().length > 0 && backend.giphyStatus !== "searching"
                                onClicked: {
                                    backend.setGiphyKey(settingsKey.text)
                                    if (backend.giphyStatus !== "saveFailed")
                                        settingsKey.clear()
                                }
                            }
                        }
                        Caption {
                            visible: backend.giphyStatus === "saveFailed"
                            text: qsTr("Could not save the GIPHY API key.")
                        }
                        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: win.lineColor }
                        LcdAction {
                            objectName: "uninstallButton"
                            text: qsTr("Uninstall Cooler")
                            Layout.fillWidth: false
                            enabled: !backend.busy
                            onClicked: confirmUninstall.open()
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        visible: win.section === 0

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                Layout.minimumWidth: 0
                                spacing: 4
                                Caption { text: qsTr("Apply to") }
                                Picker {
                                    id: lightingTargetPicker
                                    objectName: "lightingTargetPicker"
                                    property bool initialized: false
                                    textRole: "name"
                                    model: win.lightingGroups
                                    currentIndex: Math.max(0, model.findIndex(item => item.key === win.lightingTarget))
                                    enabled: win.lightingChannels.length > 0 && !backend.busy
                                    onActivated: index => win.selectTarget(model[index].key)
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                Layout.minimumWidth: 0
                                spacing: 4
                                Caption { text: qsTr("Effect") }
                                Picker {
                                    id: effectPicker
                                    objectName: "effectPicker"
                                    textRole: "name"
                                    model: win.effectOptions
                                    currentIndex: model.findIndex(item => item.id === win.effectId)
                                    displayText: count > 0 ? currentText : qsTr("No effects available")
                                    enabled: count > 0 && !backend.busy
                                    onActivated: index => win.effectId = model[index].id
                                }
                            }
                            Action {
                                id: applyButton
                                Layout.alignment: Qt.AlignBottom
                                Layout.fillWidth: false
                                Layout.preferredWidth: Math.max(136, implicitWidth)
                                Layout.preferredHeight: effectPicker.implicitHeight
                                topInset: 0
                                bottomInset: 0
                                leftInset: 0
                                rightInset: 0
                                text: qsTr("Apply lighting")
                                enabled: !backend.busy && win.supportedEffects.includes(win.hardwareEffect)
                                    && (win.effectId !== "static" || (hexField.acceptableInput && redField.acceptableInput
                                        && greenField.acceptableInput && blueField.acceptableInput))
                                onClicked: win.applyLighting()
                                background: Rectangle {
                                    radius: theme.radius
                                    color: applyButton.enabled ? theme.accent : win.panelColor
                                    opacity: applyButton.down ? 0.82 : 1
                                    border.color: applyButton.visualFocus ? theme.foreground : win.lineColor
                                }
                                contentItem: Label {
                                    text: applyButton.text
                                    color: applyButton.enabled ? theme.accentForeground : win.mutedColor
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    font.bold: true
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: colorControls.implicitHeight + 32
                            radius: theme.radius
                            color: win.panelColor
                            border.color: win.lineColor
                            visible: win.hardwareEffect === "static"

                            ColumnLayout {
                                id: colorControls
                                anchors.fill: parent
                                anchors.margins: 16
                                spacing: 12

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: win.fans.length > 0 ? 42 : 86
                                    radius: theme.radius
                                    color: win.previewColor
                                    border.color: win.lineColor

                                    Label {
                                        anchors.centerIn: parent
                                        text: win.previewColor.toString().toUpperCase()
                                        color: (0.2126 * win.previewColor.r + 0.7152 * win.previewColor.g + 0.0722 * win.previewColor.b) > 0.55 ? "#171717" : "#ffffff"
                                        font.family: "monospace"
                                        font.pixelSize: 21
                                        font.bold: true
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10
                                    visible: !win.themeAccentEffect
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.preferredWidth: 125
                                        spacing: 4
                                        Caption { text: qsTr("Hex") }
                                        ColorField {
                                            id: hexField
                                            objectName: "hexField"
                                            Accessible.name: qsTr("Hex")
                                            text: "#ffffff"
                                            maximumLength: 7
                                            validator: RegularExpressionValidator { regularExpression: /#[0-9a-fA-F]{6}/ }
                                            onTextEdited: if (acceptableInput) win.setColor(text, "hex")
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Caption { text: qsTr("Red") }
                                        RgbField { id: redField; objectName: "redField"; Accessible.name: qsTr("Red") }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Caption { text: qsTr("Green") }
                                        RgbField { id: greenField; objectName: "greenField"; Accessible.name: qsTr("Green") }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Caption { text: qsTr("Blue") }
                                        RgbField { id: blueField; objectName: "blueField"; Accessible.name: qsTr("Blue") }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    visible: !win.themeAccentEffect
                                    Repeater {
                                        model: [
                                            { name: qsTr("White"), hex: "#ffffff" },
                                            { name: qsTr("Red"), hex: "#ff0000" },
                                            { name: qsTr("Amber"), hex: "#f59e0b" },
                                            { name: qsTr("Green"), hex: "#00ff00" },
                                            { name: qsTr("Teal"), hex: "#008080" },
                                            { name: qsTr("Aqua"), hex: "#00ffff" },
                                            { name: qsTr("Blue"), hex: "#0000ff" },
                                            { name: qsTr("Purple"), hex: "#800080" },
                                            { name: qsTr("Pink"), hex: "#ff1493" }
                                        ]
                                        delegate: Action {
                                            id: swatch
                                            required property var modelData
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 56
                                            Layout.preferredHeight: 48
                                            Layout.minimumWidth: 0
                                            padding: 0
                                            leftPadding: 0
                                            rightPadding: 0
                                            topInset: 0
                                            bottomInset: 0
                                            text: modelData.name
                                            onClicked: win.setColor(modelData.hex, "")
                                            background: Item {}
                                            contentItem: ColumnLayout {
                                                spacing: 5
                                                Rectangle {
                                                    Layout.fillWidth: true
                                                    Layout.preferredHeight: 22
                                                    color: swatch.modelData.hex
                                                    radius: Math.min(4, theme.radius)
                                                    border.width: swatch.activeFocus || color.toString() === win.draftColor.toString() ? 2 : 1
                                                    border.color: swatch.activeFocus ? theme.foreground : win.lineColor
                                                }
                                                Caption {
                                                    Layout.fillWidth: true
                                                    Layout.minimumWidth: 0
                                                    text: swatch.text
                                                    font.pixelSize: 11
                                                    horizontalAlignment: Text.AlignHCenter
                                                    wrapMode: Text.Wrap
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        Caption {
                            Layout.fillWidth: true
                            visible: win.compatibleLights > 0 && win.compatibleLights < win.selectedLighting.length
                            text: qsTr("Applies to %1 of %2 selected lighting channels.")
                                .arg(win.compatibleLights).arg(win.selectedLighting.length)
                            wrapMode: Text.Wrap
                        }
                        FanMonitor {
                            Layout.fillWidth: true
                            lightingPreview: true
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        visible: win.section === 1

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Caption { text: qsTr("Apply to") }
                                Picker {
                                    id: fanPicker
                                    textRole: "name"
                                    model: win.fanGroups
                                    currentIndex: model.findIndex(item => item.key === win.fanTarget)
                                    displayText: win.selectedFans.length > 0 ? currentText : qsTr("No channels available")
                                    enabled: win.fans.length > 0 && !backend.busy
                                    onActivated: index => win.fanTarget = model[index].key
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: false
                                Layout.preferredWidth: win.selectedFans.length > 1 ? 192 : 144
                                spacing: 4
                                Caption { text: win.selectedFans.length > 1 ? qsTr("Speed range") : qsTr("Current speed") }
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: fanPicker.height
                                    color: win.panelColor
                                    border.color: win.lineColor
                                    radius: theme.radius
                                    Heading {
                                        anchors.centerIn: parent
                                        text: win.fanSpeedText()
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: chartContents.implicitHeight + 20
                            color: win.panelColor
                            border.color: win.lineColor
                            radius: theme.radius

                            ColumnLayout {
                                id: chartContents
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 5

                                RowLayout {
                                    Layout.fillWidth: true
                                    Heading { text: qsTr("Fan curve") }
                                    Label {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignRight
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        color: theme.accent
                                        text: win.mixedFanProfiles ? qsTr("Mixed profiles") : win.fanProfileName(win.visibleFanProfile)
                                        font.bold: true
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    visible: backend.fanCurve.length > 1
                                    spacing: 7

                                    ColumnLayout {
                                        id: dutyScale
                                        Layout.fillHeight: true
                                        Caption { text: "100%" }
                                        Item { Layout.fillHeight: true }
                                        Caption { text: "50%" }
                                        Item { Layout.fillHeight: true }
                                        Caption { text: "0%" }
                                    }

                                    Canvas {
                                        id: curveChart
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 58
                                        readonly property var points: backend.fanCurve
                                        readonly property color accent: theme.accent
                                        readonly property color gridColor: win.lineColor
                                        readonly property bool mirrored: win.rightToLeft
                                        onPointsChanged: requestPaint()
                                        onAccentChanged: requestPaint()
                                        onGridColorChanged: requestPaint()
                                        onMirroredChanged: requestPaint()
                                        onWidthChanged: requestPaint()
                                        onHeightChanged: requestPaint()
                                        onPaint: {
                                            const ctx = getContext("2d")
                                            ctx.reset()
                                            if (mirrored) {
                                                ctx.translate(width, 0)
                                                ctx.scale(-1, 1)
                                            }
                                            const top = 4
                                            const bottom = height - 4
                                            const plotHeight = bottom - top
                                            ctx.strokeStyle = gridColor
                                            ctx.lineWidth = 1
                                            for (let duty = 0; duty <= 100; duty += 50) {
                                                const y = bottom - plotHeight * duty / 100
                                                ctx.beginPath()
                                                ctx.moveTo(0, y)
                                                ctx.lineTo(width, y)
                                                ctx.stroke()
                                            }
                                            if (points.length < 2)
                                                return

                                            ctx.save()
                                            ctx.beginPath()
                                            ctx.rect(0, 0, width, height)
                                            ctx.clip()
                                            const first = points[0]
                                            const last = points[points.length - 1]
                                            ctx.beginPath()
                                            ctx.moveTo(0, bottom - plotHeight * first.y / 100)
                                            for (const point of points)
                                                ctx.lineTo(width * point.x / 100, bottom - plotHeight * point.y / 100)
                                            ctx.lineTo(Math.max(width, width * last.x / 100), bottom - plotHeight * last.y / 100)
                                            ctx.strokeStyle = accent
                                            ctx.lineWidth = 2
                                            ctx.stroke()
                                            ctx.lineTo(Math.max(width, width * last.x / 100), bottom)
                                            ctx.lineTo(0, bottom)
                                            ctx.closePath()
                                            ctx.fillStyle = Qt.alpha(accent, 0.13)
                                            ctx.fill()
                                            ctx.restore()
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    visible: backend.fanCurve.length > 1
                                    spacing: 7
                                    Item { Layout.preferredWidth: dutyScale.width }
                                    Caption { text: "0 °C" }
                                    Caption {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: backend.fanCurveSensor === 0 ? qsTr("CPU temperature") : qsTr("Temperature")
                                    }
                                    Caption { text: "100 °C" }
                                }

                                Caption {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    visible: win.selectedFans.length > 0 && backend.fanCurve.length < 2
                                    text: win.mixedFanProfiles ? qsTr("Select a preset or set a curve to use one profile for this group.")
                                        : qsTr("No curve data available.")
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7
                            enabled: win.selectedFans.length > 0 && !backend.busy
                            Repeater {
                                model: [
                                    { label: qsTr("Quiet"), profile: "Quiet" },
                                    { label: qsTr("Balanced"), profile: "Normal" },
                                    { label: qsTr("Performance"), profile: "Performance" },
                                    { label: qsTr("Fixed speed"), profile: "CoolerFixed", editor: true, fixed: true },
                                    { label: qsTr("Custom curve"), profile: "CoolerCurve", editor: true, fixed: false }
                                ]
                                delegate: Action {
                                    id: coolingAction
                                    required property int index
                                    required property var modelData
                                    readonly property bool chosen: modelData.editor
                                        ? win.fanProfile.startsWith(modelData.profile)
                                        : win.fanProfile === modelData.profile
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 110
                                    Layout.minimumWidth: 0
                                    Layout.preferredHeight: 42
                                    leftPadding: 4
                                    rightPadding: 4
                                    text: modelData.label
                                    onClicked: {
                                        if (modelData.editor)
                                            win.editFan(modelData.fixed)
                                        else
                                            backend.preset(win.fanTarget, index)
                                    }
                                    background: Rectangle {
                                        radius: theme.radius
                                        color: coolingAction.chosen ? Qt.alpha(theme.accent, 0.17)
                                            : coolingAction.hovered ? Qt.alpha(theme.foreground, 0.08) : win.panelColor
                                        border.color: coolingAction.chosen || coolingAction.visualFocus ? theme.accent : win.lineColor
                                    }
                                    contentItem: Label {
                                        text: coolingAction.text
                                        textFormat: Text.PlainText
                                        verticalAlignment: Text.AlignVCenter
                                        horizontalAlignment: Text.AlignHCenter
                                        wrapMode: Text.Wrap
                                        color: !coolingAction.enabled ? win.mutedColor : coolingAction.chosen ? theme.accent : theme.foreground
                                        font.bold: coolingAction.chosen
                                    }
                                }
                            }
                        }

                        FanMonitor { Layout.fillWidth: true }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        visible: win.section === 2

                        Heading {
                            objectName: "lcdDeviceName"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font.pixelSize: 21
                            text: win.lcd.hardwareName || win.lcd.name || qsTr("No LCD detected")
                        }

                        Picker {
                            id: lcdPicker
                            objectName: "lcdChannelPicker"
                            textRole: "name"
                            visible: win.displays.length > 1
                            model: win.displays.map(channel => ({ key: channel.key, name: win.channelName(channel) }))
                            currentIndex: model.findIndex(item => item.key === win.lcd.key)
                            enabled: !backend.busy
                            onActivated: index => {
                                win.lcdKey = model[index].key
                                win.lcdDraftMode = -1
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Picker {
                                id: lcdModePicker
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                Layout.minimumWidth: 0
                                textRole: "name"
                                model: win.lcdModes
                                enabled: win.lcdIndex >= 0 && !backend.busy
                                currentIndex: model.findIndex(item => item.id === win.lcdMode)
                                displayText: currentIndex >= 0 ? currentText : qsTr("Choose display mode")
                                onActivated: index => win.lcdDraftMode = model[index].id
                            }

                            LcdAction {
                                primary: true
                                text: qsTr("Apply to LCD")
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                Layout.minimumWidth: 0
                                Layout.preferredHeight: lcdModePicker.implicitHeight
                                topInset: 0
                                bottomInset: 0
                                leftInset: 0
                                rightInset: 0
                                enabled: win.lcdIndex >= 0 && !backend.busy
                                    && (win.lcdShowsImage ? (win.editingLcdImage || win.hasOverlayImage
                                        && (win.lcdOverlayChoice !== -2 || win.lcdOverlayMarginDraft !== -1))
                                        : win.lcdMode === 100 ? !!backend.lcdDesign.start && win.lcdDraftMode === 100
                                        : lcdModePicker.currentIndex >= 0)
                                onClicked: {
                                    if (win.lcdShowsImage)
                                        backend.applyLcdImage(win.lcdIndex, lcdPreview.zoom, lcdPreview.panX, lcdPreview.panY,
                                            win.hasOverlayImage ? win.lcdOverlay : -1, !win.editingLcdImage, win.lcdOverlayMargin)
                                    else if (win.lcdMode === 100)
                                        backend.applyLcdDesign(win.lcdIndex)
                                    else
                                        backend.display(win.lcdIndex, win.lcdMode)
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: lcdPanel.implicitHeight + 28
                            color: win.panelColor
                            border.color: win.lineColor
                            radius: theme.radius

                            ColumnLayout {
                                id: lcdPanel
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: win.roomyLcdLayout ? 12 : 10
                                RowLayout {
                                    Layout.fillWidth: true
                                    Heading { text: qsTr("LCD preview") }
                                    Item { Layout.fillWidth: true }
                                    Caption { text: "480 × 480" }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: win.roomyLcdLayout ? 26 : 22
                                    LcdPreview {
                                        id: lcdPreview
                                        objectName: "lcdPreview"
                                        Layout.alignment: Qt.AlignHCenter
                                        readonly property int panelSize: Math.min(244, Math.floor(lcdPanel.width * 0.44))
                                        Layout.preferredWidth: panelSize
                                        Layout.preferredHeight: panelSize
                                        HoverHandler { id: previewHover }
                                        ToolTip.visible: editable && previewHover.hovered
                                        ToolTip.delay: 850
                                        ToolTip.text: qsTr("Drag to move. Scroll on the preview to zoom.")
                                        media: win.editingLcdImage ? backend.lcdMedia
                                            : win.lcdShowsImage ? win.lcd.lcdImage || "" : ""
                                        animated: win.editingLcdImage ? backend.lcdMediaAnimated : !!win.lcd.lcdImageAnimated
                                        editable: win.editingLcdImage
                                        orientation: (win.lcd.lcdRotation || 0) * 90
                                        mediaRect: editable ? backend.lcdFrame(zoom, panX, panY) : Qt.rect(0, 0, 480, 480)
                                        gauge: win.lcdGauge
                                        gaugeFraction: win.gaugeTemperature / (win.lcdGauge.sensor === 2 ? 60 : 100)
                                        overlayMargin: win.lcdOverlayMargin
                                        readings: {
                                            if (!win.hasOverlayImage)
                                                return []
                                            const cpu = { label: qsTr("CPU temperature"), value: win.temperature(backend.cpu) }
                                            const gpu = { label: qsTr("GPU temperature"), value: win.temperature(backend.gpu) }
                                            const coolant = { label: qsTr("Coolant temperature"), value: win.temperature(win.lcd.temperature) }
                                            switch (win.lcdOverlay) {
                                            case 0: return [coolant]
                                            case 1: return [{ label: qsTr("Pump speed"), value: win.lcd.rpm >= 0 ? qsTr("%1 RPM").arg(win.lcd.rpm) : "—" }]
                                            case 2: return [cpu]
                                            case 3: return [gpu]
                                            case 4: return [cpu, gpu, coolant]
                                            case 6: return [cpu, gpu]
                                            case 9: return [{ label: qsTr("Clock"), value: clock.toLocaleTimeString(Qt.locale(translator.language), Locale.ShortFormat) }]
                                            default: return []
                                            }
                                        }
                                        outline: win.lineColor
                                        backing: win.panelColor
                                        property date clock: new Date()
                                        Timer {
                                            interval: 1000
                                            repeat: true
                                            running: win.active && win.section === 2 && (win.lcdMode === 9 || win.hasOverlayImage && win.lcdOverlay === 9)
                                            triggeredOnStart: true
                                            onTriggered: lcdPreview.clock = new Date()
                                        }
                                        readingLabel: {
                                            if (win.lcdMode === 100 && win.lcdGauge.start)
                                                return [qsTr("CPU temperature"), qsTr("GPU temperature"), qsTr("Coolant temperature")][win.lcdGauge.sensor]
                                            if (win.lcdShowsImage && !win.editingLcdImage)
                                                return qsTr("Choose an image or GIF")
                                            const mode = win.lcdModes.find(item => item.id === win.lcdMode)
                                            return mode ? mode.name : qsTr("LCD display")
                                        }
                                        reading: {
                                            switch (win.lcdMode) {
                                            case 0: return win.temperature(win.lcd.temperature)
                                            case 1: return win.lcd.rpm >= 0 ? qsTr("%1 RPM").arg(win.lcd.rpm) : "—"
                                            case 2: return win.temperature(backend.cpu)
                                            case 3: return win.temperature(backend.gpu)
                                            case 4: return win.temperature(win.lcd.temperature)
                                            case 6: return win.temperature(backend.cpu) + "\n" + win.temperature(backend.gpu)
                                            case 100: return win.lcdGauge.start ? win.temperature(win.gaugeTemperature) : ""
                                            case 9: return clock.toLocaleTimeString(Qt.locale(translator.language), Locale.ShortFormat)
                                            default: return ""
                                            }
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        Layout.alignment: Qt.AlignVCenter
                                        spacing: win.roomyLcdLayout ? 8 : 5
                                        GridLayout {
                                            Layout.fillWidth: true
                                            columns: 2
                                            rowSpacing: win.roomyLcdLayout ? 9 : 6
                                            columnSpacing: win.roomyLcdLayout ? 10 : 6
                                            enabled: win.lcdIndex >= 0 && !backend.busy
                                            CompactLcdAction {
                                                text: qsTr("Choose image")
                                                onClicked: backend.chooseLcdImage()
                                            }
                                            CompactLcdAction {
                                                text: qsTr("Add GIPHY GIF")
                                                onClicked: giphyDialog.open()
                                            }
                                            CompactLcdAction {
                                                text: qsTr("Generate with AI")
                                                onClicked: aiDialog.open()
                                            }
                                            CompactLcdAction {
                                                objectName: "openSavedGifs"
                                                text: qsTr("Saved GIFs")
                                                onClicked: {
                                                    savedGifsDialog.saving = false
                                                    savedGifsDialog.open()
                                                }
                                            }
                                            CompactLcdAction {
                                                visible: win.editingLcdImage && backend.lcdMediaAnimated
                                                text: qsTr("Save GIF")
                                                onClicked: {
                                                    savedGifsDialog.saving = true
                                                    savedGifsDialog.open()
                                                }
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            visible: win.hasOverlayImage
                                            Caption { text: qsTr("Reading overlay") }
                                            Picker {
                                                id: lcdOverlayPicker
                                                objectName: "lcdOverlayPicker"
                                                Layout.minimumWidth: 0
                                                Layout.preferredHeight: 40
                                                textRole: "name"
                                                model: win.lcdOverlayModes
                                                currentIndex: model.findIndex(option => option.id === win.lcdOverlay)
                                                enabled: !backend.busy
                                                onActivated: index => win.lcdOverlayChoice = model[index].id
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            visible: win.hasOverlayImage && win.lcdOverlay >= 0
                                            Caption { text: qsTr("Overlay position") }
                                            Slider {
                                                objectName: "lcdOverlayPosition"
                                                Layout.fillWidth: true
                                                Accessible.name: qsTr("Overlay position")
                                                from: 10
                                                to: 100
                                                stepSize: 1
                                                value: win.lcdOverlayMargin
                                                enabled: !backend.busy
                                                onMoved: win.lcdOverlayMarginDraft = value
                                            }
                                            ToolButton {
                                                id: resetLcdOverlayPosition
                                                objectName: "resetLcdOverlayPosition"
                                                text: "↺"
                                                font.pixelSize: 21
                                                Accessible.name: qsTr("Reset overlay position")
                                                ToolTip.visible: hovered
                                                ToolTip.text: qsTr("Reset overlay position")
                                                enabled: !backend.busy && win.lcdOverlayMargin !== win.defaultLcdOverlayMargin
                                                onClicked: win.lcdOverlayMarginDraft = win.defaultLcdOverlayMargin
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            visible: win.editingLcdImage
                                            Caption { text: qsTr("Zoom") }
                                            Slider {
                                                Layout.fillWidth: true
                                                from: 0.5
                                                to: 4
                                                stepSize: 0.01
                                                value: lcdPreview.zoom
                                                onMoved: lcdPreview.changeZoom(value)
                                            }
                                            ToolButton {
                                                text: "↺"
                                                font.pixelSize: 21
                                                Accessible.name: qsTr("Reset framing")
                                                ToolTip.visible: hovered
                                                ToolTip.text: qsTr("Reset framing")
                                                onClicked: lcdPreview.resetFraming()
                                            }
                                        }

                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Popup {
        id: aiDialog
        objectName: "aiDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(540, win.width - 40)
        padding: 22
        modal: true
        focus: true
        readonly property bool generating: backend.status === "aiGenerating"
        closePolicy: generating ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onOpened: aiPrompt.forceActiveFocus()
        background: Rectangle {
            color: theme.background
            border.color: theme.accent
            radius: theme.radius
        }
        contentItem: ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Heading { text: qsTr("Generate with AI") }
            Picker {
                enabled: !aiDialog.generating
                id: aiKind
                objectName: "aiKind"
                Layout.fillWidth: true
                textRole: "name"
                valueRole: "type"
                model: [
                    { type: "image", name: qsTr("Still image") },
                    { type: "dashboard", name: qsTr("Live temperature gauge") }
                ]
            }
            Caption {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: aiKind.currentValue === "dashboard" ? qsTr("Your agent designs a gauge. Cooler supplies the live temperature.")
                    : qsTr("Uses your Omarchy agent’s image tools.")
            }
            TextField {
                id: aiPrompt
                objectName: "aiPrompt"
                readOnly: aiDialog.generating
                Layout.fillWidth: true
                placeholderText: qsTr("Describe the LCD visual")
                maximumLength: 2000
                onAccepted: if (generateLcdAction.enabled) generateLcdAction.clicked()
            }
            CheckBox {
                id: matchAgentTheme
                text: qsTr("Match Omarchy theme")
                visible: theme.generationPalette.length > 0
                enabled: !aiDialog.generating
                checked: /omarchy|(?:current|selected|desktop)\s+theme/i.test(aiPrompt.text)
            }
            CheckBox {
                id: useWallpaperTextures
                objectName: "useWallpaperTextures"
                text: qsTr("Use wallpaper textures as inspiration")
                visible: aiKind.currentValue === "image" && theme.generationWallpaper().length > 0
                enabled: !aiDialog.generating
            }
            ProgressBar {
                Layout.fillWidth: true
                visible: aiDialog.generating
                indeterminate: true
            }
            Caption {
                objectName: "aiGenerationStatus"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: text.length > 0
                text: backend.status === "aiReady" ? "" : win.generationMessage(backend.status)
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                LcdAction {
                    text: aiDialog.generating ? qsTr("Cancel generation") : qsTr("Close")
                    onClicked: {
                        if (aiDialog.generating)
                            backend.cancelLcdGeneration()
                        else
                            aiDialog.close()
                    }
                }
                LcdAction {
                    id: generateLcdAction
                    objectName: "generateLcdAction"
                    text: qsTr("Generate")
                    primary: true
                    enabled: aiPrompt.text.trim().length > 0 && !backend.busy
                    onClicked: backend.generateLcd(aiKind.currentValue, aiPrompt.text,
                        matchAgentTheme.checked ? theme.generationPalette : "",
                        useWallpaperTextures.checked && aiKind.currentValue === "image" ? theme.generationWallpaper() : "")
                }
            }
        }
    }

    Popup {
        id: savedGifsDialog
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 22
        width: Math.min(560, win.width - 40)
        property bool saving: false
        property string errorText: ""
        onOpened: {
            errorText = ""
            if (saving) {
                gifName.clear()
                gifName.forceActiveFocus()
            }
        }
        background: Rectangle {
            color: theme.background
            border.color: theme.accent
            radius: theme.radius
        }
        contentItem: ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Heading { text: savedGifsDialog.saving ? qsTr("Save GIF") : qsTr("Saved GIFs") }
            TextField {
                id: gifName
                Layout.fillWidth: true
                visible: savedGifsDialog.saving
                placeholderText: qsTr("GIF name")
                maximumLength: 80
                onAccepted: if (saveGifAction.enabled) saveGifAction.clicked()
            }
            Caption {
                visible: !savedGifsDialog.saving && savedGifList.count === 0
                text: qsTr("No saved GIFs yet.")
            }
            GridView {
                id: savedGifList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Math.ceil(count / 3), 2) * cellHeight
                visible: !savedGifsDialog.saving && count > 0
                cellWidth: (width - 12) / 3
                cellHeight: 144
                clip: true
                model: backend.savedGifs
                ScrollBar.vertical: ScrollBar {}
                delegate: ColumnLayout {
                    id: savedTile
                    required property var modelData
                    width: savedGifList.cellWidth - 8
                    height: savedGifList.cellHeight - 8
                    spacing: 2
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 80
                        Button {
                            id: savedPreview
                            anchors.fill: parent
                            enabled: !backend.busy
                            padding: 0
                            Accessible.name: savedTile.modelData.name
                            background: Item {}
                            contentItem: AnimatedImage {
                                objectName: "savedGifAnimation"
                                source: savedTile.modelData.media
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                cache: false
                                playing: savedGifsDialog.opened && visible
                            }
                            onClicked: {
                                const draft = backend.openSavedGif(savedTile.modelData.id)
                                if (draft.name) {
                                    lcdPreview.changeZoom(draft.zoom)
                                    lcdPreview.panX = draft.x
                                    lcdPreview.panY = draft.y
                                    savedGifsDialog.close()
                                } else {
                                    savedGifsDialog.errorText = qsTr("Could not open the saved GIF.")
                                }
                            }
                        }
                        AbstractButton {
                            id: deleteGifIcon
                            objectName: "deleteSavedGif"
                            anchors.top: parent.top
                            anchors.right: parent.right
                            LayoutMirroring.enabled: false
                            width: 30
                            height: 30
                            padding: 0
                            enabled: !backend.busy
                            text: "×"
                            Accessible.name: qsTr("Delete")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Delete")
                            contentItem: Label {
                                text: deleteGifIcon.text
                                color: deleteGifIcon.hovered || deleteGifIcon.visualFocus ? theme.accent : "white"
                                style: Text.Outline
                                styleColor: "black"
                                font.pixelSize: 23
                                font.bold: true
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            onClicked: {
                                confirmGifDeletion.gifId = savedTile.modelData.id
                                confirmGifDeletion.gifTitle = savedTile.modelData.name
                                confirmGifDeletion.open()
                            }
                        }
                    }
                    Caption {
                        Layout.fillWidth: true
                        color: savedPreview.visualFocus ? theme.accent : win.mutedColor
                        text: savedTile.modelData.name
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignHCenter
                    }

                }
            }
            Caption {
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.Wrap
                text: savedGifsDialog.errorText
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                LcdAction { text: qsTr("Cancel"); onClicked: savedGifsDialog.close() }
                LcdAction {
                    id: saveGifAction
                    primary: true
                    visible: savedGifsDialog.saving
                    text: qsTr("Save GIF")
                    enabled: gifName.text.trim().length > 0 && !backend.busy
                    onClicked: {
                        if (backend.saveGif(gifName.text, lcdPreview.zoom, lcdPreview.panX, lcdPreview.panY))
                            savedGifsDialog.close()
                        else
                            savedGifsDialog.errorText = qsTr("Could not save the GIF.")
                    }
                }
            }
        }
    }

    Popup {
        id: confirmUninstall
        objectName: "confirmUninstall"
        anchors.centerIn: Overlay.overlay
        width: Math.min(420, win.width - 40)
        padding: 20
        modal: true
        focus: true
        property bool launchFailed: false
        onOpened: {
            launchFailed = false
            cancelUninstall.forceActiveFocus()
        }
        background: Rectangle {
            color: theme.background
            border.color: theme.accent
            radius: theme.radius
        }
        contentItem: ColumnLayout {
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Heading { text: qsTr("Uninstall Cooler") }
            Caption {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: backend.packagedInstall
                    ? qsTr("This removes the app and widget. Saved profiles and media are kept.")
                    : qsTr("This removes the app, widget, hardware service, and saved Cooler data.")
            }
            Caption {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: confirmUninstall.launchFailed
                text: qsTr("Could not open the uninstaller.")
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                LcdAction {
                    id: cancelUninstall
                    text: qsTr("Cancel")
                    onClicked: confirmUninstall.close()
                }
                LcdAction {
                    primary: true
                    text: qsTr("Uninstall")
                    enabled: !backend.busy
                    onClicked: {
                        if (backend.uninstall()) {
                            confirmUninstall.close()
                            win.close()
                        } else {
                            confirmUninstall.launchFailed = true
                        }
                    }
                }
            }
        }
    }

    Popup {
        id: confirmGifDeletion
        anchors.centerIn: Overlay.overlay
        width: Math.min(380, win.width - 40)
        padding: 20
        modal: true
        focus: true
        property string gifId: ""
        property string gifTitle: ""
        onOpened: cancelGifDeletion.forceActiveFocus()
        background: Rectangle {
            color: theme.background
            border.color: theme.accent
            radius: theme.radius
        }
        contentItem: ColumnLayout {
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Heading { text: qsTr("Confirm deletion") }
            Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Delete “%1” from Saved GIFs?").arg(confirmGifDeletion.gifTitle)
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                LcdAction {
                    id: cancelGifDeletion
                    text: qsTr("Cancel")
                    onClicked: confirmGifDeletion.close()
                }
                LcdAction {
                    primary: true
                    objectName: "confirmDeleteSavedGif"
                    text: qsTr("Delete")
                    enabled: !backend.busy
                    onClicked: {
                        const zoom = lcdPreview.zoom
                        const x = lcdPreview.panX
                        const y = lcdPreview.panY
                        const removed = backend.removeSavedGif(confirmGifDeletion.gifId)
                        lcdPreview.changeZoom(zoom)
                        lcdPreview.panX = x
                        lcdPreview.panY = y
                        savedGifsDialog.errorText = removed ? "" : qsTr("Could not remove the saved GIF.")
                        confirmGifDeletion.close()
                    }
                }
            }
        }
    }

    Popup {
        id: giphyDialog
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 22
        width: Math.min(644, win.width - 40)
        onOpened: if (backend.giphyReady) giphyQuery.forceActiveFocus()
        background: Rectangle {
            color: theme.background
            border.color: theme.accent
            radius: theme.radius
        }
        contentItem: ColumnLayout {
            implicitWidth: 600
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Heading { text: qsTr("Add GIPHY GIF") }

            RowLayout {
                Layout.fillWidth: true
                visible: backend.giphyReady
                TextField {
                    id: giphyQuery
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search GIPHY")
                    maximumLength: 50
                    onAccepted: if (searchGifs.enabled) searchGifs.clicked()
                }
                LcdAction {
                    id: searchGifs
                    primary: true
                    text: qsTr("Search")
                    enabled: giphyQuery.text.trim().length > 0 && backend.giphyStatus !== "searching"
                    onClicked: backend.searchGiphy(giphyQuery.text)
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: !backend.giphyReady
                Caption {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Enter a GIPHY API key to enable search.")
                }
                LcdAction {
                    text: qsTr("Open Settings")
                    onClicked: {
                        giphyDialog.close()
                        win.section = 3
                        settingsKey.forceActiveFocus()
                    }
                }
            }
            Caption {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: text.length > 0
                text: {
                    switch (backend.giphyStatus) {
                    case "searching": return qsTr("Searching GIPHY…")
                    case "empty": return qsTr("No GIFs found.")
                    case "keyRejected": return qsTr("GIPHY rejected the API key.")
                    case "rateLimited": return qsTr("GIPHY search limit reached. Try again later.")
                    case "searchFailed": return qsTr("GIPHY search failed. Try again.")
                    default: return ""
                    }
                }
            }
            GridView {
                id: gifResults
                Layout.fillWidth: true
                Layout.preferredHeight: visible ? 224 : 0
                visible: backend.giphyReady && count > 0
                clip: true
                keyNavigationEnabled: true
                cellWidth: width / 4
                cellHeight: 110
                model: backend.giphyResults
                ScrollBar.vertical: ScrollBar {}
                delegate: Button {
                    id: gifTile
                    required property var modelData
                    width: gifResults.cellWidth - 8
                    height: gifResults.cellHeight - 8
                    enabled: !backend.busy
                    Accessible.name: modelData.title || qsTr("Load GIF")
                    padding: 3
                    background: Rectangle {
                        color: win.panelColor
                        radius: theme.radius
                        border.color: gifTile.hovered || gifTile.visualFocus ? theme.accent : win.lineColor
                    }
                    contentItem: AnimatedImage {
                        source: modelData.thumbnail
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        cache: false
                        playing: giphyDialog.opened && visible
                    }
                    onClicked: {
                        backend.downloadGiphy(modelData.link, modelData.title || qsTr("Untitled GIF"))
                        giphyDialog.close()
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Image {
                    Layout.preferredWidth: 150
                    Layout.preferredHeight: 34
                    source: theme.light ? "giphy-light.png" : "giphy-dark.png"
                    fillMode: Image.PreserveAspectFit
                    Accessible.name: "Powered by GIPHY"
                }
                Item { Layout.fillWidth: true }
                LcdAction { text: qsTr("Cancel"); onClicked: giphyDialog.close() }
            }

        }
    }

    Popup {
        id: fanEditor
        property bool fixed: true
        property string target: ""
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.accent
            radius: theme.radius
        }
        contentItem: ColumnLayout {
            implicitWidth: 380
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Heading { text: fanEditor.fixed ? qsTr("Fixed speed") : qsTr("Custom curve") }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: fanEditor.fixed ? qsTr("Run the selected fans at a constant duty percentage.")
                                     : qsTr("Set fan duty at three CPU temperatures. The fan ramps to 100% at 85 °C.")
            }
            GridLayout {
                columns: 2
                Label { text: fanEditor.fixed ? qsTr("Fan duty (%)") : qsTr("35 °C and below (%)") }
                SpinBox { id: slowSpeed; from: 20; to: 100; editable: true; Material.roundedScale: theme.radius }
                Label { text: qsTr("55 °C (%)"); visible: !fanEditor.fixed }
                SpinBox { id: mediumSpeed; from: slowSpeed.value; to: 100; editable: true; visible: !fanEditor.fixed; Material.roundedScale: theme.radius }
                Label { text: qsTr("70 °C (%)"); visible: !fanEditor.fixed }
                SpinBox { id: highSpeed; from: mediumSpeed.value; to: 100; editable: true; visible: !fanEditor.fixed; Material.roundedScale: theme.radius }
            }
            RowLayout {
                Layout.alignment: Qt.AlignTrailing
                Action { text: qsTr("Cancel"); onClicked: fanEditor.close() }
                Action {
                    text: qsTr("Apply")
                    enabled: !backend.busy
                    onClicked: {
                        backend.fanSettings(fanEditor.target, fanEditor.fixed, slowSpeed.value, mediumSpeed.value, highSpeed.value)
                        fanEditor.close()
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
            Label { text: qsTr("%1 · Edit fan curve").arg("C") }
            Label { text: qsTr("%1 · Open lighting").arg("L") }
            Label { text: qsTr("%1 · Open cooling").arg("F") }
            Label { text: qsTr("%1 · Open LCD").arg("D") }
            Label { text: qsTr("%1 · Open Settings").arg("S") }
            Label { text: qsTr("%1 · Open GIPHY on LCD").arg("G") }
            Label { text: qsTr("%1 · Generate an LCD visual").arg("A") }
            Label { text: qsTr("%1 · Refresh").arg("Space") }
            Label { text: qsTr("%1 · Show shortcuts").arg("?") }
            Label { text: qsTr("%1 · Close window").arg("Q") }
        }
    }
}

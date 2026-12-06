import QtQuick
import Quickshell
import Quickshell.Io
import qs.Commons
import qs.Commons as Commons
import qs.Ui

BarWidget {
  id: root
  moduleName: "james.cooler"
  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  property var readings: ({})

  function temperature(value, digits, unit) {
    return Number.isFinite(value) && value > 0 && value <= 150
      ? Commons.I18n.formatNumber(value, digits) + unit : "—"
  }

  function rpm(value) {
    return Number.isInteger(value) && value >= 0 && value <= 30000
      ? Commons.I18n.formatNumber(value, 0) : "—"
  }

  function metricLines() {
    const lines = [
      strings.t("cpuTemperature").arg(temperature(readings.cpu, 1, " °C")),
      strings.t("gpuTemperature").arg(temperature(readings.gpu, 1, " °C")),
      strings.t("coolantTemperature").arg(temperature(readings.coolant, 1, " °C")),
      strings.t("pumpSpeed").arg(rpm(readings.pump))
    ]
    const fans = Array.isArray(readings.fans) ? readings.fans.slice(0, 8) : []
    for (const hub of fans) {
      if (!hub || !Number.isInteger(hub.hub) || hub.hub < 1 || hub.hub > 99 || !Array.isArray(hub.rpm))
        continue
      const speeds = hub.rpm.slice(0, 16).map(rpm).join(" · ")
      if (speeds)
        lines.push(strings.t("fanSpeeds").arg(Commons.I18n.formatNumber(hub.hub, 0)).arg(speeds))
    }
    return lines.join("\n")
  }

  Translations { id: strings; directory: Qt.resolvedUrl("i18n") }

  Timer {
    interval: 5000
    repeat: true
    triggeredOnStart: true
    running: root.visible
    onTriggered: if (!sensor.running) sensor.running = true
  }

  Process {
    id: sensor
    command: [Quickshell.env("HOME") + "/.local/bin/cooler", "--metrics"]
    stdout: StdioCollector {
      onStreamFinished: {
        try {
          root.readings = text.length <= 8192 ? JSON.parse(text) || {} : {}
        } catch (error) {
          root.readings = {}
        }
      }
    }
    onExited: function(code) { if (code !== 0) root.readings = {} }
  }

  WidgetButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    text: strings.t("barTemperatures")
      .arg(root.temperature(root.readings.cpu, 0, "°"))
      .arg(root.temperature(root.readings.gpu, 0, "°"))
      .arg(root.temperature(root.readings.coolant, 0, "°"))
    tooltipText: root.metricLines()
    onTooltipTextChanged: {
      if (tooltipHovered && bar)
        bar.showTooltip(button, tooltipText)
    }
    onPressed: function(mouseButton) {
      if (mouseButton === Qt.LeftButton)
        root.bar.run("uwsm-app -- cooler.desktop")
    }
  }
}

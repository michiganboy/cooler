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

  property real temperature: -1

  Translations { id: strings; directory: Qt.resolvedUrl("i18n") }

  Timer {
    interval: 5000
    repeat: true
    triggeredOnStart: true
    running: root.visible
    onTriggered: sensor.running = true
  }

  Process {
    id: sensor
    command: [Quickshell.env("HOME") + "/.local/bin/cooler", "--cpu"]
    stdout: StdioCollector {
      onStreamFinished: {
        const value = text.trim()
        root.temperature = /^\d{1,3}(\.\d+)?$/.test(value) && Number(value) <= 150 ? Number(value) : -1
      }
    }
    onExited: function(code) { if (code !== 0) root.temperature = -1 }
  }

  WidgetButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    text: root.temperature < 0 ? "󰔏 —" : "󰔏 " + Commons.I18n.formatNumber(root.temperature, 0) + " °C"
    tooltipText: strings.t("tooltip")
    onPressed: function(mouseButton) {
      if (mouseButton === Qt.LeftButton)
        root.bar.run("uwsm-app -- cooler.desktop")
    }
  }
}

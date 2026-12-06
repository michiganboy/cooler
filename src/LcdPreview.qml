import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    required property url media
    required property bool animated
    required property bool editable
    required property rect mediaRect
    required property string reading
    required property string readingLabel
    required property color outline
    required property color backing
    readonly property bool showingImage: media.toString().length > 0
    property int orientation: 0
    property real zoom: 1
    property real panX: 0
    property real panY: 0

    implicitWidth: 264
    implicitHeight: implicitWidth

    function changeZoom(value) {
        zoom = Math.max(0.5, Math.min(4, value))
    }

    function resetFraming() {
        zoom = 1
        panX = 0
        panY = 0
    }

    Item {
        id: viewport
        anchors.fill: parent
        anchors.margins: 8

        Rectangle {
            id: sourceFrame
            anchors.fill: parent
            color: "black"
            clip: true
            rotation: root.orientation

            Loader {
                active: root.showingImage
                x: root.mediaRect.x * sourceFrame.width / 480
                y: root.mediaRect.y * sourceFrame.height / 480
                width: root.mediaRect.width * sourceFrame.width / 480
                height: root.mediaRect.height * sourceFrame.height / 480
                sourceComponent: root.animated ? animatedMedia : stillMedia
            }

            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width * 0.82
                spacing: 4
                visible: !root.showingImage
                Label {
                    Layout.fillWidth: true
                    text: root.readingLabel
                    textFormat: Text.PlainText
                    horizontalAlignment: Text.AlignHCenter
                    color: "#bababa"
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: root.reading
                    textFormat: Text.PlainText
                    horizontalAlignment: Text.AlignHCenter
                    color: "white"
                    font.pixelSize: 32
                    font.bold: true
                }
            }
        }
    }

    // Cover the square frame outside the active circle in both Qt renderers.
    Canvas {
        id: bezel
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        Connections {
            target: root
            function onOutlineChanged() { bezel.requestPaint() }
            function onBackingChanged() { bezel.requestPaint() }
        }
        onPaint: {
            const ctx = getContext("2d")
            const radius = Math.min(width, height) / 2
            if (radius <= 8)
                return
            ctx.reset()
            ctx.fillStyle = root.backing
            ctx.fillRect(0, 0, width, height)
            ctx.beginPath()
            ctx.arc(width / 2, height / 2, radius - 0.5, 0, 2 * Math.PI)
            ctx.fillStyle = "#101010"
            ctx.fill()
            ctx.strokeStyle = root.outline
            ctx.stroke()
            ctx.globalCompositeOperation = "destination-out"
            ctx.beginPath()
            ctx.arc(width / 2, height / 2, radius - 8, 0, 2 * Math.PI)
            ctx.fillStyle = "black"
            ctx.fill()
        }
    }

    Component {
        id: stillMedia
        Image {
            source: root.media
            asynchronous: true
            cache: false
            autoTransform: false
            fillMode: Image.Stretch
        }
    }

    Component {
        id: animatedMedia
        AnimatedImage {
            source: root.media
            cache: false
            playing: root.visible
            autoTransform: false
            fillMode: Image.Stretch
        }
    }

    DragHandler {
        id: pan
        target: null
        enabled: root.editable
        property real originX: 0
        property real originY: 0
        onActiveChanged: {
            if (active) {
                originX = root.panX
                originY = root.panY
            }
        }
        onActiveTranslationChanged: {
            if (!active || viewport.width <= 0)
                return
            const angle = -root.orientation * Math.PI / 180
            const sine = Math.sin(angle)
            const cosine = Math.cos(angle)
            const dx = activeTranslation.x / viewport.width
            const dy = activeTranslation.y / viewport.height
            root.panX = Math.max(-2, Math.min(2, originX + dx * cosine - dy * sine))
            root.panY = Math.max(-2, Math.min(2, originY + dx * sine + dy * cosine))
        }
    }

    WheelHandler {
        target: null
        enabled: root.editable
        onWheel: function(event) {
            root.changeZoom(root.zoom * Math.pow(1.12, event.angleDelta.y / 120))
            event.accepted = true
        }
    }
}

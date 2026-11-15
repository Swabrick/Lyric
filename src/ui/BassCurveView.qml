import QtQuick
import Lyric.UI

// The bass stage's frequency response, 20 Hz to 2 kHz, drawn from the controller's curve (dB at log-spaced points).
Rectangle {
    id: view
    property var sound
    property real maxDb: 12
    property real minDb: -3
    implicitHeight: 170
    radius: 10
    color: Theme.pill
    border.width: 1
    border.color: Theme.panelBorder

    Canvas {
        id: canvas
        anchors.fill: parent
        anchors.margins: 12
        antialiasing: true
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const w = width, h = height
            const yOf = (db) => h - (Math.max(view.minDb, Math.min(view.maxDb, db)) - view.minDb) / (view.maxDb - view.minDb) * h
            ctx.lineWidth = 1
            ctx.font = "10px sans-serif"
            ctx.fillStyle = "#8F9290"
            for (const db of [0, 3, 6, 9, 12]) {
                ctx.strokeStyle = db === 0 ? "#3A4247" : "#252C30"
                ctx.beginPath(); ctx.moveTo(0, yOf(db)); ctx.lineTo(w, yOf(db)); ctx.stroke()
                ctx.fillText((db > 0 ? "+" : "") + db + " dB", 2, yOf(db) - 3)
            }
            const freqs = [20, 50, 100, 200, 500, 1000, 2000]
            for (const f of freqs) {
                const x = Math.log(f / 20) / Math.log(100) * w
                ctx.strokeStyle = "#20272A"
                ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, h); ctx.stroke()
                ctx.fillText(f >= 1000 ? (f / 1000) + "k" : "" + f, Math.min(w - 18, x + 2), h - 3)
            }
            const curve = view.sound ? view.sound.bassCurve : []
            if (!curve || curve.length < 2) return
            const grad = ctx.createLinearGradient(0, 0, 0, h)
            grad.addColorStop(0, "rgba(248,227,207,0.30)")
            grad.addColorStop(1, "rgba(248,227,207,0.02)")
            ctx.beginPath()
            ctx.moveTo(0, yOf(0))
            for (let i = 0; i < curve.length; ++i) ctx.lineTo(i / (curve.length - 1) * w, yOf(curve[i]))
            ctx.lineTo(w, yOf(0))
            ctx.closePath()
            ctx.fillStyle = grad
            ctx.fill()
            ctx.beginPath()
            for (let i = 0; i < curve.length; ++i) {
                const x = i / (curve.length - 1) * w
                if (i === 0) ctx.moveTo(x, yOf(curve[i])); else ctx.lineTo(x, yOf(curve[i]))
            }
            ctx.strokeStyle = "#F8E3CF"
            ctx.lineWidth = 2
            ctx.stroke()
        }
    }
    Connections {
        target: view.sound
        function onBassChanged() { canvas.requestPaint() }
    }
    onWidthChanged: canvas.requestPaint()
    Component.onCompleted: canvas.requestPaint()
}

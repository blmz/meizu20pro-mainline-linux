import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: win
    visible: true
    width: 480
    height: 1000
    title: "M2391 硬件工具箱"
    color: "#0B1120"

    property int tabIndex: 0
    property var info: ({
        rtc: "检测中...", rtc_ok: false,
        iris: "检测中...", iris_ok: false,
        haptics: "检测中...", haptics_ok: false,
        cameras: "检测中...", cam_ok: false,
        audio: "检测中...", audio_ok: false,
        sensors: "检测中...", sensors_ok: false,
        battery: "检测中...", soc_temp: "--",
        mem_sleep: "--", succ_fail: "--",
        heading: null, ssc_heading: null, pitch: null, roll: null, lux: null, prox: null, accel: null, gyro: null, mag: null
    })
    property string lastVibMsg: "点击下方按钮测试线性马达震动"
    property string calMsg: ""
    property bool calibrating: false

    function dirName(deg) {
        if (deg === null || deg === undefined) return "待传感器"
        var dirs = ["北", "东北", "东", "东南", "南", "西南", "西", "西北"]
        return dirs[Math.round(((deg % 360) + 360) % 360 / 45) % 8]
    }

    function runHelper(arg, cb) {
        var xhr = new XMLHttpRequest()
        xhr.open("GET", "http://127.0.0.1:18391/" + arg)
        xhr.onreadystatechange = function() {
            if (xhr.readyState === XMLHttpRequest.DONE) {
                if (xhr.status === 200) {
                    try { cb(JSON.parse(xhr.responseText)) } catch (e) {}
                }
            }
        }
        xhr.send()
    }

    function refreshStatus() {
        runHelper("status", function(obj) {
            info = obj
            compassCanvas.requestPaint()
            levelCanvas.requestPaint()
        })
    }

    function calibrateCompass() {
        if (win.calibrating) return
        win.calibrating = true
        win.calMsg = "请在空中画 8 字翻面挥动 8 秒 (远离电脑/磁铁)..."
        runHelper("magcal", function(obj) {
            win.calibrating = false
            win.calMsg = obj.msg || (obj.ok ? "校准完成" : "校准失败")
        })
    }

    function testRtp(mode, label) {
        lastVibMsg = "正在触发 " + label + "..."
        runHelper("rtp?mode=" + mode, function(obj) {
            lastVibMsg = obj.msg || (obj.ok ? "完成" : "失败")
        })
    }

    function refreshSensors() {
        runHelper("sensors", function(obj) {
            var next = Object.assign({}, info)
            next.heading = obj.heading
            next.ssc_heading = obj.ssc_heading
            next.pitch = obj.pitch
            next.roll = obj.roll
            next.lux = obj.lux
            next.prox = obj.prox
            next.accel = obj.accel
            next.gyro = obj.gyro
            next.mag = obj.mag
            next.sensors_ok = obj.sensors_ok
            info = next
            compassCanvas.requestPaint()
            levelCanvas.requestPaint()
        })
    }

    Timer {
        interval: 2500
        running: true
        repeat: true
        onTriggered: refreshStatus()
    }

    Timer {
        interval: 180
        running: win.tabIndex < 2
        repeat: true
        onTriggered: refreshSensors()
    }

    Component.onCompleted: refreshStatus()

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#0F172A" }
            GradientStop { position: 1.0; color: "#060913" }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        // Header
        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: "M2391 硬件工具箱"
                    color: "#F8FAFC"
                    font.pixelSize: 22
                    font.bold: true
                }
                Label {
                    text: "指南针 · 水平仪 · 马达 · 传感器 · 硬件体检"
                    color: "#94A3B8"
                    font.pixelSize: 12
                }
            }
            Rectangle {
                width: 64; height: 34; radius: 10
                color: "#1E293B"; border.color: "#334155"
                Label { anchors.centerIn: parent; text: "退出"; color: "#FCA5A5"; font.pixelSize: 13; font.bold: true }
                MouseArea { anchors.fill: parent; onClicked: Qt.quit() }
            }
        }

        // Tabs
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Repeater {
                model: ["罗盘水平", "马达传感", "硬件体检"]
                delegate: Rectangle {
                    Layout.fillWidth: true
                    height: 44
                    radius: 12
                    color: win.tabIndex === index ? "#0284C7" : "#1E293B"
                    border.color: win.tabIndex === index ? "#38BDF8" : "#334155"
                    Label {
                        anchors.centerIn: parent
                        text: modelData
                        color: win.tabIndex === index ? "#FFFFFF" : "#CBD5E1"
                        font.pixelSize: 15
                        font.bold: win.tabIndex === index
                    }
                    MouseArea { anchors.fill: parent; onClicked: { win.tabIndex = index; refreshStatus() } }
                }
            }
        }

        // Tab 0: Compass + Spirit Level
        ColumnLayout {
            visible: win.tabIndex === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            // Compass Card
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 20
                color: "#111827"
                border.color: "#1E293B"

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "指南针"; color: "#F1F5F9"; font.pixelSize: 17; font.bold: true }
                        Rectangle {
                            width: 78; height: 28; radius: 8
                            color: win.calibrating ? "#92400E" : "#1E293B"
                            border.color: win.calibrating ? "#F59E0B" : "#475569"
                            Label {
                                anchors.centerIn: parent
                                text: win.calibrating ? "校准中..." : "校准罗盘"
                                color: win.calibrating ? "#FDE68A" : "#E2E8F0"
                                font.pixelSize: 11; font.bold: true
                            }
                            MouseArea { anchors.fill: parent; onClicked: calibrateCompass() }
                        }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: info.heading === null ? "等待磁力计 (MMC56X3X)" : (Math.round(info.heading) + "° " + dirName(info.heading))
                            color: info.heading === null ? "#FBBF24" : "#38BDF8"
                            font.pixelSize: 13
                            font.bold: true
                        }
                    }

                    Canvas {
                        id: compassCanvas
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 230
                        Layout.preferredHeight: 230
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            var cx = width / 2, cy = height / 2, r = 98
                            // Outer ring
                            ctx.beginPath()
                            ctx.arc(cx, cy, r, 0, Math.PI * 2)
                            ctx.fillStyle = "#020617"
                            ctx.fill()
                            ctx.lineWidth = 3
                            ctx.strokeStyle = info.heading === null ? "#334155" : "#38BDF8"
                            ctx.stroke()
                            // Ticks
                            for (var a = 0; a < 360; a += 15) {
                                var rad = (a - 90) * Math.PI / 180
                                var len = (a % 90 === 0) ? 14 : (a % 45 === 0 ? 10 : 5)
                                ctx.beginPath()
                                ctx.moveTo(cx + Math.cos(rad) * (r - len), cy + Math.sin(rad) * (r - len))
                                ctx.lineTo(cx + Math.cos(rad) * (r - 2), cy + Math.sin(rad) * (r - 2))
                                ctx.strokeStyle = (a === 0) ? "#EF4444" : (a % 90 === 0 ? "#E2E8F0" : "#475569")
                                ctx.lineWidth = (a % 90 === 0) ? 3 : 1.5
                                ctx.stroke()
                            }
                            // Cardinal labels
                            ctx.fillStyle = "#EF4444"
                            ctx.font = "bold 18px sans-serif"
                            ctx.textAlign = "center"
                            ctx.fillText("N", cx, cy - r + 34)
                            ctx.fillStyle = "#94A3B8"
                            ctx.fillText("S", cx, cy + r - 22)
                            ctx.fillText("E", cx + r - 26, cy + 6)
                            ctx.fillText("W", cx - r + 26, cy + 6)
                            // Needle
                            var h = info.heading === null ? 0 : info.heading
                            ctx.save()
                            ctx.translate(cx, cy)
                            ctx.rotate(-h * Math.PI / 180)
                            ctx.globalAlpha = info.heading === null ? 0.35 : 1.0
                            ctx.beginPath()
                            ctx.moveTo(0, -64); ctx.lineTo(-10, 0); ctx.lineTo(10, 0); ctx.closePath()
                            ctx.fillStyle = "#EF4444"; ctx.fill()
                            ctx.beginPath()
                            ctx.moveTo(0, 64); ctx.lineTo(-10, 0); ctx.lineTo(10, 0); ctx.closePath()
                            ctx.fillStyle = "#64748B"; ctx.fill()
                            ctx.restore()
                            // Center cap
                            ctx.beginPath()
                            ctx.arc(cx, cy, 7, 0, Math.PI * 2)
                            ctx.fillStyle = "#F8FAFC"; ctx.fill()
                        }
                    }

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: win.calMsg !== "" ? win.calMsg : (info.heading === null ? "正在唤醒 SSC 磁力计与加速度计..." : ("倾斜补偿 · SSC " + (info.ssc_heading === null ? "--" : (info.ssc_heading.toFixed(1) + "°")) + (info.mag ? (" · |B|=" + Math.sqrt(info.mag[0]*info.mag[0]+info.mag[1]*info.mag[1]+info.mag[2]*info.mag[2]).toFixed(1) + "μT") : "")))
                        color: "#64748B"
                        font.pixelSize: 11
                    }
                }
            }

            // Spirit Level Card
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 20
                color: "#111827"
                border.color: "#1E293B"

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "水平仪"; color: "#F1F5F9"; font.pixelSize: 17; font.bold: true }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: (info.pitch === null || info.roll === null)
                                  ? "等待加速度计 (ICM4x6xx)"
                                  : ("X:" + info.pitch.toFixed(1) + "°  Y:" + info.roll.toFixed(1) + "°")
                            color: (info.pitch === null) ? "#FBBF24" : "#34D399"
                            font.pixelSize: 13
                            font.bold: true
                        }
                    }

                    Canvas {
                        id: levelCanvas
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 220
                        Layout.preferredHeight: 220
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            var cx = width / 2, cy = height / 2, r = 92
                            ctx.beginPath()
                            ctx.arc(cx, cy, r, 0, Math.PI * 2)
                            ctx.fillStyle = "#020617"; ctx.fill()
                            ctx.strokeStyle = "#334155"; ctx.lineWidth = 3; ctx.stroke()
                            ctx.beginPath()
                            ctx.arc(cx, cy, 56, 0, Math.PI * 2)
                            ctx.strokeStyle = "#1E293B"; ctx.lineWidth = 1.5; ctx.stroke()
                            ctx.beginPath()
                            ctx.arc(cx, cy, 24, 0, Math.PI * 2)
                            ctx.strokeStyle = "#34D399"; ctx.lineWidth = 2; ctx.stroke()
                            // Crosshair
                            ctx.beginPath()
                            ctx.moveTo(cx - r, cy); ctx.lineTo(cx + r, cy)
                            ctx.moveTo(cx, cy - r); ctx.lineTo(cx, cy + r)
                            ctx.strokeStyle = "#1E293B"; ctx.lineWidth = 1; ctx.stroke()
                            // Bubble
                            var px = info.roll === null ? 0 : Math.max(-68, Math.min(68, info.roll * 2.2))
                            var py = info.pitch === null ? 0 : Math.max(-68, Math.min(68, info.pitch * 2.2))
                            var flat = info.roll !== null && Math.abs(info.roll) < 1.5 && Math.abs(info.pitch) < 1.5
                            ctx.save()
                            ctx.globalAlpha = info.roll === null ? 0.35 : 1.0
                            ctx.beginPath()
                            ctx.arc(cx + px, cy + py, 18, 0, Math.PI * 2)
                            ctx.fillStyle = flat ? "#22C55E" : "#38BDF8"
                            ctx.fill()
                            ctx.beginPath()
                            ctx.arc(cx + px - 5, cy + py - 5, 5, 0, Math.PI * 2)
                            ctx.fillStyle = "#E0F2FE"
                            ctx.fill()
                            ctx.restore()
                        }
                    }

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: info.roll === null ? "正在唤醒 SSC 加速度计..." : ("气泡居中即为水平" + (info.gyro ? (" · 角速度 " + info.gyro[0].toFixed(2) + "," + info.gyro[1].toFixed(2) + "," + info.gyro[2].toFixed(2)) : ""))
                        color: "#64748B"
                        font.pixelSize: 11
                    }
                }
            }
        }

        // Tab 1: Haptics + Environment Sensors
        ColumnLayout {
            visible: win.tabIndex === 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            Rectangle {
                Layout.fillWidth: true
                radius: 20
                color: "#111827"
                border.color: "#1E293B"
                Layout.preferredHeight: 230

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "线性马达震动测试"; color: "#F1F5F9"; font.pixelSize: 17; font.bold: true }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: info.haptics_ok ? "已就绪" : "待刷入启用"
                            color: info.haptics_ok ? "#34D399" : "#FBBF24"
                            font.pixelSize: 13; font.bold: true
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: info.haptics
                        color: "#94A3B8"; font.pixelSize: 12
                        elide: Text.ElideRight
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Repeater {
                            model: [
                                { t: "轻点", m: "tick", c: "#1D4ED8" },
                                { t: "机械单击", m: "click", c: "#0284C7" },
                                { t: "清脆双击", m: "double", c: "#0891B2" },
                                { t: "重击快门", m: "heavy", c: "#4F46E5" }
                            ]
                            delegate: Rectangle {
                                Layout.fillWidth: true
                                height: 64
                                radius: 14
                                color: modelData.c
                                Label {
                                    anchors.centerIn: parent
                                    text: modelData.t
                                    color: "#FFFFFF"; font.pixelSize: 13; font.bold: true
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: testRtp(modelData.m, modelData.t)
                                }
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: win.lastVibMsg
                        color: "#CBD5E1"; font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 20
                color: "#111827"
                border.color: "#1E293B"

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    Label { text: "环境与状态传感器"; color: "#F1F5F9"; font.pixelSize: 17; font.bold: true }

                    Repeater {
                        model: [
                            { k: "光线传感器 (ALS)", v: info.lux === null ? "等待亮度变化" : (info.lux.toFixed(1) + " lux") },
                            { k: "距离传感器 (PS)", v: info.prox === null ? "等待状态上报" : info.prox },
                            { k: "传感器中枢", v: info.sensors },
                            { k: "SoC 最高温度", v: info.soc_temp },
                            { k: "电池与供电", v: info.battery }
                        ]
                        delegate: Rectangle {
                            Layout.fillWidth: true
                            height: 52
                            radius: 12
                            color: "#0F172A"
                            border.color: "#1E293B"
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                Label { text: modelData.k; color: "#94A3B8"; font.pixelSize: 13 }
                                Item { Layout.fillWidth: true }
                                Label { text: modelData.v; color: "#F8FAFC"; font.pixelSize: 13; font.bold: true }
                            }
                        }
                    }
                    Item { Layout.fillHeight: true }
                }
            }
        }

        // Tab 2: Hardware Check Dashboard
        ScrollView {
            visible: win.tabIndex === 2
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            ColumnLayout {
                width: win.width - 32
                spacing: 10

                Repeater {
                    model: [
                        { name: "视频硬解 (Iris VPU)", val: info.iris, ok: info.iris_ok },
                        { name: "硬件时钟 (RTC / 闹钟)", val: info.rtc, ok: info.rtc_ok },
                        { name: "线性马达 (AW8697)", val: info.haptics, ok: info.haptics_ok },
                        { name: "传感器中枢 (SSC)", val: info.sensors, ok: info.sensors_ok },
                        { name: "摄像头传感器", val: info.cameras, ok: info.cam_ok },
                        { name: "扬声器与麦克风", val: info.audio, ok: info.audio_ok },
                        { name: "电池状态", val: info.battery, ok: true },
                        { name: "主板最高温度", val: info.soc_temp, ok: true },
                        { name: "睡眠模式 / 计数", val: info.mem_sleep + "  (" + info.succ_fail + ")", ok: info.mem_sleep.indexOf("[s2idle]") >= 0 }
                    ]
                    delegate: Rectangle {
                        Layout.fillWidth: true
                        height: 68
                        radius: 14
                        color: "#111827"
                        border.color: modelData.ok ? "#065F46" : "#78350F"
                        border.width: 1.5

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 10
                            Rectangle {
                                width: 10; height: 10; radius: 5
                                color: modelData.ok ? "#34D399" : "#FBBF24"
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label { text: modelData.name; color: "#F1F5F9"; font.pixelSize: 15; font.bold: true }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.val
                                    color: "#94A3B8"; font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

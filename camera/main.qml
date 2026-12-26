import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: win
    visible: true
    width: 480
    height: 1000
    title: "M2391 相机"
    color: "#000000"

    property int lensIdx: 1
    property int frameTick: 0
    property bool frontIsA: true
    property bool torchOn: false
    property bool awbOn: true
    property int evVal: 0
    property string statusMsg: "1× 主摄 · 就绪"
    property string lastPhoto: ""
    property bool showLast: false
    property bool loading: false
    property var lensNames: ["0.5× 超广角", "1× 主摄", "2× 长焦", "前摄"]
    property var lensShort: ["0.5×", "1×", "2×", "前摄"]

    function api(path, cb) {
        var xhr = new XMLHttpRequest()
        xhr.open("GET", "http://127.0.0.1:18392" + path)
        xhr.onreadystatechange = function() {
            if (xhr.readyState === XMLHttpRequest.DONE && xhr.status === 200) {
                try { if (cb) cb(JSON.parse(xhr.responseText)) } catch (e) {}
            }
        }
        xhr.send()
    }

    function switchLens(idx) {
        if (idx === win.lensIdx) return
        win.lensIdx = idx
        win.statusMsg = "正在切换 " + win.lensNames[idx] + "..."
        api("/select?cam=" + idx, function(o) {
            win.statusMsg = win.lensNames[idx] + " · 实时预览"
        })
    }

    function snap() {
        flashAnim.restart()
        win.statusMsg = "正在保存..."
        api("/snap", function(obj) {
            if (obj.ok) {
                win.lastPhoto = "file://" + obj.path
                var fn = obj.path.split("/").pop()
                win.statusMsg = "已保存 " + fn + " (" + Math.round(obj.bytes/1024) + " KB)"
            } else {
                win.statusMsg = obj.msg || "拍照失败"
            }
        })
    }

    function quitApp() {
        pollTimer.stop()
        api("/stop", function() { Qt.quit() })
        quitFallback.start()
    }

    Timer { id: quitFallback; interval: 500; onTriggered: Qt.quit() }

    Timer {
        id: pollTimer
        interval: 90
        running: !win.showLast
        repeat: true
        onTriggered: {
            if (win.loading) return
            win.loading = true
            win.frameTick++
            var url = "http://127.0.0.1:18392/frame?t=" + win.frameTick
            if (win.frontIsA) imgB.source = url
            else imgA.source = url
        }
    }

    Component.onCompleted: api("/select?cam=1", null)
    onClosing: function(close) {
        pollTimer.stop()
        api("/stop", null)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            height: 58
            color: "#111827"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 6

                Rectangle {
                    height: 34; Layout.preferredWidth: 58; radius: 10
                    color: win.torchOn ? "#B45309" : "#1E293B"
                    border.color: win.torchOn ? "#FBBF24" : "#334155"
                    Label { anchors.centerIn: parent; text: win.torchOn ? "灯开" : "闪光"; color: "#F8FAFC"; font.pixelSize: 12; font.bold: true }
                    MouseArea { anchors.fill: parent; onClicked: api("/torch?on=" + (win.torchOn ? "0" : "1"), function(o){ win.torchOn = o.torch }) }
                }
                Rectangle {
                    height: 34; Layout.preferredWidth: 54; radius: 10
                    color: win.awbOn ? "#0369A1" : "#1E293B"
                    border.color: win.awbOn ? "#38BDF8" : "#334155"
                    Label { anchors.centerIn: parent; text: "AWB"; color: "#F8FAFC"; font.pixelSize: 12; font.bold: true }
                    MouseArea { anchors.fill: parent; onClicked: api("/awb?on=" + (win.awbOn ? "0" : "1"), function(o){ win.awbOn = o.awb; win.statusMsg = o.awb ? "自动白平衡开" : "自动白平衡关" }) }
                }
                Rectangle {
                    height: 34; Layout.preferredWidth: 74; radius: 10
                    color: "#1E293B"; border.color: "#334155"
                    RowLayout {
                        anchors.fill: parent; spacing: 0
                        Label {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            text: "−"; color: "#E2E8F0"; font.pixelSize: 16; font.bold: true
                            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                            MouseArea { anchors.fill: parent; onClicked: api("/ev?v=" + Math.max(-3, win.evVal - 1), function(o){ win.evVal = o.ev; win.statusMsg = "曝光补偿 " + o.ev }) }
                        }
                        Label { text: (win.evVal >= 0 ? "+" : "") + win.evVal; color: "#FBBF24"; font.pixelSize: 11; font.bold: true }
                        Label {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            text: "+"; color: "#E2E8F0"; font.pixelSize: 16; font.bold: true
                            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                            MouseArea { anchors.fill: parent; onClicked: api("/ev?v=" + Math.min(3, win.evVal + 1), function(o){ win.evVal = o.ev; win.statusMsg = "曝光补偿 " + o.ev }) }
                        }
                    }
                }
                Rectangle {
                    height: 34; Layout.preferredWidth: 42; radius: 10
                    color: "#1E293B"; border.color: "#334155"
                    Label { anchors.centerIn: parent; text: "↻"; color: "#F8FAFC"; font.pixelSize: 17; font.bold: true }
                    MouseArea { anchors.fill: parent; onClicked: api("/rotate", function(o){ win.statusMsg = "已旋转至 " + o.rot + "°" }) }
                }
                Item { Layout.fillWidth: true }
                Rectangle {
                    height: 34; Layout.preferredWidth: 56; radius: 10
                    color: "#1E293B"; border.color: "#334155"
                    Label { anchors.centerIn: parent; text: "退出"; color: "#FCA5A5"; font.pixelSize: 12; font.bold: true }
                    MouseArea { anchors.fill: parent; onClicked: quitApp() }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "#000000"
            clip: true

            Image {
                id: imgA
                anchors.fill: parent
                visible: !win.showLast
                z: win.frontIsA ? 2 : 1
                cache: false
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                onStatusChanged: {
                    if (!win.frontIsA && (status === Image.Ready || status === Image.Error)) {
                        if (status === Image.Ready) win.frontIsA = true
                        win.loading = false
                    }
                }
            }
            Image {
                id: imgB
                anchors.fill: parent
                visible: !win.showLast
                z: win.frontIsA ? 1 : 2
                cache: false
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                onStatusChanged: {
                    if (win.frontIsA && (status === Image.Ready || status === Image.Error)) {
                        if (status === Image.Ready) win.frontIsA = false
                        win.loading = false
                    }
                }
            }
            Image {
                anchors.fill: parent
                visible: win.showLast
                z: 5
                cache: false
                fillMode: Image.PreserveAspectFit
                source: win.lastPhoto
                MouseArea { anchors.fill: parent; onClicked: win.showLast = false }
            }
            Rectangle {
                id: flashOverlay
                anchors.fill: parent
                z: 10
                color: "#FFFFFF"
                opacity: 0
                SequentialAnimation {
                    id: flashAnim
                    NumberAnimation { target: flashOverlay; property: "opacity"; to: 0.75; duration: 60 }
                    NumberAnimation { target: flashOverlay; property: "opacity"; to: 0.0; duration: 180 }
                }
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                z: 12
                height: 26
                width: statusLabel.implicitWidth + 24
                radius: 13
                color: "#AA000000"
                Label {
                    id: statusLabel
                    anchors.centerIn: parent
                    text: win.showLast ? "轻点返回取景" : win.statusMsg
                    color: "#E2E8F0"; font.pixelSize: 12
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 170
            color: "#0B1120"
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 12; spacing: 12
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 10
                    Repeater {
                        model: 4
                        delegate: Rectangle {
                            width: 68; height: 34; radius: 17
                            color: win.lensIdx === index ? "#F59E0B" : "#1E293B"
                            border.color: win.lensIdx === index ? "#FCD34D" : "#334155"
                            Label {
                                anchors.centerIn: parent
                                text: win.lensShort[index]
                                color: win.lensIdx === index ? "#0B1120" : "#E2E8F0"
                                font.pixelSize: 13; font.bold: true
                            }
                            MouseArea { anchors.fill: parent; onClicked: switchLens(index) }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.leftMargin: 24; Layout.rightMargin: 24
                    Rectangle {
                        width: 56; height: 56; radius: 12
                        color: "#1E293B"; border.color: "#475569"; clip: true
                        Image { anchors.fill: parent; source: win.lastPhoto; fillMode: Image.PreserveAspectCrop; visible: win.lastPhoto !== "" }
                        Label { anchors.centerIn: parent; text: "相册"; color: "#64748B"; font.pixelSize: 11; visible: win.lastPhoto === "" }
                        MouseArea { anchors.fill: parent; onClicked: if (win.lastPhoto !== "") win.showLast = !win.showLast }
                    }
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        width: 76; height: 76; radius: 38
                        color: "transparent"; border.color: "#FFFFFF"; border.width: 4
                        Rectangle { anchors.centerIn: parent; width: 60; height: 60; radius: 30; color: "#F8FAFC" }
                        MouseArea { anchors.fill: parent; onClicked: snap() }
                    }
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        width: 56; height: 56; radius: 28
                        color: "#1E293B"; border.color: "#475569"
                        Label { anchors.centerIn: parent; text: win.lensIdx === 3 ? "后置" : "自拍"; color: "#E2E8F0"; font.pixelSize: 12; font.bold: true }
                        MouseArea { anchors.fill: parent; onClicked: switchLens(win.lensIdx === 3 ? 1 : 3) }
                    }
                }
            }
        }
    }
}

import QtQuick 2.14
import OfflineMap 1.0

Item {
    id: root
    property real animatedZoom: 1
    property real zoomAnchorX: 0
    property real zoomAnchorY: 0
    property real velocityX: 0
    property real velocityY: 0
    property double lastFlingTime: 0
    property string hoverText: "Hover over the map for coordinates"
    property string selectedTitle: ""
    property string selectedDetails: ""
    function updateHover(x, y) {
        var c = map.coordinateAt(x, y)
        hoverText = "Lat " + Number(c.latitude).toFixed(6) + "   Lon " + Number(c.longitude).toFixed(6)
    }
    Connections {
        target: map
        onViewChanged: {
            if (pointer.containsMouse) root.updateHover(pointer.mouseX, pointer.mouseY)
        }
    }
    onAnimatedZoomChanged: {
        if (zoomMotion.running)
            map.zoomAt(zoomAnchorX, zoomAnchorY, animatedZoom - map.zoom)
    }
    function smoothZoom(x, y, delta) {
        flingTimer.stop()
        var destination = Math.max(0, Math.min(22, (zoomMotion.running ? zoomMotion.to : map.zoom) + delta))
        zoomMotion.stop()
        zoomAnchorX = x
        zoomAnchorY = y
        animatedZoom = map.zoom
        zoomMotion.from = map.zoom
        zoomMotion.to = destination
        zoomMotion.start()
    }
    function zoomIn() { smoothZoom(width / 2, height / 2, 1) }
    function zoomOut() { smoothZoom(width / 2, height / 2, -1) }
    function resetMap() {
        zoomMotion.stop()
        flingTimer.stop()
        map.resetView()
    }
    NumberAnimation {
        id: zoomMotion
        target: root
        property: "animatedZoom"
        duration: 200
        easing.type: Easing.OutCubic
    }
    Timer {
        id: flingTimer
        interval: 16
        repeat: true
        onTriggered: {
            var now = Date.now()
            var dt = Math.min(50, now - root.lastFlingTime)
            root.lastFlingTime = now
            map.pan(root.velocityX * dt, root.velocityY * dt)
            var decay = Math.exp(-dt / 230)
            root.velocityX *= decay
            root.velocityY *= decay
            if (Math.abs(root.velocityX) + Math.abs(root.velocityY) < 0.03)
                stop()
        }
    }

    MapCanvas {
        id: map
        objectName: "mapCanvas"
        anchors.fill: parent
    }
    Rectangle {
        anchors.centerIn: parent
        visible: !map.configured
        width: message.width + 32
        height: message.height + 24
        radius: 6
        color: "#f5ffffff"
        Text {
            id: message
            anchors.centerIn: parent
            text: "Choose a tile folder from the toolbar"
            color: "#354638"
        }
    }
    PinchArea {
        anchors.fill: parent
        pinch.minimumScale: 0.25
        pinch.maximumScale: 4
        property real previousScale: 1
        property point previousCenter
        onPinchStarted: {
            zoomMotion.stop()
            flingTimer.stop()
            previousScale = 1
            previousCenter = pinch.center
        }
        onPinchUpdated: {
            map.pan(pinch.center.x - previousCenter.x, pinch.center.y - previousCenter.y)
            map.zoomAt(pinch.center.x, pinch.center.y, Math.log(pinch.scale / previousScale) / Math.LN2)
            previousScale = pinch.scale
            previousCenter = pinch.center
        }
        MouseArea {
            id: pointer
            anchors.fill: parent
            hoverEnabled: true
            property real lastX
            property real lastY
            property double lastTime
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            onPressed: {
                root.selectedTitle = ""
                zoomMotion.stop()
                flingTimer.stop()
                root.velocityX = 0
                root.velocityY = 0
                lastX = mouse.x
                lastY = mouse.y
                lastTime = Date.now()
                pressX = mouse.x
                pressY = mouse.y
            }
            property real pressX: 0
            property real pressY: 0
            onClicked: {
                if (Math.abs(mouse.x - pressX) + Math.abs(mouse.y - pressY) > 6) return
                var f = map.featureAt(mouse.x, mouse.y)
                if (f.name || f.number || f.type) {
                    root.selectedTitle = f.name || f.number || "Map feature"
                    var details = []
                    if (f.type) details.push(String(f.type).replace(/_/g, " "))
                    if (f.number) details.push("Number " + f.number)
                    if (f.ref && f.ref !== f.name) details.push("Ref " + f.ref)
                    root.selectedDetails = details.join("  ·  ")
                }
            }
            onPositionChanged: {
                root.updateHover(mouse.x, mouse.y)
                if (pressed) {
                    var now = Date.now()
                    var dt = Math.max(1, now - lastTime)
                    var dx = mouse.x - lastX
                    var dy = mouse.y - lastY
                    map.pan(dx, dy)
                    root.velocityX = 0.5 * root.velocityX + 0.5 * dx / dt
                    root.velocityY = 0.5 * root.velocityY + 0.5 * dy / dt
                    lastX = mouse.x
                    lastY = mouse.y
                    lastTime = now
                }
            }
            onEntered: root.updateHover(mouseX, mouseY)
            onExited: root.hoverText = "Hover over the map for coordinates"
            onReleased: {
                if (Date.now() - lastTime < 100) {
                    root.lastFlingTime = Date.now()
                    flingTimer.start()
                }
            }
            onWheel: {
                var amount = wheel.angleDelta.y / 120
                if (amount !== 0) root.smoothZoom(wheel.x, wheel.y, amount)
            }
            onDoubleClicked: root.smoothZoom(mouse.x, mouse.y, 1)
        }
    }
    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.margins: 10
        visible: root.selectedTitle.length > 0
        width: Math.min(root.width - 20, Math.max(titleLabel.width, detailLabel.width) + 42)
        height: 57
        radius: 5
        color: "#f9ffffff"
        Text {
            id: titleLabel
            x: 10
            y: 7
            text: root.selectedTitle
            textFormat: Text.PlainText
            font.bold: true
            color: "#17324a"
        }
        Text {
            id: detailLabel
            x: 10
            y: 29
            text: root.selectedDetails
            textFormat: Text.PlainText
            color: "#526575"
        }
        Text {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 8
            text: "×"
            font.pixelSize: 18
            color: "#526575"
            MouseArea {
                anchors.fill: parent
                onClicked: root.selectedTitle = ""
            }
        }
    }
    Rectangle {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 8
        width: hoverLabel.width + 16
        height: hoverLabel.height + 10
        radius: 3
        color: "#f5ffffff"
        Text {
            id: hoverLabel
            anchors.centerIn: parent
            text: root.hoverText
            color: "#17324a"
            font.pixelSize: 13
        }
    }
    Rectangle {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 8
        width: credit.width + 16
        height: credit.height + 8
        color: "#eaffffff"
        radius: 3
        Text {
            id: credit
            anchors.centerIn: parent
            text: "© OpenStreetMap contributors"
            color: "#354638"
            font.pixelSize: 12
        }
    }
}

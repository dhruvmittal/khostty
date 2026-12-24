import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

Rectangle {
    id: chromeRoot

    property string title: "Terminal"
    property string positionTag: ""
    property bool isActive: false
    property bool isZoomed: false
    property bool hasAlert: false
    property color accentColor: "#3daee9"
    property color bgColor: "#232629"
    property color fgColor: "#fcfcfc"
    property real bgOpacity: 1.0

    signal headerClicked()
    signal splitRightClicked()
    signal splitDownClicked()
    signal zoomClicked()
    signal closeClicked()

    implicitHeight: 26
    clip: true
    color: Qt.rgba(bgColor.r, bgColor.g, bgColor.b, Math.min(1.0, bgOpacity + 0.08))

    // Active accent tint layered over the opaque/translucent base (never see-through!)
    Rectangle {
        anchors.fill: parent
        visible: chromeRoot.isActive
        color: Qt.rgba(chromeRoot.accentColor.r,
                       chromeRoot.accentColor.g,
                       chromeRoot.accentColor.b,
                       0.16)
    }

    component ChromeButton: Rectangle {
        id: btnRoot
        property string label: ""
        property string tooltipText: ""
        property int fontSize: 11
        signal clicked()

        implicitWidth: 22
        implicitHeight: 20
        radius: 3
        color: btnMouse.pressed
               ? Qt.rgba(chromeRoot.fgColor.r, chromeRoot.fgColor.g, chromeRoot.fgColor.b, 0.22)
               : (btnMouse.containsMouse
                  ? Qt.rgba(chromeRoot.fgColor.r, chromeRoot.fgColor.g, chromeRoot.fgColor.b, 0.12)
                  : "transparent")

        Text {
            anchors.centerIn: parent
            text: btnRoot.label
            color: chromeRoot.fgColor
            opacity: btnMouse.containsMouse ? 1.0 : 0.78
            font.pixelSize: btnRoot.fontSize
            renderType: Text.NativeRendering
        }

        MouseArea {
            id: btnMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: btnRoot.clicked()
        }

        QQC2.ToolTip.text: btnRoot.tooltipText
        QQC2.ToolTip.visible: btnMouse.containsMouse && btnRoot.tooltipText.length > 0
        QQC2.ToolTip.delay: 450
    }

    MouseArea {
        anchors.fill: parent
        onClicked: chromeRoot.headerClicked()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 4
        spacing: 6

        // Focus / alert dot
        Rectangle {
            width: 6
            height: 6
            radius: 3
            color: hasAlert ? "#f67400" : (isActive ? accentColor : Qt.rgba(fgColor.r, fgColor.g, fgColor.b, 0.25))
        }

        // Pane title
        Text {
            Layout.fillWidth: true
            text: chromeRoot.title
            color: fgColor
            opacity: isActive ? 1.0 : 0.72
            font.pixelSize: 11
            font.weight: isActive ? Font.DemiBold : Font.Normal
            elide: Text.ElideRight
        }

        // Position pill (e.g. "Col 1/2 · 1/2")
        Rectangle {
            visible: chromeRoot.positionTag.length > 0
            radius: 3
            color: Qt.rgba(fgColor.r, fgColor.g, fgColor.b, 0.09)
            implicitWidth: posLabel.implicitWidth + 8
            implicitHeight: 16
            Text {
                id: posLabel
                anchors.centerIn: parent
                text: chromeRoot.positionTag
                color: fgColor
                opacity: 0.7
                font.pixelSize: 10
            }
        }

        // Zoom badge
        Rectangle {
            visible: chromeRoot.isZoomed
            radius: 3
            color: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, 0.28)
            implicitWidth: zoomLabel.implicitWidth + 8
            implicitHeight: 16
            Text {
                id: zoomLabel
                anchors.centerIn: parent
                text: "ZOOM"
                color: fgColor
                font.pixelSize: 9
                font.weight: Font.Bold
            }
        }

        ChromeButton {
            label: "◫"
            tooltipText: "Split Right"
            onClicked: chromeRoot.splitRightClicked()
        }

        ChromeButton {
            label: "⬓"
            tooltipText: "Split Down"
            onClicked: chromeRoot.splitDownClicked()
        }

        ChromeButton {
            label: chromeRoot.isZoomed ? "❐" : "□"
            tooltipText: chromeRoot.isZoomed ? "Unzoom Split" : "Zoom Split"
            onClicked: chromeRoot.zoomClicked()
        }

        ChromeButton {
            label: "×"
            fontSize: 13
            tooltipText: "Close Pane"
            onClicked: chromeRoot.closeClicked()
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: isActive
               ? Qt.rgba(accentColor.r, accentColor.g, accentColor.b, 0.4)
               : Qt.rgba(fgColor.r, fgColor.g, fgColor.b, 0.1)
    }
}

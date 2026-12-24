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

    implicitHeight: 24
    color: isActive
           ? Qt.rgba(accentColor.r, accentColor.g, accentColor.b, 0.14)
           : Qt.rgba(bgColor.r, bgColor.g, bgColor.b, Math.min(1.0, bgOpacity + 0.08))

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

        QQC2.ToolButton {
            text: "◫"
            focusPolicy: Qt.NoFocus
            activeFocusOnTab: false
            implicitWidth: 20
            implicitHeight: 20
            padding: 0
            font.pixelSize: 11
            QQC2.ToolTip.text: "Split Right"
            QQC2.ToolTip.visible: hovered
            onClicked: chromeRoot.splitRightClicked()
        }

        QQC2.ToolButton {
            text: "⬓"
            focusPolicy: Qt.NoFocus
            activeFocusOnTab: false
            implicitWidth: 20
            implicitHeight: 20
            padding: 0
            font.pixelSize: 11
            QQC2.ToolTip.text: "Split Down"
            QQC2.ToolTip.visible: hovered
            onClicked: chromeRoot.splitDownClicked()
        }

        QQC2.ToolButton {
            text: chromeRoot.isZoomed ? "❐" : "□"
            focusPolicy: Qt.NoFocus
            activeFocusOnTab: false
            implicitWidth: 20
            implicitHeight: 20
            padding: 0
            font.pixelSize: 11
            QQC2.ToolTip.text: chromeRoot.isZoomed ? "Unzoom Split" : "Zoom Split"
            QQC2.ToolTip.visible: hovered
            onClicked: chromeRoot.zoomClicked()
        }

        QQC2.ToolButton {
            text: "×"
            focusPolicy: Qt.NoFocus
            activeFocusOnTab: false
            implicitWidth: 20
            implicitHeight: 20
            padding: 0
            font.pixelSize: 12
            QQC2.ToolTip.text: "Close Pane"
            QQC2.ToolTip.visible: hovered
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

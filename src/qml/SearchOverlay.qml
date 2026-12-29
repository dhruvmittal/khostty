import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

Rectangle {
    id: searchRoot

    property var controller: null

    visible: controller ? controller.searchVisible : false
    implicitWidth: 340
    implicitHeight: 40
    radius: 6
    color: controller
           ? Qt.rgba(controller.defaultBackground.r,
                     controller.defaultBackground.g,
                     controller.defaultBackground.b,
                     0.96)
           : "#232629"
    border.width: 1
    border.color: controller
                  ? Qt.rgba(controller.defaultForeground.r,
                            controller.defaultForeground.g,
                            controller.defaultForeground.b,
                            0.22)
                  : "#555"

    Timer {
        id: debounceTimer
        interval: 60
        repeat: false
        onTriggered: {
            if (searchRoot.controller) {
                searchRoot.controller.startSearch(searchField.text)
            }
        }
    }

    onVisibleChanged: {
        if (!visible) {
            debounceTimer.stop()
        }
        if (visible) {
            Qt.callLater(function() {
                searchField.forceActiveFocus()
                searchField.selectAll()
            })
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 6
        spacing: 4

        QQC2.TextField {
            id: searchField
            Layout.fillWidth: true
            placeholderText: "Find in terminal..."
            selectByMouse: true
            onTextChanged: {
                if (!searchRoot.controller) {
                    return
                }
                if (text.length === 0) {
                    debounceTimer.stop()
                    searchRoot.controller.startSearch(text)
                } else {
                    debounceTimer.restart()
                }
            }
            Keys.onReturnPressed: function(event) {
                if (!searchRoot.controller) {
                    return
                }
                if (debounceTimer.running) {
                    // Flush the pending query now; startSearch() already selects a match.
                    debounceTimer.stop()
                    searchRoot.controller.startSearch(text)
                    return
                }
                if (event.modifiers & Qt.ShiftModifier) {
                    searchRoot.controller.searchPrevious()
                } else {
                    searchRoot.controller.searchNext()
                }
            }
            Keys.onEscapePressed: {
                debounceTimer.stop()
                if (searchRoot.controller) {
                    searchRoot.controller.searchVisible = false
                }
            }
        }

        Text {
            visible: searchField.text.length > 0
            text: {
                if (!searchRoot.controller) {
                    return ""
                }
                const count = searchRoot.controller.searchMatchCount
                const sel = searchRoot.controller.searchSelectedIndex
                if (count <= 0) {
                    return "0 / 0"
                }
                return (sel >= 0 ? (sel + 1) : 1) + " / " + count
            }
            color: searchRoot.controller ? searchRoot.controller.defaultForeground : "#fcfcfc"
            opacity: 0.72
            font.pixelSize: 11
        }

        QQC2.ToolButton {
            text: "▲"
            focusPolicy: Qt.NoFocus
            activeFocusOnTab: false
            implicitWidth: 24
            implicitHeight: 24
            padding: 0
            enabled: searchRoot.controller && searchRoot.controller.searchMatchCount > 0
            onClicked: searchRoot.controller && searchRoot.controller.searchPrevious()
        }

        QQC2.ToolButton {
            text: "▼"
            focusPolicy: Qt.NoFocus
            activeFocusOnTab: false
            implicitWidth: 24
            implicitHeight: 24
            padding: 0
            enabled: searchRoot.controller && searchRoot.controller.searchMatchCount > 0
            onClicked: searchRoot.controller && searchRoot.controller.searchNext()
        }

        QQC2.ToolButton {
            text: "×"
            focusPolicy: Qt.NoFocus
            activeFocusOnTab: false
            implicitWidth: 24
            implicitHeight: 24
            padding: 0
            onClicked: {
                if (searchRoot.controller) {
                    searchRoot.controller.searchVisible = false
                }
            }
        }
    }
}

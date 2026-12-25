import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

Item {
    id: paletteRoot

    property var controller: null
    property var filteredActions: []

    visible: controller ? controller.paletteVisible : false

    function refreshList() {
        if (!controller || !controller.actions) {
            filteredActions = []
            return
        }
        filteredActions = controller.actions.filterActions(queryField.text)
        resultList.currentIndex = filteredActions.length > 0 ? 0 : -1
    }

    function executeSelected() {
        if (resultList.currentIndex < 0 || resultList.currentIndex >= filteredActions.length) {
            return
        }
        const entry = filteredActions[resultList.currentIndex]
        const ctrl = controller
        const actionId = entry.id
        if (ctrl) {
            ctrl.paletteVisible = false
            ctrl.triggerAction(actionId)
        }
    }

    onVisibleChanged: {
        if (visible) {
            queryField.text = ""
            refreshList()
            Qt.callLater(function() {
                queryField.forceActiveFocus()
            })
        }
    }

    Component.onCompleted: {
        if (visible) {
            refreshList()
            Qt.callLater(function() {
                queryField.forceActiveFocus()
            })
        }
    }

    // Dim backdrop
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.35)
        MouseArea {
            anchors.fill: parent
            onClicked: {
                if (paletteRoot.controller) {
                    paletteRoot.controller.paletteVisible = false
                }
            }
        }
    }

    Rectangle {
        id: card
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Math.min(80, parent.height * 0.12)
        width: Math.min(540, parent.width - 40)
        height: Math.min(420, 62 + Math.max(1, paletteRoot.filteredActions.length) * 36)
        radius: 8
        color: paletteRoot.controller
               ? Qt.rgba(paletteRoot.controller.defaultBackground.r,
                         paletteRoot.controller.defaultBackground.g,
                         paletteRoot.controller.defaultBackground.b,
                         0.98)
               : "#232629"
        border.width: 1
        border.color: paletteRoot.controller
                      ? Qt.rgba(paletteRoot.controller.accentColor.r,
                                paletteRoot.controller.accentColor.g,
                                paletteRoot.controller.accentColor.b,
                                0.45)
                      : "#3daee9"

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 6

            QQC2.TextField {
                id: queryField
                Layout.fillWidth: true
                placeholderText: "Type a command..."
                selectByMouse: true
                onTextChanged: paletteRoot.refreshList()
                Keys.onEscapePressed: {
                    if (paletteRoot.controller) {
                        paletteRoot.controller.paletteVisible = false
                    }
                }
                Keys.onDownPressed: {
                    if (resultList.count > 0) {
                        resultList.currentIndex = (resultList.currentIndex + 1) % resultList.count
                    }
                }
                Keys.onUpPressed: {
                    if (resultList.count > 0) {
                        resultList.currentIndex = (resultList.currentIndex - 1 + resultList.count) % resultList.count
                    }
                }
                Keys.onReturnPressed: paletteRoot.executeSelected()
            }

            ListView {
                id: resultList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: paletteRoot.filteredActions

                delegate: Rectangle {
                    required property int index
                    required property var modelData

                    width: resultList.width
                    height: 34
                    radius: 4
                    color: resultList.currentIndex === index
                           ? (paletteRoot.controller
                              ? Qt.rgba(paletteRoot.controller.accentColor.r,
                                        paletteRoot.controller.accentColor.g,
                                        paletteRoot.controller.accentColor.b,
                                        0.24)
                              : "#333")
                           : (itemMouse.containsMouse
                              ? Qt.rgba(1, 1, 1, 0.06)
                              : "transparent")

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 8

                        Text {
                            text: modelData.category
                            color: paletteRoot.controller ? paletteRoot.controller.accentColor : "#3daee9"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }

                        Text {
                            Layout.fillWidth: true
                            text: modelData.title
                            color: paletteRoot.controller ? paletteRoot.controller.defaultForeground : "#fcfcfc"
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }

                        Text {
                            visible: modelData.shortcutText && modelData.shortcutText.length > 0
                            text: modelData.shortcutText || ""
                            color: paletteRoot.controller ? paletteRoot.controller.defaultForeground : "#fcfcfc"
                            opacity: 0.55
                            font.pixelSize: 11
                        }
                    }

                    MouseArea {
                        id: itemMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            resultList.currentIndex = index
                            paletteRoot.executeSelected()
                        }
                    }
                }
            }
        }
    }
}

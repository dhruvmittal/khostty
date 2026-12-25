import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

Rectangle {
    id: sidebarRoot

    property var sidebarModel: null
    property var workspaceModel: null
    property color accentColor: "#3daee9"
    property color bgColor: "#232629"
    property color fgColor: "#fcfcfc"
    property real bgOpacity: 1.0

    signal newWorklaneRequested()
    signal terminalFocusRequested()

    color: Qt.rgba(bgColor.r, bgColor.g, bgColor.b, Math.min(1.0, bgOpacity + 0.06))

    // Internal pointer-drag state (NO Drag.Automatic — keeps Ctrl modifier live on Wayland!)
    property bool dragging: false
    property int dragItemType: 0
    property int dragFromTabIndex: -1
    property var dragPaneId: 0
    property string dragTitle: ""
    property real dragX: 0
    property real dragY: 0
    property int dropTargetRow: -1
    property bool dropInsertAfter: true
    property bool dropStackUnder: false
    property bool dropValid: false

    function updateDropTarget(localX, localY, modifiers) {
        dragX = localX
        dragY = localY
        dropStackUnder = (modifiers & Qt.ControlModifier) !== 0

        const listPos = mapToItem(sidebarList, localX, localY)
        const contentY = listPos.y + sidebarList.contentY
        let targetRow = sidebarList.indexAt(Math.max(4, Math.min(sidebarList.width - 4, listPos.x)), contentY)
        if (targetRow < 0) {
            if (sidebarList.count > 0 && listPos.y >= 0) {
                targetRow = sidebarList.count - 1
                dropInsertAfter = true
            } else {
                dropTargetRow = -1
                dropValid = false
                return
            }
        } else {
            const item = sidebarList.itemAtIndex(targetRow)
            if (item) {
                const mid = item.y + item.height * 0.5
                dropInsertAfter = contentY >= mid
            } else {
                dropInsertAfter = true
            }
        }

        dropTargetRow = targetRow
        if (dragItemType === 2 && sidebarModel) {
            dropValid = sidebarModel.canDropPaneOnRow(dragPaneId, targetRow)
        } else if (dragItemType === 1) {
            dropValid = true
        } else {
            dropValid = false
        }
    }

    function commitDrop() {
        if (!dragging || !dropValid || dropTargetRow < 0 || !sidebarModel) {
            cancelDrag()
            return
        }
        const targetItem = sidebarList.itemAtIndex(dropTargetRow)
        if (dragItemType === 1 && targetItem) {
            const toTab = targetItem.rowTabIndex
            if (toTab >= 0 && toTab !== dragFromTabIndex) {
                sidebarModel.moveTab(dragFromTabIndex, toTab)
            }
        } else if (dragItemType === 2 && targetItem) {
            const targetTab = targetItem.rowTabIndex
            const targetPane = targetItem.rowItemType === 2 ? targetItem.rowPaneId : 0
            if (targetTab >= 0) {
                sidebarModel.movePane(dragPaneId, targetTab, targetPane, dropInsertAfter, dropStackUnder)
            }
        }
        cancelDrag()
        terminalFocusRequested()
    }

    function cancelDrag() {
        dragging = false
        dragItemType = 0
        dragFromTabIndex = -1
        dragPaneId = 0
        dragTitle = ""
        dropTargetRow = -1
        dropValid = false
        autoScrollTimer.stop()
    }

    Timer {
        id: autoScrollTimer
        interval: 32
        repeat: true
        running: sidebarRoot.dragging
        onTriggered: {
            const listPos = sidebarRoot.mapToItem(sidebarList, sidebarRoot.dragX, sidebarRoot.dragY)
            const edge = 28
            const maxY = Math.max(0, sidebarList.contentHeight - sidebarList.height)
            if (listPos.y < edge && sidebarList.contentY > 0) {
                sidebarList.contentY = Math.max(0, sidebarList.contentY - 10)
            } else if (listPos.y > sidebarList.height - edge && sidebarList.contentY < maxY) {
                sidebarList.contentY = Math.min(maxY, sidebarList.contentY + 10)
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Sidebar header
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            color: "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 6
                spacing: 6

                Text {
                    Layout.fillWidth: true
                    text: "WORKLANES"
                    color: sidebarRoot.fgColor
                    opacity: 0.65
                    font.pixelSize: 10
                    font.weight: Font.Bold
                    font.letterSpacing: 0.8
                }

                QQC2.ToolButton {
                    text: "+"
                    focusPolicy: Qt.NoFocus
                    activeFocusOnTab: false
                    implicitWidth: 24
                    implicitHeight: 24
                    padding: 0
                    QQC2.ToolTip.text: "New Tab"
                    QQC2.ToolTip.visible: hovered
                    onClicked: sidebarRoot.newWorklaneRequested()
                }
            }

            Rectangle {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: Qt.rgba(sidebarRoot.fgColor.r, sidebarRoot.fgColor.g, sidebarRoot.fgColor.b, 0.1)
            }
        }

        ListView {
            id: sidebarList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: sidebarRoot.sidebarModel
            spacing: 2
            topMargin: 4
            bottomMargin: 8

            delegate: Item {
                id: rowItem
                required property int index
                required property int itemType
                required property string title
                required property int tabIndex
                required property var paneId
                required property int paneCount
                required property bool isCurrentTab
                required property string pwd
                required property string colTag
                required property bool isActive
                required property bool hasAlert

                readonly property int rowItemType: itemType
                readonly property int rowTabIndex: tabIndex
                readonly property var rowPaneId: paneId
                readonly property bool isTab: itemType === 1
                readonly property bool isDropTarget: sidebarRoot.dragging && sidebarRoot.dropTargetRow === index

                width: sidebarList.width
                height: isTab ? 28 : 44

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: isTab ? 4 : 12
                    anchors.rightMargin: 4
                    radius: isTab ? 4 : 6
                    color: isTab
                           ? (isCurrentTab
                              ? Qt.rgba(sidebarRoot.accentColor.r, sidebarRoot.accentColor.g, sidebarRoot.accentColor.b, 0.12)
                              : (rowMouse.containsMouse
                                 ? Qt.rgba(sidebarRoot.fgColor.r, sidebarRoot.fgColor.g, sidebarRoot.fgColor.b, 0.06)
                                 : "transparent"))
                           : (isActive
                              ? Qt.rgba(sidebarRoot.accentColor.r, sidebarRoot.accentColor.g, sidebarRoot.accentColor.b, 0.22)
                              : (rowMouse.containsMouse
                                 ? Qt.rgba(sidebarRoot.fgColor.r, sidebarRoot.fgColor.g, sidebarRoot.fgColor.b, 0.08)
                                 : Qt.rgba(sidebarRoot.fgColor.r, sidebarRoot.fgColor.g, sidebarRoot.fgColor.b, 0.03)))
                    border.width: !isTab && isActive ? 1 : (isDropTarget && sidebarRoot.dropStackUnder && sidebarRoot.dropValid ? 2 : 0)
                    border.color: (isDropTarget && sidebarRoot.dropStackUnder)
                                  ? (sidebarRoot.dropValid ? sidebarRoot.accentColor : "#ed1515")
                                  : sidebarRoot.accentColor

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 6

                        Rectangle {
                            width: 6
                            height: 6
                            radius: 3
                            visible: hasAlert || (!isTab && isActive)
                            color: hasAlert ? "#f67400" : sidebarRoot.accentColor
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                Layout.fillWidth: true
                                text: rowItem.title
                                color: sidebarRoot.fgColor
                                opacity: (isTab ? (isCurrentTab ? 0.95 : 0.72) : (isActive ? 1.0 : 0.85))
                                font.pixelSize: isTab ? 11 : 12
                                font.weight: (isTab ? Font.DemiBold : (isActive ? Font.DemiBold : Font.Normal))
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                visible: !isTab && rowItem.pwd.length > 0
                                text: rowItem.pwd
                                color: sidebarRoot.fgColor
                                opacity: 0.52
                                font.pixelSize: 10
                                elide: Text.ElideMiddle
                            }
                        }

                        Rectangle {
                            visible: !isTab && rowItem.colTag.length > 0
                            radius: 3
                            color: Qt.rgba(sidebarRoot.fgColor.r, sidebarRoot.fgColor.g, sidebarRoot.fgColor.b, 0.09)
                            implicitWidth: tagText.implicitWidth + 6
                            implicitHeight: 15
                            Text {
                                id: tagText
                                anchors.centerIn: parent
                                text: rowItem.colTag
                                color: sidebarRoot.fgColor
                                opacity: 0.65
                                font.pixelSize: 9
                            }
                        }

                        Text {
                            visible: isTab && rowItem.paneCount > 1
                            text: rowItem.paneCount.toString()
                            color: sidebarRoot.fgColor
                            opacity: 0.5
                            font.pixelSize: 10
                        }
                    }

                    // Drop indicator line (insert before/after column)
                    Rectangle {
                        visible: isDropTarget && !sidebarRoot.dropStackUnder
                        anchors.left: parent.left
                        anchors.right: parent.right
                        y: sidebarRoot.dropInsertAfter ? parent.height - 1 : -1
                        height: 2
                        color: sidebarRoot.dropValid ? sidebarRoot.accentColor : "#ed1515"
                        z: 10
                    }

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        preventStealing: pressed
                        property point pressPos: Qt.point(0, 0)
                        property bool movedPastThreshold: false

                        onPressed: function(mouse) {
                            pressPos = Qt.point(mouse.x, mouse.y)
                            movedPastThreshold = false
                        }

                        onPositionChanged: function(mouse) {
                            if (!pressed) {
                                return
                            }
                            const dx = mouse.x - pressPos.x
                            const dy = mouse.y - pressPos.y
                            if (!movedPastThreshold && (dx * dx + dy * dy) > 36) {
                                movedPastThreshold = true
                                sidebarRoot.dragging = true
                                sidebarRoot.dragItemType = rowItem.itemType
                                sidebarRoot.dragFromTabIndex = rowItem.tabIndex
                                sidebarRoot.dragPaneId = rowItem.paneId
                                sidebarRoot.dragTitle = rowItem.title
                            }
                            if (sidebarRoot.dragging) {
                                const pt = mapToItem(sidebarRoot, mouse.x, mouse.y)
                                sidebarRoot.updateDropTarget(pt.x, pt.y, mouse.modifiers)
                            }
                        }

                        onReleased: function(mouse) {
                            const root = sidebarRoot
                            if (!root) {
                                return
                            }
                            if (root.dragging) {
                                const pt = mapToItem(root, mouse.x, mouse.y)
                                root.updateDropTarget(pt.x, pt.y, mouse.modifiers)
                                root.commitDrop()
                            } else if (root.sidebarModel) {
                                const idx = rowItem.index
                                root.sidebarModel.activateRow(idx)
                                root.terminalFocusRequested()
                            }
                        }

                        onCanceled: {
                            if (sidebarRoot.dragging) {
                                sidebarRoot.cancelDrag()
                            }
                        }
                    }
                }
            }
        }
    }

    // Floating ghost preview while dragging (shows live Ctrl stack-under vs insert mode)
    Rectangle {
        visible: sidebarRoot.dragging
        x: Math.max(4, Math.min(sidebarRoot.width - width - 4, sidebarRoot.dragX - width * 0.5))
        y: Math.max(4, Math.min(sidebarRoot.height - height - 4, sidebarRoot.dragY - height * 0.5))
        width: Math.min(sidebarRoot.width - 16, 220)
        height: 30
        radius: 6
        z: 50
        color: Qt.rgba(sidebarRoot.bgColor.r, sidebarRoot.bgColor.g, sidebarRoot.bgColor.b, 0.92)
        border.width: 1
        border.color: sidebarRoot.dropValid ? sidebarRoot.accentColor : "#ed1515"

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            spacing: 6

            Text {
                Layout.fillWidth: true
                text: sidebarRoot.dragTitle
                color: sidebarRoot.fgColor
                font.pixelSize: 11
                elide: Text.ElideRight
            }

            Text {
                visible: sidebarRoot.dragItemType === 2
                text: sidebarRoot.dropStackUnder ? "Stack" : "Column"
                color: sidebarRoot.dropValid ? sidebarRoot.accentColor : "#ed1515"
                font.pixelSize: 10
                font.weight: Font.Bold
            }
        }
    }
}

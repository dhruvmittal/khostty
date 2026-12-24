import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import Khostty 1.0

Item {
    id: canvasRoot

    property var worklaneModel: null
    property var controller: null

    signal contextMenuRequested(var paneId, point pos, string url, var sourceItem)

    readonly property int sepWidth: worklaneModel ? worklaneModel.separatorWidth : 8
    readonly property int colCount: worklaneModel ? worklaneModel.columnCount : 0
    readonly property int canvasWidth: worklaneModel ? worklaneModel.canvasWidth : width
    readonly property bool showScrollbar: worklaneModel && controller
                                          ? (controller.config.showWorklaneScrollbar && colCount > 1)
                                          : false

    Component.onCompleted: syncViewportSize()
    onWidthChanged: syncViewportSize()
    onHeightChanged: syncViewportSize()
    onWorklaneModelChanged: {
        syncViewportSize()
        flick.contentX = 0
        Qt.callLater(focusActivePane)
    }

    function syncViewportSize() {
        if (worklaneModel && width > 0 && height > 0) {
            worklaneModel.setViewportSize(Math.round(width), Math.round(height))
        }
    }

    function focusActivePane() {
        if (!worklaneModel) {
            return
        }
        const targetId = worklaneModel.activePaneId
        for (let i = 0; i < columnRepeater.count; ++i) {
            const colItem = columnRepeater.itemAt(i)
            if (colItem && colItem.focusPane(targetId)) {
                return
            }
        }
    }

    function ensurePaneVisible(paneId) {
        if (!worklaneModel || paneId === 0) {
            return
        }
        let targetColItem = null
        for (let i = 0; i < columnRepeater.count; ++i) {
            const colItem = columnRepeater.itemAt(i)
            if (!colItem || !colItem.panes) {
                continue
            }
            for (let r = 0; r < colItem.panes.length; ++r) {
                const p = colItem.panes[r]
                if (p && p.paneId === paneId) {
                    targetColItem = colItem
                    break
                }
            }
            if (targetColItem) {
                break
            }
        }
        if (!targetColItem) {
            return
        }
        const left = targetColItem.x
        const right = targetColItem.x + targetColItem.width
        if (left < flick.contentX) {
            flick.contentX = Math.max(0, left)
        } else if (right > flick.contentX + flick.width) {
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, right - flick.width))
        }
    }

    Connections {
        target: canvasRoot.worklaneModel
        function onEnsurePaneVisibleRequested(paneId) {
            Qt.callLater(function() {
                canvasRoot.ensurePaneVisible(paneId)
            })
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: Math.max(width, canvasRoot.canvasWidth)
        contentHeight: height
        interactive: false

        // Horizontal Wheel / Trackpad panning handler (Shift|Alt+Wheel or delta.x)
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                const dx = Math.abs(event.angleDelta.x) > Math.abs(event.angleDelta.y)
                           ? event.angleDelta.x
                           : ((event.modifiers & (Qt.ShiftModifier | Qt.AltModifier)) ? event.angleDelta.y : 0)
                if (dx !== 0 && flick.contentWidth > flick.width) {
                    flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX - dx))
                    event.accepted = true
                } else {
                    event.accepted = false
                }
            }
        }

        QQC2.ScrollBar.horizontal: QQC2.ScrollBar {
            policy: canvasRoot.showScrollbar ? QQC2.ScrollBar.AsNeeded : QQC2.ScrollBar.AlwaysOff
            activeFocusOnTab: false
        }

        Item {
            id: canvasContent
            width: Math.max(flick.width, canvasRoot.canvasWidth)
            height: flick.height

            Repeater {
                id: columnRepeater
                model: canvasRoot.worklaneModel

                delegate: Item {
                    id: colDelegate
                    required property int index
                    required property int columnId
                    required property int computedX
                    required property int computedWidth
                    required property int separatorX
                    required property var panes

                    x: computedX
                    y: 0
                    width: Math.max(1, computedWidth)
                    height: canvasContent.height

                    // Viewport-bounds occlusion flag passed to TerminalItem
                    readonly property bool isColumnOccluded:
                        (x + width) <= flick.contentX || x >= (flick.contentX + flick.width)

                    function focusPane(targetPaneId) {
                        for (let r = 0; r < paneRepeater.count; ++r) {
                            const p = paneRepeater.itemAt(r)
                            if (p && p.paneData && p.paneData.paneId === targetPaneId) {
                                p.focusTerminal()
                                return true
                            }
                        }
                        return false
                    }

                    // Stacked panes inside this column
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        Repeater {
                            id: paneRepeater
                            model: colDelegate.panes

                            delegate: Item {
                                id: paneSlot
                                required property int index
                                required property var modelData
                                readonly property var paneData: modelData
                                readonly property bool paneVisible: paneData ? paneData.isVisible : true
                                readonly property bool paneActive: paneData ? paneData.isActive : false
                                readonly property bool paneShowHeader: paneData ? paneData.showHeader : false
                                readonly property bool paneShowBorder: paneData ? paneData.showBorder : false
                                readonly property int paneHeightHint: paneData && paneData.computedHeight > 0
                                                                       ? paneData.computedHeight
                                                                       : Math.max(60, colDelegate.height)

                                visible: paneVisible
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.preferredHeight: paneVisible ? paneHeightHint : 0
                                Layout.minimumHeight: paneVisible ? 60 : 0

                                function focusTerminal() {
                                    termItem.forceTerminalFocus()
                                }

                                // Split drag handle above rows after row 0
                                Rectangle {
                                    id: splitHandle
                                    visible: index > 0 && paneVisible && canvasRoot.worklaneModel.zoomedPaneId === 0
                                    anchors.top: parent.top
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: visible ? 5 : 0
                                    z: 5
                                    color: splitMouse.containsMouse || splitMouse.pressed
                                           ? Qt.rgba(canvasRoot.controller.accentColor.r,
                                                     canvasRoot.controller.accentColor.g,
                                                     canvasRoot.controller.accentColor.b,
                                                     0.55)
                                           : Qt.rgba(canvasRoot.controller.defaultForeground.r,
                                                     canvasRoot.controller.defaultForeground.g,
                                                     canvasRoot.controller.defaultForeground.b,
                                                     0.14)

                                    MouseArea {
                                        id: splitMouse
                                        anchors.fill: parent
                                        anchors.topMargin: -2
                                        anchors.bottomMargin: -2
                                        hoverEnabled: true
                                        cursorShape: Qt.SplitVCursor
                                        property real startY: 0
                                        property real startRatio: 0.5
                                        onPressed: function(mouse) {
                                            const prevPane = colDelegate.panes[index - 1]
                                            startY = mapToItem(colDelegate, 0, mouse.y).y
                                            startRatio = prevPane ? prevPane.heightRatio : 0.5
                                        }
                                        onPositionChanged: function(mouse) {
                                            if (!pressed || !canvasRoot.worklaneModel || colDelegate.height <= 0) {
                                                return
                                            }
                                            const curY = mapToItem(colDelegate, 0, mouse.y).y
                                            const deltaRatio = (curY - startY) / colDelegate.height
                                            canvasRoot.worklaneModel.setSplitHeightRatio(
                                                colDelegate.index, index - 1, startRatio + deltaRatio)
                                        }
                                    }
                                }

                                // Active / split border frame
                                Rectangle {
                                    anchors.fill: parent
                                    anchors.topMargin: splitHandle.visible ? splitHandle.height : 0
                                    color: "transparent"
                                    border.width: paneShowBorder ? (paneActive ? 1.5 : 1) : 0
                                    border.color: paneActive
                                                  ? canvasRoot.controller.accentColor
                                                  : Qt.rgba(canvasRoot.controller.defaultForeground.r,
                                                            canvasRoot.controller.defaultForeground.g,
                                                            canvasRoot.controller.defaultForeground.b,
                                                            0.15)
                                    z: 4

                                    ColumnLayout {
                                        anchors.fill: parent
                                        anchors.margins: paneShowBorder ? 1 : 0
                                        spacing: 0

                                        PaneChrome {
                                            id: chrome
                                            visible: paneShowHeader
                                            Layout.fillWidth: true
                                            title: paneData && paneData.title ? paneData.title : "Terminal"
                                            positionTag: paneData ? (paneData.positionTag || "") : ""
                                            isActive: paneActive
                                            isZoomed: paneData ? paneData.isZoomed : false
                                            hasAlert: paneData ? paneData.hasAlert : false
                                            accentColor: canvasRoot.controller.accentColor
                                            bgColor: canvasRoot.controller.defaultBackground
                                            fgColor: canvasRoot.controller.defaultForeground
                                            bgOpacity: canvasRoot.controller.config.backgroundOpacity
                                            onHeaderClicked: {
                                                if (canvasRoot.worklaneModel && paneData) {
                                                    canvasRoot.worklaneModel.setActivePane(paneData.paneId)
                                                    termItem.forceTerminalFocus()
                                                }
                                            }
                                            onSplitRightClicked: {
                                                if (canvasRoot.worklaneModel && paneData) {
                                                    canvasRoot.worklaneModel.setActivePane(paneData.paneId)
                                                    canvasRoot.worklaneModel.addColumnAfter(colDelegate.index)
                                                    Qt.callLater(canvasRoot.focusActivePane)
                                                }
                                            }
                                            onSplitDownClicked: {
                                                if (canvasRoot.worklaneModel && paneData) {
                                                    canvasRoot.worklaneModel.setActivePane(paneData.paneId)
                                                    canvasRoot.worklaneModel.splitVertical(paneData.paneId)
                                                    Qt.callLater(canvasRoot.focusActivePane)
                                                }
                                            }
                                            onZoomClicked: {
                                                if (canvasRoot.worklaneModel && paneData) {
                                                    canvasRoot.worklaneModel.setActivePane(paneData.paneId)
                                                    canvasRoot.worklaneModel.toggleSplitZoom()
                                                    Qt.callLater(canvasRoot.focusActivePane)
                                                }
                                            }
                                            onCloseClicked: {
                                                if (canvasRoot.worklaneModel && paneData) {
                                                    canvasRoot.worklaneModel.closePane(paneData.paneId)
                                                    Qt.callLater(canvasRoot.focusActivePane)
                                                }
                                            }
                                        }

                                        TerminalPaneItem {
                                            id: termItem
                                            Layout.fillWidth: true
                                            Layout.fillHeight: true
                                            worklaneModel: canvasRoot.worklaneModel
                                            paneId: paneData ? paneData.paneId : 0
                                            actionRegistry: canvasRoot.controller ? canvasRoot.controller.actions : null
                                            fontFamily: canvasRoot.controller ? canvasRoot.controller.effectiveFontFamily : "monospace"
                                            fontSize: canvasRoot.controller ? canvasRoot.controller.effectiveFontSize : 11
                                            backgroundOpacity: canvasRoot.controller ? canvasRoot.controller.config.backgroundOpacity : 1.0
                                            minContrast: canvasRoot.controller ? canvasRoot.controller.config.minContrast : 1.0
                                            defaultForeground: canvasRoot.controller ? canvasRoot.controller.defaultForeground : "#fcfcfc"
                                            defaultBackground: canvasRoot.controller ? canvasRoot.controller.defaultBackground : "#232629"
                                            cursorColor: canvasRoot.controller ? canvasRoot.controller.cursorColor : "#fcfcfc"
                                            selectionColor: canvasRoot.controller ? canvasRoot.controller.selectionColor : "#3daee9"
                                            occluded: !paneVisible || colDelegate.isColumnOccluded

                                            onActiveFocusChanged: {
                                                if (activeFocus && canvasRoot.worklaneModel && paneData) {
                                                    canvasRoot.worklaneModel.setActivePane(paneData.paneId)
                                                }
                                            }
                                            onContextMenuRequested: function(pos) {
                                                const url = termItem.urlAt(pos.x, pos.y)
                                                canvasRoot.contextMenuRequested(
                                                    paneData ? paneData.paneId : 0, pos, url, termItem)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Drag-resize column separator on right edge of each column
                    Rectangle {
                        id: colSeparator
                        visible: canvasRoot.colCount > 1 && colDelegate.index < canvasRoot.colCount - 1
                        x: colDelegate.width
                        y: 0
                        width: canvasRoot.sepWidth
                        height: colDelegate.height
                        color: colSepMouse.containsMouse || colSepMouse.pressed
                               ? Qt.rgba(canvasRoot.controller.accentColor.r,
                                         canvasRoot.controller.accentColor.g,
                                         canvasRoot.controller.accentColor.b,
                                         0.45)
                               : Qt.rgba(canvasRoot.controller.defaultForeground.r,
                                         canvasRoot.controller.defaultForeground.g,
                                         canvasRoot.controller.defaultForeground.b,
                                         0.08)

                        Rectangle {
                            anchors.centerIn: parent
                            width: 2
                            height: 36
                            radius: 1
                            color: canvasRoot.controller.defaultForeground
                            opacity: colSepMouse.containsMouse || colSepMouse.pressed ? 0.85 : 0.25
                        }

                        MouseArea {
                            id: colSepMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.SplitHCursor
                            property real startX: 0
                            property int startWidth: 0
                            onPressed: function(mouse) {
                                startX = mapToItem(canvasContent, mouse.x, 0).x
                                startWidth = colDelegate.width
                            }
                            onPositionChanged: function(mouse) {
                                if (!pressed || !canvasRoot.worklaneModel) {
                                    return
                                }
                                const curX = mapToItem(canvasContent, mouse.x, 0).x
                                const newWidth = Math.round(startWidth + (curX - startX))
                                canvasRoot.worklaneModel.setColumnWidth(colDelegate.index, newWidth)
                            }
                        }
                    }
                }
            }
        }
    }
}

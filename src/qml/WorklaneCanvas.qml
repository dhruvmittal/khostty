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
                if (colItem.panes[r] === paneId) {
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
        function onActivePaneChanged(paneId) {
            if (paneId === 0) {
                return
            }
            const ctrl = canvasRoot.controller
            if (ctrl && (ctrl.searchVisible || ctrl.paletteVisible || ctrl.preferencesVisible || ctrl.confirmDialogVisible)) {
                return
            }
            Qt.callLater(canvasRoot.focusActivePane)
        }
        function onEnsurePaneVisibleRequested(paneId) {
            Qt.callLater(function() {
                canvasRoot.ensurePaneVisible(paneId)
            })
        }
    }

    // Outer wheel catcher (acceptedButtons: NoButton never steals clicks/drags).
    // Receives ALL bubbled horizontal & Shift|Alt+Wheel events regardless of orientation or modifiers.
    MouseArea {
        id: panWheelArea
        anchors.fill: parent
        acceptedButtons: Qt.NoButton

        onWheel: function(wheel) {
            const maxScroll = Math.max(0, flick.contentWidth - flick.width)
            if (maxScroll <= 0) {
                wheel.accepted = false
                return
            }

            const mods = wheel.modifiers
            const hasPanMod = (mods & (Qt.ShiftModifier | Qt.AltModifier)) !== 0
            // Match WorklaneView feel: 2.5x base speed, 5x hyper-scroll with Ctrl
            const mult = (mods & Qt.ControlModifier) ? 5.0 : 2.5

            let dx = 0
            if (wheel.pixelDelta.x !== 0 && (Math.abs(wheel.pixelDelta.x) >= Math.abs(wheel.pixelDelta.y) || hasPanMod)) {
                dx = wheel.pixelDelta.x * mult
            } else if (wheel.angleDelta.x !== 0 && (Math.abs(wheel.angleDelta.x) >= Math.abs(wheel.angleDelta.y) || hasPanMod)) {
                dx = wheel.angleDelta.x * mult
            } else if (hasPanMod) {
                if (wheel.pixelDelta.y !== 0) {
                    dx = wheel.pixelDelta.y * mult
                } else if (wheel.angleDelta.y !== 0) {
                    dx = wheel.angleDelta.y * mult
                }
            }

            if (dx !== 0) {
                flick.contentX = Math.max(0, Math.min(maxScroll, flick.contentX - dx))
                wheel.accepted = true
            } else {
                wheel.accepted = false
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

            onContentWidthChanged: {
                const maxScroll = Math.max(0, contentWidth - width)
                if (contentX > maxScroll) {
                    contentX = maxScroll
                }
            }
            onWidthChanged: {
                const maxScroll = Math.max(0, contentWidth - width)
                if (contentX > maxScroll) {
                    contentX = maxScroll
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
                            if (p && p.paneId === targetPaneId) {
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
                                readonly property var paneId: modelData
                                readonly property var modelRef: canvasRoot.worklaneModel
                                property var paneData: null
                                readonly property bool paneVisible: paneData ? paneData.isVisible : true
                                readonly property bool paneActive: modelRef ? (modelRef.activePaneId === paneSlot.paneId) : false
                                readonly property bool paneShowHeader: paneData ? paneData.showHeader : false
                                readonly property bool paneShowBorder: paneData ? paneData.showBorder : false
                                readonly property int paneHeightHint: paneData && paneData.computedHeight > 0
                                                                       ? paneData.computedHeight
                                                                       : Math.max(60, colDelegate.height)

                                function refreshPaneData() {
                                    const info = modelRef && paneId ? modelRef.paneInfo(paneId) : null
                                    paneData = info && info.paneId ? info : null
                                }

                                Component.onCompleted: refreshPaneData()
                                onPaneIdChanged: refreshPaneData()
                                onModelRefChanged: refreshPaneData()

                                Connections {
                                    target: paneSlot.modelRef
                                    function onPaneMetadataChanged(changedId) {
                                        if (changedId === paneSlot.paneId) {
                                            paneSlot.refreshPaneData()
                                        }
                                    }
                                    function onAlertsChanged() {
                                        paneSlot.refreshPaneData()
                                    }
                                    function onZoomChanged() {
                                        paneSlot.refreshPaneData()
                                    }
                                    function onLayoutChanged() {
                                        paneSlot.refreshPaneData()
                                    }
                                }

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
                                    color: Qt.rgba(canvasRoot.controller.defaultBackground.r,
                                                   canvasRoot.controller.defaultBackground.g,
                                                   canvasRoot.controller.defaultBackground.b,
                                                   Math.min(1.0, canvasRoot.controller.config.backgroundOpacity + 0.06))

                                    Rectangle {
                                        anchors.fill: parent
                                        color: splitMouse.containsMouse || splitMouse.pressed
                                               ? Qt.rgba(canvasRoot.controller.accentColor.r,
                                                         canvasRoot.controller.accentColor.g,
                                                         canvasRoot.controller.accentColor.b,
                                                         0.55)
                                               : Qt.rgba(canvasRoot.controller.defaultForeground.r,
                                                         canvasRoot.controller.defaultForeground.g,
                                                         canvasRoot.controller.defaultForeground.b,
                                                         0.14)
                                    }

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
                                            const prevPaneId = colDelegate.panes[index - 1]
                                            const prevInfo = prevPaneId && canvasRoot.worklaneModel
                                                             ? canvasRoot.worklaneModel.paneInfo(prevPaneId)
                                                             : null
                                            startY = mapToItem(colDelegate, 0, mouse.y).y
                                            startRatio = prevInfo && prevInfo.paneId ? prevInfo.heightRatio : 0.5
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

                                // Active / split border frame (opaque base on border ring, never transparent gap)
                                Item {
                                    anchors.fill: parent
                                    anchors.topMargin: splitHandle.visible ? splitHandle.height : 0
                                    z: 4

                                    ColumnLayout {
                                        anchors.fill: parent
                                        anchors.margins: paneShowBorder ? 1 : 0
                                        spacing: 0

                                        PaneChrome {
                                            id: chrome
                                            visible: paneShowHeader
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 26
                                            Layout.minimumHeight: 26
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
                                                const wl = canvasRoot.worklaneModel
                                                const pid = paneSlot.paneId
                                                const item = termItem
                                                if (wl && pid !== 0) {
                                                    wl.setActivePane(pid)
                                                    if (item) {
                                                        item.forceTerminalFocus()
                                                    }
                                                }
                                            }
                                            onSplitRightClicked: {
                                                const root = canvasRoot
                                                const wl = root.worklaneModel
                                                const pid = paneSlot.paneId
                                                const cIdx = colDelegate.index
                                                if (wl && pid !== 0) {
                                                    wl.setActivePane(pid)
                                                    wl.addColumnAfter(cIdx)
                                                    Qt.callLater(root.focusActivePane)
                                                }
                                            }
                                            onSplitDownClicked: {
                                                const root = canvasRoot
                                                const wl = root.worklaneModel
                                                const pid = paneSlot.paneId
                                                if (wl && pid !== 0) {
                                                    wl.setActivePane(pid)
                                                    wl.splitVertical(pid)
                                                    Qt.callLater(root.focusActivePane)
                                                }
                                            }
                                            onZoomClicked: {
                                                const root = canvasRoot
                                                const wl = root.worklaneModel
                                                const pid = paneSlot.paneId
                                                if (wl && pid !== 0) {
                                                    wl.setActivePane(pid)
                                                    wl.toggleSplitZoom()
                                                    Qt.callLater(root.focusActivePane)
                                                }
                                            }
                                            onCloseClicked: {
                                                const root = canvasRoot
                                                const wl = root.worklaneModel
                                                const pid = paneSlot.paneId
                                                if (wl && pid !== 0) {
                                                    wl.closePane(pid)
                                                    Qt.callLater(root.focusActivePane)
                                                }
                                            }
                                        }

                                        TerminalPaneItem {
                                            id: termItem
                                            Layout.fillWidth: true
                                            Layout.fillHeight: true
                                            worklaneModel: canvasRoot.worklaneModel
                                            paneId: paneSlot.paneId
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
                                                if (activeFocus && canvasRoot.worklaneModel && paneSlot.paneId) {
                                                    canvasRoot.worklaneModel.setActivePane(paneSlot.paneId)
                                                }
                                            }
                                            onContextMenuRequested: function(pos) {
                                                const url = termItem.urlAt(pos.x, pos.y)
                                                canvasRoot.contextMenuRequested(
                                                    paneSlot.paneId, pos, url, termItem)
                                            }
                                        }
                                    }

                                    // Crisp 1px border overlay aligned with ColumnLayout margins
                                    Rectangle {
                                        anchors.fill: parent
                                        visible: paneShowBorder
                                        color: "transparent"
                                        border.width: 1
                                        border.color: paneActive
                                                      ? canvasRoot.controller.accentColor
                                                      : Qt.tint(
                                                            Qt.rgba(canvasRoot.controller.defaultBackground.r,
                                                                    canvasRoot.controller.defaultBackground.g,
                                                                    canvasRoot.controller.defaultBackground.b,
                                                                    Math.min(1.0, canvasRoot.controller.config.backgroundOpacity + 0.06)),
                                                            Qt.rgba(canvasRoot.controller.defaultForeground.r,
                                                                    canvasRoot.controller.defaultForeground.g,
                                                                    canvasRoot.controller.defaultForeground.b,
                                                                    0.22))
                                        z: 10
                                    }
                                }
                            }
                        }
                    }

                    // Drag-resize column separator on right edge of each column (opaque base, never see-through)
                    Rectangle {
                        id: colSeparator
                        visible: canvasRoot.colCount > 1
                        x: colDelegate.width
                        y: 0
                        width: canvasRoot.sepWidth
                        height: colDelegate.height
                        color: Qt.rgba(canvasRoot.controller.defaultBackground.r,
                                       canvasRoot.controller.defaultBackground.g,
                                       canvasRoot.controller.defaultBackground.b,
                                       Math.min(1.0, canvasRoot.controller.config.backgroundOpacity + 0.06))

                        Rectangle {
                            anchors.fill: parent
                            color: colSepMouse.containsMouse || colSepMouse.pressed
                                   ? Qt.rgba(canvasRoot.controller.accentColor.r,
                                             canvasRoot.controller.accentColor.g,
                                             canvasRoot.controller.accentColor.b,
                                             0.45)
                                   : Qt.rgba(canvasRoot.controller.defaultForeground.r,
                                             canvasRoot.controller.defaultForeground.g,
                                             canvasRoot.controller.defaultForeground.b,
                                             0.08)
                        }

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
}

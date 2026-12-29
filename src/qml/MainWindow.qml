import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import Qt.labs.platform as Platform
import Khostty 1.0

QQC2.ApplicationWindow {
    id: root

    width: 1120
    height: 720
    visible: true
    color: appController.config.backgroundOpacity >= 0.999 ? appController.defaultBackground : "transparent"
    title: appController.windowTitle

    palette.window: appController.defaultBackground
    palette.windowText: appController.defaultForeground
    palette.button: appController.defaultBackground
    palette.buttonText: appController.defaultForeground
    palette.highlight: appController.accentColor

    property var activeTerminalItem: null

    Component.onCompleted: {
        appController.attachWindow(root)
        Qt.callLater(function() {
            worklaneCanvas.focusActivePane()
        })
    }

    onClosing: function(close) {
        if (!appController.requestWindowClose()) {
            close.accepted = false
        }
    }

    Connections {
        target: appController
        function onFocusActiveTerminalRequested() {
            Qt.callLater(function() {
                worklaneCanvas.focusActivePane()
            })
        }
        function onCloseWindowRequested() {
            root.close()
        }
    }

    // Exported to Plasma Global Menu (Single Shortcut Owner: NO shortcut bindings here)
    Platform.MenuBar {
        id: platformMenuBar

        Platform.Menu {
            title: "File"
            Platform.MenuItem {
                text: "New Tab"
                onTriggered: appController.triggerAction("new_tab")
            }
            Platform.MenuItem {
                text: "New Window"
                onTriggered: appController.triggerAction("new_window")
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: "Close Active Terminal"
                onTriggered: appController.triggerAction("close_active")
            }
            Platform.MenuItem {
                text: "Close Tab"
                onTriggered: appController.triggerAction("close_tab")
            }
            Platform.MenuItem {
                text: "Close Window"
                onTriggered: appController.triggerAction("close_window")
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: "Quit"
                onTriggered: appController.triggerAction("file_quit")
            }
        }

        Platform.Menu {
            title: "Edit"
            Platform.MenuItem {
                text: "Copy"
                onTriggered: appController.triggerAction("edit_copy")
            }
            Platform.MenuItem {
                text: "Paste"
                onTriggered: appController.triggerAction("edit_paste")
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: "Find"
                onTriggered: appController.triggerAction("edit_find")
            }
        }

        Platform.Menu {
            title: "View"
            Platform.MenuItem {
                text: "Command Palette"
                onTriggered: appController.triggerAction("open_kcommand_bar")
            }
            Platform.MenuItem {
                text: "Toggle Worklane Sidebar"
                checkable: true
                checked: appController.sidebarVisible
                onTriggered: appController.triggerAction("toggle_sidebar")
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: "Next Tab"
                enabled: appController.tabCount > 1
                onTriggered: appController.triggerAction("next_tab")
            }
            Platform.MenuItem {
                text: "Previous Tab"
                enabled: appController.tabCount > 1
                onTriggered: appController.triggerAction("prev_tab")
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: "Zoom In"
                onTriggered: appController.triggerAction("view_zoom_in")
            }
            Platform.MenuItem {
                text: "Zoom Out"
                onTriggered: appController.triggerAction("view_zoom_out")
            }
            Platform.MenuItem {
                text: "Reset Zoom"
                onTriggered: appController.triggerAction("view_zoom_reset")
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: "Clear Scrollback"
                onTriggered: appController.triggerAction("clear_scrollback")
            }
        }

        Platform.Menu {
            title: "Worklanes"
            Platform.MenuItem {
                text: "Split Right"
                onTriggered: appController.triggerAction("new_split_right")
            }
            Platform.MenuItem {
                text: "Split Down"
                onTriggered: appController.triggerAction("new_split_down")
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: "Toggle Split Zoom"
                onTriggered: appController.triggerAction("toggle_split_zoom")
            }
            Platform.MenuItem {
                text: "Equalize Splits"
                onTriggered: appController.triggerAction("equalize_splits")
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: "Focus Left Split"
                onTriggered: appController.triggerAction("focus_prev_column")
            }
            Platform.MenuItem {
                text: "Focus Right Split"
                onTriggered: appController.triggerAction("focus_next_column")
            }
            Platform.MenuItem {
                text: "Focus Up Split"
                onTriggered: appController.triggerAction("focus_up")
            }
            Platform.MenuItem {
                text: "Focus Down Split"
                onTriggered: appController.triggerAction("focus_down")
            }
        }

        Platform.Menu {
            title: "Settings"
            Platform.MenuItem {
                text: "Show Menu Bar"
                checkable: true
                checked: appController.config.showMenuBar
                onTriggered: appController.triggerAction("options_show_menubar")
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: "Configure Keyboard Shortcuts"
                onTriggered: appController.triggerAction("options_configure_keybinding")
            }
            Platform.MenuItem {
                text: "Configure Khostty"
                onTriggered: appController.triggerAction("options_configure")
            }
        }
    }

    // In-window menu bar hidden automatically when Plasma Global Menu is active.
    // Single Shortcut Owner: QQC2 MenuItem has NO shortcut property; shortcut text is display-only.
    component KhosttyMenuItem: QQC2.MenuItem {
        id: mi
        property string actionId: ""
        property string shortcutHint: actionId !== "" ? appController.actions.shortcutText(actionId) : ""
        focusPolicy: Qt.NoFocus
        activeFocusOnTab: false
        onTriggered: {
            if (actionId !== "") {
                appController.triggerAction(actionId)
            }
        }
        contentItem: RowLayout {
            spacing: 16
            QQC2.Label {
                text: mi.text
                color: mi.enabled ? root.palette.windowText : Qt.darker(root.palette.windowText, 1.5)
                Layout.fillWidth: true
                verticalAlignment: Text.AlignVCenter
            }
            QQC2.Label {
                text: mi.shortcutHint
                visible: mi.shortcutHint.length > 0
                color: Qt.rgba(root.palette.windowText.r, root.palette.windowText.g, root.palette.windowText.b, 0.55)
                font.pixelSize: Math.max(10, appController.effectiveFontSize - 1)
                verticalAlignment: Text.AlignVCenter
            }
        }
    }

    header: Loader {
        id: inWindowMenuBarLoader
        active: appController.menuBarVisible
        visible: active
        height: active && item ? item.implicitHeight : 0

        sourceComponent: QQC2.MenuBar {
            id: menuBar
            focusPolicy: Qt.NoFocus
            activeFocusOnTab: false

            QQC2.Menu {
                title: "File"
                KhosttyMenuItem { text: "New Tab"; actionId: "new_tab" }
                KhosttyMenuItem { text: "New Window"; actionId: "new_window" }
                QQC2.MenuSeparator {}
                KhosttyMenuItem { text: "Close Active Terminal"; actionId: "close_active" }
                KhosttyMenuItem { text: "Close Tab"; actionId: "close_tab" }
                KhosttyMenuItem { text: "Close Window"; actionId: "close_window" }
                QQC2.MenuSeparator {}
                KhosttyMenuItem { text: "Quit"; actionId: "file_quit" }
            }

            QQC2.Menu {
                title: "Edit"
                KhosttyMenuItem { text: "Copy"; actionId: "edit_copy" }
                KhosttyMenuItem { text: "Paste"; actionId: "edit_paste" }
                QQC2.MenuSeparator {}
                KhosttyMenuItem { text: "Find"; actionId: "edit_find" }
            }

            QQC2.Menu {
                title: "View"
                KhosttyMenuItem { text: "Command Palette"; actionId: "open_kcommand_bar" }
                KhosttyMenuItem {
                    text: "Toggle Worklane Sidebar"
                    actionId: "toggle_sidebar"
                    checkable: true
                    checked: appController.sidebarVisible
                }
                QQC2.MenuSeparator {}
                KhosttyMenuItem { text: "Next Tab"; actionId: "next_tab"; enabled: appController.tabCount > 1 }
                KhosttyMenuItem { text: "Previous Tab"; actionId: "prev_tab"; enabled: appController.tabCount > 1 }
                QQC2.MenuSeparator {}
                KhosttyMenuItem { text: "Zoom In"; actionId: "view_zoom_in" }
                KhosttyMenuItem { text: "Zoom Out"; actionId: "view_zoom_out" }
                KhosttyMenuItem { text: "Reset Zoom"; actionId: "view_zoom_reset" }
                QQC2.MenuSeparator {}
                KhosttyMenuItem { text: "Clear Scrollback"; actionId: "clear_scrollback" }
            }

            QQC2.Menu {
                title: "Worklanes"
                KhosttyMenuItem { text: "Split Right"; actionId: "new_split_right" }
                KhosttyMenuItem { text: "Split Down"; actionId: "new_split_down" }
                QQC2.MenuSeparator {}
                KhosttyMenuItem { text: "Toggle Split Zoom"; actionId: "toggle_split_zoom" }
                KhosttyMenuItem { text: "Equalize Splits"; actionId: "equalize_splits" }
                QQC2.MenuSeparator {}
                KhosttyMenuItem { text: "Focus Left Split"; actionId: "focus_prev_column" }
                KhosttyMenuItem { text: "Focus Right Split"; actionId: "focus_next_column" }
                KhosttyMenuItem { text: "Focus Up Split"; actionId: "focus_up" }
                KhosttyMenuItem { text: "Focus Down Split"; actionId: "focus_down" }
            }

            QQC2.Menu {
                title: "Settings"
                KhosttyMenuItem {
                    text: "Show Menu Bar"
                    actionId: "options_show_menubar"
                    checkable: true
                    checked: appController.config.showMenuBar
                }
                QQC2.MenuSeparator {}
                KhosttyMenuItem { text: "Configure Keyboard Shortcuts"; actionId: "options_configure_keybinding" }
                KhosttyMenuItem { text: "Configure Khostty"; actionId: "options_configure" }
            }
        }
    }

    Item {
        id: rootContent
        anchors.fill: parent

        RowLayout {
            anchors.fill: parent
            spacing: 0

            Loader {
                id: sidebarLoader
                objectName: "sidebarLoader"
                active: appController.sidebarVisible
                visible: active
                Layout.fillHeight: true
                Layout.preferredWidth: active ? 250 : 0
                Layout.minimumWidth: active ? 180 : 0
                Layout.maximumWidth: active ? 420 : 0

                sourceComponent: WorklaneSidebar {
                    sidebarModel: appController.sidebar
                    workspaceModel: appController.workspace
                    accentColor: appController.accentColor
                    bgColor: appController.defaultBackground
                    fgColor: appController.defaultForeground
                    bgOpacity: appController.config.backgroundOpacity
                    onNewWorklaneRequested: appController.triggerAction("new_tab")
                    onTerminalFocusRequested: worklaneCanvas.focusActivePane()
                }
            }

            // Thin divider between sidebar and canvas
            Rectangle {
                visible: sidebarLoader.active
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                color: Qt.tint(
                    Qt.rgba(appController.defaultBackground.r,
                            appController.defaultBackground.g,
                            appController.defaultBackground.b,
                            Math.min(1.0, appController.config.backgroundOpacity + 0.06)),
                    Qt.rgba(appController.defaultForeground.r,
                            appController.defaultForeground.g,
                            appController.defaultForeground.b,
                            0.18))
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Tab bar shown when sidebar is hidden and more than one tab exists
                Rectangle {
                    id: tabStrip
                    visible: !appController.sidebarVisible && appController.tabCount > 1
                    Layout.fillWidth: true
                    Layout.preferredHeight: visible ? 32 : 0
                    color: Qt.rgba(appController.defaultBackground.r,
                                   appController.defaultBackground.g,
                                   appController.defaultBackground.b,
                                   Math.min(1.0, appController.config.backgroundOpacity + 0.08))

                    RowLayout {
                        anchors.fill: parent
                        spacing: 0

                        ListView {
                            id: tabListView
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            orientation: ListView.Horizontal
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: appController.workspace

                            delegate: Rectangle {
                                required property int index
                                required property int tabIndex
                                required property string displayTitle
                                required property bool isCurrent
                                required property bool hasAlert

                                width: Math.min(240, Math.max(110, tabTitleText.implicitWidth + 46))
                                height: tabListView.height
                                color: isCurrent
                                       ? Qt.rgba(appController.accentColor.r,
                                                 appController.accentColor.g,
                                                 appController.accentColor.b,
                                                 0.16)
                                       : (tabMouse.containsMouse
                                          ? Qt.rgba(appController.defaultForeground.r,
                                                    appController.defaultForeground.g,
                                                    appController.defaultForeground.b,
                                                    0.06)
                                          : "transparent")

                                Rectangle {
                                    anchors.bottom: parent.bottom
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: 2
                                    color: appController.accentColor
                                    visible: isCurrent
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 6
                                    spacing: 6

                                    Rectangle {
                                        width: 6
                                        height: 6
                                        radius: 3
                                        color: appController.accentColor
                                        visible: hasAlert && !isCurrent
                                    }

                                    Text {
                                        id: tabTitleText
                                        Layout.fillWidth: true
                                        text: displayTitle
                                        color: appController.defaultForeground
                                        opacity: isCurrent ? 1.0 : 0.72
                                        elide: Text.ElideRight
                                        font.pixelSize: 12
                                        font.weight: isCurrent ? Font.DemiBold : Font.Normal
                                    }

                                    QQC2.ToolButton {
                                        text: "×"
                                        focusPolicy: Qt.NoFocus
                                        activeFocusOnTab: false
                                        implicitWidth: 20
                                        implicitHeight: 20
                                        padding: 0
                                        opacity: (isCurrent || tabMouse.containsMouse) ? 0.8 : 0.0
                                        onClicked: appController.workspace.closeTab(tabIndex)
                                    }
                                }

                                MouseArea {
                                    id: tabMouse
                                    anchors.fill: parent
                                    anchors.rightMargin: 24
                                    hoverEnabled: true
                                    onClicked: {
                                        appController.workspace.setCurrentIndex(tabIndex)
                                        worklaneCanvas.focusActivePane()
                                    }
                                }
                            }
                        }

                        QQC2.ToolButton {
                            text: "+"
                            focusPolicy: Qt.NoFocus
                            activeFocusOnTab: false
                            implicitWidth: 32
                            Layout.fillHeight: true
                            QQC2.ToolTip.text: "New Tab"
                            QQC2.ToolTip.visible: hovered
                            onClicked: appController.triggerAction("new_tab")
                        }
                    }

                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: 1
                        color: Qt.rgba(appController.defaultForeground.r,
                                       appController.defaultForeground.g,
                                       appController.defaultForeground.b,
                                       0.12)
                    }
                }

                // Active Worklane Canvas
                WorklaneCanvas {
                    id: worklaneCanvas
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    worklaneModel: appController.workspace.currentWorklane
                    controller: appController
                    onContextMenuRequested: function(paneId, pos, url, sourceItem) {
                        contextMenu.openForPane(paneId, pos, url, sourceItem)
                    }
                }
            }
        }

        // Floating Search Overlay
        SearchOverlay {
            id: searchOverlay
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: tabStrip.visible ? 40 : 8
            anchors.rightMargin: 12
            z: 20
            controller: appController
        }

        // Command Palette Overlay (lazy-loaded)
        Loader {
            id: commandPaletteLoader
            objectName: "commandPaletteLoader"
            anchors.fill: parent
            z: 30
            active: appController.paletteVisible
            sourceComponent: CommandPalette {
                controller: appController
            }
        }

        // Preferences Window (lazy-loaded non-modal top-level dialog window)
        Loader {
            id: preferencesDialogLoader
            objectName: "preferencesDialogLoader"
            active: appController.preferencesVisible
            sourceComponent: PreferencesDialog {
                transientParent: root
                controller: appController
            }
        }

        // Security Confirmation Dialog (lazy-loaded unsafe paste & OSC 52 read)
        Loader {
            id: pasteConfirmDialogLoader
            objectName: "pasteConfirmDialogLoader"
            active: appController.confirmDialogVisible
            sourceComponent: PasteConfirmDialog {
                parent: rootContent
                controller: appController
            }
        }

        // Right-click Context Menu
        AppContextMenu {
            id: contextMenu
            controller: appController
        }
    }
}

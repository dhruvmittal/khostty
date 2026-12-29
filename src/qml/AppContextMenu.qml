import QtQuick
import QtQuick.Controls as QQC2

QQC2.Menu {
    id: ctxMenu

    property var controller: null
    property var targetPaneId: 0
    property string targetUrl: ""
    property bool canOpenDir: false
    property bool canCopy: false

    function openForPane(paneId, pos, url, sourceItem) {
        targetPaneId = paneId
        targetUrl = url || ""
        canOpenDir = controller ? controller.canOpenFileManager(paneId) : false
        canCopy = controller ? controller.hasActiveSelection() : false
        popup(sourceItem, pos)
    }

    QQC2.MenuItem {
        text: "Open Link"
        visible: ctxMenu.targetUrl.length > 0
        height: visible ? implicitHeight : 0
        focusPolicy: Qt.NoFocus
        onTriggered: {
            if (ctxMenu.controller) {
                ctxMenu.controller.openUrl(ctxMenu.targetUrl)
            }
        }
    }

    QQC2.MenuItem {
        text: "Copy Link"
        visible: ctxMenu.targetUrl.length > 0
        height: visible ? implicitHeight : 0
        focusPolicy: Qt.NoFocus
        onTriggered: {
            if (ctxMenu.controller) {
                ctxMenu.controller.copyText(ctxMenu.targetUrl)
            }
        }
    }

    QQC2.MenuSeparator {
        visible: ctxMenu.targetUrl.length > 0
        height: visible ? implicitHeight : 0
    }

    QQC2.MenuItem {
        text: "Copy"
        enabled: ctxMenu.canCopy
        focusPolicy: Qt.NoFocus
        onTriggered: {
            if (ctxMenu.controller) {
                ctxMenu.controller.triggerAction("edit_copy")
            }
        }
    }

    QQC2.MenuItem {
        text: "Paste"
        focusPolicy: Qt.NoFocus
        onTriggered: {
            if (ctxMenu.controller) {
                ctxMenu.controller.triggerAction("edit_paste")
            }
        }
    }

    QQC2.MenuSeparator {}

    QQC2.MenuItem {
        text: "Open File Manager"
        enabled: ctxMenu.canOpenDir
        focusPolicy: Qt.NoFocus
        onTriggered: {
            if (ctxMenu.controller) {
                ctxMenu.controller.openFileManager(ctxMenu.targetPaneId)
            }
        }
    }

    QQC2.MenuItem {
        text: "Clear Scrollback"
        focusPolicy: Qt.NoFocus
        onTriggered: {
            if (ctxMenu.controller) {
                ctxMenu.controller.triggerAction("clear_scrollback")
            }
        }
    }

    QQC2.MenuSeparator {}

    QQC2.Menu {
        title: "Split View"
        QQC2.MenuItem {
            text: "Split Right"
            focusPolicy: Qt.NoFocus
            onTriggered: ctxMenu.controller && ctxMenu.controller.triggerAction("new_split_right")
        }
        QQC2.MenuItem {
            text: "Split Down"
            focusPolicy: Qt.NoFocus
            onTriggered: ctxMenu.controller && ctxMenu.controller.triggerAction("new_split_down")
        }
        QQC2.MenuItem {
            text: "Toggle Split Zoom"
            focusPolicy: Qt.NoFocus
            onTriggered: ctxMenu.controller && ctxMenu.controller.triggerAction("toggle_split_zoom")
        }
        QQC2.MenuItem {
            text: "Equalize Splits"
            focusPolicy: Qt.NoFocus
            onTriggered: ctxMenu.controller && ctxMenu.controller.triggerAction("equalize_splits")
        }
    }

    QQC2.MenuSeparator {}

    QQC2.MenuItem {
        text: "New Tab"
        focusPolicy: Qt.NoFocus
        onTriggered: ctxMenu.controller && ctxMenu.controller.triggerAction("new_tab")
    }

    QQC2.MenuItem {
        text: "New Window"
        focusPolicy: Qt.NoFocus
        onTriggered: ctxMenu.controller && ctxMenu.controller.triggerAction("new_window")
    }

    QQC2.MenuSeparator {}

    QQC2.MenuItem {
        text: "Configure Khostty"
        focusPolicy: Qt.NoFocus
        onTriggered: ctxMenu.controller && ctxMenu.controller.triggerAction("options_configure")
    }
}

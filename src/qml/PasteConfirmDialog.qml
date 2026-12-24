import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

QQC2.Dialog {
    id: confirmDialog

    property var controller: null

    title: controller ? controller.confirmDialogTitle : "Confirm"
    modal: true
    anchors.centerIn: parent
    width: Math.min(480, parent ? parent.width - 40 : 480)
    visible: controller ? controller.confirmDialogVisible : false
    closePolicy: QQC2.Popup.CloseOnEscape

    onRejected: {
        if (controller) {
            controller.confirmDialogReject()
        }
    }

    contentItem: ColumnLayout {
        spacing: 10

        QQC2.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: confirmDialog.controller ? confirmDialog.controller.confirmDialogMessage : ""
        }

        Rectangle {
            visible: confirmDialog.controller && confirmDialog.controller.confirmDialogDetail.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(140, detailLabel.implicitHeight + 16)
            radius: 4
            color: Qt.rgba(0, 0, 0, 0.28)
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.14)

            QQC2.ScrollView {
                anchors.fill: parent
                anchors.margins: 8
                clip: true

                QQC2.Label {
                    id: detailLabel
                    width: parent.width
                    wrapMode: Text.WrapAnywhere
                    font.family: "monospace"
                    font.pixelSize: 11
                    text: confirmDialog.controller ? confirmDialog.controller.confirmDialogDetail : ""
                }
            }
        }
    }

    footer: QQC2.DialogButtonBox {
        QQC2.Button {
            text: "Cancel"
            QQC2.DialogButtonBox.buttonRole: QQC2.DialogButtonBox.RejectRole
            onClicked: {
                if (confirmDialog.controller) {
                    confirmDialog.controller.confirmDialogReject()
                }
            }
        }
        QQC2.Button {
            text: confirmDialog.controller && confirmDialog.controller.confirmDialogAcceptText.length > 0
                  ? confirmDialog.controller.confirmDialogAcceptText
                  : "Allow"
            QQC2.DialogButtonBox.buttonRole: QQC2.DialogButtonBox.AcceptRole
            onClicked: {
                if (confirmDialog.controller) {
                    confirmDialog.controller.confirmDialogAccept()
                }
            }
        }
    }
}

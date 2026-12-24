import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

QQC2.Dialog {
    id: prefsDialog

    property var controller: null

    title: "Configure Khostty"
    modal: true
    anchors.centerIn: parent
    width: Math.min(560, parent ? parent.width - 40 : 560)
    height: Math.min(500, parent ? parent.height - 60 : 500)
    visible: controller ? controller.preferencesVisible : false
    standardButtons: QQC2.Dialog.Close

    onClosed: {
        if (controller) {
            controller.config.save()
            controller.preferencesVisible = false
        }
    }

    contentItem: ColumnLayout {
        spacing: 10

        QQC2.TabBar {
            id: tabBar
            Layout.fillWidth: true
            currentIndex: prefsDialog.controller ? prefsDialog.controller.preferencesTab : 0
            onCurrentIndexChanged: {
                if (prefsDialog.controller) {
                    prefsDialog.controller.preferencesTab = currentIndex
                }
            }
            QQC2.TabButton { text: "Appearance"; focusPolicy: Qt.NoFocus }
            QQC2.TabButton { text: "General"; focusPolicy: Qt.NoFocus }
            QQC2.TabButton { text: "Shortcuts"; focusPolicy: Qt.NoFocus }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabBar.currentIndex

            // Tab 0: Appearance
            QQC2.ScrollView {
                clip: true
                contentWidth: availableWidth

                GridLayout {
                    width: parent.width
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 10

                    QQC2.Label { text: "Color Scheme:" }
                    QQC2.ComboBox {
                        Layout.fillWidth: true
                        model: prefsDialog.controller ? prefsDialog.controller.availableColorSchemes : []
                        currentIndex: {
                            if (!prefsDialog.controller) {
                                return 0
                            }
                            const idx = model.indexOf(prefsDialog.controller.config.colorSchemeName)
                            return idx >= 0 ? idx : 0
                        }
                        onActivated: function(idx) {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.colorSchemeName = model[idx]
                            }
                        }
                    }

                    QQC2.Label {
                        text: prefsDialog.controller
                              ? ("Background Opacity: " + Math.round(prefsDialog.controller.config.backgroundOpacity * 100) + "%")
                              : "Background Opacity:"
                    }
                    QQC2.Slider {
                        Layout.fillWidth: true
                        from: 0.2
                        to: 1.0
                        stepSize: 0.02
                        value: prefsDialog.controller ? prefsDialog.controller.config.backgroundOpacity : 1.0
                        onMoved: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.backgroundOpacity = value
                            }
                        }
                    }

                    QQC2.Label { text: "Background Blur:" }
                    QQC2.CheckBox {
                        text: "Enable blur behind translucent window"
                        checked: prefsDialog.controller ? prefsDialog.controller.config.backgroundBlur : false
                        onToggled: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.backgroundBlur = checked
                            }
                        }
                    }

                    QQC2.Label {
                        text: prefsDialog.controller
                              ? ("Minimum Contrast: " + prefsDialog.controller.config.minContrast.toFixed(1))
                              : "Minimum Contrast:"
                    }
                    QQC2.Slider {
                        Layout.fillWidth: true
                        from: 1.0
                        to: 21.0
                        stepSize: 0.5
                        value: prefsDialog.controller ? prefsDialog.controller.config.minContrast : 1.0
                        onMoved: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.minContrast = value
                            }
                        }
                    }

                    QQC2.Label { text: "Custom Accent Hex:" }
                    QQC2.TextField {
                        Layout.fillWidth: true
                        placeholderText: "Empty uses Plasma highlight color (e.g. #3daee9)"
                        text: prefsDialog.controller ? prefsDialog.controller.config.customAccentColor : ""
                        onEditingFinished: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.customAccentColor = text.trim()
                            }
                        }
                    }

                    QQC2.Label { text: "Font Source:" }
                    QQC2.CheckBox {
                        text: "Use KDE system monospace font"
                        checked: prefsDialog.controller ? prefsDialog.controller.config.useSystemFixedFont : true
                        onToggled: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.useSystemFixedFont = checked
                            }
                        }
                    }

                    QQC2.Label { text: "Font Family:" }
                    QQC2.TextField {
                        Layout.fillWidth: true
                        enabled: prefsDialog.controller ? !prefsDialog.controller.config.useSystemFixedFont : false
                        placeholderText: "e.g. JetBrains Mono"
                        text: prefsDialog.controller ? prefsDialog.controller.config.fontFamily : ""
                        onEditingFinished: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.fontFamily = text.trim()
                            }
                        }
                    }

                    QQC2.Label { text: "Font Size (pt):" }
                    QQC2.SpinBox {
                        enabled: prefsDialog.controller ? !prefsDialog.controller.config.useSystemFixedFont : false
                        from: 6
                        to: 48
                        value: prefsDialog.controller
                               ? Math.max(6, Math.round(prefsDialog.controller.config.resolvedFontSize()))
                               : 11
                        onValueModified: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.fontSize = value
                            }
                        }
                    }
                }
            }

            // Tab 1: General
            QQC2.ScrollView {
                clip: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width
                    spacing: 10

                    QQC2.CheckBox {
                        text: "New tabs inherit current working directory"
                        checked: prefsDialog.controller ? prefsDialog.controller.config.newTabInheritsPwd : false
                        onToggled: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.newTabInheritsPwd = checked
                            }
                        }
                    }

                    QQC2.CheckBox {
                        text: "New splits inherit current working directory"
                        checked: prefsDialog.controller ? prefsDialog.controller.config.newSplitInheritsPwd : true
                        onToggled: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.newSplitInheritsPwd = checked
                            }
                        }
                    }

                    QQC2.CheckBox {
                        text: "Show pane header only when split"
                        checked: prefsDialog.controller ? prefsDialog.controller.config.showHeaderOnlyOnSplit : true
                        onToggled: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.showHeaderOnlyOnSplit = checked
                            }
                        }
                    }

                    QQC2.CheckBox {
                        text: "Show horizontal worklane scrollbar"
                        checked: prefsDialog.controller ? prefsDialog.controller.config.showWorklaneScrollbar : false
                        onToggled: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.showWorklaneScrollbar = checked
                            }
                        }
                    }

                    QQC2.CheckBox {
                        text: "Show in-window menu bar (when Global Menu is inactive)"
                        checked: prefsDialog.controller ? prefsDialog.controller.config.showMenuBar : true
                        onToggled: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.showMenuBar = checked
                            }
                        }
                    }

                    QQC2.CheckBox {
                        text: "Allow OSC 52 clipboard read without prompting"
                        checked: prefsDialog.controller ? prefsDialog.controller.config.allowOsc52Read : false
                        onToggled: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.allowOsc52Read = checked
                            }
                        }
                    }

                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        opacity: 0.7
                        font.pixelSize: 11
                        text: "Settings are persisted natively to ~/.config/khosttyrc."
                    }
                }
            }

            // Tab 2: Shortcuts
            ColumnLayout {
                spacing: 8

                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: prefsDialog.controller ? prefsDialog.controller.actions : null

                    delegate: RowLayout {
                        required property string title
                        required property string category
                        required property string shortcutText

                        width: ListView.view.width
                        height: 28
                        spacing: 8

                        QQC2.Label {
                            text: category
                            opacity: 0.6
                            font.pixelSize: 11
                            Layout.preferredWidth: 80
                        }
                        QQC2.Label {
                            text: title
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        QQC2.Label {
                            text: shortcutText
                            font.family: "monospace"
                            font.pixelSize: 11
                            opacity: 0.8
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    QQC2.Button {
                        text: "Reset All Defaults"
                        onClicked: {
                            if (prefsDialog.controller && prefsDialog.controller.actions) {
                                prefsDialog.controller.actions.resetAllShortcuts()
                                prefsDialog.controller.actions.saveShortcuts()
                            }
                        }
                    }
                }
            }
        }
    }
}

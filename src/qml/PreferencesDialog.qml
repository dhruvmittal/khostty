import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts

QQC2.ApplicationWindow {
    id: prefsDialog

    property var controller: null
    property string shortcutFilterText: ""

    title: "Configure Khostty"
    flags: Qt.Dialog
    modality: Qt.NonModal
    width: 680
    height: 540
    minimumWidth: 560
    minimumHeight: 440
    visible: controller ? controller.preferencesVisible : false

    onVisibleChanged: {
        if (visible) {
            raise()
            requestActivate()
        }
    }

    Component.onCompleted: {
        if (visible) {
            raise()
            requestActivate()
        }
    }

    onClosing: {
        if (controller) {
            controller.config.save()
            controller.preferencesVisible = false
        }
        shortcutFilterText = ""
    }

    Shortcut {
        sequences: [StandardKey.Cancel]
        enabled: prefsDialog.visible
        onActivated: prefsDialog.close()
    }

    readonly property int currentTab: controller ? controller.preferencesTab : 0
    readonly property var schemePreviews: controller ? controller.availableColorSchemePreviews : []
    readonly property int activeSchemeIndex: {
        if (!controller || schemePreviews.length === 0) {
            return 0
        }
        const target = controller.config.colorSchemeName
        for (let i = 0; i < schemePreviews.length; ++i) {
            if (schemePreviews[i].name === target) {
                return i
            }
        }
        return 0
    }
    readonly property var activeSchemePreview: schemePreviews.length > 0
                                               ? schemePreviews[activeSchemeIndex]
                                               : ({ name: "Plasma", bg: "#2e3440", fg: "#d8dee9", accent: "#88c0d0" })
    readonly property bool hasCustomAccent: controller ? controller.config.customAccentColor.length > 0 : false
    readonly property bool isOpaque: controller ? controller.config.backgroundOpacity >= 0.999 : true

    // Native KDE Plasma / Qt FontDialog (monospaced fonts)
    FontDialog {
        id: terminalFontDialog
        title: "Choose Terminal Font"
        options: FontDialog.MonospacedFonts
        selectedFont: Qt.font({
            family: prefsDialog.controller ? prefsDialog.controller.effectiveFontFamily : "JetBrains Mono",
            pointSize: prefsDialog.controller ? Math.max(6, Math.round(prefsDialog.controller.config.resolvedFontSize())) : 11
        })
        onAccepted: {
            if (prefsDialog.controller) {
                prefsDialog.controller.config.fontFamily = selectedFont.family
                if (selectedFont.pointSize > 0) {
                    prefsDialog.controller.config.fontSize = selectedFont.pointSize
                }
            }
        }
    }

    // Native KDE Plasma / Qt ColorDialog for custom accent color
    ColorDialog {
        id: accentColorDialog
        title: "Choose Accent Color"
        selectedColor: prefsDialog.controller ? prefsDialog.controller.accentColor : "#3daee9"
        onAccepted: {
            if (prefsDialog.controller) {
                prefsDialog.controller.config.customAccentColor = selectedColor.toString()
            }
        }
    }

    component SwatchDots: Row {
        property color bgDot: "#2e3440"
        property color fgDot: "#d8dee9"
        property color accDot: "#88c0d0"
        spacing: 3

        Rectangle {
            width: 10
            height: 10
            radius: 5
            color: bgDot
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.25)
        }
        Rectangle {
            width: 10
            height: 10
            radius: 5
            color: fgDot
            border.width: 1
            border.color: Qt.rgba(0, 0, 0, 0.25)
        }
        Rectangle {
            width: 10
            height: 10
            radius: 5
            color: accDot
        }
    }

    component NavItem: Rectangle {
        id: navBtn
        property string label: ""
        property int tabIndex: 0
        readonly property bool selected: prefsDialog.currentTab === tabIndex

        Layout.fillWidth: true
        implicitHeight: 32
        radius: 5
        color: selected
               ? (prefsDialog.controller ? prefsDialog.controller.accentColor : "#3daee9")
               : (navMouse.containsMouse
                  ? Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.08)
                  : "transparent")

        QQC2.Label {
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 12
            anchors.rightMargin: 8
            text: navBtn.label
            font.weight: navBtn.selected ? Font.DemiBold : Font.Normal
            color: navBtn.selected ? "#ffffff" : palette.windowText
            elide: Text.ElideRight
        }

        MouseArea {
            id: navMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: {
                if (prefsDialog.controller) {
                    prefsDialog.controller.preferencesTab = navBtn.tabIndex
                }
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Left Plasma KCM-style sidebar navigation
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 148
            color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.04)

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 4

                NavItem { label: "Appearance"; tabIndex: 0 }
                NavItem { label: "Worklanes"; tabIndex: 1 }
                NavItem { label: "Shortcuts"; tabIndex: 2 }

                Item { Layout.fillHeight: true }

                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 6
                    Layout.rightMargin: 6
                    text: "Saved to khosttyrc"
                    opacity: 0.55
                    font.pixelSize: 10
                    wrapMode: Text.WordWrap
                }
            }
        }

        // Sidebar divider
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.12)
        }

        // Right content stack
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: prefsDialog.currentTab

            // Page 0: Appearance
            QQC2.ScrollView {
                clip: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width - 28
                    x: 14
                    y: 12
                    spacing: 14

                    // Theme & Surface section
                    QQC2.Label {
                        text: "Theme & Surface"
                        font.weight: Font.DemiBold
                        opacity: 0.78
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 12
                        rowSpacing: 10

                        QQC2.Label {
                            text: "Color scheme:"
                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            // Keep org.kde.desktop ComboBox's default TextField contentItem intact
                            // (avoids positionToRectangle TypeError) and show the active swatch alongside it.
                            Rectangle {
                                implicitWidth: activeDots.implicitWidth + 12
                                implicitHeight: 26
                                radius: 4
                                color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.05)
                                border.width: 1
                                border.color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.14)

                                SwatchDots {
                                    id: activeDots
                                    anchors.centerIn: parent
                                    bgDot: prefsDialog.activeSchemePreview.bg
                                    fgDot: prefsDialog.activeSchemePreview.fg
                                    accDot: prefsDialog.activeSchemePreview.accent
                                }
                            }

                            QQC2.ComboBox {
                                id: schemeCombo
                                Layout.fillWidth: true
                                model: prefsDialog.schemePreviews
                                textRole: "name"
                                currentIndex: prefsDialog.activeSchemeIndex

                                delegate: QQC2.ItemDelegate {
                                    required property var modelData
                                    required property int index
                                    width: schemeCombo.width
                                    highlighted: schemeCombo.highlightedIndex === index
                                    contentItem: RowLayout {
                                        spacing: 8
                                        SwatchDots {
                                            bgDot: modelData.bg
                                            fgDot: modelData.fg
                                            accDot: modelData.accent
                                        }
                                        QQC2.Label {
                                            Layout.fillWidth: true
                                            text: modelData.name
                                            verticalAlignment: Text.AlignVCenter
                                            elide: Text.ElideRight
                                        }
                                    }
                                }

                                onActivated: function(idx) {
                                    if (prefsDialog.controller && idx >= 0 && idx < prefsDialog.schemePreviews.length) {
                                        prefsDialog.controller.config.colorSchemeName = prefsDialog.schemePreviews[idx].name
                                    }
                                }
                            }
                        }

                        QQC2.Label {
                            text: "Accent color:"
                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            QQC2.Button {
                                leftPadding: 10
                                rightPadding: 12
                                topPadding: 5
                                bottomPadding: 5
                                implicitWidth: accentBtnRow.implicitWidth + leftPadding + rightPadding
                                onClicked: {
                                    accentColorDialog.selectedColor = prefsDialog.controller
                                        ? prefsDialog.controller.accentColor
                                        : "#3daee9"
                                    accentColorDialog.open()
                                }
                                contentItem: RowLayout {
                                    id: accentBtnRow
                                    spacing: 8
                                    Rectangle {
                                        width: 14
                                        height: 14
                                        radius: 3
                                        color: prefsDialog.controller ? prefsDialog.controller.accentColor : "#3daee9"
                                        border.width: 1
                                        border.color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.35)
                                    }
                                    QQC2.Label {
                                        text: prefsDialog.hasCustomAccent
                                              ? prefsDialog.controller.config.customAccentColor
                                              : "Plasma Accent"
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }
                            }

                            QQC2.Button {
                                visible: prefsDialog.hasCustomAccent
                                text: "Reset"
                                onClicked: {
                                    if (prefsDialog.controller) {
                                        prefsDialog.controller.config.customAccentColor = ""
                                    }
                                }
                            }

                            Item { Layout.fillWidth: true }
                        }

                        QQC2.Label {
                            text: "Background opacity:"
                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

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

                            QQC2.Label {
                                Layout.preferredWidth: 38
                                horizontalAlignment: Text.AlignRight
                                text: prefsDialog.controller
                                      ? (Math.round(prefsDialog.controller.config.backgroundOpacity * 100) + "%")
                                      : "100%"
                            }
                        }

                        QQC2.Label {
                            text: "Background blur:"
                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        }
                        QQC2.CheckBox {
                            enabled: !prefsDialog.isOpaque
                            text: prefsDialog.isOpaque
                                  ? "Enable blur (lower opacity below 100%)"
                                  : "Enable KWin blur behind translucent window"
                            checked: prefsDialog.controller ? prefsDialog.controller.config.backgroundBlur : false
                            onToggled: {
                                if (prefsDialog.controller) {
                                    prefsDialog.controller.config.backgroundBlur = checked
                                }
                            }
                        }

                        QQC2.Label {
                            text: "Minimum contrast:"
                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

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

                            QQC2.Label {
                                Layout.preferredWidth: 46
                                horizontalAlignment: Text.AlignRight
                                opacity: prefsDialog.controller && prefsDialog.controller.config.minContrast <= 1.01 ? 0.65 : 1.0
                                text: !prefsDialog.controller || prefsDialog.controller.config.minContrast <= 1.01
                                      ? "Off"
                                      : (prefsDialog.controller.config.minContrast.toFixed(1) + ":1")
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.1)
                    }

                    // Typography section
                    QQC2.Label {
                        text: "Typography"
                        font.weight: Font.DemiBold
                        opacity: 0.78
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 12
                        rowSpacing: 10

                        QQC2.Label {
                            text: "Font source:"
                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        }
                        QQC2.CheckBox {
                            text: "Use KDE system monospace font"
                            checked: prefsDialog.controller ? prefsDialog.controller.config.useSystemFixedFont : true
                            onToggled: {
                                if (prefsDialog.controller) {
                                    prefsDialog.controller.config.useSystemFixedFont = checked
                                }
                            }
                        }

                        QQC2.Label {
                            text: "Terminal font:"
                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            readonly property bool customEnabled: prefsDialog.controller
                                                                  ? !prefsDialog.controller.config.useSystemFixedFont
                                                                  : false

                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 30
                                radius: 4
                                color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.05)
                                border.width: 1
                                border.color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.14)
                                opacity: parent.customEnabled ? 1.0 : 0.55

                                QQC2.Label {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                    text: prefsDialog.controller
                                          ? (prefsDialog.controller.effectiveFontFamily + ", " +
                                             Math.round(prefsDialog.controller.config.resolvedFontSize()) + " pt")
                                          : "JetBrains Mono, 11 pt"
                                }
                            }

                            QQC2.Button {
                                text: "Choose…"
                                enabled: parent.customEnabled
                                onClicked: {
                                    if (prefsDialog.controller) {
                                        terminalFontDialog.selectedFont = Qt.font({
                                            family: prefsDialog.controller.effectiveFontFamily,
                                            pointSize: Math.max(6, Math.round(prefsDialog.controller.config.resolvedFontSize()))
                                        })
                                    }
                                    terminalFontDialog.open()
                                }
                            }
                        }
                    }

                    // Compact live preview strip
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.topMargin: 2
                        Layout.bottomMargin: 8
                        implicitHeight: 62
                        radius: 6
                        color: prefsDialog.controller
                               ? Qt.rgba(prefsDialog.controller.defaultBackground.r,
                                         prefsDialog.controller.defaultBackground.g,
                                         prefsDialog.controller.defaultBackground.b,
                                         Math.max(0.45, prefsDialog.controller.config.backgroundOpacity))
                               : "#2e3440"
                        border.width: 1
                        border.color: prefsDialog.controller ? prefsDialog.controller.accentColor : "#3daee9"

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 3

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Rectangle {
                                    width: 6
                                    height: 6
                                    radius: 3
                                    color: prefsDialog.controller ? prefsDialog.controller.accentColor : "#3daee9"
                                }
                                Text {
                                    text: "Preview — " + (prefsDialog.controller ? prefsDialog.controller.config.colorSchemeName : "Plasma")
                                    color: prefsDialog.controller ? prefsDialog.controller.defaultForeground : "#fcfcfc"
                                    opacity: 0.72
                                    font.pixelSize: 10
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: "dhruv  ~  →  ls --color=auto  0123456789  !=  =>"
                                color: prefsDialog.controller ? prefsDialog.controller.defaultForeground : "#fcfcfc"
                                font.family: prefsDialog.controller ? prefsDialog.controller.effectiveFontFamily : "monospace"
                                font.pointSize: prefsDialog.controller
                                                ? Math.min(13, Math.max(9, prefsDialog.controller.config.resolvedFontSize() - 1))
                                                : 10
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }

            // Page 1: Worklanes & Behavior
            QQC2.ScrollView {
                clip: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width - 28
                    x: 14
                    y: 12
                    spacing: 12

                    QQC2.Label {
                        text: "Working Directory"
                        font.weight: Font.DemiBold
                        opacity: 0.78
                    }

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

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.1)
                    }

                    QQC2.Label {
                        text: "Worklane Chrome"
                        font.weight: Font.DemiBold
                        opacity: 0.78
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
                        text: "Show in-window menu bar"
                        checked: prefsDialog.controller ? prefsDialog.controller.config.showMenuBar : true
                        onToggled: {
                            if (prefsDialog.controller) {
                                prefsDialog.controller.config.showMenuBar = checked
                            }
                        }
                    }
                    QQC2.Label {
                        Layout.leftMargin: 26
                        Layout.topMargin: -8
                        text: "Automatically hidden when Plasma Global Menu is active."
                        opacity: 0.6
                        font.pixelSize: 11
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.1)
                    }

                    QQC2.Label {
                        text: "Security"
                        font.weight: Font.DemiBold
                        opacity: 0.78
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
                        Layout.leftMargin: 26
                        Layout.topMargin: -8
                        Layout.bottomMargin: 8
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "Lets terminal applications read your clipboard silently instead of showing a confirmation dialog."
                        opacity: 0.6
                        font.pixelSize: 11
                    }
                }
            }

            // Page 2: Shortcuts
            ColumnLayout {
                Layout.margins: 12
                spacing: 8

                QQC2.TextField {
                    id: shortcutSearch
                    Layout.fillWidth: true
                    Layout.topMargin: 12
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    placeholderText: "Filter shortcuts…"
                    text: prefsDialog.shortcutFilterText
                    onTextEdited: prefsDialog.shortcutFilterText = text
                }

                ListView {
                    id: shortcutList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: prefsDialog.controller && prefsDialog.controller.actions
                           ? prefsDialog.controller.actions.filterActions(prefsDialog.shortcutFilterText)
                           : []

                    delegate: Rectangle {
                        required property var modelData
                        width: ListView.view.width
                        height: 30
                        color: "transparent"

                        RowLayout {
                            anchors.fill: parent
                            spacing: 8

                            QQC2.Label {
                                text: modelData.category || ""
                                opacity: 0.58
                                font.pixelSize: 11
                                Layout.preferredWidth: 76
                                elide: Text.ElideRight
                            }
                            QQC2.Label {
                                text: modelData.title || ""
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                visible: (modelData.shortcutText || "").length > 0
                                radius: 4
                                color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.08)
                                implicitWidth: scText.implicitWidth + 12
                                implicitHeight: 22

                                QQC2.Label {
                                    id: scText
                                    anchors.centerIn: parent
                                    text: modelData.shortcutText || ""
                                    font.family: "monospace"
                                    font.pixelSize: 11
                                }
                            }
                        }

                        Rectangle {
                            anchors.bottom: parent.bottom
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: 1
                            color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.06)
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    Layout.bottomMargin: 10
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

    footer: Rectangle {
        implicitHeight: 46
        color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.03)

        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: Qt.rgba(palette.windowText.r, palette.windowText.g, palette.windowText.b, 0.12)
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 12
            spacing: 8

            QQC2.Label {
                text: "Changes apply live"
                opacity: 0.6
                font.pixelSize: 11
            }

            Item { Layout.fillWidth: true }

            QQC2.Button {
                text: "Close"
                onClicked: prefsDialog.close()
            }
        }
    }
}

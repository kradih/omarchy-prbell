import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    // The layer role is assigned in C++ before the first show.
    visible: false
    title: "PR Bell"
    flags: Qt.FramelessWindowHint | Qt.Window
    color: "transparent"
    width: Math.min(Screen.width - 24, Math.max(484, base * 37))
    height: Math.min(Screen.height - 70, Math.max(
                     chromeHeight + Math.max(116, rowHeight * Math.min(6, list.count)),
                     settings.visible ? settings.implicitHeight + 28 : 0,
                     help.visible ? help.implicitHeight + 28 : 0))
    readonly property int rowHeight: Math.max(70, 4 * base + 22)
    readonly property int chromeHeight: panelHeader.implicitHeight + 24 + tabs.implicitHeight
                                         + panelFooter.implicitHeight + 15 + (problemBar.visible ? problemBar.implicitHeight : 0)
    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool browsing: !settings.visible && !help.visible
    readonly property color ink: theme.colors.bright_foreground || theme.foreground
    readonly property color rule: Qt.alpha(theme.foreground, 0.16)
    readonly property color secondary: Qt.alpha(theme.foreground, 0.86)
    readonly property int base: theme.textSize
    readonly property var labels: [qsTr("To review"), qsTr("My PRs"), qsTr("Comments")]
    readonly property var groups: [backend.reviews, backend.authored, backend.comments]
    property int section: 0

    function localNumber(n: int): string {
        const lang = translator.language
        return n.toLocaleString(Qt.locale(), "f", 0)
    }
    function timeText(value: date): string {
        const lang = translator.language
        return Qt.formatTime(value, Qt.locale().timeFormat(Locale.ShortFormat))
    }
    function rowTime(value: date): string {
        const lang = translator.language
        if (isNaN(value.getTime())) return ""
        if (value.toDateString() === new Date().toDateString()) return timeText(value)
        return value.toLocaleDateString(Qt.locale(), value.getFullYear() === new Date().getFullYear()
                                        ? "d MMM" : "d MMM yy")
    }
    function showSection(index: int) {
        section = index
        list.currentIndex = list.count ? 0 : -1
        list.positionViewAtBeginning()
    }
    function openSelected() {
        const row = list.model[list.currentIndex]
        if (row && backend.openItem(row.url) && backend.trayAvailable)
            win.hide()
    }
    function dismiss() {
        if (backend.trayAvailable) win.hide()
        else Qt.quit()
    }
    onActiveChanged: if (!active && visible && backend.trayAvailable) hide()
    onVisibleChanged: {
        if (!visible) {
            help.close()
            settings.close()
        }
    }

    Connections {
        target: backend
        function onInboxChanged() {
            if (!backend.ready && !backend.reviews.length)
                win.showSection(backend.authored.length ? 1 : backend.comments.length ? 2 : 0)
        }
    }

    Shortcut { sequence: "?"; enabled: !settings.visible; onActivated: help.visible ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: win.browsing; onActivated: Qt.quit() }
    Shortcut { sequence: "Escape"; enabled: win.browsing; onActivated: win.dismiss() }
    Shortcut { sequence: "S"; enabled: win.browsing; onActivated: settings.open() }
    Shortcut { sequence: "R"; enabled: win.browsing && backend.canRefresh; onActivated: backend.refresh() }
    Shortcut { sequence: "1"; enabled: win.browsing; onActivated: win.showSection(0) }
    Shortcut { sequence: "2"; enabled: win.browsing; onActivated: win.showSection(1) }
    Shortcut { sequence: "3"; enabled: win.browsing; onActivated: win.showSection(2) }
    Shortcut { sequence: "Down"; enabled: win.browsing; onActivated: list.incrementCurrentIndex() }
    Shortcut { sequence: "Up"; enabled: win.browsing; onActivated: list.decrementCurrentIndex() }
    Shortcut { sequence: "Space"; enabled: win.browsing; onActivated: win.openSelected() }
    Shortcut { sequence: "Return"; enabled: win.browsing; onActivated: win.openSelected() }

    component Caption: Label {
        color: win.secondary
        font.pixelSize: win.base
        textFormat: Text.PlainText
    }
    component ActionButton: Button {
        id: action
        property bool solid: false
        Material.roundedScale: theme.radius
        focusPolicy: Qt.NoFocus
        topInset: 0
        bottomInset: 0
        implicitHeight: 36
        horizontalPadding: 14
        contentItem: Label {
            text: action.text
            color: action.solid ? theme.accentForeground : theme.foreground
            font.pixelSize: win.base + 1
            font.weight: Font.Medium
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
        }
        background: Rectangle {
            radius: theme.radius
            color: action.solid ? theme.accent : action.hovered ? Qt.alpha(theme.accent, 0.12) : "transparent"
            border.color: action.solid ? theme.accent : win.rule
        }
        opacity: !enabled ? 0.55 : pressed ? 0.75 : 1
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }

    component Tool: AbstractButton {
        id: tool
        required property int shape
        implicitWidth: 34
        implicitHeight: 34
        focusPolicy: Qt.NoFocus
        Accessible.name: text
        opacity: enabled ? 1 : 0.5
        ToolTip.visible: hovered && win.visible
        ToolTip.delay: 450
        ToolTip.text: text
        background: Rectangle {
            radius: Math.min(4, theme.radius)
            color: tool.hovered ? Qt.alpha(theme.accent, 0.13) : "transparent"
        }
        contentItem: Item {
            Mark {
                anchors.centerIn: parent
                width: 19
                height: 19
                kind: tool.shape
                tint: tool.hovered ? theme.accent : win.ink
                RotationAnimator on rotation {
                    from: 0
                    to: 360
                    duration: 1100
                    loops: Animation.Infinite
                    running: tool.shape === 4 && backend.busy && win.visible
                }
            }
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }

    component Mark: Canvas {
        id: glyph
        required property int kind
        property color tint: theme.accent
        onKindChanged: requestPaint()
        onTintChanged: requestPaint()
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.scale(width / 24, height / 24)
            c.strokeStyle = tint
            c.fillStyle = tint
            c.lineWidth = 1.8
            c.lineJoin = "round"
            c.lineCap = "round"
            c.beginPath()
            if (kind === 2) {
                c.roundedRect(3, 4, 18, 13, 3, 3)
                c.moveTo(7, 17); c.lineTo(7, 21); c.lineTo(12, 17)
                c.moveTo(8, 10.5); c.lineTo(16, 10.5)
            } else if (kind === 3) {
                c.arc(12, 12, 9.5, 0, Math.PI * 2)
                c.moveTo(7.5, 12); c.lineTo(11, 15.5); c.lineTo(17, 9)
            } else if (kind === 4) {
                c.arc(12, 12, 8, 0.12, 5.57)
                c.lineTo(18, 2)
                c.moveTo(18, 7); c.lineTo(13, 7)
            } else if (kind === 5) {
                c.moveTo(3, 7); c.lineTo(6, 7)
                c.moveTo(11, 7); c.arc(8.5, 7, 2.5, 0, Math.PI * 2)
                c.moveTo(11, 7); c.lineTo(21, 7)
                c.moveTo(3, 17); c.lineTo(13, 17)
                c.moveTo(18, 17); c.arc(15.5, 17, 2.5, 0, Math.PI * 2)
                c.moveTo(18, 17); c.lineTo(21, 17)
            } else if (kind === 6) {
                c.moveTo(5, 5); c.lineTo(19, 19)
                c.moveTo(19, 5); c.lineTo(5, 19)
            } else {
                c.arc(5, 5, 2.4, 0, Math.PI * 2)
                c.moveTo(5, 7.5); c.lineTo(5, 16.5)
                c.moveTo(7.4, 19); c.arc(5, 19, 2.4, 0, Math.PI * 2)
                c.moveTo(15, 2); c.lineTo(12, 5); c.lineTo(15, 8)
                c.moveTo(12, 5); c.lineTo(16, 5); c.quadraticCurveTo(19, 5, 19, 8)
                c.lineTo(19, 16.5)
                c.moveTo(21.4, 19); c.arc(19, 19, 2.4, 0, Math.PI * 2)
            }
            c.stroke()
        }
    }

    Rectangle {
        anchors.fill: parent
        color: theme.background
        radius: theme.radius
        border.color: Qt.alpha(theme.accent, 0.52)
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 1
            spacing: 0
            RowLayout {
                id: panelHeader
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 10
                Layout.topMargin: 14
                Layout.bottomMargin: 10
                spacing: 4
                Rectangle {
                    implicitWidth: 34
                    implicitHeight: 34
                    Layout.rightMargin: 6
                    color: theme.accent
                    radius: theme.radius
                    Mark { anchors.centerIn: parent; width: 22; height: 22; kind: 0; tint: theme.accentForeground }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: "PR Bell"
                        color: win.ink
                        font.pixelSize: win.base + 6
                        font.weight: Font.DemiBold
                    }
                    Caption {
                        Layout.fillWidth: true
                        text: backend.busy ? qsTr("Checking GitHub…") : backend.ready
                              ? qsTr("GitHub  ·  Updated at %1").arg(win.timeText(backend.checked)) : "GitHub"
                        elide: Text.ElideRight
                    }
                }
                Tool {
                    shape: 4
                    objectName: "refresh"
                    text: qsTr("Refresh")
                    enabled: backend.canRefresh
                    onClicked: backend.refresh()
                }
                Tool {
                    shape: 5
                    objectName: "preferences"
                    text: qsTr("Settings")
                    onClicked: settings.open()
                }
                Tool {
                    objectName: "hide"
                    shape: 6
                    text: qsTr("Hide panel")
                    onClicked: win.dismiss()
                }
            }

            Rectangle {
                id: problemBar
                Layout.fillWidth: true
                visible: backend.error.length > 0
                color: Qt.alpha(theme.colors.red, 0.12)
                implicitHeight: problem.implicitHeight + 20
                Caption {
                    id: problem
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 22
                    color: win.ink
                    text: backend.error
                    wrapMode: Text.Wrap
                }
            }

            RowLayout {
                id: tabs
                Layout.fillWidth: true
                spacing: 0
                Repeater {
                    model: 3
                    delegate: AbstractButton {
                        id: tab
                        required property int index
                        readonly property bool chosen: win.section === index
                        objectName: "tab" + index
                        Accessible.name: win.labels[index]
                        Layout.fillWidth: true
                        Layout.preferredWidth: tabTitle.implicitWidth + 32
                        implicitHeight: Math.max(42, win.base * 3)
                        focusPolicy: Qt.NoFocus
                        onClicked: win.showSection(index)
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        background: Rectangle {
                            color: tab.hovered ? Qt.alpha(theme.accent, 0.06) : "transparent"
                            Rectangle {
                                width: parent.width
                                anchors.bottom: parent.bottom
                                height: tab.chosen ? 2 : 1
                                color: tab.chosen ? theme.accent : win.rule
                            }
                        }
                        RowLayout {
                            id: tabTitle
                            anchors.centerIn: parent
                            spacing: 7
                            Caption {
                                text: win.labels[tab.index]
                                color: tab.chosen ? theme.accent : win.secondary
                                font.pixelSize: win.base + 1
                                font.weight: Font.DemiBold
                            }
                            Rectangle {
                                implicitWidth: Math.max(24, number.implicitWidth + 12)
                                implicitHeight: Math.max(21, number.implicitHeight + 5)
                                radius: Math.min(4, theme.radius)
                                color: tab.chosen ? theme.accent : Qt.alpha(theme.foreground, 0.1)
                                Caption {
                                    id: number
                                    objectName: "count" + tab.index
                                    anchors.centerIn: parent
                                    text: backend.ready ? win.localNumber(win.groups[tab.index].length) : "–"
                                    color: tab.chosen ? theme.accentForeground : theme.foreground
                                    font.weight: Font.DemiBold
                                }
                            }
                        }
                    }
                }
            }

            Item {
                Layout.fillHeight: true
                Layout.fillWidth: true
                ListView {
                    id: list
                    objectName: "inbox"
                    anchors.fill: parent
                    clip: true
                    model: win.groups[win.section]
                    keyNavigationWraps: false
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar { }
                    delegate: AbstractButton {
                        id: row
                        required property var modelData
                        required property int index
                        objectName: "row" + index
                        readonly property bool selected: ListView.isCurrentItem
                        Accessible.name: modelData.title
                        width: ListView.view.width
                        height: win.rowHeight
                        focusPolicy: Qt.NoFocus
                        onClicked: {
                            list.currentIndex = index
                            win.openSelected()
                        }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        background: Rectangle {
                            color: row.selected ? Qt.alpha(theme.accent, 0.11) :
                                   row.hovered ? Qt.alpha(theme.foreground, 0.055) : "transparent"
                            Rectangle {
                                anchors.left: parent.left
                                height: parent.height
                                width: 3
                                visible: row.selected
                                color: theme.accent
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                anchors.horizontalCenter: parent.horizontalCenter
                                height: 1
                                width: parent.width - 32
                                color: win.rule
                            }
                        }
                        ColumnLayout {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 17
                            anchors.rightMargin: 17
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 7
                                Mark {
                                    Layout.preferredWidth: win.base + 3
                                    Layout.preferredHeight: win.base + 3
                                    kind: win.section
                                    tint: win.section === 2 ? theme.accent : theme.colors.green
                                }
                                Caption {
                                    Layout.fillWidth: true
                                    text: row.modelData.repo + "  #" + row.modelData.number
                                    elide: Text.ElideMiddle
                                    color: theme.accent
                                    font.weight: Font.Medium
                                }
                                Caption { text: win.rowTime(row.modelData.updated) }
                                Caption {
                                    visible: row.selected || row.hovered
                                    color: theme.accent
                                    text: "↗"
                                    font.pixelSize: win.base + 1
                                }
                            }
                            Caption {
                                Layout.fillWidth: true
                                text: row.modelData.title
                                elide: Text.ElideRight
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                font.pixelSize: win.base + 2
                                font.weight: Font.Medium
                                color: win.ink
                            }
                        }
                    }
                }
                ColumnLayout {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    spacing: 12
                    Mark {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 42
                        Layout.preferredHeight: 42
                        kind: backend.ready ? 3 : 0
                    }
                    Caption {
                        Layout.alignment: Qt.AlignHCenter
                        font.pixelSize: win.base + 4
                        font.weight: Font.Medium
                        text: !backend.ready ? (backend.busy ? qsTr("Checking GitHub…") : qsTr("Inbox unavailable"))
                              : [qsTr("No reviews requested"), qsTr("No open PRs"), qsTr("No unread comments")][win.section]
                    }
                }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: win.rule }
            RowLayout {
                Layout.fillWidth: true
                id: panelFooter
                Layout.leftMargin: 16
                Layout.rightMargin: 10
                Layout.topMargin: 6
                Layout.bottomMargin: 6
                spacing: 8
                Rectangle {
                    implicitWidth: 8
                    implicitHeight: 8
                    radius: width / 2
                    color: backend.error ? theme.colors.red : backend.busy ? theme.accent : theme.colors.green
                }
                Caption {
                    Layout.fillWidth: true
                    text: backend.busy ? qsTr("Checking GitHub…")
                          : qsTr("Next check at %1").arg(win.timeText(backend.nextCheck))
                    elide: Text.ElideRight
                }
                Caption {
                    visible: !backend.alerts
                    text: qsTr("Alerts off")
                }
                ActionButton {
                    objectName: "shortcuts"
                    implicitHeight: 28
                    horizontalPadding: 9
                    text: qsTr("Shortcuts") + "   ?"
                    onClicked: help.open()
                }
            }
        }
    }

    component Panel: Popup {
        anchors.centerIn: Overlay.overlay
        modal: true
        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.46) }
        focus: true
        padding: 18
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.rule
            radius: theme.radius
        }
    }
    Panel {
        id: settings
        objectName: "settings"
        width: Math.min(win.width - 48, 440)
        contentItem: ColumnLayout {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            spacing: 14
            Caption { text: qsTr("Settings"); color: win.ink; font.pixelSize: win.base + 7; font.bold: true }
            RowLayout {
                Layout.fillWidth: true
                Caption {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Interval in minutes")
                    font.pixelSize: win.base + 1
                }
                SpinBox {
                    id: interval
                    objectName: "interval"
                    Material.roundedScale: theme.radius
                    from: 1
                    to: 1440
                    value: backend.minutes
                    editable: true
                    locale: Qt.locale()
                    onValueModified: backend.minutes = value
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Caption {
                    Layout.fillWidth: true
                    font.pixelSize: win.base + 1
                    text: qsTr("Desktop notifications")
                    wrapMode: Text.Wrap
                }
                Switch {
                    objectName: "alerts"
                    Material.roundedScale: theme.radius
                    checked: backend.alerts
                    onToggled: backend.alerts = checked
                }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: win.rule }
            Caption {
                Layout.fillWidth: true
                text: qsTr("The tray keeps checking while the panel is hidden. Press Q in the inbox to quit.")
                wrapMode: Text.Wrap
            }
            ActionButton {
                objectName: "done"
                Layout.alignment: Qt.AlignRight
                solid: true
                text: qsTr("Done")
                onClicked: settings.close()
            }
        }
    }
    Panel {
        id: help
        objectName: "help"
        contentItem: ColumnLayout {
            spacing: 9
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Caption { text: qsTr("Shortcuts"); color: win.ink; font.pixelSize: win.base + 7; font.bold: true }
            Repeater {
                model: [
                    { keys: "1 / 2 / 3", action: qsTr("Switch tabs") },
                    { keys: "↑ / ↓", action: qsTr("Select a thread") },
                    { keys: "Space / Enter", action: qsTr("Open on GitHub") },
                    { keys: "R", action: qsTr("Refresh") },
                    { keys: "S", action: qsTr("Settings") },
                    { keys: "?", action: qsTr("Shortcuts") },
                    { keys: "Esc", action: qsTr("Close panel or hide in tray") },
                    { keys: "Q", action: qsTr("Quit PR Bell") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 22
                    Caption {
                        Layout.preferredWidth: Math.max(106, win.base * 7.5)
                        text: modelData.keys
                        color: theme.accent
                        font.weight: Font.DemiBold
                    }
                    Caption { text: modelData.action }
                }
            }
        }
    }
}

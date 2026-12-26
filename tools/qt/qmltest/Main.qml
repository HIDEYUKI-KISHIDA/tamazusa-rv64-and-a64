import QtQuick

Window {
    id: root
    visible: true
    width: 720; height: 1280
    color: "#d8ecd8"
    // 画面の幅で並べ方を変える（携帯・タブレット・デスクトップで同じ部品）
    readonly property int cols: width < 600 ? 4 : (width < 1100 ? 6 : 8)

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 40; spacing: 24
        // ウィジェット: 時計
        Rectangle {
            width: root.width - 80; height: 200; radius: 28; color: "#ffffff"
            Text { id: clk; anchors.centerIn: parent; font.pixelSize: 72; text: Qt.formatTime(new Date(), "hh:mm") }
            Timer { interval: 1000; running: true; repeat: true; onTriggered: clk.text = Qt.formatTime(new Date(), "hh:mm:ss") }
        }
        // ウィジェット: 電池
        Rectangle {
            width: root.width - 80; height: 120; radius: 28; color: "#ffffff"
            Text { anchors.centerIn: parent; font.pixelSize: 40; text: "QML OK  cols=" + root.cols }
        }
        // アイコンの並び
        Grid {
            columns: root.cols; spacing: 20
            Repeater { model: root.cols * 2
                Rectangle { width: 100; height: 100; radius: 24; color: Qt.hsla(index / 12, 0.6, 0.6, 1)
                    MouseArea { anchors.fill: parent; onPressed: parent.scale = 0.9; onReleased: parent.scale = 1 }
                    Behavior on scale { NumberAnimation { duration: 120 } } }
            }
        }
    }
    // ドック
    Rectangle {
        anchors.bottom: parent.bottom; anchors.bottomMargin: 24; anchors.horizontalCenter: parent.horizontalCenter
        width: root.width - 60; height: 130; radius: 36; color: "#80ffffff"
        Row { anchors.centerIn: parent; spacing: 30
            Repeater { model: 4; Rectangle { width: 90; height: 90; radius: 22; color: ["#4a90e2","#50c878","#f5a623","#e94e77"][index] } }
        }
    }
}

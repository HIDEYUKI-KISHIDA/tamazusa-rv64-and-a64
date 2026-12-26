// tz_touch.h — 指で押すための見た目(自設計。大きさの目安は、iOS の 44pt・Android の 48dp の押す面)。
//   ボタンや入力部品を大きくし、一覧は指でなぞって動かせるようにする(慣性つき)。
//   使い方: QApplication を作って、フォントを決めたあとに tzApplyTouch(a) を 1 回呼ぶ。
#pragma once
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QApplication>
#include <QEvent>
#include <QObject>
#include <QScrollBar>
#include <QScroller>
#include <QScrollerProperties>
#include <QScreen>
#include <QGuiApplication>
#include <QSize>
#include <cstdio>
#include <cstdlib>

// パソコンで見るときの窓の大きさ。環境変数 TZ_SIZE=360x640 で縦長にできる(既定 640x400)。
inline QSize tzHostSize() {
    int w = 640, h = 400;
    if (const char *e = std::getenv("TZ_SIZE")) std::sscanf(e, "%dx%d", &w, &h);
    return QSize(w, h);
}

class TzTouchScroll : public QObject {
public:
    explicit TzTouchScroll(QObject *p) : QObject(p) {}
    bool eventFilter(QObject *o, QEvent *e) override {
        if (e->type() == QEvent::Show || e->type() == QEvent::Polish) {
            if (auto *v = qobject_cast<QAbstractItemView *>(o)) setup(v);
            else if (auto *s = qobject_cast<QAbstractScrollArea *>(o)) { if (!qobject_cast<QAbstractItemView *>(o) && s->metaObject()->className() != QByteArray("QTextEdit")) setup(s); }
        }
        return false;
    }
private:
    static void setup(QAbstractScrollArea *v) {
        if (v->property("tzTouch").toBool()) return;
        v->setProperty("tzTouch", true);
        if (auto *iv = qobject_cast<QAbstractItemView *>(v)) {
            iv->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
            iv->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        }
        QScroller::grabGesture(v->viewport(), QScroller::LeftMouseButtonGesture);
        QScrollerProperties sp = QScroller::scroller(v->viewport())->scrollerProperties();
        sp.setScrollMetric(QScrollerProperties::DragStartDistance, 0.012);   // 指のぶれでは動かさない
        sp.setScrollMetric(QScrollerProperties::OvershootDragResistanceFactor, 0.3);
        QScroller::scroller(v->viewport())->setScrollerProperties(sp);
    }
};

inline void tzApplyTouch(QApplication &a) {
    // 低い画面(いまの 640×400 の窓)では何もしない。スマホの大きさ(縦が 560 px 以上、または縦長)のときだけ働く。
    if (QScreen *s = QGuiApplication::primaryScreen()) {
        QSize z = s->geometry().size();
        if (z.height() < 560 && z.height() >= z.width()) {} else if (z.height() < 560) return;
    }
    a.setStyleSheet(
        "QPushButton { min-height: 44px; min-width: 0px; padding: 4px 6px; border: 1px solid #b5b5ba; border-radius: 10px; background: #f4f4f6; }"
        "QPushButton:pressed { background: #d8d8de; }"
        "QPushButton:disabled { color: #a0a0a6; background: #ececee; }"
        "QToolButton { min-height: 44px; min-width: 44px; }"
        "QSpinBox, QDoubleSpinBox, QLineEdit, QComboBox { min-height: 44px; border: 1px solid #b5b5ba; border-radius: 8px; padding: 0 8px; }"
        "QSpinBox::up-button, QSpinBox::down-button { width: 30px; }"
        "QCheckBox { min-height: 44px; spacing: 4px; }"
        "QCheckBox::indicator { width: 24px; height: 24px; }"
        "QRadioButton { min-height: 44px; spacing: 10px; }"
        "QListView::item, QListWidget::item, QTreeView::item, QTableView::item { min-height: 48px; padding: 2px 6px; }"
        "QScrollBar:vertical { width: 24px; }"
        "QScrollBar:horizontal { height: 24px; }"
        "QPushButton#tzCell { padding: 0px; min-height: 38px; }"
        "QPushButton#tzTab { min-width: 0; padding: 4px 2px; font-size: 10pt; }"
        "QTabBar::tab { min-height: 44px; min-width: 60px; padding: 4px 14px; }");
    a.installEventFilter(new TzTouchScroll(&a));
}

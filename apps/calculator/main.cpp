// Tamazusa calculator UI (Qt5/Qt6 Widgets). Layout and key mapping follow OPIE calculator.
// Derived from OPIE/Qtopia calculator, Copyright (C) 2000 Trolltech AS, GNU GPL v2.
#include <QApplication>
#include <QWidget>
#include <QGridLayout>
#include <QPushButton>
#include <QLabel>
#include <QKeyEvent>
#include <QComboBox>
#include <QMap>
#ifdef TAMAZUSA_FB
#include <QFontDatabase>
#include <QTimer>
#include "../common/tz_home.h"
#include "../common/tz_touch.h"
#include <cstdio>
#endif
#include "../common/tz_touch.h"
#include "calc_engine.h"
#include "unit_converter.h"
#include "unit_data.h"

class CalcWidget : public QWidget {
public:
    CalcWidget() {
        setWindowTitle(QString::fromUtf8("電卓"));
        auto *g = new QGridLayout(this);
        lcd_ = new QLabel("0"); lcd_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        QFont f = lcd_->font(); f.setPointSize(26); lcd_->setFont(f);
        lcd_->setMinimumHeight(56); lcd_->setFrameStyle(QFrame::Panel | QFrame::Sunken);
        mark_ = new QLabel("m", lcd_); mark_->move(6, 2); mark_->hide();
        g->addWidget(lcd_, 0, 0, 1, 4);
        using O = CalcEngine::Operation;
        mode_ = new QComboBox;
        mode_->addItem(QString::fromUtf8("標準"));
        units_.parse(kUnitConversionData);
        // Japanese captions for the conversion types (added for Tamazusa)
        static const QMap<QString, QString> ja = {
            {"Weight", QString::fromUtf8("重さ")}, {"Distance", QString::fromUtf8("長さ")},
            {"Area", QString::fromUtf8("面積")}, {"Temperatures", QString::fromUtf8("温度")},
            {"Volume", QString::fromUtf8("体積")}};
        for (const auto &t : units_.types()) {
            QString n = QString::fromUtf8(t.name.c_str());
            mode_->addItem(ja.value(n, n));
        }
        mode_->setFocusPolicy(Qt::NoFocus);
        g->addWidget(mode_, 1, 0, 1, 4);
        connect(mode_, QOverload<int>::of(&QComboBox::activated), this, [this](int m){ setMode(m); });
        add(g, 2, 0, "M+", [this]{ e_.memAdd(); upd(); });
        add(g, 2, 1, "MR", [this]{ e_.memRecall(); upd(); });
        add(g, 2, 2, "MC", [this]{ e_.memClear(); upd(); });
        add(g, 2, 3, "CE", [this]{ e_.clearEntry(); upd(); });
        struct F { const char *t; O op; };
        const F fn[12] = {{"sin",O::oSin},{"cos",O::oCos},{"tan",O::oTan},{"1/x",O::oDivX},
                          {"%",O::oPercent},{"x^y",O::oXsquared},{"y\xE2\x88\x9Ax",O::oRoot},{"log",O::oLog},
                          {"ln",O::oLn},{"+/-",O::oChSign},{"(",O::oOpenBrace},{")",O::oCloseBrace}};
        for (int i = 0; i < 12; i++) { O op = fn[i].op;
            faces_[i] = QString::fromUtf8(fn[i].t);
            func_[i] = add(g, 3 + i / 4, i % 4, faces_[i], [this, i, op]{ funcPressed(i, op); }); }
        const char *rows[4][4] = {{"7","8","9","\xC3\xB7"},{"4","5","6","\xC3\x97"},{"1","2","3","\xE2\x88\x92"},{"0",".","=","+"}};
        for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) {
            QString t = QString::fromUtf8(rows[r][c]);
            add(g, 6 + r, c, t, [this, t]{ press(t); });
        }
        resize(320, 540);
    }
protected:
    void keyPressEvent(QKeyEvent *k) override {
        int key = k->key();
        if (key >= Qt::Key_0 && key <= Qt::Key_9) { e_.enterDigit(key - Qt::Key_0); upd(); return; }
        switch (key) {
        case Qt::Key_Period: press("."); break;
        case Qt::Key_Plus: press("+"); break;
        case Qt::Key_Minus: press(QString::fromUtf8("\xE2\x88\x92")); break;
        case Qt::Key_Asterisk: press(QString::fromUtf8("\xC3\x97")); break;
        case Qt::Key_Slash: press(QString::fromUtf8("\xC3\xB7")); break;
        case Qt::Key_Equal: case Qt::Key_Return: case Qt::Key_Enter: press("="); break;
        case Qt::Key_Percent: e_.exec(CalcEngine::oPercent); upd(); break;
        case Qt::Key_ParenLeft: if (inConv()) break; e_.exec(CalcEngine::oOpenBrace); upd(); break;
        case Qt::Key_ParenRight: if (inConv()) break; e_.exec(CalcEngine::oCloseBrace); upd(); break;
        case Qt::Key_Escape: case Qt::Key_Delete: e_.clearEntry(); upd(); break;
        default: QWidget::keyPressEvent(k);
        }
    }
private:
    template <class Fn> QPushButton *add(QGridLayout *g, int r, int c, const QString &t, Fn fn) {
        auto *b = new QPushButton(t); 
#ifdef TAMAZUSA_FB
        b->setMinimumSize(60, 28);     // Tamazusa の試験画面(640x400)に全部が収まるように低くする
#else
        b->setMinimumSize(60, 48);
#endif
         b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QPushButton::clicked, this, fn); g->addWidget(b, r, c); return b;
    }
    // mode 0 = standard, 1.. = unit conversion (same behaviour as OPIE)
    bool inConv() const { return mode_->currentIndex() > 0; }
    void setMode(int m) {
        last_ = -1;
        for (int i = 0; i < UnitConverter::kChangeable; i++) {
            func_[i]->setCheckable(m > 0); func_[i]->setChecked(false);
            func_[i]->setText(m > 0 ? QString::fromUtf8(units_.types()[m - 1].unit[i].c_str()) : faces_[i]);
        }
        e_.clear(); upd();
    }
    void funcPressed(int i, CalcEngine::Operation op) {
        if (!inConv() || i >= UnitConverter::kChangeable) { e_.exec(op); upd(); return; }
        // conversion: radio-style selection of the unit the number is currently in
        const ConvType &t = units_.types()[mode_->currentIndex() - 1];
        if (t.unit[i].empty()) { func_[i]->setChecked(false); return; }
        for (int k = 0; k < UnitConverter::kChangeable; k++) func_[k]->setChecked(k == i);
        if (last_ > -1 && last_ != i) { int from = last_; e_.applyConversion([&](double v){ return UnitConverter::convert(t, from, i, v); }); }
        last_ = i; upd();
    }
    void press(const QString &t) {
        using O = CalcEngine::Operation;
        if (t.size() == 1 && t[0].isDigit()) e_.enterDigit(t[0].digitValue());
        else if (t == ".") e_.exec(O::oPoint);
        else if (t == "=") e_.exec(O::oSum);
        else if (t == "+") e_.exec(O::oAdd);
        else if (t == QString::fromUtf8("\xE2\x88\x92")) e_.exec(O::oSub);
        else if (t == QString::fromUtf8("\xC3\x97")) e_.exec(O::oMult);
        else if (t == QString::fromUtf8("\xC3\xB7")) e_.exec(O::oDiv);
        upd();
    }
    void upd() { lcd_->setText(QString::fromStdString(e_.display())); mark_->setVisible(e_.hasMemory());
#ifdef TAMAZUSA_FB
        std::printf("QT lcd=%s\n", e_.display().c_str()); std::fflush(stdout);
#endif
    }
    CalcEngine e_; QLabel *lcd_, *mark_; QComboBox *mode_; UnitConverter units_;
    QPushButton *func_[12]; QString faces_[12]; int last_ = -1;
};

#ifdef TAMAZUSA_FB
// Tamazusa(linuxfb)用の起動: 日本語フォントを読み、全画面で出す。試験のため、押す場所を標準出力へ書く。
int main(int argc, char **argv) {
    QApplication a(argc, argv);
    tzApplyTouch(a);
    int id = QFontDatabase::addApplicationFont("/ipag.ttf");
    QStringList fl = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (!fl.isEmpty()) a.setFont(QFont(fl.at(0), 12));
    CalcWidget w;
    w.showFullScreen();
    QTimer::singleShot(600, [&w] {
        for (QPushButton *b : w.findChildren<QPushButton *>()) {
            QPoint c = b->mapTo(&w, b->rect().center());
            std::printf("QT btn %s %d %d\n", b->text().toUtf8().constData(), c.x(), c.y());
        }
        std::printf("QT calc ready\n"); std::fflush(stdout);
    });
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
    tzInstallHomeGesture(a);
    return a.exec();
}
#else
int main(int argc, char **argv) { QApplication a(argc, argv); tzApplyTouch(a); CalcWidget w; w.resize(tzHostSize().width() == 640 ? QSize(320, 540) : tzHostSize()); w.show(); return a.exec(); }
#endif

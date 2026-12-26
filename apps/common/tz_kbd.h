// tz_kbd.h — 画面キーボード(自設計)。左下の切り替えキーを押すたびに「A → あ → 1 → A」と変わる(Android の [aあ1] キーに近い形)。
//   A  : 英字の QWERTY(日本語入力は切)
//   あ : 日本語の 12 キー。押すと「あ段」、左・上・右・下へはじく(フリック)と「い・う・え・お」段(Android の標準の 12 キーと同じ並び)
//        かなは TzIme(Anthy の入力ライブラリ)へ渡す。空白で変換、確定、候補の選択は物理キーボードと同じ
//   1  : 数字と記号
//   画面に出すのは「鍵盤」ボタン(showButton())で、閉じるキー(閉)で隠す。環境変数 TZ_SOFTKBD=1 なら、入力欄を押したら自動で出す。
//   手本: OpenWnn(Apache 2.0)と Android の 12 キーの並び。コードの写しはしない。見た目・はじく距離の判定・濁点キーの動きは自設計。
//   押したキーは、今フォーカスのある入力欄へ QKeyEvent として送る(入力欄からフォーカスを奪わない)。
#pragma once
#include "tz_ime.h"
#include <QGridLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QHBoxLayout>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QTimer>
#include <cmath>
#include <functional>
#include <vector>

class TzFlickKey : public QPushButton {
public:
    // out = { タップ, 左, 上, 右, 下 }(空の文字列は「なし」)。hintOnly = false のとき、caption をそのまま描く
    TzFlickKey(const QString &name, const QStringList &out, const QString &caption, QWidget *p)
        : QPushButton(p), name_(name), out_(out), cap_(caption) {
        setFocusPolicy(Qt::NoFocus);        // 押しても、入力欄からフォーカスを奪わない
        setMinimumSize(40, 30);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    const QString &name() const { return name_; }
    void setCaption(const QString &c) { cap_ = c; update(); }
    std::function<void(int)> fire;          // 0 タップ / 1 左 / 2 上 / 3 右 / 4 下
protected:
    void mousePressEvent(QMouseEvent *e) override { p0_ = e->position(); QPushButton::mousePressEvent(e); }
    void mouseReleaseEvent(QMouseEvent *e) override {
        QPointF d = e->position() - p0_;
        int idx = 0;
        if (out_.size() > 1 && std::hypot(d.x(), d.y()) >= kFlickPx) {
            if (std::fabs(d.x()) >= std::fabs(d.y())) idx = d.x() < 0 ? 1 : 3; else idx = d.y() < 0 ? 2 : 4;
            if (idx >= out_.size() || out_[idx].isEmpty()) idx = 0;
        }
        QPushButton::mouseReleaseEvent(e);
        if (fire) fire(idx);
    }
    void paintEvent(QPaintEvent *ev) override {
        QPushButton::paintEvent(ev);
        QPainter p(this);
        QFont f = font();
        if (out_.size() > 1) {              // 12 キー: 真ん中に大きく、はじいた先の文字を小さく
            f.setPointSizeF(f.pointSizeF() * 1.3); p.setFont(f);
            p.drawText(rect(), Qt::AlignCenter, out_[0]);
            f.setPointSizeF(f.pointSizeF() * 0.5); p.setFont(f); p.setPen(QColor(0x80, 0x80, 0x80));
            int m = 3;
            if (out_.size() > 1 && !out_[1].isEmpty()) p.drawText(rect().adjusted(m, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, out_[1]);
            if (out_.size() > 2 && !out_[2].isEmpty()) p.drawText(rect().adjusted(0, m, 0, 0), Qt::AlignHCenter | Qt::AlignTop, out_[2]);
            if (out_.size() > 3 && !out_[3].isEmpty()) p.drawText(rect().adjusted(0, 0, -m, 0), Qt::AlignRight | Qt::AlignVCenter, out_[3]);
            if (out_.size() > 4 && !out_[4].isEmpty()) p.drawText(rect().adjusted(0, 0, 0, -m), Qt::AlignHCenter | Qt::AlignBottom, out_[4]);
        } else {
            p.setFont(f);
            p.drawText(rect(), Qt::AlignCenter, cap_);
        }
    }
private:
    static constexpr double kFlickPx = 16.0;   // これだけ動いたらはじいたとみなす(実機で調整する)
    QString name_; QStringList out_; QString cap_; QPointF p0_;
};

class TzKeyboard : public QWidget {
public:
    enum Mode { MODE_A = 0, MODE_KANA = 1, MODE_NUM = 2 };

    TzKeyboard(QWidget *parent, TzIme *ime) : QWidget(parent), ime_(ime) {
        setFixedHeight(168 + 36);
        auto *lay = new QVBoxLayout(this); lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(2);
        lay->addWidget(buildStrip());
        pages_ = new QStackedWidget; lay->addWidget(pages_);
        pages_->addWidget(buildQwerty());
        pages_->addWidget(buildKana());
        pages_->addWidget(buildNum());
        ime_->onChanged = [this] { refreshStrip(); };
        hide();
        btn_ = new QPushButton(QString::fromUtf8("鍵盤"), parent);
        btn_->setFocusPolicy(Qt::NoFocus);
        QObject::connect(btn_, &QPushButton::clicked, this, [this] { setShown(!isVisible()); });
        const char *e = std::getenv("TZ_SOFTKBD");
        if (e && *e == '1') {
            autoShow_ = true;
            QObject::connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
                if (now && (qobject_cast<QLineEdit *>(now) || qobject_cast<QPlainTextEdit *>(now)) && now->window() == window()) setShown(true);
            });
        }
    }
    QPushButton *showButton() const { return btn_; }
    Mode mode() const { return mode_; }

    void setShown(bool on) {
        if (on) { syncModeFromIme(); show(); } else hide();
#ifdef TAMAZUSA_FB
        QTimer::singleShot(300, this, [this] { printPositions(); });
#endif
    }

    // 試験用: キーの中心の位置(画面の座標)を「QT btn kbd<モード番号>-<名前> x y」で出す
    void printPositions() const {
#ifdef TAMAZUSA_FB
        if (btn_->isVisible()) {
            QPoint c = btn_->mapTo(btn_->window(), btn_->rect().center());
            std::printf("QT btn %s %d %d\n", btn_->text().toUtf8().constData(), c.x(), c.y());
        }
        if (isVisible()) {
            for (TzFlickKey *k : pages_->currentWidget()->findChildren<TzFlickKey *>()) {
                QPoint c = k->mapTo(k->window(), k->rect().center());
                std::printf("QT btn kbd%d-%s %d %d\n", (int)mode_, k->name().toUtf8().constData(), c.x(), c.y());
            }
            std::printf("QT kbd ready mode=%d\n", (int)mode_);
        }
        std::fflush(stdout);
#endif
    }

private:
    // ---- キーの送り出し ----
    static void sendKey(int key, const QString &text = QString(), Qt::KeyboardModifiers m = Qt::NoModifier) {
        QWidget *w = QApplication::focusWidget();
        if (!w) return;
        QKeyEvent p(QEvent::KeyPress, key, m, text);
        QApplication::sendEvent(w, &p);
        QKeyEvent r(QEvent::KeyRelease, key, m, text);
        QApplication::sendEvent(w, &r);
    }
    static int keyOf(QChar c) {
        ushort u = c.unicode();
        if (u >= 'a' && u <= 'z') return Qt::Key_A + (u - 'a');
        if (u >= 'A' && u <= 'Z') return Qt::Key_A + (u - 'A');
        return u;                           // 数字・記号は文字そのものが Qt のキー番号と同じ
    }
    void typeText(const QString &t) {
        lastKana_.clear();
        for (QChar c : t) {
            if (c.unicode() < 0x80) sendKey(keyOf(c), QString(c), c.isUpper() ? Qt::ShiftModifier : Qt::NoModifier);
            else sendKey(0, QString(c));
        }
    }
    void setMode(Mode m) {
        mode_ = m;
        lastKana_.clear();
        ime_->setOn(m == MODE_KANA);       // 「あ」のときだけ日本語入力(最初は辞書を読み込むので少し待つ)
        if (m == MODE_KANA && !ime_->on()) mode_ = MODE_A;   // 変換エンジンを開始できなかったら、英字のまま
        pages_->setCurrentIndex((int)mode_);
        shift_ = false;
#ifdef TAMAZUSA_FB
        std::printf("QT kbd mode %d\n", (int)mode_);
        QTimer::singleShot(300, this, [this] { printPositions(); });
#endif
    }
    void syncModeFromIme() {                // 物理キーボードで日本語入力を入にした場合などに、表示を合わせる
        if (ime_->on() && mode_ == MODE_A) { mode_ = MODE_KANA; pages_->setCurrentIndex(1); }
        else if (!ime_->on() && mode_ == MODE_KANA) { mode_ = MODE_A; pages_->setCurrentIndex(0); }
    }
    void cycleMode() { setMode(mode_ == MODE_A ? MODE_KANA : mode_ == MODE_KANA ? MODE_NUM : MODE_A); }

    // ---- 共通のキー ----
    TzFlickKey *key(QWidget *page, QGridLayout *g, int r, int c, int rs, int cs, const QString &name, const QString &cap, const QStringList &out = QStringList()) {
        auto *k = new TzFlickKey(name, out, cap, page);
        g->addWidget(k, r, c, rs, cs);
        return k;
    }
    // ---- A: QWERTY ----
    // ---- 候補欄 + 道具行: [候補 候補 候補 候補 候補][▼][貼付] ----
    QWidget *buildStrip() {
        auto *w = new QWidget; auto *h = new QHBoxLayout(w); h->setContentsMargins(0, 0, 0, 0); h->setSpacing(2);
        w->setFixedHeight(34);
        for (int i = 0; i < kCandShown; i++) {
            auto *b = new QPushButton; b->setFocusPolicy(Qt::NoFocus); b->setMinimumWidth(40);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            QObject::connect(b, &QPushButton::clicked, this, [this, i] { ime_->pickCandidate(candBase_ + i); });
            cand_.push_back(b); h->addWidget(b, 1);
        }
        more_ = new QPushButton(QString::fromUtf8("▼")); more_->setFocusPolicy(Qt::NoFocus); more_->setFixedWidth(40);
        QObject::connect(more_, &QPushButton::clicked, this, [this] {
            candBase_ += kCandShown;                 // 次の候補のまとまりへ。最後まで行ったら先頭へ戻る
            if (candBase_ >= candTotal_) candBase_ = 0;
            refreshStrip(false);
        });
        auto *paste = new QPushButton(QString::fromUtf8("貼付")); paste->setFocusPolicy(Qt::NoFocus); paste->setFixedWidth(52);
        QObject::connect(paste, &QPushButton::clicked, this, [] { TzIme::pasteClip(); });
        h->addWidget(more_); h->addWidget(paste);
        strip_ = w;
        return w;
    }
    void refreshStrip(bool reset = true) {
        if (reset) candBase_ = 0;
        QStringList all = ime_->candidates(60);
        candTotal_ = all.size();
        for (int i = 0; i < (int)cand_.size(); i++) {
            int j = candBase_ + i;
            cand_[i]->setText(j < all.size() ? all[j] : QString());
            cand_[i]->setEnabled(j < all.size());
        }
        more_->setEnabled(all.size() > kCandShown);
#ifdef TAMAZUSA_FB
        if (reset && isVisible() && candTotal_ > 0) QTimer::singleShot(200, this, [this] { printStrip(); });
#endif
    }
    void printStrip() const {
#ifdef TAMAZUSA_FB
        std::printf("QT cand n=%d\n", candTotal_);
        for (int i = 0; i < (int)cand_.size(); i++) {
            if (!cand_[i]->isEnabled()) continue;
            QPoint c = cand_[i]->mapTo(cand_[i]->window(), cand_[i]->rect().center());
            std::printf("QT btn cand-%d %d %d\n", i, c.x(), c.y());
        }
        std::fflush(stdout);
#endif
    }

    QWidget *buildQwerty() {
        auto *page = new QWidget; auto *g = new QGridLayout(page); g->setContentsMargins(0, 0, 0, 0); g->setSpacing(2);
        const char *rows[3] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" };
        for (int r = 0; r < 3; r++) {
            int off = r == 1 ? 1 : r == 2 ? 2 : 0;           // 列は 20 等分: 1 キー = 2 列
            QString row = QString::fromLatin1(rows[r]);
            for (int i = 0; i < row.size(); i++) {
                QString ch = row.mid(i, 1);
                auto *k = key(page, g, r, off + i * 2, 1, 2, ch, ch);
                k->fire = [this, ch](int) { typeText(shift_ ? ch.toUpper() : ch); if (shift_) { shift_ = false; refreshShift(); } };
                letters_.push_back(k);
            }
        }
        auto *sh = key(page, g, 2, 0, 1, 2, "shift", "Shift");
        sh->fire = [this](int) { shift_ = !shift_; refreshShift(); };
        auto *bs = key(page, g, 2, 16, 1, 4, "bs", QString::fromUtf8("削除"));
        bs->fire = [this](int) { lastKana_.clear(); sendKey(Qt::Key_Backspace); };
        // 下の段: [モード][,][空白][.][確定][閉]
        auto *m = key(page, g, 3, 0, 1, 3, "mode", ""); m->fire = [this](int) { cycleMode(); }; m->setCaption("A"); modeKeys_.push_back(m);
        auto *c1 = key(page, g, 3, 3, 1, 2, "comma", ","); c1->fire = [this](int) { typeText(","); };
        auto *sp = key(page, g, 3, 5, 1, 8, "space", QString::fromUtf8("空白")); sp->fire = [this](int) { sendKey(Qt::Key_Space, " "); };
        auto *c2 = key(page, g, 3, 13, 1, 2, "dot", "."); c2->fire = [this](int) { typeText("."); };
        auto *en = key(page, g, 3, 15, 1, 3, "enter", QString::fromUtf8("確定")); en->fire = [this](int) { sendKey(Qt::Key_Return); };
        auto *cl = key(page, g, 3, 18, 1, 2, "close", QString::fromUtf8("閉")); cl->fire = [this](int) { setShown(false); };
        for (int c = 0; c < 20; c++) g->setColumnStretch(c, 1);
        return page;
    }
    void refreshShift() {
        for (TzFlickKey *k : letters_) k->setCaption(shift_ ? k->name().toUpper() : k->name());
    }

    // ---- 1: 数字と記号 ----
    QWidget *buildNum() {
        auto *page = new QWidget; auto *g = new QGridLayout(page); g->setContentsMargins(0, 0, 0, 0); g->setSpacing(2);
        const QStringList rows = { QString::fromUtf8("1234567890"), QString::fromUtf8("-/:;()¥&@\""), QString::fromUtf8(".,?!'~+=") };
        for (int r = 0; r < 3; r++) {
            const QString &row = rows[r];
            int w = r == 2 ? 2 : 2;
            int off = r == 2 ? 2 : 0;
            for (int i = 0; i < row.size(); i++) {
                QString ch = row.mid(i, 1);
                auto *k = key(page, g, r, off + i * w, 1, w, "n" + QString::number(r) + QString::number(i), ch);
                k->fire = [this, ch](int) { typeText(ch); };
            }
        }
        auto *bs = key(page, g, 2, 18, 1, 2, "bs", QString::fromUtf8("削除")); bs->fire = [this](int) { sendKey(Qt::Key_Backspace); };
        auto *m = key(page, g, 3, 0, 1, 3, "mode", ""); m->fire = [this](int) { cycleMode(); }; m->setCaption("1"); modeKeys_.push_back(m);
        auto *sp = key(page, g, 3, 3, 1, 11, "space", QString::fromUtf8("空白")); sp->fire = [this](int) { sendKey(Qt::Key_Space, " "); };
        auto *en = key(page, g, 3, 14, 1, 4, "enter", QString::fromUtf8("確定")); en->fire = [this](int) { sendKey(Qt::Key_Return); };
        auto *cl = key(page, g, 3, 18, 1, 2, "close", QString::fromUtf8("閉")); cl->fire = [this](int) { setShown(false); };
        for (int c = 0; c < 20; c++) g->setColumnStretch(c, 1);
        return page;
    }

    // ---- あ: 12 キー ----
    // 濁点・半濁点・小文字の巡り(巡りの中の次の文字になる)
    static QString nextVariant(const QString &c) {
        static const char *cycles[] = { "かが", "きぎ", "くぐ", "けげ", "こご", "さざ", "しじ", "すず", "せぜ", "そぞ", "ただ", "ちぢ", "てで", "とど",
                                        "はばぱ", "ひびぴ", "ふぶぷ", "へべぺ", "ほぼぽ", "つっづ", "うぅゔ", "あぁ", "いぃ", "えぇ", "おぉ", "やゃ", "ゆゅ", "よょ", "わゎ" };
        for (const char *cy : cycles) {
            QString s = QString::fromUtf8(cy);
            int i = s.indexOf(c);
            if (i >= 0) return QString(s[(i + 1) % s.size()]);
        }
        return QString();
    }
    QWidget *buildKana() {
        auto *page = new QWidget; auto *g = new QGridLayout(page); g->setContentsMargins(0, 0, 0, 0); g->setSpacing(2);
        struct Row { const char *name; const char *chars; };    // タップ・左・上・右・下
        const Row kana[3][3] = {
            { { "a", "あいうえお" }, { "ka", "かきくけこ" }, { "sa", "さしすせそ" } },
            { { "ta", "たちつてと" }, { "na", "なにぬねの" }, { "ha", "はひふへほ" } },
            { { "ma", "まみむめも" }, { "ya", "や「ゆ」よ" }, { "ra", "らりるれろ" } },
        };
        for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) {
            QString chars = QString::fromUtf8(kana[r][c].chars);
            QStringList out; for (QChar ch : chars) out << QString(ch);
            auto *k = key(page, g, r, 1 + c, 1, 1, kana[r][c].name, "", out);
            k->fire = [this, out](int i) { kanaOut(out[i]); };
        }
        // 下の段: [゛゜小][わ を ん ー][、。？！]
        auto *dk = key(page, g, 3, 1, 1, 1, "dk", QString::fromUtf8("゛゜小"));
        dk->fire = [this](int) {
            if (lastKana_.isEmpty()) return;
            QString n = nextVariant(lastKana_);
            if (!n.isEmpty() && ime_->softReplaceLast(n)) lastKana_ = n;
        };
        { QStringList out = { QString::fromUtf8("わ"), QString::fromUtf8("を"), QString::fromUtf8("ん"), QString::fromUtf8("ー"), QString::fromUtf8("〜") };
          auto *k = key(page, g, 3, 2, 1, 1, "wa", "", out); k->fire = [this, out](int i) { kanaOut(out[i]); }; }
        { QStringList out = { QString::fromUtf8("、"), QString::fromUtf8("。"), QString::fromUtf8("？"), QString::fromUtf8("！"), QString::fromUtf8("…") };
          auto *k = key(page, g, 3, 3, 1, 1, "pu", "", out); k->fire = [this, out](int i) { kanaOut(out[i]); }; }
        // 左の列: ← → ↓(次の候補) モード / 右の列: 削除 空白(変換) 確定 閉
        auto *lf = key(page, g, 0, 0, 1, 1, "left", QString::fromUtf8("←")); lf->fire = [this](int) { lastKana_.clear(); sendKey(Qt::Key_Left); };
        auto *rt = key(page, g, 1, 0, 1, 1, "right", QString::fromUtf8("→")); rt->fire = [this](int) { lastKana_.clear(); sendKey(Qt::Key_Right); };
        auto *dn = key(page, g, 2, 0, 1, 1, "down", QString::fromUtf8("↓")); dn->fire = [this](int) { lastKana_.clear(); sendKey(Qt::Key_Down); };
        auto *m = key(page, g, 3, 0, 1, 1, "mode", ""); m->fire = [this](int) { cycleMode(); }; m->setCaption(QString::fromUtf8("あ")); modeKeys_.push_back(m);
        auto *bs = key(page, g, 0, 4, 1, 1, "bs", QString::fromUtf8("削除")); bs->fire = [this](int) { lastKana_.clear(); sendKey(Qt::Key_Backspace); };
        auto *sp = key(page, g, 1, 4, 1, 1, "space", QString::fromUtf8("変換")); sp->fire = [this](int) { lastKana_.clear(); sendKey(Qt::Key_Space, " "); };
        auto *en = key(page, g, 2, 4, 1, 1, "enter", QString::fromUtf8("確定")); en->fire = [this](int) { lastKana_.clear(); sendKey(Qt::Key_Return); };
        auto *cl = key(page, g, 3, 4, 1, 1, "close", QString::fromUtf8("閉")); cl->fire = [this](int) { setShown(false); };
        for (int c = 0; c < 5; c++) g->setColumnStretch(c, 1);
        return page;
    }
    void kanaOut(const QString &k) {
        if (k.isEmpty()) return;
        ime_->softKana(k);
        lastKana_ = k;
    }

    TzIme *ime_; QStackedWidget *pages_; QPushButton *btn_; Mode mode_ = MODE_A; bool shift_ = false, autoShow_ = false;
    QString lastKana_;
    static constexpr int kCandShown = 5;
    std::vector<QPushButton *> cand_; QPushButton *more_ = nullptr; QWidget *strip_ = nullptr; int candBase_ = 0, candTotal_ = 0;
    std::vector<TzFlickKey *> letters_, modeKeys_;
};

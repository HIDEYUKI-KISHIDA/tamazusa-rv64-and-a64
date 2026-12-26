// tz_ime.h — 日本語入力(ローマ字 → かな → 漢字)。QLineEdit と QPlainTextEdit に付ける部品(自設計)。
//   変換の中身は Anthy の入力ライブラリ(anthy_input_*。anthy-agent や各種の入力方式が実際に使っている部品)に任せる。
//   ここで作ったのは、キーの割り当てと、変換中の文字を出す帯(bar())と、切り替えだけ。
//   Qt の入力方式プラグインは使わない(静的な linuxfb の Qt では扱いが重い)ので、キーを横取りして、確定した文字を入力欄に差し込む。
//
//   切り替え: 半角/全角キー(US 配列では ` のキー)、Ctrl+Space、または toggleButton()。起動時は切(英数)。環境変数 TZ_IME_ON=1 で入にする。
//   入のとき: 英字 → ローマ字をかなにして下線つきで帯に出す / 空白 → 変換、続けて空白か ↓ → 次の候補、↑ → 前の候補
//            ←→ → 文節の移動(変換中)・かなの中の移動 / Shift+←→ → 文節を縮める・伸ばす / Enter → 確定
//            Backspace・Esc → 戻す・取り消し / 変換していないときの空白・Enter・矢印は、そのまま入力欄へ渡る
//   TZ_IME を定義して作ったときだけ Anthy を使う。定義がなければ、何もしない部品になる(パソコンでの試験用)。
//   辞書は、最初に「入」にしたときに読み込む(約 20MB。アプリの起動を遅くしないため)。設定ファイルは TZ_ANTHY_CONF(既定 /anthy/anthy-unicode.conf)。
//   ライセンス: Anthy は LGPL 2.1 以上。静的に結合して配るときは、ソースと作り方を添える(配る前に決める)。
#pragma once
#include <QApplication>
#include <QClipboard>
#include <QStringList>
#include <functional>
#include <QEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QString>
#include <QWidget>
#include <cstdio>
#include <cstdlib>
#ifdef TZ_IME
extern "C" {
#include <anthy/anthy.h>
#include <anthy/input.h>
}
#endif

class TzIme : public QObject {
public:
    explicit TzIme(QWidget *parent) : QObject(parent) {
        bar_ = new QLabel(parent);
        bar_->setTextFormat(Qt::RichText);
        bar_->setMinimumHeight(22);
        bar_->setStyleSheet("background:#f4f4e8;border:1px solid #c8c8b0;padding:1px 4px;");
        btn_ = new QPushButton(parent);
        btn_->setFocusPolicy(Qt::NoFocus);            // 押しても、入力欄から文字の入力先を奪わない
        QObject::connect(btn_, &QPushButton::clicked, this, [this] { setOn(!on_); });
#ifdef TZ_IME
        const char *e = std::getenv("TZ_IME_ON");
        if (e && *e == '1') setOn(true); else refreshUi();
#else
        bar_->hide(); btn_->hide();
#endif
    }
    ~TzIme() override {
#ifdef TZ_IME
        if (ictx_) anthy_input_free_context(ictx_);
        if (cfg_) anthy_input_free_config(cfg_);
#endif
    }
    QLabel *bar() const { return bar_; }                  // 変換中の文字を出す帯。アプリが画面の配置に入れる
    QPushButton *toggleButton() const { return btn_; }    // 「あ / A」の切り替えボタン
    bool on() const { return on_; }
    void attach(QWidget *w) { w->installEventFilter(this); }

    void setOn(bool on) {
#ifdef TZ_IME
        if (on && !ensureInit()) on = false;
        if (!on && ictx_ && anthy_input_get_state(ictx_) != ANTHY_INPUT_ST_NONE) anthy_input_quit(ictx_);
        on_ = on;
        refreshUi();
        showPreedit();
#else
        (void)on;
#endif
    }

    // ---- 候補欄(tz_kbd.h)から使う ----
    std::function<void()> onChanged;                 // 変換前・候補が変わったときに呼ぶ
    // 変換中の文節の候補(最大 max 個)。変換中でなければ空
    QStringList candidates(int max) {
        QStringList r;
#ifdef TZ_IME
        if (!on_ || !ictx_) return r;
        int st = anthy_input_get_state(ictx_);
        if (st != ANTHY_INPUT_ST_CONV && st != ANTHY_INPUT_ST_CSEG) return r;
        struct anthy_input_preedit *p = anthy_input_get_preedit(ictx_);
        int n = 0;
        for (struct anthy_input_segment *sg = p ? p->segment : nullptr; sg; sg = sg->next)
            if (sg->flag & ANTHY_INPUT_SF_CURSOR) n = sg->nr_cand;
        if (p) anthy_input_free_preedit(p);
        for (int i = 0; i < n && i < max; i++) {
            struct anthy_input_segment *c = anthy_input_get_candidate(ictx_, i);
            if (c) { if (c->str) r << QString::fromUtf8(c->str); anthy_input_free_segment(c); }
        }
#else
        (void)max;
#endif
        return r;
    }
    // i 番目の候補を選び、確定する
    void pickCandidate(int i) {
#ifdef TZ_IME
        if (!on_ || !ictx_) return;
        anthy_input_select_candidate(ictx_, i);
        anthy_input_commit(ictx_);
        flush(QApplication::focusWidget());
#else
        (void)i;
#endif
    }
    // 入力欄の今の位置に、クリップボードの文字を入れる
    static void pasteClip() {
        QWidget *w = QApplication::focusWidget();
        QString t = QApplication::clipboard()->text();
        if (t.isEmpty()) return;
        if (auto *le = qobject_cast<QLineEdit *>(w)) le->insert(t);
        else if (auto *pe = qobject_cast<QPlainTextEdit *>(w)) pe->insertPlainText(t);
    }

    // ---- 画面キーボード(tz_kbd.h)から使う ----
    // かな(UTF-8)を、変換前の文字に足す。入のときだけ働く
    void softKana(const QString &kana) {
#ifdef TZ_IME
        if (!on_ || !ictx_) return;
        QWidget *w = QApplication::focusWidget();
        for (QChar ch : kana) {
            const char *r = romaji(ch);
            if (r) {                                        // かな: ローマ字にして Anthy へ(anthy_input_str は文字を 7 ビットに削るので使えない)
                for (const char *q = r; *q; q++) anthy_input_key(ictx_, (unsigned char)*q);
            } else {                                        // 句読点・記号: いまの変換前を確定してから、そのまま入れる
                if (anthy_input_get_state(ictx_) != ANTHY_INPUT_ST_NONE) { anthy_input_commit(ictx_); flush(w); }
                QString c(ch);
                if (auto *le = qobject_cast<QLineEdit *>(w)) le->insert(c);
                else if (auto *pe = qobject_cast<QPlainTextEdit *>(w)) pe->insertPlainText(c);
            }
        }
        flush(w);
#else
        (void)kana;
#endif
    }
    // 変換前の最後の 1 文字を kana に置き換える(濁点・小文字の切り替え用)。置き換えたら true
    bool softReplaceLast(const QString &kana) {
#ifdef TZ_IME
        if (!on_ || !ictx_ || anthy_input_get_state(ictx_) != ANTHY_INPUT_ST_EDIT) return false;
        if (kana.size() != 1 || !romaji(kana[0])) return false;
        anthy_input_erase_prev(ictx_);
        for (const char *q = romaji(kana[0]); *q; q++) anthy_input_key(ictx_, (unsigned char)*q);
        flush(QApplication::focusWidget());
        return true;
#else
        (void)kana; return false;
#endif
    }

    bool eventFilter(QObject *o, QEvent *e) override {
#ifdef TZ_IME
        if (e->type() == QEvent::FocusOut) {
            if (ictx_ && anthy_input_get_state(ictx_) != ANTHY_INPUT_ST_NONE) { anthy_input_quit(ictx_); showPreedit(); }
            return false;
        }
        if (e->type() != QEvent::KeyPress) return false;
        auto *k = static_cast<QKeyEvent *>(e);
        Qt::KeyboardModifiers m = k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
        int key = k->key();
        if (key == Qt::Key_Zenkaku_Hankaku || (key == Qt::Key_QuoteLeft && !m) || (key == Qt::Key_Space && (m & Qt::ControlModifier))) {
            setOn(!on_);
            return true;
        }
        if (!on_ || !ictx_ || m) return false;
        QWidget *w = qobject_cast<QWidget *>(o);
        int st = anthy_input_get_state(ictx_);
        bool shift = k->modifiers() & Qt::ShiftModifier;
        bool handled = true;
        QString t = k->text();
        if (key == Qt::Key_Space) {
            if (st == ANTHY_INPUT_ST_NONE) return false;
            anthy_input_space(ictx_);
        } else if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (st == ANTHY_INPUT_ST_NONE) return false;
            anthy_input_commit(ictx_);
        } else if (key == Qt::Key_Backspace) {
            if (st == ANTHY_INPUT_ST_NONE) return false;
            if (st == ANTHY_INPUT_ST_EDIT) anthy_input_erase_prev(ictx_); else anthy_input_quit(ictx_);
        } else if (key == Qt::Key_Delete) {
            if (st != ANTHY_INPUT_ST_EDIT) return false;
            anthy_input_erase_next(ictx_);
        } else if (key == Qt::Key_Escape) {
            if (st == ANTHY_INPUT_ST_NONE) return false;
            anthy_input_quit(ictx_);
        } else if (key == Qt::Key_Left || key == Qt::Key_Right) {
            if (st == ANTHY_INPUT_ST_NONE) return false;
            int d = key == Qt::Key_Left ? -1 : 1;
            if (shift && st != ANTHY_INPUT_ST_EDIT) anthy_input_resize(ictx_, d); else anthy_input_move(ictx_, d);
        } else if (key == Qt::Key_Down || key == Qt::Key_Up) {
            if (st == ANTHY_INPUT_ST_NONE) return false;
            if (st == ANTHY_INPUT_ST_EDIT) { if (key == Qt::Key_Down) anthy_input_space(ictx_); }
            else if (key == Qt::Key_Down) anthy_input_next_candidate(ictx_); else anthy_input_prev_candidate(ictx_);
        } else if (key == Qt::Key_Home || key == Qt::Key_End) {
            if (st != ANTHY_INPUT_ST_EDIT) return false;
            if (key == Qt::Key_Home) anthy_input_beginning_of_line(ictx_); else anthy_input_end_of_line(ictx_);
        } else if (t.size() == 1 && t[0].unicode() >= 0x21 && t[0].unicode() <= 0x7e) {
            anthy_input_key(ictx_, t[0].unicode());
        } else {
            handled = false;
        }
        if (!handled) return false;
        flush(w);
        return true;
#else
        (void)o; (void)e;
        return false;
#endif
    }

private:
#ifdef TZ_IME
    // かな 1 文字 → Anthy の標準ローマ字(ないものは nullptr)
    static const char *romaji(QChar c) {
        static const char *tbl[] = {
            "あ","a","い","i","う","u","え","e","お","o","か","ka","き","ki","く","ku","け","ke","こ","ko",
            "が","ga","ぎ","gi","ぐ","gu","げ","ge","ご","go","さ","sa","し","si","す","su","せ","se","そ","so",
            "ざ","za","じ","zi","ず","zu","ぜ","ze","ぞ","zo","た","ta","ち","ti","つ","tu","て","te","と","to",
            "だ","da","ぢ","di","づ","du","で","de","ど","do","な","na","に","ni","ぬ","nu","ね","ne","の","no",
            "は","ha","ひ","hi","ふ","hu","へ","he","ほ","ho","ば","ba","び","bi","ぶ","bu","べ","be","ぼ","bo",
            "ぱ","pa","ぴ","pi","ぷ","pu","ぺ","pe","ぽ","po","ま","ma","み","mi","む","mu","め","me","も","mo",
            "や","ya","ゆ","yu","よ","yo","ら","ra","り","ri","る","ru","れ","re","ろ","ro","わ","wa","を","wo","ん","nn",
            "ぁ","xa","ぃ","xi","ぅ","xu","ぇ","xe","ぉ","xo","ゃ","xya","ゅ","xyu","ょ","xyo","っ","xtu","ゎ","xwa","ゔ","vu","ー","-",
        };
        for (size_t i = 0; i + 1 < sizeof(tbl) / sizeof(tbl[0]); i += 2)
            if (QString::fromUtf8(tbl[i]) == QString(c)) return tbl[i + 1];
        return nullptr;
    }
    bool ensureInit() {
        if (ictx_) return true;
        if (!inited_) {
            const char *conf = std::getenv("TZ_ANTHY_CONF");
            anthy_conf_override("CONFFILE", conf && *conf ? conf : "/anthy/anthy-unicode.conf");
            inited_ = true;
            initOk_ = anthy_input_init() == 0;
#ifdef TAMAZUSA_FB
            std::printf("QT ime init ok=%d\n", initOk_ ? 1 : 0); std::fflush(stdout);
#endif
        }
        if (!initOk_) { bar_->setText(QString::fromUtf8("変換エンジンを開始できません")); return false; }
        cfg_ = anthy_input_create_config();
        ictx_ = cfg_ ? anthy_input_create_context(cfg_) : nullptr;
        return ictx_ != nullptr;
    }
    void refreshUi() {
        btn_->setText(on_ ? QString::fromUtf8("あ") : QString::fromUtf8("A"));
        if (!on_) bar_->setText(QString::fromUtf8("<span style='color:#808080'>英数(半角/全角キーで日本語)</span>"));
    }
    // 確定した文字を入力欄に差し込み、帯を直す
    void flush(QWidget *w) {
        struct anthy_input_preedit *p = anthy_input_get_preedit(ictx_);
        if (p && p->commit && *p->commit) {
            QString c = QString::fromUtf8(p->commit);
            if (auto *le = qobject_cast<QLineEdit *>(w)) le->insert(c);
            else if (auto *pe = qobject_cast<QPlainTextEdit *>(w)) pe->insertPlainText(c);
#ifdef TAMAZUSA_FB
            std::printf("QT ime commit %s\n", p->commit); std::fflush(stdout);
#endif
        }
        if (p) anthy_input_free_preedit(p);
        showPreedit();
    }
    void showPreedit() {
        if (!ictx_ || !on_) return;
        struct anthy_input_preedit *p = anthy_input_get_preedit(ictx_);
        QString h = QString::fromUtf8("<b>あ</b> ");
        if (p && (p->state == ANTHY_INPUT_ST_EDIT || p->state == ANTHY_INPUT_ST_CONV || p->state == ANTHY_INPUT_ST_CSEG)) {
            for (struct anthy_input_segment *s = p->segment; s; s = s->next) {
                if (!s->str) { if (s->flag & ANTHY_INPUT_SF_CURSOR) h += "|"; continue; }
                QString x = QString::fromUtf8(s->str).toHtmlEscaped();
                if (s->flag & ANTHY_INPUT_SF_CURSOR)
                    h += "<span style='background:#3a7bd5;color:#ffffff'>" + x + "</span>" + (s->nr_cand > 0 ? QString(" <small>(%1/%2)</small>").arg(s->cand_no + 1).arg(s->nr_cand) : QString());
                else
                    h += "<u>" + x + "</u>";
            }
        }
        bar_->setText(h);
        if (p) anthy_input_free_preedit(p);
        if (onChanged) onChanged();
    }
    struct anthy_input_config *cfg_ = nullptr;
    struct anthy_input_context *ictx_ = nullptr;
    bool inited_ = false, initOk_ = false;
#else
    void refreshUi() {}
    void showPreedit() {}
#endif
    QLabel *bar_; QPushButton *btn_; bool on_ = false;
};

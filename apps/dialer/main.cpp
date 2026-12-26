// Tamazusa ダイヤラー(電話)— 数字キー、発信、消す、緊急通報の表示。
//   見た目と動きは、スマートフォンの標準的な電話アプリに倣う(自設計。手本は Phosh の Calls・Android の電話)。
//   モデムにはまだつなげていない。「発信」を押すと、番号と種別を標準出力へ書き、画面に「発信中」を出すだけ。
//   緊急通報の番号(110・118・119)は、通常の発信と区別して表示する(日本の番号表。計画書の段階4の要件)。
#include <QApplication>
#include <QWidget>
#include <QGridLayout>
#include <QVBoxLayout>
#include <QPushButton>
#include <QLabel>
#include <QKeyEvent>
#include <QFont>
#include <functional>
#ifdef TAMAZUSA_FB
#include <QFontDatabase>
#include <QTimer>
#include "../common/tz_home.h"
#include <cstdio>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <atomic>
#include <vector>
#include <mutex>
#include <thread>
#include <fcntl.h>
#include <unistd.h>
#endif
#include "../common/tz_touch.h"

// キーを押したときの音(プッシュ音 DTMF)。国際標準(ITU-T Q.23)の周波数: 行 697/770/852/941Hz、列 1209/1336/1477Hz を重ねる。
// /dev/dsp(22050Hz・16 ビット・モノラル)へ 90ms 書く。書き込みは再生が終わるまで待つので別スレッドで、順番に鳴らす。音の装置が無ければ何もしない。
static std::mutex g_dspMu;
static void dtmfPlay(QChar k) {
    static const char *keys = "123456789*0#";
    static const int row[4] = { 697, 770, 852, 941 }, col[3] = { 1209, 1336, 1477 };
    const char c = k.toLatin1();
    const char *p = c ? std::strchr(keys, c) : nullptr;
    if (!p) return;
    const int idx = (int)(p - keys), f1 = row[idx / 3], f2 = col[idx % 3];
    std::thread([f1, f2]{
        std::lock_guard<std::mutex> lk(g_dspMu);
        int fd = ::open("/dev/dsp", O_WRONLY);
        if (fd < 0) return;
        const int rate = 22050, n = rate * 90 / 1000;
        std::vector<int16_t> b(n);
        for (int i = 0; i < n; i++) {
            double t = 2.0 * 3.14159265358979 * i / rate;
            b[i] = (int16_t)(4500 * (std::sin(t * f1) + std::sin(t * f2)));
        }
        size_t left = n * 2; const char *q = (const char *)b.data();
        while (left > 0) { ssize_t w = ::write(fd, q, left); if (w <= 0) break; q += w; left -= (size_t)w; }
        ::close(fd);
    }).detach();
}

// 呼出音・話中音(自設計の仮の音): 日本の呼出音は 400Hz を 16Hz で振幅変調(384・416Hz の成分)、1 秒鳴って 2 秒休む。
// 話中音は 400Hz を 0.5 秒鳴らして 0.5 秒休む(3 秒で自動で止まる)。実際の回線がつながるまでの仮のもので、つながったら網から来る音に替える。
// 100ms ずつ書き、止める指示にすぐ応じる。
static std::atomic<int> g_tone(0);              // 0 止める / 1 呼出音 / 2 話中音
static std::atomic<bool> g_toneRun(false);
static void toneSet(int mode) {
    g_tone = mode;
    if (mode == 0) return;
    bool e = false;
    if (!g_toneRun.compare_exchange_strong(e, true)) return;
    std::thread([]{
        {
            std::lock_guard<std::mutex> lk(g_dspMu);
            int fd = ::open("/dev/dsp", O_WRONLY);
            if (fd >= 0) {
                const int rate = 22050, n = rate / 10;
                std::vector<int16_t> tone(n), quiet(n, 0);
                long pos = 0;
                int last = 0, cycle = 0, busyChunks = 0;
                auto put = [&](const std::vector<int16_t> &b) {
                    size_t left = b.size() * 2; const char *q = (const char *)b.data();
                    while (left > 0) { ssize_t w = ::write(fd, q, left); if (w <= 0) return false; q += w; left -= (size_t)w; }
                    return true;
                };
                for (;;) {
                    int m = g_tone;
                    if (m == 0) break;
                    if (m != last) { last = m; cycle = 0; busyChunks = 0; }
                    bool on;
                    if (m == 1) { on = cycle < 10; cycle = (cycle + 1) % 30; }                       // 呼出音: 鳴 1 秒 + 休 2 秒
                    else { on = cycle < 5; cycle = (cycle + 1) % 10; if (++busyChunks > 30) { g_tone = 0; break; } }   // 話中音: 0.5 秒ずつ
                    if (on) for (int i = 0; i < n; i++, pos++) {
                        double t = 2.0 * 3.14159265358979 * pos / rate;
                        double env = (m == 1) ? (0.55 + 0.45 * std::sin(t * 16.0)) : 1.0;
                        tone[i] = (int16_t)(7000 * std::sin(t * 400.0) * env);
                    }
                    if (!put(on ? tone : quiet)) break;
                }
                ::close(fd);
            }
        }
        g_toneRun = false;
        if (g_tone != 0) toneSet(g_tone);           // 止めた直後に次の音が頼まれていたら、鳴らし直す
    }).detach();
}
static void ringbackStart() { toneSet(1); }
static void ringbackStop() { toneSet(0); }

class DialerWidget : public QWidget {
public:
    DialerWidget() {
        setWindowTitle(QString::fromUtf8("電話"));
        auto *v = new QVBoxLayout(this);
        num_ = new QLabel;
        num_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        QFont f = num_->font(); f.setPointSize(28); num_->setFont(f);
        num_->setMinimumHeight(56);
        num_->setFrameStyle(QFrame::Panel | QFrame::Sunken);
        v->addWidget(num_);
        status_ = new QLabel;
        status_->setAlignment(Qt::AlignCenter);
        status_->setMinimumHeight(28);
        v->addWidget(status_);
        auto *g = new QGridLayout;
        static const char *keys[12] = {"1","2","3","4","5","6","7","8","9","*","0","#"};
        for (int i = 0; i < 12; i++) {
            QString t = QString::fromUtf8(keys[i]);
            QPushButton *b = add(g, i / 3, i % 3, t, [this, t]{ press(t); });
            QFont kf = b->font(); kf.setPointSize(20); b->setFont(kf);
        }
        del_ = add(g, 4, 0, QString::fromUtf8("消す"), [this]{ erase(); });
        del_->setObjectName("DEL");
        call_ = add(g, 4, 1, QString::fromUtf8("発信"), [this]{ callOrEnd(); });
        call_->setObjectName("CALL");
        add(g, 4, 2, QString(), []{})->hide();                     // 右下は空き(将来: 連絡先から選ぶ)
        v->addLayout(g, 1);
        { int tf = ::open("/dev/tel", O_RDWR); if (tf >= 0) { ::close(tf); tel_ = true; } }
        if (tel_) { poll_ = new QTimer(this); connect(poll_, &QTimer::timeout, this, [this]{ telPoll(); }); poll_->start(200); }
        refresh();
    }
protected:
    void keyPressEvent(QKeyEvent *k) override {
        int key = k->key();
        if (key >= Qt::Key_0 && key <= Qt::Key_9) { press(QString(QChar('0' + (key - Qt::Key_0)))); return; }
        switch (key) {
        case Qt::Key_Asterisk: press("*"); break;
        case Qt::Key_NumberSign: press("#"); break;
        case Qt::Key_Backspace: erase(); break;
        case Qt::Key_Return: case Qt::Key_Enter: callOrEnd(); break;
        default: QWidget::keyPressEvent(k);
        }
    }
private:
    QPushButton *add(QGridLayout *g, int r, int c, const QString &t, std::function<void()> fn) {
        auto *b = new QPushButton(t);
        b->setFocusPolicy(Qt::NoFocus);
        b->setMinimumHeight(44);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        connect(b, &QPushButton::clicked, this, [fn]{ fn(); });
        g->addWidget(b, r, c);
        return b;
    }
    void press(const QString &t) { if (calling_ || number_.size() >= 20) return; note_.clear(); number_ += t; dtmfPlay(t.isEmpty() ? QChar() : t[0]); refresh(); }
    void erase() { if (calling_ || number_.isEmpty()) return; note_.clear(); number_.chop(1); refresh(); }
    // 緊急通報の番号か(日本: 110 警察、118 海上保安、119 消防・救急)。見つかれば名前を返す
    static QString emergencyName(const QString &n) {
        if (n == "110") return QString::fromUtf8("警察");
        if (n == "118") return QString::fromUtf8("海上保安");
        if (n == "119") return QString::fromUtf8("消防・救急");
        return QString();
    }
    // ---- 通話の下回り(/dev/tel: "dial <番号>" / "hangup" を書く。"state=… reason=…" を読む) ----
    static int telWrite(const char *cmd) {
        int fd = ::open("/dev/tel", O_WRONLY);
        if (fd < 0) return -1;
        size_t n = std::strlen(cmd);
        ssize_t w = ::write(fd, cmd, n);
        ::close(fd);
        return w == (ssize_t)n ? 0 : -1;
    }
    static QString reasonText(const QString &r) {
        if (r == "local") return QString::fromUtf8("通話を終了しました");
        if (r == "remote") return QString::fromUtf8("相手が切りました");
        if (r == "busy") return QString::fromUtf8("相手は話し中です");
        if (r == "noanswer") return QString::fromUtf8("応答がありません");
        if (r == "noservice") return QString::fromUtf8("圏外です(つながりません)");
        if (r == "simlock") return QString::fromUtf8("SIM の PIN 入力が必要です");
        if (r == "nosim") return QString::fromUtf8("SIM がありません");
        if (r == "timeout") return QString::fromUtf8("モデムから応答がありません");
        return QString::fromUtf8("発信できませんでした");
    }
    void telPoll() {
        char buf[200];
        int fd = ::open("/dev/tel", O_RDONLY);
        if (fd < 0) return;
        ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
        ::close(fd);
        if (n <= 0) return;
        buf[n] = 0;
        auto field = [&](const char *key) {
            const char *p = std::strstr(buf, key);
            if (!p) return QString();
            p += std::strlen(key);
            const char *e = p;
            while (*e && *e != ' ' && *e != '\n') e++;
            return QString::fromLatin1(p, (int)(e - p));
        };
        const QString st = field("state="), rs = field("reason=");
        if (st == telState_ && rs == telReason_) return;
        telState_ = st; telReason_ = rs;
#ifdef TAMAZUSA_FB
        std::printf("QT tel state=%s reason=%s\n", st.toUtf8().constData(), rs.toUtf8().constData()); std::fflush(stdout);
#endif
        if (st == "alerting") toneSet(1);
        else if (st == "active") toneSet(0);
        else if (st == "ended") { toneSet(rs == "busy" ? 2 : 0); if (calling_) { calling_ = false; note_ = reasonText(rs); } }
        else if (st == "idle" && calling_) { calling_ = false; toneSet(0); }
        refresh();
    }
    void telCallOrEnd() {
        if (calling_) {
            if (telWrite("hangup") != 0) { toneSet(0); calling_ = false; }
            QTimer::singleShot(100, this, [this]{ telPoll(); });
            return;
        }
        if (number_.isEmpty()) return;
        const QByteArray cmd = QByteArray("dial ") + number_.toUtf8();
        note_.clear();
        if (telWrite(cmd.constData()) != 0) { note_ = QString::fromUtf8("発信できません(今は発信できない状態です)"); refresh(); return; }
        calling_ = true; telState_ = "dialing"; telReason_ = "none";
#ifdef TAMAZUSA_FB
        std::printf("QT dial %s kind=%s\n", number_.toUtf8().constData(), emergencyName(number_).isEmpty() ? "normal" : "emergency"); std::fflush(stdout);
#endif
        refresh();
    }
    void callOrEnd() {
        if (tel_) { telCallOrEnd(); return; }
        if (calling_) {
            calling_ = false;
            ringbackStop();
#ifdef TAMAZUSA_FB
            std::printf("QT ringback off\n");
#endif
#ifdef TAMAZUSA_FB
            std::printf("QT hangup\n"); std::fflush(stdout);
#endif
            refresh();
            return;
        }
        if (number_.isEmpty()) return;
        calling_ = true;
        ringbackStart();
#ifdef TAMAZUSA_FB
        std::printf("QT ringback on\n");
#endif
        const bool emerg = !emergencyName(number_).isEmpty();
#ifdef TAMAZUSA_FB
        std::printf("QT dial %s kind=%s\n", number_.toUtf8().constData(), emerg ? "emergency" : "normal"); std::fflush(stdout);
#endif
        (void)emerg;
        refresh();
    }
    void refresh() {
        num_->setText(number_);
        const QString en = emergencyName(number_);
        if (calling_ && tel_) {
            const QString lead = en.isEmpty() ? QString() : QString::fromUtf8("緊急通報 ") + number_ + QString::fromUtf8("(") + en + QString::fromUtf8(") ");
            QString t = QString::fromUtf8("発信中…");
            if (telState_ == "alerting") t = QString::fromUtf8("呼出し中…");
            else if (telState_ == "active") t = QString::fromUtf8("通話中(音声はまだ扱えません)");
            status_->setText(lead + t);
            call_->setText(QString::fromUtf8("切る"));
            call_->setStyleSheet("background:#d03030;color:white;");
        } else if (calling_) {
            status_->setText(en.isEmpty() ? QString::fromUtf8("発信中…(モデム未接続の試験表示)")
                                          : QString::fromUtf8("緊急通報 ") + number_ + QString::fromUtf8("(") + en + QString::fromUtf8(")発信中…"));
            call_->setText(QString::fromUtf8("切る"));
            call_->setStyleSheet("background:#d03030;color:white;");
        } else {
            status_->setText(!note_.isEmpty() ? note_ : en.isEmpty() ? QString() : QString::fromUtf8("緊急通報 ") + number_ + QString::fromUtf8("(") + en + QString::fromUtf8(")"));
            call_->setText(QString::fromUtf8("発信"));
            call_->setStyleSheet("background:#30a050;color:white;");
        }
        status_->setStyleSheet(en.isEmpty() ? "" : "color:#d03030;font-weight:bold;");
        del_->setEnabled(!calling_);
#ifdef TAMAZUSA_FB
        std::printf("QT num=%s\n", number_.toUtf8().constData()); std::fflush(stdout);
#endif
    }
    QLabel *num_, *status_;
    QPushButton *del_, *call_;
    QString number_;
    bool calling_ = false;
    bool tel_ = false;                      // /dev/tel があれば、本物の通話の下回り(モデム)で発信する。なければ試験表示だけ
    QString note_, telState_, telReason_;
    QTimer *poll_ = nullptr;
};

#ifdef TAMAZUSA_FB
int main(int argc, char **argv) {
    QApplication a(argc, argv);
    tzApplyTouch(a);
    int id = QFontDatabase::addApplicationFont("/ipag.ttf");
    QStringList fl = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (!fl.isEmpty()) a.setFont(QFont(fl.at(0), 12));
    DialerWidget w;
    w.showFullScreen();
    QTimer::singleShot(600, [&w] {
        for (QPushButton *b : w.findChildren<QPushButton *>()) {
            if (!b->isVisible()) continue;
            QPoint c = b->mapTo(&w, b->rect().center());
            std::printf("QT btn %s %d %d\n", (b->objectName().isEmpty() ? b->text() : b->objectName()).toUtf8().constData(), c.x(), c.y());
        }
        std::printf("QT dialer ready\n"); std::fflush(stdout);
    });
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
    tzInstallHomeGesture(a);
    return a.exec();
}
#else
int main(int argc, char **argv) { QApplication a(argc, argv); tzApplyTouch(a); DialerWidget w; w.resize(tzHostSize().width() == 640 ? QSize(320, 540) : tzHostSize()); w.show(); return a.exec(); }
#endif

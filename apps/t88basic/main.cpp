// T88-BASIC(アプリ版)。BASIC(basic.elf)を疑似端末(pty)につなぎ、80桁×25行の文字の面を描く小さな端末。
// 手本: 端末の ESC [ … の扱いは、basic.c の文字の面(tx_feed)と同じ範囲(H J K m A B C D s u と ?25)。pty の使い方は ptytest.c。
// 範囲(第1段): 文字だけ。キーボードは、実機のキーと、画面下のキー列(Esc・Ctrl-C・矢印・Enter・F1〜F10)。
//   グラフィックス(SCREEN・PSET など)は /dev/fb0 へ直に描くので、このアプリでは出ない(のちの段階)。日本語入力は、のち。
// 試験用の環境変数: T88_AUTOTYPE(起動して少し待ち、この文字を打ち込む。\r は改行)、T88_DUMP=1(終わるとき、画面の文字を出す)。
#include <QApplication>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QPushButton>
#include <QPainter>
#include <QKeyEvent>
#include <QSocketNotifier>
#include <QFontDatabase>
#include <QTimer>
#include <QByteArray>
#include <cstdio>
#include <cerrno>
#include <functional>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include "../common/tz_home.h"
#include "../common/tz_touch.h"

namespace {
const int COLS = 80, ROWS = 25;

struct Cell { uint32_t ch = ' '; uint8_t fg = 7, bg = 0, wide = 0; };   // wide: 1 = 全角の左半分、2 = 右半分

bool isWide(uint32_t c) {
    return (c >= 0x1100 && c <= 0x115f) || (c >= 0x2e80 && c <= 0xa4cf) || (c >= 0xac00 && c <= 0xd7a3)
        || (c >= 0xf900 && c <= 0xfaff) || (c >= 0xfe30 && c <= 0xfe6f) || (c >= 0xff00 && c <= 0xff60) || (c >= 0xffe0 && c <= 0xffe6);
}
bool isHalfKana(uint32_t c) { return c >= 0xff61 && c <= 0xff9f; }

const QColor kAnsi[8] = { QColor(0, 0, 0), QColor(0xe0, 0x30, 0x30), QColor(0x30, 0xd0, 0x30), QColor(0xe0, 0xd0, 0x30),
                          QColor(0x40, 0x60, 0xf0), QColor(0xe0, 0x40, 0xe0), QColor(0x30, 0xe0, 0xe0), QColor(0xf0, 0xf0, 0xf0) };

class TermView : public QWidget {
public:
    TermView() {
        setFocusPolicy(Qt::StrongFocus);
        cells_.assign(ROWS * COLS, Cell());
        setMinimumSize(160, 100);
    }
    void feed(const char *s, int n) {
        for (int i = 0; i < n; i++) put1((unsigned char)s[i]);
        update();
    }
    QString dump() const {
        QString all;
        for (int r = 0; r < ROWS; r++) {
            QString l;
            for (int c = 0; c < COLS; c++) { const Cell &k = cells_[r * COLS + c]; if (k.wide == 2) continue; l += QChar::fromUcs4(k.ch); }
            while (l.endsWith(' ')) l.chop(1);
            all += l + "\n";
        }
        return all;
    }
    std::function<void(const QByteArray &)> send;
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), Qt::black);
        double cw = width() / double(COLS), ch = height() / double(ROWS);
        // 80 桁を幅いっぱいに。縦は 横の 3 倍まで(狭い画面では、文字を縦に長くして読みやすくし、字は横に縮める)。広い画面は 縦:横 = 2:1(8x16)
        const double maxRatio = cw < 6 ? 3.0 : 2.0;
        if (ch > cw * maxRatio) ch = cw * maxRatio;
        else if (cw > ch / 2) cw = ch / 2;
        const int px = qMax(6, int(ch * 0.85));
        const double sx = qMin(1.0, cw * 2.0 / px);       // 字の横の縮め方(全角は 2 桁ぶん)
        QFont f = font(); f.setPixelSize(px); p.setFont(f);
        double ox = (width() - cw * COLS) / 2;
        for (int r = 0; r < ROWS; r++)
            for (int c = 0; c < COLS; c++) {
                const Cell &k = cells_[r * COLS + c];
                QRectF cell(ox + c * cw, r * ch, cw, ch);
                int fg = k.fg, bg = k.bg;
                if (bg) p.fillRect(cell, kAnsi[bg]);
                if (k.wide == 2) continue;
                if (k.ch > ' ') {
                    p.setPen(kAnsi[fg]);
                    const double wc = k.wide == 1 ? 2 : 1;
                    p.save();
                    p.translate(cell.x() + cw * wc / 2, cell.y());
                    p.scale(sx, 1.0);
                    p.drawText(QRectF(-cw * wc / 2 / sx, 0, cw * wc / sx, ch), Qt::AlignCenter, QString::fromUcs4(&k.ch, 1));
                    p.restore();
                }
            }
        if (curVis_) {
            p.setPen(Qt::NoPen); p.setBrush(QColor(255, 255, 255, 150));
            p.drawRect(QRectF(ox + cx_ * cw, cy_ * ch + ch - qMax(2.0, ch * 0.15), cw, qMax(2.0, ch * 0.15)));
        }
    }
    void keyPressEvent(QKeyEvent *e) override {
        QByteArray b;
        switch (e->key()) {
        case Qt::Key_Return: case Qt::Key_Enter: b = "\r"; break;
        case Qt::Key_Backspace: b = "\x7f"; break;
        case Qt::Key_Escape: b = "\x1b"; break;
        case Qt::Key_Up: b = "\x1b[A"; break;
        case Qt::Key_Down: b = "\x1b[B"; break;
        case Qt::Key_Right: b = "\x1b[C"; break;
        case Qt::Key_Left: b = "\x1b[D"; break;
        case Qt::Key_Home: return QWidget::keyPressEvent(e);   // Home はアプリを閉じる合図(tz_home.h)
        case Qt::Key_End: b = "\x1b[F"; break;
        case Qt::Key_Delete: b = "\x1b[3~"; break;
        case Qt::Key_Tab: b = "\t"; break;
        default:
            if (e->key() >= Qt::Key_F1 && e->key() <= Qt::Key_F10) { b = fkey(e->key() - Qt::Key_F1); break; }
            if ((e->modifiers() & Qt::ControlModifier) && e->key() >= Qt::Key_A && e->key() <= Qt::Key_Z) { b = QByteArray(1, char(e->key() - Qt::Key_A + 1)); break; }
            b = e->text().toUtf8();
            if (!b.isEmpty() && (unsigned char)b[0] < 0x20) b.clear();
        }
        if (!b.isEmpty() && send) send(b);
    }
public:
    static QByteArray fkey(int n) {
        static const char *k[10] = { "\x1bOP", "\x1bOQ", "\x1bOR", "\x1bOS", "\x1b[15~", "\x1b[17~", "\x1b[18~", "\x1b[19~", "\x1b[20~", "\x1b[21~" };
        return n >= 0 && n < 10 ? QByteArray(k[n]) : QByteArray();
    }
private:
    void clearCells(int r, int c0, int c1) { for (int c = c0; c < c1 && c < COLS; c++) { Cell &k = cells_[r * COLS + c]; k = Cell(); k.fg = fg_; k.bg = bg_; } }
    void lf() {
        if (cy_ + 1 < ROWS) { cy_++; return; }
        for (int r = 0; r + 1 < ROWS; r++) for (int c = 0; c < COLS; c++) cells_[r * COLS + c] = cells_[(r + 1) * COLS + c];
        clearCells(ROWS - 1, 0, COLS);
    }
    void putc_(uint32_t c) {
        int w = isWide(c) ? 2 : 1;
        if (cx_ + w > COLS) { cx_ = 0; lf(); }
        Cell &k = cells_[cy_ * COLS + cx_];
        if (k.wide == 2 && cx_ > 0) { cells_[cy_ * COLS + cx_ - 1] = Cell(); }
        k.ch = c; k.fg = fg_; k.bg = bg_; k.wide = w == 2 ? 1 : 0;
        if (w == 2) { Cell &k2 = cells_[cy_ * COLS + cx_ + 1]; k2 = Cell(); k2.fg = fg_; k2.bg = bg_; k2.wide = 2; }
        cx_ += w;
        if (cx_ >= COLS) { cx_ = COLS; }             // 次の文字で折り返す(うしろの桁で止まる)
    }
    void put1(unsigned char b) {
        if (esc_ == 1) { esc_ = b == '[' ? 2 : 0; np_ = 0; p_[0] = 0; priv_ = false; return; }
        if (esc_ == 2) {
            if (b >= '0' && b <= '9') { if (np_ == 0) { np_ = 1; p_[0] = 0; } p_[np_ - 1] = p_[np_ - 1] * 10 + (b - '0'); }
            else if (b == ';') { if (np_ == 0) { np_ = 1; p_[0] = 0; } if (np_ < 8) p_[np_++] = 0; }
            else if (b == '?') priv_ = true;
            else { esc_ = 0; csi(b); }
            return;
        }
        if (u8n_ > 0) {
            if ((b & 0xc0) == 0x80) { u8_ = (u8_ << 6) | (b & 0x3f); if (--u8n_ == 0) putc_(u8_); return; }
            u8n_ = 0;
        }
        if (b >= 0xc0) { u8n_ = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : 1; u8_ = b & (0x3f >> u8n_); }
        else if (b == 0x1b) esc_ = 1;
        else if (b == '\r') cx_ = 0;
        else if (b == '\n') { cx_ = 0; lf(); }          // 端末は \n を \r\n にする(ONLCR)
        else if (b == 8) { if (cx_ > 0) cx_--; }
        else if (b == '\t') { cx_ = qMin(COLS - 1, (cx_ + 8) & ~7); }
        else if (b == 12) { for (int r = 0; r < ROWS; r++) clearCells(r, 0, COLS); cx_ = cy_ = 0; }
        else if (b >= 0x20 && b < 0x7f) putc_(b);
    }
    void csi(unsigned char b) {
        int a = np_ > 0 && p_[0] > 0 ? p_[0] : 1, bb = np_ > 1 && p_[1] > 0 ? p_[1] : 1;
        if (cx_ >= COLS && b != 'm') cx_ = COLS - 1;
        if (priv_) { if (b == 'l' && np_ && p_[0] == 25) curVis_ = false; else if (b == 'h' && np_ && p_[0] == 25) curVis_ = true; return; }
        switch (b) {
        case 'm':
            if (np_ == 0) { fg_ = 7; bg_ = 0; }
            for (int i = 0; i < np_; i++) {
                int v = p_[i];
                if (v == 0) { fg_ = 7; bg_ = 0; }
                else if (v >= 30 && v <= 37) fg_ = v - 30;
                else if (v >= 40 && v <= 47) bg_ = v - 40;
                else if (v == 7) { uint8_t t = fg_; fg_ = bg_; bg_ = t; }
            }
            break;
        case 'H': case 'f': cy_ = qMin(a - 1, ROWS - 1); cx_ = qMin(bb - 1, COLS - 1); break;
        case 'J':
            if (np_ && p_[0] == 2) for (int r = 0; r < ROWS; r++) clearCells(r, 0, COLS);
            else { clearCells(cy_, cx_, COLS); for (int r = cy_ + 1; r < ROWS; r++) clearCells(r, 0, COLS); }
            break;
        case 'K': clearCells(cy_, cx_, COLS); break;
        case 'A': cy_ = qMax(0, cy_ - a); break;
        case 'B': cy_ = qMin(ROWS - 1, cy_ + a); break;
        case 'C': cx_ = qMin(COLS - 1, cx_ + a); break;
        case 'D': cx_ = qMax(0, cx_ - a); break;
        case 's': sx_ = cx_; sy_ = cy_; break;
        case 'u': cx_ = sx_; cy_ = sy_; break;
        }
    }
    std::vector<Cell> cells_;
    int cx_ = 0, cy_ = 0, sx_ = 0, sy_ = 0, esc_ = 0, np_ = 0, p_[8] = {0}, u8n_ = 0;
    uint32_t u8_ = 0;
    uint8_t fg_ = 7, bg_ = 0;
    bool curVis_ = true, priv_ = false;
};

class T88Widget : public QWidget {
public:
    T88Widget() {
        setWindowTitle("T88-BASIC");
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 26);
        v->setSpacing(2);
        term_ = new TermView;
        v->addWidget(term_, 1);
        auto mkBtn = [&](const QString &label, std::function<void()> fn, int stretch = 1) {
            auto *b = new QPushButton(label);
            b->setFocusPolicy(Qt::NoFocus);
            b->setStyleSheet("min-height:28px;padding:0px;");
            QObject::connect(b, &QPushButton::clicked, this, fn);
            return std::make_pair(b, stretch);
        };
        auto sendRow = [&](std::vector<std::pair<QString, QByteArray>> keys) {
            auto *h = new QHBoxLayout; h->setSpacing(2); h->setContentsMargins(2, 0, 2, 0);
            for (auto &k : keys) { QByteArray d = k.second; h->addWidget(mkBtn(k.first, [this, d] { writeBytes(d); }).first); }
            v->addLayout(h);
        };
        sendRow({ {"Esc", "\x1b"}, {"Ctrl-C", "\x03"}, {"<", "\x1b[D"}, {"^", "\x1b[A"}, {"v", "\x1b[B"}, {">", "\x1b[C"}, {"Del", "\x1b[3~"} });
        std::vector<std::pair<QString, QByteArray>> fk;
        for (int i = 0; i < 10; i++) fk.push_back({ QString("F%1").arg(i + 1), TermView::fkey(i) });
        sendRow(fk);
        // 画面のキーボード(実機のキーが合成役まで届かないため。自設計): 英数の面と、記号の面
        static const char *abc[3] = { "1234567890", "qwertyuiop", "asdfghjkl" };
        static const char *sym[3] = { "!\"#$%&'()0", "+-*/=<>?@^", ":;,._[]\\{}" };
        kbRows_.resize(3);
        for (int r = 0; r < 3; r++) {
            auto *h = new QHBoxLayout; h->setSpacing(2); h->setContentsMargins(r == 2 ? 14 : 2, 0, r == 2 ? 14 : 2, 0);
            for (int c = 0; c < 10 - (r == 2 ? 1 : 0); c++) {
                auto *b = mkBtn(QString(QChar(abc[r][c])), [this, r, c] { typeKey(r, c); }).first;
                kbRows_[r].push_back(b); h->addWidget(b);
            }
            v->addLayout(h);
        }
        {
            auto *h = new QHBoxLayout; h->setSpacing(2); h->setContentsMargins(2, 0, 2, 0);
            shift_ = mkBtn(QString::fromUtf8("⇧"), [this] { shiftOn_ = !shiftOn_; refreshKeys(); }).first; h->addWidget(shift_, 3);
            static const char *z = "zxcvbnm";
            for (int c = 0; c < 7; c++) { auto *b = mkBtn(QString(QChar(z[c])), [this, c] { typeKey(3, c); }).first; kbRows_.size() < 4 ? kbRows_.resize(4) : void(); kbRows_[3].push_back(b); h->addWidget(b, 2); }
            h->addWidget(mkBtn("BS", [this] { writeBytes("\x7f"); }).first, 3);
            v->addLayout(h);
        }
        {
            auto *h = new QHBoxLayout; h->setSpacing(2); h->setContentsMargins(2, 0, 2, 0);
            layer_ = mkBtn("123", [this] { symOn_ = !symOn_; refreshKeys(); }).first; h->addWidget(layer_, 2);
            h->addWidget(mkBtn("Space", [this] { writeBytes(" "); }).first, 6);
            h->addWidget(mkBtn("Enter", [this] { writeBytes("\r"); }).first, 3);
            v->addLayout(h);
        }
        (void)abc; (void)sym;
        term_->send = [this](const QByteArray &b) { writeBytes(b); };
        term_->setFocus();
        startBasic();
    }
    ~T88Widget() { stopBasic(); }
    void autotype(const QByteArray &s) { writeBytes(s); }
    QString dump() const { return term_->dump(); }
private:
    void writeBytes(const QByteArray &b) { if (master_ >= 0) { ssize_t r = ::write(master_, b.constData(), b.size()); (void)r; } }
    void startBasic() {
        master_ = posix_openpt(O_RDWR | O_NOCTTY);
        if (master_ < 0 || grantpt(master_) != 0 || unlockpt(master_) != 0) { std::printf("QT t88 pty NG\n"); std::fflush(stdout); return; }
        char name[64];
        if (ptsname_r(master_, name, sizeof(name)) != 0) return;
        struct winsize ws = { ROWS, COLS, 0, 0 };
        ioctl(master_, TIOCSWINSZ, &ws);
        pid_ = fork();
        if (pid_ == 0) {
            setsid();
            int s = open(name, O_RDWR);
            if (s < 0) _exit(126);
            ioctl(s, TIOCSCTTY, 0);
            dup2(s, 0); dup2(s, 1); dup2(s, 2);
            if (s > 2) ::close(s);
            ::close(master_);
            setenv("TERM", "vt100", 1);
            const char *exe = std::getenv("T88_BASIC") ? std::getenv("T88_BASIC") : "/basic.elf";
            execl(exe, exe, (char *)nullptr);
            _exit(127);
        }
        fcntl(master_, F_SETFL, O_NONBLOCK);
        auto *n = new QSocketNotifier(master_, QSocketNotifier::Read, this);
        QObject::connect(n, &QSocketNotifier::activated, this, [this] {
            char buf[4096];
            for (;;) {
                ssize_t r = ::read(master_, buf, sizeof(buf));
                if (r > 0) { term_->feed(buf, (int)r); continue; }
                if (r < 0 && errno == EAGAIN) return;
                finished();                      // BASIC が終わった(SYSTEM)
                return;
            }
        });
        auto *t = new QTimer(this);
        QObject::connect(t, &QTimer::timeout, this, [this] {
            int st; if (pid_ > 0 && waitpid(pid_, &st, WNOHANG) == pid_) { pid_ = -1; finished(); }
        });
        t->start(500);
    }
    void finished() {
        if (done_) return;
        done_ = true;
        std::printf("QT t88 basic finished\n"); std::fflush(stdout);
        QTimer::singleShot(300, qApp, &QApplication::quit);
    }
    void stopBasic() {
        if (pid_ > 0) { kill(pid_, SIGHUP); int st; waitpid(pid_, &st, 0); pid_ = -1; }
        if (master_ >= 0) { ::close(master_); master_ = -1; }
    }
    void typeKey(int r, int c) {
        static const char *abc[4] = { "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm" };
        static const char *sym[4] = { "!\"#$%&'()0", "+-*/=<>?@^", ":;,._[]\\{}", "~|`'\".?" };
        char ch = symOn_ ? sym[r][c] : abc[r][c];
        if (!symOn_ && shiftOn_ && ch >= 'a' && ch <= 'z') ch = char(ch - 32);
        writeBytes(QByteArray(1, ch));
        if (shiftOn_) { shiftOn_ = false; refreshKeys(); }
    }
    void refreshKeys() {
        static const char *abc[4] = { "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm" };
        static const char *sym[4] = { "!\"#$%&'()0", "+-*/=<>?@^", ":;,._[]\\{}", "~|`'\".?" };
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < (int)kbRows_[r].size(); c++) {
                char ch = symOn_ ? sym[r][c] : abc[r][c];
                if (!symOn_ && shiftOn_ && ch >= 'a' && ch <= 'z') ch = char(ch - 32);
                kbRows_[r][c]->setText(QString(QChar(ch)));
            }
        layer_->setText(symOn_ ? "abc" : "123");
        shift_->setStyleSheet(shiftOn_ ? "min-height:28px;padding:0px;background:#c8a0b8;" : "min-height:28px;padding:0px;");
    }
    std::vector<std::vector<QPushButton *>> kbRows_;
    QPushButton *shift_ = nullptr, *layer_ = nullptr;
    bool shiftOn_ = false, symOn_ = false;
    TermView *term_ = nullptr;
    int master_ = -1; pid_t pid_ = -1; bool done_ = false;
};
}  // namespace

int main(int argc, char **argv) {
    QApplication a(argc, argv);
    tzApplyTouch(a);
#ifdef TAMAZUSA_FB
    int id = QFontDatabase::addApplicationFont("/ipag.ttf");
    QStringList fl = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (!fl.isEmpty()) a.setFont(QFont(fl.at(0), 12));
#endif
    T88Widget w;
#ifdef TAMAZUSA_FB
    w.showFullScreen();
#else
    w.resize(tzHostSize().width() == 640 ? QSize(480, 400) : tzHostSize()); w.show();
#endif
    if (const char *s = std::getenv("T88_AUTOTYPE")) {
        QByteArray in(s); in.replace("\\r", "\r");
        QTimer::singleShot(2500, &w, [&w, in] { w.autotype(in); });
    }
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
    tzInstallHomeGesture(a);
    int rc = a.exec();
    if (std::getenv("T88_DUMP")) { std::printf("QT t88 screen begin\n%sQT t88 screen end\n", w.dump().toUtf8().constData()); std::fflush(stdout); }
    return rc;
}

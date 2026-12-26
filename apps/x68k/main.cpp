// Human68k(アプリ版)。X68000 エミュレータ px68k-libretro(GPL2)の核を、Qt の窓に乗せる。
// 手本: 核の呼び出しは libretro の決まり(tools/px68k/frontend_headless.c と同じ。核は retro_run を 1 回呼ぶと 1 フレーム進む)。
//   キーは、毎フレーム input_state が RETRO_DEVICE_KEYBOARD の RETROK_* を聞いてくる。X68000 の配列は核が決める(libretro.c の表)。
// ROM とディスクはあなたの手元のもの。置き場: 環境変数 X68K_SYS(その下の keropi に iplromxv.dat など)・X68K_DISK。
//   既定は /data/x68k と /data/x68k/human302.xdf。無ければ、窓にその旨を出す。
// 範囲(第1段): 映像と画面のキーボード。音(いまは捨てる)・マウス・ディスクの入れ替えは、のち。
// 試験用: X68K_FRAMES=N で N フレーム進めて "QT x68k frame WxH sum=..." を出して終わる。
#include <QApplication>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QPainter>
#include <QImage>
#include <QKeyEvent>
#include <QTimer>
#include <QFile>
#include <QFontDatabase>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <map>
#include <vector>
#include <functional>
#include "../common/tz_home.h"
#include "../common/tz_touch.h"
extern "C" {
#include "libretro.h"
}

namespace {
// ---- 核とのやりとり ----
QByteArray g_sys;
QImage g_img;
bool g_keyDown[RETROK_LAST + 1];
std::map<unsigned, int> g_hold;           // キー → 残りフレーム(押している間)

bool env_cb(unsigned cmd, void *data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = g_sys.constData(); return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888 || *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565 || *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_0RGB1555;
    default: return false;
    }
}
retro_pixel_format g_fmt = RETRO_PIXEL_FORMAT_0RGB1555;
void logcb(enum retro_log_level, const char *fmt, ...) {      // 核は、記録の入り口が無いと落ちる(ヘッドレスの手本と同じく渡す)
    va_list ap; va_start(ap, fmt); std::fprintf(stderr, "[core] "); std::vfprintf(stderr, fmt, ap); va_end(ap);
}
bool env_cb2(unsigned cmd, void *data) {
    if (cmd == RETRO_ENVIRONMENT_GET_LOG_INTERFACE) { ((struct retro_log_callback *)data)->log = logcb; return true; }
    if (cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) { g_fmt = *(enum retro_pixel_format *)data; return true; }
    return env_cb(cmd, data);
}
void video_cb(const void *d, unsigned w, unsigned h, size_t pitch) {
    if (!d) return;
    QImage::Format f = g_fmt == RETRO_PIXEL_FORMAT_XRGB8888 ? QImage::Format_RGB32 : g_fmt == RETRO_PIXEL_FORMAT_RGB565 ? QImage::Format_RGB16 : QImage::Format_RGB555;
    g_img = QImage((const uchar *)d, (int)w, (int)h, (qsizetype)pitch, f).copy();
}
void audio_cb(int16_t, int16_t) {}
size_t audio_batch_cb(const int16_t *, size_t n) { return n; }
void poll_cb() {}
int16_t input_cb(unsigned, unsigned dev, unsigned, unsigned id) {
    if (dev == RETRO_DEVICE_KEYBOARD && id <= RETROK_LAST) return g_keyDown[id] ? 1 : 0;
    return 0;
}

// 文字 → (RETROK, shift)。X68000 の配列(libretro.c の表の注釈)に合わせる
struct KS { unsigned key; bool shift; };
bool charKey(char c, KS &k) {
    k.shift = false;
    if (c >= 'a' && c <= 'z') { k.key = RETROK_a + (c - 'a'); return true; }
    if (c >= 'A' && c <= 'Z') { k.key = RETROK_a + (c - 'A'); k.shift = true; return true; }
    if (c >= '0' && c <= '9') { k.key = RETROK_0 + (c - '0'); return true; }
    static const char sh1[] = "!\"#$%&'()";            // Shift + 1〜9
    for (int i = 0; sh1[i]; i++) if (c == sh1[i]) { k.key = RETROK_1 + i; k.shift = true; return true; }
    switch (c) {
    case ' ': k.key = RETROK_SPACE; return true;
    case '-': k.key = RETROK_MINUS; return true;
    case '=': k.key = RETROK_MINUS; k.shift = true; return true;
    case '^': k.key = RETROK_EQUALS; return true;
    case '~': k.key = RETROK_EQUALS; k.shift = true; return true;
    case '\\': k.key = RETROK_BACKSLASH; return true;
    case '|': k.key = RETROK_BACKSLASH; k.shift = true; return true;
    case '@': k.key = RETROK_BACKQUOTE; return true;
    case '`': k.key = RETROK_BACKQUOTE; k.shift = true; return true;
    case '[': k.key = RETROK_RIGHTBRACKET; return true;
    case '{': k.key = RETROK_RIGHTBRACKET; k.shift = true; return true;
    case ']': k.key = RETROK_LEFTBRACKET; return true;
    case '}': k.key = RETROK_LEFTBRACKET; k.shift = true; return true;
    case ';': k.key = RETROK_SEMICOLON; return true;
    case '+': k.key = RETROK_SEMICOLON; k.shift = true; return true;
    case ':': k.key = RETROK_QUOTE; return true;
    case '*': k.key = RETROK_QUOTE; k.shift = true; return true;
    case ',': k.key = RETROK_COMMA; return true;
    case '<': k.key = RETROK_COMMA; k.shift = true; return true;
    case '.': k.key = RETROK_PERIOD; return true;
    case '>': k.key = RETROK_PERIOD; k.shift = true; return true;
    case '/': k.key = RETROK_SLASH; return true;
    case '?': k.key = RETROK_SLASH; k.shift = true; return true;
    }
    return false;
}

class Screen : public QWidget {
public:
    QString msg;
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), Qt::black);
        if (!g_img.isNull()) {
            QSize s = g_img.size().scaled(size(), Qt::KeepAspectRatio);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            p.drawImage(QRect(QPoint((width() - s.width()) / 2, (height() - s.height()) / 2), s), g_img);
        }
        if (!msg.isEmpty()) { p.setPen(QColor(0xf0, 0xf0, 0xf0)); p.drawText(rect().adjusted(8, 8, -8, -8), Qt::AlignCenter | Qt::TextWordWrap, msg); }
    }
};

class X68kWidget : public QWidget {
public:
    X68kWidget() {
        setWindowTitle("Human68k");
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 26); v->setSpacing(2);
        scr_ = new Screen;
        scr_->setMinimumHeight(120);
        v->addWidget(scr_, 3);
        auto mk = [&](const QString &t, std::function<void()> fn) {
            auto *b = new QPushButton(t); b->setFocusPolicy(Qt::NoFocus);
            b->setStyleSheet("min-height:26px;padding:0px;");
            QObject::connect(b, &QPushButton::clicked, this, fn); return b;
        };
        auto row = [&](std::vector<std::pair<QString, std::function<void()>>> bs, std::vector<int> st = {}) {
            auto *h = new QHBoxLayout; h->setSpacing(2); h->setContentsMargins(2, 0, 2, 0);
            int i = 0; for (auto &b : bs) { h->addWidget(mk(b.first, b.second), i < (int)st.size() ? st[i] : 1); i++; }
            v->addLayout(h);
        };
        auto key = [this](unsigned k, bool shift = false) { return [this, k, shift] { tap(k, shift); }; };
        row({ {"Esc", key(RETROK_ESCAPE)}, {"BRK", key(RETROK_BREAK)}, {"Ctrl", [this] { ctrl_ = !ctrl_; }}, {"<", key(RETROK_LEFT)}, {"^", key(RETROK_UP)}, {"v", key(RETROK_DOWN)}, {">", key(RETROK_RIGHT)}, {"Del", key(RETROK_DELETE)} });
        std::vector<std::pair<QString, std::function<void()>>> fk;
        for (int i = 0; i < 10; i++) fk.push_back({ QString("F%1").arg(i + 1), key(RETROK_F1 + i) });
        row(fk);
        static const char *abc[3] = { "1234567890", "qwertyuiop", "asdfghjkl" };
        static const char *sym[3] = { "!\"#$%&'()-", "=^\\@[];:+*", ",./<>?{}|~" };
        for (int r = 0; r < 3; r++) {
            auto *h = new QHBoxLayout; h->setSpacing(2); h->setContentsMargins(r == 2 ? 14 : 2, 0, r == 2 ? 14 : 2, 0);
            for (int c = 0; c < (r == 2 ? 9 : 10); c++) {
                auto *b = mk(QString(QChar(abc[r][c])), [this, r, c] { typeKey(r, c); });
                kb_.push_back({ r, c, b }); h->addWidget(b);
            }
            v->addLayout(h);
        }
        {
            auto *h = new QHBoxLayout; h->setSpacing(2); h->setContentsMargins(2, 0, 2, 0);
            shiftB_ = mk(QString::fromUtf8("⇧"), [this] { shiftOn_ = !shiftOn_; refresh(); }); h->addWidget(shiftB_, 3);
            static const char *z = "zxcvbnm";
            for (int c = 0; c < 7; c++) { auto *b = mk(QString(QChar(z[c])), [this, c] { typeKey(3, c); }); kb_.push_back({ 3, c, b }); h->addWidget(b, 2); }
            h->addWidget(mk("BS", key(RETROK_BACKSPACE)), 3);
            v->addLayout(h);
        }
        {
            auto *h = new QHBoxLayout; h->setSpacing(2); h->setContentsMargins(2, 0, 2, 0);
            layerB_ = mk("123", [this] { symOn_ = !symOn_; refresh(); }); h->addWidget(layerB_, 2);
            h->addWidget(mk("Space", key(RETROK_SPACE)), 6);
            h->addWidget(mk("Enter", key(RETROK_RETURN)), 3);
            v->addLayout(h);
        }
        (void)sym;
        setFocusPolicy(Qt::StrongFocus);
        start();
    }
    ~X68kWidget() { if (started_) { retro_unload_game(); retro_deinit(); } }
protected:
    void keyPressEvent(QKeyEvent *e) override {
        if (e->key() == Qt::Key_Home) return QWidget::keyPressEvent(e);
        KS k{ 0, false };
        switch (e->key()) {
        case Qt::Key_Return: case Qt::Key_Enter: k.key = RETROK_RETURN; break;
        case Qt::Key_Backspace: k.key = RETROK_BACKSPACE; break;
        case Qt::Key_Escape: k.key = RETROK_ESCAPE; break;
        case Qt::Key_Up: k.key = RETROK_UP; break; case Qt::Key_Down: k.key = RETROK_DOWN; break;
        case Qt::Key_Left: k.key = RETROK_LEFT; break; case Qt::Key_Right: k.key = RETROK_RIGHT; break;
        case Qt::Key_Delete: k.key = RETROK_DELETE; break; case Qt::Key_Tab: k.key = RETROK_TAB; break;
        default:
            if (e->key() >= Qt::Key_F1 && e->key() <= Qt::Key_F10) { k.key = RETROK_F1 + (e->key() - Qt::Key_F1); break; }
            { QByteArray t = e->text().toLatin1(); if (t.isEmpty() || !charKey(t[0], k)) return; }
        }
        if (k.key) tap(k.key, k.shift);
    }
private:
    struct Kb { int r, c; QPushButton *b; };
    void typeKey(int r, int c) {
        static const char *abc[4] = { "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm" };
        static const char *sym[4] = { "!\"#$%&'()-", "=^\\@[];:+*", ",./<>?{}|~", "_`ABCDE" };
        char ch = symOn_ ? sym[r][c] : abc[r][c];
        if (!symOn_ && shiftOn_ && ch >= 'a' && ch <= 'z') ch = char(ch - 32);
        KS k; if (charKey(ch, k)) tap(k.key, k.shift);
        if (shiftOn_) { shiftOn_ = false; refresh(); }
    }
    void refresh() {
        static const char *abc[4] = { "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm" };
        static const char *sym[4] = { "!\"#$%&'()-", "=^\\@[];:+*", ",./<>?{}|~", "_`ABCDE" };
        for (auto &k : kb_) {
            char ch = symOn_ ? sym[k.r][k.c] : abc[k.r][k.c];
            if (!symOn_ && shiftOn_ && ch >= 'a' && ch <= 'z') ch = char(ch - 32);
            k.b->setText(QString(QChar(ch)));
        }
        layerB_->setText(symOn_ ? "abc" : "123");
    }
    void tap(unsigned key, bool shift) {                  // 何フレームか押して、離す(遅い環境でも取りこぼさないよう 4 フレーム)
        if (shift || shiftOn_) g_hold[RETROK_LSHIFT] = 5;
        if (ctrl_) { g_hold[RETROK_LCTRL] = 5; ctrl_ = false; }
        g_hold[key] = 4;
    }
    void start() {
        g_sys = qgetenv("X68K_SYS"); if (g_sys.isEmpty()) g_sys = "/data/x68k";
        QByteArray disk = qgetenv("X68K_DISK"); if (disk.isEmpty()) disk = g_sys + "/human302.xdf";
        const char *roms[] = { "iplrom.dat", "iplrom30.dat", "iplromco.dat", "iplromxv.dat" };
        bool rom = false; for (auto r : roms) if (QFile::exists(QString::fromUtf8(g_sys + "/keropi/" + r))) rom = true;
        if (!rom || !QFile::exists(QString::fromUtf8(g_sys + "/keropi/cgrom.dat"))) {
            scr_->msg = QString::fromUtf8("ROM が見つかりません。\n%1/keropi に\niplromxv.dat と cgrom.dat を\n置いてください。").arg(QString::fromUtf8(g_sys));
            std::printf("QT x68k no-rom\n"); std::fflush(stdout);
            if (std::getenv("X68K_FRAMES")) QTimer::singleShot(500, qApp, &QApplication::quit);      // 試験: ROM が無ければ、すぐ終える
            return;
        }
        retro_set_environment(env_cb2);
        retro_set_video_refresh(video_cb); retro_set_audio_sample(audio_cb); retro_set_audio_sample_batch(audio_batch_cb);
        retro_set_input_poll(poll_cb); retro_set_input_state(input_cb);
        retro_init();
        struct retro_game_info gi; std::memset(&gi, 0, sizeof gi);
        QByteArray dp = QFile::exists(QString::fromUtf8(disk)) ? disk : QByteArray();
        gi.path = dp.constData();
        if (!retro_load_game(&gi)) { scr_->msg = QString::fromUtf8("エミュレータを始められません。"); std::printf("QT x68k load NG\n"); std::fflush(stdout); retro_deinit(); return; }
        struct retro_system_av_info av; std::memset(&av, 0, sizeof av);
        retro_get_system_av_info(&av);      // 核は、ここで映像・音の準備を整える(ヘッドレスの手本と同じ順)
        std::printf("QT x68k av %ux%u fps=%.1f\n", av.geometry.base_width, av.geometry.base_height, av.timing.fps);
        started_ = true;
        std::printf("QT x68k started disk=%s\n", dp.isEmpty() ? "(none)" : dp.constData()); std::fflush(stdout);
        timer_ = new QTimer(this);
        QObject::connect(timer_, &QTimer::timeout, this, [this] { step(); });
        timer_->start(1);
    }
    void step() {
        std::memset(g_keyDown, 0, sizeof g_keyDown);
        for (auto it = g_hold.begin(); it != g_hold.end();) { g_keyDown[it->first] = true; if (--it->second <= 0) it = g_hold.erase(it); else ++it; }
        retro_run();
        frames_++;
        if (frames_ % 2 == 0) scr_->update();
        if (const char *n = std::getenv("X68K_FRAMES")) {
            if (frames_ >= std::atoi(n)) {
                unsigned long sum = 0; for (int y = 0; y < g_img.height(); y += 7) for (int x = 0; x < g_img.width(); x += 5) sum += g_img.pixel(x, y) & 0xffffff;
                std::printf("QT x68k frame %dx%d sum=%lu frames=%d\n", g_img.width(), g_img.height(), sum, frames_); std::fflush(stdout);
                QApplication::quit();
            }
        }
    }
    Screen *scr_ = nullptr;
    QTimer *timer_ = nullptr;
    std::vector<Kb> kb_;
    QPushButton *shiftB_ = nullptr, *layerB_ = nullptr;
    bool shiftOn_ = false, symOn_ = false, ctrl_ = false, started_ = false;
    int frames_ = 0;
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
    X68kWidget w;
#ifdef TAMAZUSA_FB
    w.showFullScreen();
#else
    w.resize(tzHostSize().width() == 640 ? QSize(480, 400) : tzHostSize()); w.show();
#endif
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
    tzInstallHomeGesture(a);
    return a.exec();
}

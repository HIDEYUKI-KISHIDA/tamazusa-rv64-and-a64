// ホーム画面（Tamazusa）。タイルを指で押すと、そのアプリの名前を /tmp/tz_launch に書いて終わる。
// 起動役 tzlauncher が、それを読んでアプリを動かし、アプリが終わったらこのホーム画面をもう一度出す。
// 見た目は iPhone のホーム画面を手本にした自設計（角丸のアイコン・時計・下のホームバー）。
#include <QApplication>
#include <QDate>
#include <QFile>
#include <QFontDatabase>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QTime>
#include <QTimer>
#include <QWidget>
#include <cstdio>
#include <vector>
#include "../common/tz_home.h"
#include "../common/tz_settings.h"
#include "../common/tz_touch.h"

struct AppTile {
    QString name;       // 表示名
    QString exec;       // 起動するファイル（空なら準備中）
    QColor c1, c2;      // アイコンの色（上・下）
    int glyph;          // 0 人 1 電卓 2 暦 3 チェック 4 メモ 5 時計 6 受話器
};

static const std::vector<AppTile> &tiles() {
    static const std::vector<AppTile> t = {
        { QString::fromUtf8("連絡先"),   "contacts.elf",   QColor(0x5b, 0x9b, 0xf0), QColor(0x2a, 0x62, 0xc8), 0 },
        { QString::fromUtf8("電卓"),     "calculator.elf", QColor(0xff, 0x9f, 0x40), QColor(0xe0, 0x6a, 0x10), 1 },
        { QString::fromUtf8("カレンダー"), "calendar.elf",   QColor(0xf0, 0x60, 0x58), QColor(0xc8, 0x30, 0x30), 2 },
        { QString::fromUtf8("ToDo"),     "todo.elf",       QColor(0x60, 0xc8, 0x78), QColor(0x2a, 0x9a, 0x50), 3 },
        { QString::fromUtf8("メモ"),     "memo.elf",       QColor(0xf5, 0xd0, 0x4a), QColor(0xd8, 0xa8, 0x20), 4 },
        { QString::fromUtf8("時計"),     "clock.elf",             QColor(0x60, 0x60, 0x68), QColor(0x30, 0x30, 0x38), 5 },
        { QString::fromUtf8("電話"),     "dialer.elf",     QColor(0x58, 0xd0, 0x70), QColor(0x20, 0x9a, 0x44), 6 },
        { QString::fromUtf8("設定"),     "settings.elf",   QColor(0x70, 0x78, 0x88), QColor(0x40, 0x48, 0x58), 7 },
        { QString::fromUtf8("T88-BASIC"), "t88basic.elf",  QColor(0xc8, 0x18, 0x68), QColor(0xc8, 0x18, 0x68), 8 },
        { QString::fromUtf8("Human68k"), "x68k.elf",       QColor(0x00, 0xa2, 0xe8), QColor(0x00, 0xa2, 0xe8), 9 },
    };
    return t;
}

class HomeWidget : public QWidget {
public:
    HomeWidget() {
        auto *t = new QTimer(this);
        connect_timer(t);
        t->start(10000);
    }
    QRect tileRect(int i) const {
        const int n = (int)tiles().size();
        int cols = width() >= 560 ? 6 : (width() >= 360 ? 4 : 3);
        int s = icon();
        int gap = (width() - cols * s) / (cols + 1);
        int col = i % cols, row = i / cols;
        int x = gap + col * (s + gap);
        int y = 70 + row * (s + 46);
        (void)n;
        return QRect(x, y, s, s);
    }
    int icon() const { return width() >= 560 ? 72 : 64; }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient g(0, 0, 0, height());
        g.setColorAt(0, QColor(0x14, 0x2a, 0x55)); g.setColorAt(1, QColor(0x2a, 0x7a, 0x8a));
        p.fillRect(rect(), g);
        // ステータスバー
        QFont f = font(); f.setPointSize(11); p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(QRect(10, 4, width() / 3, 22), Qt::AlignLeft | Qt::AlignVCenter, "Tamazusa");
        p.drawText(QRect(0, 4, width(), 22), Qt::AlignHCenter | Qt::AlignVCenter, tzs::timeText(tzs::timeNow()));
        QDate d = tzs::today();
        static const char *wd[] = { "月", "火", "水", "木", "金", "土", "日" };
        QString ds = QString::fromUtf8("%1月%2日(%3)").arg(d.month()).arg(d.day()).arg(QString::fromUtf8(wd[(d.dayOfWeek() + 6) % 7]));
        p.drawText(QRect(width() * 2 / 3 - 10, 4, width() / 3, 22), Qt::AlignRight | Qt::AlignVCenter, ds);
        // アイコン
        QFont lf = font(); lf.setPointSize(10); p.setFont(lf);
        for (int i = 0; i < (int)tiles().size(); i++) {
            const AppTile &t = tiles()[i];
            QRect r = tileRect(i);
            bool live = !t.exec.isEmpty();
            QRect rr = (down_ == i) ? r.adjusted(3, 3, -3, -3) : r;
            const QPixmap &ic = iconOf(t.glyph);
            if (!ic.isNull()) {                                   // KDE の既存アイコン(icons/ICON-LICENSES.txt)
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                p.setOpacity(live ? 1.0 : 0.4);
                p.drawPixmap(rr, ic);
                p.setOpacity(1.0);
            } else {
                QLinearGradient ig(0, r.top(), 0, r.bottom());
                ig.setColorAt(0, live ? t.c1 : t.c1.darker(220)); ig.setColorAt(1, live ? t.c2 : t.c2.darker(220));
                p.setPen(Qt::NoPen); p.setBrush(ig);
                p.drawRoundedRect(rr, rr.width() * 0.22, rr.width() * 0.22);
                drawGlyph(p, rr, t.glyph, live);
            }
            p.setPen(live ? Qt::white : QColor(255, 255, 255, 110));
            p.drawText(QRect(r.left() - 12, r.bottom() + 4, r.width() + 24, 20), Qt::AlignHCenter | Qt::AlignTop, t.name);
        }
        // ホームバー
        p.setPen(Qt::NoPen); p.setBrush(QColor(255, 255, 255, 200));
        p.drawRoundedRect(QRect(width() / 2 - 60, height() - 10, 120, 5), 2.5, 2.5);
    }
    void mousePressEvent(QMouseEvent *e) override { down_ = hit(e->position().toPoint()); update(); }
    void mouseReleaseEvent(QMouseEvent *e) override {
        int up = hit(e->position().toPoint());
        int d = down_; down_ = -1; update();
        if (d >= 0 && d == up && !tiles()[d].exec.isEmpty()) launch(tiles()[d].exec);
    }
    void keyPressEvent(QKeyEvent *e) override {
#ifdef TAMAZUSA_FB
        if (e->key() == Qt::Key_Q) QApplication::quit();      // 試験用: 起動役ごと終える
#else
        (void)e;
#endif
    }
private:
    void connect_timer(QTimer *t) { QObject::connect(t, &QTimer::timeout, this, [this] { update(); }); }
    int hit(QPoint pt) const {
        for (int i = 0; i < (int)tiles().size(); i++) if (tileRect(i).adjusted(-6, -6, 6, 26).contains(pt)) return i;
        return -1;
    }
    void launch(const QString &exec) {
        const bool resident = std::getenv("TZ_RESIDENT") != nullptr;      // 起動役が、ホームを裏に残したまま、アプリを重ねて動かす
        if (resident && (QFile::exists(launchFile()) || QFile::exists(runningFile()))) return;   // 起動中・動作中に、重ねて押されても無視する
        QFile f(launchFile());
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { f.write(exec.toUtf8()); f.write("\n"); f.close(); }
        if (!resident) QApplication::quit();
    }
    static QString runningFile() {
        const char *e = std::getenv("TZ_RUNNING_FILE");
        return e ? QString::fromUtf8(e) : QString("/tmp/tz_running");
    }
    static QString launchFile() {
        const char *e = std::getenv("TZ_LAUNCH_FILE");
        return e ? QString::fromUtf8(e) : QString("/tmp/tz_launch");
    }
    static const QPixmap &iconOf(int g) {
        static const char *names[10] = { "contacts", "calc", "calendar", "todo", "memo", "clock", "phone", "settings", "t88basic", "x68k" };
        static QPixmap cache[10];
        static bool loaded[10] = { false, false, false, false, false, false, false, false, false, false };
        if (g < 0 || g > 9) { static QPixmap none; return none; }
        if (!loaded[g]) { cache[g] = QPixmap(QString(":/icons/%1.png").arg(names[g])); loaded[g] = true; }
        return cache[g];
    }
    static void drawGlyph(QPainter &p, const QRect &r, int g, bool live) {
        QColor w(255, 255, 255, live ? 255 : 120);
        p.setPen(Qt::NoPen); p.setBrush(w);
        int cx = r.center().x(), cy = r.center().y(), u = r.width() / 10;
        switch (g) {
        case 0: p.drawEllipse(QPoint(cx, cy - 2 * u), 2 * u, 2 * u); p.drawRoundedRect(QRect(cx - 3 * u, cy + u, 6 * u, 3 * u), u, u); break;
        case 1: for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) p.drawRoundedRect(QRect(cx - 4 * u + a * 3 * u, cy - 4 * u + b * 3 * u, 2 * u, 2 * u), 0.5 * u, 0.5 * u); break;
        case 2: p.drawRoundedRect(QRect(cx - 4 * u, cy - 3 * u, 8 * u, 7 * u), u, u); p.setBrush(QColor(0xc8, 0x30, 0x30, live ? 255 : 120)); p.drawRect(QRect(cx - 4 * u, cy - 3 * u, 8 * u, 2 * u)); break;
        case 3: { QPen pen(w, 1.4 * u); pen.setCapStyle(Qt::RoundCap); p.setPen(pen); p.drawLine(cx - 3 * u, cy, cx - u, cy + 2 * u); p.drawLine(cx - u, cy + 2 * u, cx + 3 * u, cy - 3 * u); break; }
        case 4: p.drawRoundedRect(QRect(cx - 3 * u, cy - 4 * u, 6 * u, 8 * u), u, u); break;
        case 6: {                                   // 受話器: 世界共通の受話器の形(左上が耳、右下が口。両端のふくらみは耳と口に当てる側)
            auto P = [&](double x, double y) { return QPointF(cx + (x - 245) * (10.4 * u / 315.0), cy + (y - 253) * (10.4 * u / 315.0)); };
            QPainterPath h;
            h.moveTo(P(92, 150));
            h.cubicTo(P(100, 118), P(125, 95), P(155, 97));
            h.cubicTo(P(175, 98), P(190, 115), P(192, 140));
            h.cubicTo(P(190, 165), P(172, 185), P(178, 215));
            h.cubicTo(P(190, 250), P(240, 300), P(275, 322));
            h.cubicTo(P(290, 320), P(292, 305), P(310, 302));
            h.cubicTo(P(340, 295), P(380, 320), P(395, 345));
            h.cubicTo(P(405, 365), P(405, 390), P(385, 405));
            h.cubicTo(P(375, 415), P(360, 414), P(345, 408));
            h.cubicTo(P(260, 370), P(140, 280), P(98, 185));
            h.cubicTo(P(92, 165), P(90, 155), P(92, 150));
            h.closeSubpath();
            p.setPen(Qt::NoPen); p.setBrush(w); p.drawPath(h);
            break; }
        case 5: { QPen pen(w, 1.2 * u); p.setPen(pen); p.setBrush(Qt::NoBrush); p.drawEllipse(QPoint(cx, cy), 4 * u, 4 * u); p.drawLine(cx, cy, cx, cy - 3 * u); p.drawLine(cx, cy, cx + 2 * u, cy); break; }
        }
    }
    int down_ = -1;
};

int main(int argc, char **argv) {
    QApplication a(argc, argv);
    tzApplyTouch(a);
#ifdef TAMAZUSA_FB
    int id = QFontDatabase::addApplicationFont("/ipag.ttf");
    QStringList fl = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (!fl.isEmpty()) a.setFont(QFont(fl.at(0), 11));
#endif
    HomeWidget w;
#ifdef TAMAZUSA_FB
    w.setWindowTitle("Tamazusa Home");   // 合成役 tzcomp が、ホームの窓を見分けるための名前
    w.showFullScreen();
    QTimer::singleShot(600, [&w] {
        for (int i = 0; i < (int)tiles().size(); i++) {
            if (tiles()[i].exec.isEmpty()) continue;
            QPoint c = w.tileRect(i).center();
            std::printf("QT btn %s %d %d\n", tiles()[i].name.toUtf8().constData(), c.x(), c.y());
        }
        std::printf("QT home ready\n"); std::fflush(stdout);
    });
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
#else
    w.resize(tzHostSize()); w.show();
#endif
    return a.exec();
}

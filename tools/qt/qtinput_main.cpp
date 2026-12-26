#include <QApplication>
#include <QWidget>
#include <QPainter>
#include <QTimer>
#include <QKeyEvent>
#include <QMouseEvent>
#include <cstdio>
class W : public QWidget {
public:
    int keys = 0, presses = 0, moves = 0;
    void check() { if (keys && presses) QTimer::singleShot(300, qApp, &QApplication::quit); }
protected:
    void paintEvent(QPaintEvent *) override { QPainter p(this); p.fillRect(rect(), QColor(0x30, 0x30, 0x30)); }
    void keyPressEvent(QKeyEvent *e) override { std::printf("QT key=%d text=%s\n", e->key(), qPrintable(e->text())); std::fflush(stdout); keys++; check(); }
    void mousePressEvent(QMouseEvent *e) override { std::printf("QT mouse press x=%d y=%d btn=%d\n", (int)e->position().x(), (int)e->position().y(), (int)e->button()); std::fflush(stdout); presses++; check(); }
    void mouseMoveEvent(QMouseEvent *e) override { moves++; (void)e; }
};
int main(int argc, char **argv) {
    QApplication a(argc, argv);
    W w;
    w.setMouseTracking(true);
    w.showFullScreen();
    w.activateWindow();
    w.setFocus();
    QTimer::singleShot(400, [] { std::printf("QT input ready\n"); std::fflush(stdout); });
    QTimer::singleShot(8000, &a, &QApplication::quit);
    int r = a.exec();
    std::printf("QT input done keys=%d presses=%d moves=%d\n", w.keys, w.presses, w.moves);
    return r;
}

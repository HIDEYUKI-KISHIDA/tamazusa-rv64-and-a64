#include <QApplication>
#include <QWidget>
#include <QPainter>
#include <QTimer>
#include <QFontDatabase>
#include <QFontMetrics>
#include <cstdio>
static QString fam;
class W : public QWidget {
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(0x20, 0x40, 0xc0));
        p.fillRect(QRect(10, 10, 100, 60), QColor(0xf0, 0x80, 0x10));
        p.setPen(QColor(255, 255, 255));
        p.drawLine(0, 0, width() - 1, height() - 1);
        QFont f(fam, 28);
        p.setFont(f);
        p.drawText(QRect(10, 300, 400, 60), Qt::AlignLeft | Qt::AlignVCenter, QString::fromUtf8("日本語 Qt 玉梓"));
    }
};
int main(int argc, char **argv) {
    QApplication a(argc, argv);
    std::printf("QT platform=%s\n", qPrintable(QGuiApplication::platformName()));
    int id = QFontDatabase::addApplicationFont("/ipag.ttf");
    QStringList fl = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (!fl.isEmpty()) fam = fl.at(0);
    std::printf("QT font id=%d family=%s\n", id, qPrintable(fam));
    if (!fam.isEmpty()) {
        std::printf("QT s1\n"); std::fflush(stdout);
        QFontMetrics fm{QFont(fam, 28)};
        std::printf("QT s2\n"); std::fflush(stdout);
        int g = (int)fm.inFontUcs4(0x65e5);
        std::printf("QT s3 g=%d\n", g); std::fflush(stdout);
        int wd = fm.horizontalAdvance(QString::fromUtf8("日本語"));
        std::printf("QT glyph ja=%d width=%d\n", g, wd);
    }
    W w;
    w.showFullScreen();
    QTimer::singleShot(1500, &a, &QApplication::quit);
    int r = a.exec();
    std::printf("QT done r=%d\n", r);
    return r;
}

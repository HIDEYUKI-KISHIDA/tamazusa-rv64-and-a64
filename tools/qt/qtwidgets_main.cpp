#include <QApplication>
#include <QWidget>
#include <QLabel>
#include <QPushButton>
#include <QFontDatabase>
#include <QTimer>
#include <cstdio>
int main(int argc, char **argv) {
    QApplication a(argc, argv);
    int id = QFontDatabase::addApplicationFont("/ipag.ttf");
    QStringList fl = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (!fl.isEmpty()) a.setFont(QFont(fl.at(0), 20));
    QWidget w;
    w.setStyleSheet("");
    QLabel title(QString::fromUtf8("玉梓 ボタン試験"), &w);
    title.setGeometry(20, 20, 400, 50);
    QPushButton btn(QString::fromUtf8("押す"), &w);
    btn.setGeometry(100, 100, 200, 60);
    QLabel cnt(QString::fromUtf8("押した回数: 0"), &w);
    cnt.setGeometry(20, 200, 400, 50);
    int n = 0;
    QObject::connect(&btn, &QPushButton::clicked, [&] {
        n++;
        cnt.setText(QString::fromUtf8("押した回数: %1").arg(n));
        std::printf("QT clicked n=%d label=%s\n", n, qPrintable(cnt.text())); std::fflush(stdout);
        QTimer::singleShot(400, qApp, &QApplication::quit);
    });
    w.showFullScreen();
    QTimer::singleShot(500, [] { std::printf("QT widgets ready\n"); std::fflush(stdout); });
    QTimer::singleShot(10000, &a, &QApplication::quit);
    int r = a.exec();
    std::printf("QT widgets done n=%d\n", n);
    return r;
}

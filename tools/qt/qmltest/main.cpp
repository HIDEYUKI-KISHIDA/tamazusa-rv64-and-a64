// QML の試験: ソフトウェア描画の Qt Quick が Tamazusa で動くか（ドックとウィジェットのひな形を出す）
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QUrl>
#include <QTimer>
#include <cstdio>

int main(int argc, char **argv)
{
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);   // OpenGL なし
    QGuiApplication app(argc, argv);
    QQmlApplicationEngine engine;
    engine.load(QUrl(QStringLiteral("qrc:/TzShell/Main.qml")));   // Qt 6.4 には loadFromModule がない
    if (engine.rootObjects().isEmpty()) {
        std::printf("QT qml load failed\n");
        std::fflush(stdout);
        return 1;
    }
    std::printf("QT qml platform=%s\n", qPrintable(QGuiApplication::platformName()));
    std::fflush(stdout);
    auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (w) {
        QObject::connect(w, &QQuickWindow::frameSwapped, w, [] {
            static bool once = false;
            if (!once) {
                once = true;
                std::printf("QT qml frame\n");
                std::fflush(stdout);
            }
        });
    }
    QTimer::singleShot(8000, &app, &QCoreApplication::quit);      // 試験用: 8 秒で終わる
    int r = app.exec();
    std::printf("QT qml done r=%d\n", r);
    std::fflush(stdout);
    return r;
}

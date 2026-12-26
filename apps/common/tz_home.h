// tz_home.h — どのアプリからでも「ホームへ戻る」ための操作（自設計。見た目の手本は iPhone の下端スワイプ）。
//   画面の下端から上へ 40 px 以上なぞって離す、または Home キー → アプリを終える。
//   終えると、起動役（tzlauncher）がホーム画面を出し直す。
#pragma once
#include <QApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QObject>
#include <QScreen>
#include <QSocketNotifier>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#include <cstdlib>

class TzHomeGesture : public QObject {
public:
    explicit TzHomeGesture(QObject *p) : QObject(p) {}
    bool eventFilter(QObject *, QEvent *e) override {
        switch (e->type()) {
        case QEvent::MouseButtonPress: {
            auto *m = static_cast<QMouseEvent *>(e);
            int h = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->geometry().height() : 400;
            armed_ = m->globalPosition().y() >= h - 28;
            y0_ = m->globalPosition().y();
            break;
        }
        case QEvent::MouseButtonRelease: {
            auto *m = static_cast<QMouseEvent *>(e);
            if (armed_ && y0_ - m->globalPosition().y() >= 40) QCoreApplication::quit();
            armed_ = false;
            break;
        }
        case QEvent::KeyPress:
            if (static_cast<QKeyEvent *>(e)->key() == Qt::Key_Home) QCoreApplication::quit();
            break;
        default: break;
        }
        return false;
    }
private:
    bool armed_ = false;
    double y0_ = 0;
};

// 外から SIGTERM が来たら、きれいに終える(起動役がアラームを鳴らすために、いまのアプリを閉じるときの合図)。
// シグナルの中では書くだけにして、Qt の側で quit する(自設計。シグナルの中で Qt を呼ばないための定番の形)。
static int g_tzTermFd[2] = { -1, -1 };
inline void tzTermHandler(int) { char c = 1; ssize_t r = ::write(g_tzTermFd[1], &c, 1); (void)r; }
inline void tzInstallTermHandler(QApplication &a) {
    if (::pipe(g_tzTermFd) != 0) return;
    ::fcntl(g_tzTermFd[0], F_SETFL, O_NONBLOCK); ::fcntl(g_tzTermFd[1], F_SETFL, O_NONBLOCK);
    struct sigaction sa; sa.sa_handler = tzTermHandler; sigemptyset(&sa.sa_mask); sa.sa_flags = 0;
    ::sigaction(SIGTERM, &sa, nullptr);
    auto *n = new QSocketNotifier(g_tzTermFd[0], QSocketNotifier::Read, &a);
    QObject::connect(n, &QSocketNotifier::activated, &a, [] { char c; ssize_t r = ::read(g_tzTermFd[0], &c, 1); (void)r; QCoreApplication::quit(); });
}

inline void tzInstallHomeGesture(QApplication &a) { a.installEventFilter(new TzHomeGesture(&a)); tzInstallTermHandler(a); }

// 試験用: 環境変数 QT_APP_TIMEOUT_MS があれば、その時間で終える（既定は終えない）
inline int tzAppTimeoutMs() {
    const char *e = std::getenv("QT_APP_TIMEOUT_MS");
    return e ? std::atoi(e) : 0;
}

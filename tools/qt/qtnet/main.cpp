#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslSocket>
#include <QTimer>
#include <cstdio>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    std::printf("NET ssl=%d backends=%s\n", (int)QSslSocket::supportsSsl(), qPrintable(QSslSocket::availableBackends().join(",")));
    std::fflush(stdout);
    QNetworkAccessManager nam;
    QNetworkRequest rq(QUrl(argc > 1 ? argv[1] : "https://api.met.no/weatherapi/locationforecast/2.0/compact?lat=34.68&lon=135.80"));
    rq.setHeader(QNetworkRequest::UserAgentHeader, "TamazusaWeather/0.1 (test)");
    QNetworkReply *r = nam.get(rq);
    QObject::connect(r, &QNetworkReply::finished, [&] {
        std::printf("NET done err=%d status=%d bytes=%lld\n", (int)r->error(),
                    r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), (long long)r->bytesAvailable());
        std::printf("NET msg=%s\n", qPrintable(r->errorString()));
        std::fflush(stdout);
        app.quit();
    });
    QTimer::singleShot(20000, &app, [&] { std::printf("NET timeout\n"); std::fflush(stdout); app.quit(); });
    return app.exec();
}

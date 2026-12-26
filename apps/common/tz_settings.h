// tz_settings.h — 設定(key=value の行)の読み書きと、設定のタイムゾーンで見たいまの時刻(自設計)
//   仕様は x86_64 版の docs/internal/SETTINGS_MIN10_FIELDS.ja.md(キー名 timeZone・timeHour24・uiLanguage はそのまま使う)。
//   保存先: 環境変数 TZ_SETTINGS_FILE(試験用)、無ければ /data/settings、書けなければ /tmp/settings。
//   タイムゾーンは「固定の時差」の表から選ぶ(夏時間のない地域だけ。夏時間は未対応)。Qt の地域時刻は使わず、世界時に時差を足す。
#pragma once
#include <QString>
#include <QFile>
#include <QDir>
#include <QDate>
#include <QTime>
#include <QDateTime>
#include <QByteArray>
#include <QStringList>
#include <cstdlib>

namespace tzs {

struct Zone { const char *id; const char *ja; int minutes; };

inline const Zone *zones(int *n) {
    static const Zone z[] = {
        { "Asia/Tokyo",         "日本",          540 },
        { "Asia/Seoul",         "韓国",        540 },
        { "Asia/Shanghai",      "中国",          480 },
        { "Asia/Taipei",        "台湾",          480 },
        { "Asia/Manila",        "フィリピン",  480 },
        { "Asia/Ho_Chi_Minh",   "ベトナム", 420 },
        { "Asia/Jakarta",       "インドネシア", 420 },
        { "Asia/Yangon",        "ミャンマー", 390 },
        { "Asia/Kathmandu",     "ネパール", 345 },
        { "Asia/Colombo",       "スリランカ", 330 },
        { "America/Sao_Paulo",  "ブラジル", -180 },
        { "UTC",                "UTC(世界時)",       0 },
    };
    *n = (int)(sizeof z / sizeof z[0]);
    return z;
}

inline QString path() {
    if (const char *e = std::getenv("TZ_SETTINGS_FILE")) return QString::fromUtf8(e);
    QFile probe("/data/.settings_probe");
    if (probe.open(QIODevice::WriteOnly)) { probe.close(); probe.remove(); return "/data/settings"; }
    return "/tmp/settings";
}

inline QString get(const QString &key, const QString &def) {
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly)) return def;
    const QList<QByteArray> lines = f.readAll().split('\n');
    const QByteArray k = key.toUtf8() + "=";
    for (const QByteArray &ln : lines) if (ln.startsWith(k)) return QString::fromUtf8(ln.mid(k.size()).trimmed());
    return def;
}

// key の行だけ書き換える(ほかの行はそのまま)。書けたら true
inline bool set(const QString &key, const QString &val) {
    QList<QByteArray> out;
    { QFile f(path()); if (f.open(QIODevice::ReadOnly)) out = f.readAll().split('\n'); }
    const QByteArray k = key.toUtf8() + "=", line = k + val.toUtf8();
    bool done = false;
    for (QByteArray &ln : out) if (ln.startsWith(k)) { ln = line; done = true; }
    if (!done) { while (!out.isEmpty() && out.last().isEmpty()) out.removeLast(); out.append(line); }
    while (!out.isEmpty() && out.last().isEmpty()) out.removeLast();
    QFile f(path());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(out.join('\n') + "\n");
    return true;
}

// いまの時差(分)。設定の読み直しは 2 秒に 1 回まで。設定が無い・知らない名前なら日本(+9 時間)
inline int offsetMinutes() {
    static qint64 last = -100000; static int cached = 540;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - last < 2000) return cached;
    last = now;
    const QString id = get("timeZone", "Asia/Tokyo");
    int n; const Zone *z = zones(&n);
    cached = 540;
    for (int i = 0; i < n; i++) if (id == z[i].id) cached = z[i].minutes;
    return cached;
}

// 設定のタイムゾーンで見たいまの時刻(Qt::UTC の印のまま、値だけが現地の値)
inline QDateTime nowLocal() { return QDateTime::currentDateTimeUtc().addSecs(offsetMinutes() * 60); }
inline QDate today() { return nowLocal().date(); }
inline QTime timeNow() { return nowLocal().time(); }

inline bool hour24() { return get("timeHour24", "1") != "0"; }
inline QString timeText(const QTime &t) { return hour24() ? t.toString("HH:mm") : t.toString("AP h:mm"); }

}  // namespace tzs

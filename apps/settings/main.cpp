// 設定(Tamazusa)。11 カテゴリ(クラウドの案「Tamazusa 設定アプリ 最初の画面」の並びとアイコン) > 節 > 項目の三層。
// 手本: 案の11カテゴリ(固定)と、x86_64 版の仕様(キー名・反映の区分)。一覧の「地域」「壁紙」「文字の大きさ」は話し合って足した(自設計)。
// 画面は自設計(x86_64 版はビットマップ描画の机の中なので、コードは使えない)。まだ効かない節は、消さずに「未対応」と出す(仕様の決まり)。
// いま動くもの: システム > 日付と時刻(タイムゾーン、24 時間表示)、システム > 言語(保存のみ)、システム > 情報(表示のみ)。
// 保存: apps/common/tz_settings.h(key=value の行。ホーム・時計・カレンダー・ToDo・アラームがタイムゾーンを読む)。
#include <QApplication>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QPushButton>
#include <QLabel>
#include <QFont>
#include <QPixmap>
#include <QIcon>
#include <QFontDatabase>
#include <QTimer>
#include <vector>
#include <functional>
#include <cstdio>
#include "../common/tz_home.h"
#include "../common/tz_settings.h"
#include "../common/tz_touch.h"

namespace {
// live: 0 まだ使えない、1 端末情報(表示のみ)、2 日付と時刻、3 表示言語(保存のみ)
struct Sec { const char *name; int live; };
struct Cat { const char *name; const char *icon; std::vector<Sec> secs; };
const std::vector<Cat> &cats() {
    static const std::vector<Cat> c = {
        { "ネットワーク", "network", { {"Wi-Fi",0}, {"モバイル通信",0}, {"SIM",0}, {"Bluetooth",0}, {"NFC",0}, {"テザリング",0}, {"VPN",0} } },
        { "アカウント", "account", { {"Tamazusa ID",0}, {"外部アカウント同期",0}, {"クラウド・バックアップ",0} } },
        { "画面", "display", { {"明るさ",0}, {"ダークモード・伝統色テーマ",0}, {"壁紙",0}, {"文字の大きさ・スケーリング(DPI)",0}, {"リフレッシュレート",0}, {"スリープ",0} } },
        { "音", "sound", { {"音量ミキサー",0}, {"出力先切替(Bluetooth・USB Audio)",0}, {"サウンドテーマ",0}, {"バイブレーション",0} } },
        { "バッテリー", "battery", { {"状態・ヘルス",0}, {"電源プロファイル",0}, {"アプリ別電力制御",0}, {"充電上限",0} } },
        { "ストレージ", "storage", { {"使用量の内訳",0}, {"キャッシュ削除",0}, {"SD・USB外部ストレージ",0}, {"メモリ・zRAM",0} } },
        { "アプリ", "apps", { {"アプリ管理・強制停止",0}, {"通知設定",0}, {"デフォルトアプリ",0}, {"アプリ別権限",0} } },
        { "プライバシーとセキュリティ", "privacy", { {"画面ロック",0}, {"生体認証",0}, {"暗号化",0}, {"位置情報",0}, {"権限管理",0}, {"緊急情報",0} } },
        { "言語と地域", "language", { {"表示言語",3}, {"地域(日付の表記・週の始まり)",0}, {"キーボード・IME",0}, {"音声入力",0} } },
        { "アクセシビリティ", "access", { {"視覚",0}, {"聴覚",0}, {"操作サポート",0} } },
        { "一般", "general", { {"日付と時刻",2}, {"接続デバイス・USB",0}, {"システム更新・ロールバック",0}, {"端末情報",1}, {"開発者向け",0}, {"リセット",0} } },
    };
    return c;
}
QString U(const char *s) { return QString::fromUtf8(s); }
}  // namespace

class SettingsWidget : public QWidget {
public:
    SettingsWidget() {
        setWindowTitle(U("設定"));
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(8, 8, 8, 26);
        auto *h = new QHBoxLayout;
        back_ = new QPushButton(U("< 戻る"));
        back_->setObjectName("BACK");
        back_->setMinimumHeight(40);
        connect(back_, &QPushButton::clicked, this, [this]{ goBack(); });
        title_ = new QLabel;
        QFont tf = title_->font(); tf.setPointSize(15); tf.setBold(true); title_->setFont(tf);
        h->addWidget(back_);
        h->addWidget(title_, 1);
        v->addLayout(h);
        body_ = new QVBoxLayout;
        body_->setSpacing(2);
        v->addLayout(body_, 1);
        note_ = new QLabel;
        note_->setWordWrap(true);
        note_->setStyleSheet("color:#666;");
        v->addWidget(note_);
        tick_ = new QTimer(this);
        connect(tick_, &QTimer::timeout, this, [this]{ if (level_ == 2 && curLive() == 2) refreshClock(); });
        tick_->start(1000);
        showCats();
    }
    // 画面の確認と試験のため、押せるボタンの位置を出す("QT btn <名前または文字> x y")
    void setReady() { ready_ = true; }
    void announce(const char *page) {
        if (!ready_) { QTimer::singleShot(500, this, [this, page]{ announce(page); }); return; }   // 全画面になる前の大きさでは位置を出さない
        layout()->activate();
        std::printf("QT win %d %d\n", width(), height());
        for (QPushButton *b : findChildren<QPushButton *>()) {
            if (!b->isVisible()) continue;
            QPoint c = b->mapTo(this, b->rect().center());
            std::printf("QT btn %s %d %d\n", (b->objectName().isEmpty() ? b->text() : b->objectName()).toUtf8().constData(), c.x(), c.y());
            if (b->height() > 0) std::printf("QT geo %s h=%d en=%d\n", b->objectName().toUtf8().constData(), b->height(), (int)b->isEnabled());
        }
        std::printf("QT page %s ready\n", page); std::fflush(stdout);
    }
private:
    QPushButton *row(const QString &text, const QString &name, std::function<void()> fn, bool enabled = true, int h = 26) {
        auto *b = new QPushButton(text);
        b->setObjectName(name);
        b->setMinimumHeight(h);
        b->setMaximumHeight(56);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);   // 画面の高さに合わせて広がる(小さい画面でも最後の行まで入る)
        b->setEnabled(enabled);
        b->setStyleSheet("text-align:left;padding-left:12px;min-height:26px;");
        connect(b, &QPushButton::clicked, this, [fn]{ fn(); });
        body_->addWidget(b);
        return b;
    }
    static void dropLayout(QLayout *l) {
        while (QLayoutItem *it = l->takeAt(0)) {
            if (QWidget *w = it->widget()) { w->hide(); w->deleteLater(); }
            if (QLayout *c = it->layout()) { dropLayout(c); c->deleteLater(); }
            delete it;
        }
    }
    void clearBody() {
        dropLayout(body_);
        clockL_ = nullptr;
        zoneBtns_.clear();
    }
    void goBack() { if (level_ == 2) showSecs(); else if (level_ == 1) showCats(); }
    void showCats() {
        level_ = 0; clearBody(); back_->setVisible(false);
        title_->setText(U("設定"));
        for (int i = 0; i < (int)cats().size(); i++) {
            QPushButton *b = row(U(cats()[i].name), "C" + QString::number(i + 1), [this, i]{ cat_ = i; showSecs(); });
            QPixmap pm(QString(":/cat/%1.png").arg(cats()[i].icon));
            if (!pm.isNull()) { b->setIcon(QIcon(pm)); b->setIconSize(QSize(22, 22)); }
        }
        setNote(QString());
        QTimer::singleShot(1000, this, [this]{ announce("cats"); });
    }
    int liveOf(int cat, int sec) const { return cats()[cat].secs[sec].live; }
    int curLive() const { return liveOf(cat_, sec_); }
    void setNote(const QString &t) { note_->setText(t); note_->setVisible(!t.isEmpty()); }
    void showSecs() {
        level_ = 1; clearBody(); back_->setVisible(true);
        title_->setText(U(cats()[cat_].name));
        const auto &s = cats()[cat_].secs;
        for (int i = 0; i < (int)s.size(); i++) {
            const bool ok = liveOf(cat_, i) != 0;
            row(U(s[i].name) + (ok ? U("  >") : U("   (未対応)")), "S" + QString::number(i + 1), [this, i]{ sec_ = i; showDetail(); }, ok);
        }
        body_->addStretch(1);
        setNote(cat_ == 10 || cat_ == 8 ? U("(未対応)と書いた項目は、まだ使えません。") : U("この分類は、この版ではまだ使えません。"));
        QTimer::singleShot(1000, this, [this]{ announce("secs"); });
    }
    void showDetail() {
        level_ = 2; clearBody(); back_->setVisible(true);
        title_->setText(U(cats()[cat_].secs[sec_].name));
        setNote(QString());
        const int lv = curLive();
        if (lv == 1) detailInfo();
        else if (lv == 2) detailTime();
        else detailLang();
        QTimer::singleShot(1000, this, [this]{ announce("detail"); });
    }
    void infoLine(const QString &k, const QString &v) {
        auto *l = new QLabel(k + U("    ") + v);
        l->setMinimumHeight(34);
        body_->addWidget(l);
    }
    void detailInfo() {
        infoLine(U("OS"), "Tamazusa (AArch64)");
        infoLine(U("画面"), U("Wayland クライアント"));
        infoLine(U("設定の保存先"), tzs::path());
        body_->addStretch(1);
        setNote(U("表示のみです。"));
    }
    void markZones() {
        const QString cur = tzs::get("timeZone", "Asia/Tokyo");
        int n; const tzs::Zone *z = tzs::zones(&n);
        for (int i = 0; i < n && i < (int)zoneBtns_.size(); i++) zoneBtns_[i]->setText((cur == z[i].id ? U("✓ ") : U("   ")) + U(z[i].ja));
    }
    static QString zoneLabel(const tzs::Zone &z) {
        const int m = z.minutes, a = m < 0 ? -m : m;
        return U(z.ja) + QString("  UTC%1%2:%3").arg(m < 0 ? "-" : "+").arg(a / 60).arg(a % 60, 2, 10, QChar('0'));
    }
    void refreshClock() {
        if (!clockL_) return;
        const QString cur = tzs::get("timeZone", "Asia/Tokyo");
        int n; const tzs::Zone *z = tzs::zones(&n); int mins = 540;
        for (int i = 0; i < n; i++) if (cur == z[i].id) mins = z[i].minutes;
        const QDateTime t = QDateTime::currentDateTimeUtc().addSecs(mins * 60);
        const int a = mins < 0 ? -mins : mins;
        clockL_->setText(U("いま  ") + t.toString("yyyy-MM-dd HH:mm:ss") + QString("  (UTC%1%2:%3)").arg(mins < 0 ? "-" : "+").arg(a / 60).arg(a % 60, 2, 10, QChar('0')));
    }
    void detailTime() {
        clockL_ = new QLabel;
        clockL_->setMinimumHeight(30);
        body_->addWidget(clockL_);
        refreshClock();
        hour_ = row(QString(), "H1", [this]{ tzs::set("timeHour24", tzs::get("timeHour24", "1") == "0" ? "1" : "0"); std::printf("QT set timeHour24=%s\n", tzs::get("timeHour24", "1").toUtf8().constData()); std::fflush(stdout); markHour(); }, true, 34);
        markHour();
        int n; const tzs::Zone *z = tzs::zones(&n);
        auto *grid = new QGridLayout;
        grid->setSpacing(4);
        for (int i = 0; i < n; i++) {
            const QString id = U(z[i].id);
            auto *b = new QPushButton;
            b->setObjectName("Z" + QString::number(i));
            b->setMinimumHeight(34);
            b->setStyleSheet("text-align:left;padding-left:6px;");
            connect(b, &QPushButton::clicked, this, [this, id]{
                tzs::set("timeZone", id);
                std::printf("QT set timeZone=%s\n", id.toUtf8().constData()); std::fflush(stdout);
                markZones(); refreshClock();
            });
            grid->addWidget(b, i / 2, i % 2);
            zoneBtns_.push_back(b);
        }
        body_->addLayout(grid);
        body_->addStretch(1);
        markZones();
        setNote(U("夏時間のない地域だけです(夏時間は未対応)。変えると、ホーム・時計・カレンダー・ToDo・アラームが従います。"));
    }
    void markHour() { if (hour_) hour_->setText(U("24 時間表示: ") + (tzs::get("timeHour24", "1") == "0" ? U("オフ") : U("オン"))); }
    void markLang() {
        const QString cur = tzs::get("uiLanguage", "ja");
        if (lja_) lja_->setText((cur == "ja" ? U("✓ ") : U("   ")) + U("日本語"));
        if (len_) len_->setText((cur == "en" ? U("✓ ") : U("   ")) + "English");
    }
    void detailLang() {
        lja_ = row(QString(), "L0", [this]{ setLang("ja"); });
        len_ = row(QString(), "L1", [this]{ setLang("en"); });
        markLang();
        body_->addStretch(1);
        setNote(U("選んだ言語は保存だけです。画面の文字の切り替えは、翻訳の表ができてからです(仕様: 保存のみ)。"));
    }
    void setLang(const QString &l) { tzs::set("uiLanguage", l); std::printf("QT set uiLanguage=%s\n", l.toUtf8().constData()); std::fflush(stdout); markLang(); }

    QPushButton *back_ = nullptr, *hour_ = nullptr, *lja_ = nullptr, *len_ = nullptr;
    QLabel *title_ = nullptr, *note_ = nullptr, *clockL_ = nullptr;
    QVBoxLayout *body_ = nullptr;
    QTimer *tick_ = nullptr;
    std::vector<QPushButton *> zoneBtns_;
    int level_ = 0, cat_ = 0, sec_ = 0;
    bool ready_ = false;
};

#ifdef TAMAZUSA_FB
int main(int argc, char **argv) {
    QApplication a(argc, argv);
    tzApplyTouch(a);
    int id = QFontDatabase::addApplicationFont("/ipag.ttf");
    QStringList fl = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (!fl.isEmpty()) a.setFont(QFont(fl.at(0), 12));
    SettingsWidget w;
    w.showFullScreen();
    QTimer::singleShot(1500, [&w] { w.setReady(); std::printf("QT settings ready\n"); std::fflush(stdout); });
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
    tzInstallHomeGesture(a);
    return a.exec();
}
#else
int main(int argc, char **argv) { QApplication a(argc, argv); tzApplyTouch(a); SettingsWidget w; w.setReady(); w.resize(tzHostSize().width() == 640 ? QSize(320, 540) : tzHostSize()); w.show(); return a.exec(); }
#endif

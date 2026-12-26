// 時計(Tamazusa)。時計・アラーム・タイマー・ストップウォッチ。アラームは iCalendar の VEVENT + VALARM、1 件 = 1 ファイル(alarm-<番号>.ics)。
// 手本: OPIE の clock(アラーム・タイマーの考え方)。コードの写しはしない(GPL v2 の OPIE を参考にしただけ)。画面の配置、鳴動の頁は自設計。
// 時刻は日本時間(UTC+9 固定)。音は出さない(画面で知らせる)。アラームは、この画面を開いている間だけ鳴る。
#include <QApplication>
#include <QWidget>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QLabel>
#include <QSpinBox>
#include <QCheckBox>
#include <QFile>
#include <QDir>
#include <QDateTime>
#include <QFontDatabase>
#include <QTimer>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <vector>
#include <thread>
#include <cmath>
#include <fcntl.h>
#include <unistd.h>
#include "clockdata.h"
#include "../common/tz_home.h"
#include "../common/tz_settings.h"
#include "../common/tz_touch.h"
#include "../common/tz_kbd.h"

static QString Q(const std::string &s) { return QString::fromUtf8(s.c_str(), (int)s.size()); }
static std::string S(const QString &s) { return s.toUtf8().toStdString(); }
static QString U(const char *s) { return QString::fromUtf8(s); }

static std::string readFile(const QString &path, bool *ok = nullptr) {
    QFile f(path);
    bool o = f.open(QIODevice::ReadOnly);
    if (ok) *ok = o;
    return o ? f.readAll().toStdString() : std::string();
}
static bool writeFile(const QString &path, const std::string &data) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    bool ok = f.write(data.data(), (qint64)data.size()) == (qint64)data.size();
    f.close();
    return ok;
}


// 音(自設計): /dev/dsp(22050Hz・16 ビット符号つき・モノラル)へ「ピピッ」を繰り返し書く。書き込みは再生が終わるまで待つので、別のスレッドで。
// 音の装置が無い(開けない)ときは、何もしない(画面だけで知らせる)。
static std::atomic<bool> g_beep(false);
static void beepLoop() {
    int fd = ::open("/dev/dsp", O_WRONLY);
    if (fd < 0) { g_beep = false; return; }
    const int rate = 22050;
    auto chunk = [&](int ms, bool tone) {
        int n = rate * ms / 1000;
        std::vector<int16_t> b(n);
        for (int i = 0; i < n; i++) b[i] = tone ? (int16_t)(9000 * std::sin(2.0 * 3.14159265358979 * 880.0 * i / rate)) : 0;
        size_t left = n * 2; const char *p = (const char *)b.data();
        while (left > 0) { ssize_t w = ::write(fd, p, left); if (w <= 0) break; p += w; left -= (size_t)w; }
    };
    while (g_beep) { chunk(120, true); chunk(80, false); if (!g_beep) break; chunk(120, true); chunk(600, false); }
    ::close(fd);
}
static void beepStart() { bool e = false; if (g_beep.compare_exchange_strong(e, true)) std::thread(beepLoop).detach(); }
static void beepStop() { g_beep = false; }

class Store {
public:
    explicit Store(const QString &dir) : dir_(dir) {}
    QString pathOf(long id) const { return dir_ + "/alarm-" + QString::number(id) + ".ics"; }
    std::vector<clk::Alarm> loadAll() {
        std::vector<clk::Alarm> v;
        QDir d(dir_);
        for (const QString &n : d.entryList(QStringList() << "alarm-*.ics", QDir::Files)) {
            bool ok = false; long id = n.mid(6, n.size() - 10).toLong(&ok);
            if (!ok) continue;
            bool rd = false; std::string raw = readFile(dir_ + "/" + n, &rd);
            clk::Alarm a;
            if (!rd || !clk::parse(raw, a)) continue;
            a.id = id; v.push_back(a);
        }
        std::sort(v.begin(), v.end(), [](const clk::Alarm &a, const clk::Alarm &b) {
            return a.hour != b.hour ? a.hour < b.hour : a.min != b.min ? a.min < b.min : a.id < b.id; });
        return v;
    }
    long nextId(const std::vector<clk::Alarm> &v) const { long m = 0; for (const auto &e : v) m = std::max(m, e.id); return m + 1; }
    bool put(const clk::Alarm &a) { return writeFile(pathOf(a.id), clk::serialize(a, S(QDateTime::currentDateTimeUtc().toString("yyyyMMdd'T'HHmmss'Z'")))); }
    bool remove(long id) { return QFile::remove(pathOf(id)); }
private:
    QString dir_;
};

class ClockWidget : public QWidget {
public:
    explicit ClockWidget(const QString &dir) : store_(dir) {
        if (const char *e = std::getenv("CLOCK_NOW")) {            // 試験用: "2026-12-11T06:59:56"(いまをこの時刻にずらす)
            QDateTime t = QDateTime::fromString(QString::fromUtf8(e), Qt::ISODate);
            if (t.isValid()) {
                t = QDateTime(t.date(), t.time(), Qt::UTC);                       // 書いた値を、そのまま日本時間の値として使う
                offsetSec_ = t.toSecsSinceEpoch() - tzs::offsetMinutes() * 60 - QDateTime::currentSecsSinceEpoch();
            }
        }
        auto *outer = new QVBoxLayout(this); outer->setContentsMargins(4, 4, 4, 4);
        top_ = new QStackedWidget; outer->addWidget(top_);

        // ---- 0: 本体(上の見出し + 4 つの頁) ----
        auto *main = new QWidget; auto *mv = new QVBoxLayout(main); mv->setContentsMargins(2, 2, 2, 2);
        auto *tabs = new QHBoxLayout;
        const char *tn[4] = { "時計", "アラーム", "タイマー", "ウォッチ" };
        for (int i = 0; i < 4; i++) {
            auto *b = new QPushButton(U(tn[i])); b->setObjectName("tzTab"); b->setCheckable(true); b->setFocusPolicy(Qt::NoFocus);
            connect(b, &QPushButton::clicked, this, [this, i] { showTab(i); });
            tabs->addWidget(b); tab_.push_back(b);
        }
        mv->addLayout(tabs);
        pages_ = new QStackedWidget; mv->addWidget(pages_, 1);
        top_->addWidget(main);

        // 時計
        auto *cp = new QWidget; auto *cv = new QVBoxLayout(cp);
        timeL_ = new QLabel; timeL_->setAlignment(Qt::AlignCenter);
        { QFont f = timeL_->font(); f.setPointSize(54); f.setBold(true); timeL_->setFont(f); timeL_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); }
        dateL_ = new QLabel; dateL_->setAlignment(Qt::AlignCenter);
        { QFont f = dateL_->font(); f.setPointSize(18); dateL_->setFont(f); }
        cv->addStretch(1); cv->addWidget(timeL_); cv->addWidget(dateL_); cv->addStretch(1);
        pages_->addWidget(cp);

        // アラーム
        auto *ap = new QWidget; auto *av = new QVBoxLayout(ap);
        auto *at = new QHBoxLayout;
        bNew_ = new QPushButton(U("追加")); bEdit_ = new QPushButton(U("編集")); bOnOff_ = new QPushButton(U("入/切")); bDel_ = new QPushButton(U("削除"));
        for (auto *b : { bNew_, bEdit_, bOnOff_, bDel_ }) at->addWidget(b);
        at->addStretch(1);
        av->addLayout(at);
        list_ = new QListWidget; av->addWidget(list_, 1);
        pages_->addWidget(ap);

        // タイマー
        auto *tp = new QWidget; auto *tv = new QVBoxLayout(tp);
        remL_ = new QLabel; remL_->setAlignment(Qt::AlignCenter);
        { QFont f = remL_->font(); f.setPointSize(34); f.setBold(true); remL_->setFont(f); remL_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); }
        auto *tset = new QHBoxLayout;
        hS_ = new QSpinBox; hS_->setRange(0, 23); mS_ = new QSpinBox; mS_->setRange(0, 59); sS_ = new QSpinBox; sS_->setRange(0, 59);
        int def = 180; if (const char *e = std::getenv("CLOCK_TIMER_SEC")) def = std::max(1, std::atoi(e));
        hS_->setValue(def / 3600); mS_->setValue(def / 60 % 60); sS_->setValue(def % 60);
        tset->addStretch(1); tset->addWidget(hS_); tset->addWidget(new QLabel(U("時間"))); tset->addWidget(mS_); tset->addWidget(new QLabel(U("分")));
        tset->addWidget(sS_); tset->addWidget(new QLabel(U("秒"))); tset->addStretch(1);
        auto *tb = new QHBoxLayout;
        bTStart_ = new QPushButton(U("開始")); bTReset_ = new QPushButton(U("戻す"));
        tb->addStretch(1); tb->addWidget(bTStart_); tb->addWidget(bTReset_); tb->addStretch(1);
        tv->addStretch(1); tv->addWidget(remL_); tv->addLayout(tset); tv->addLayout(tb); tv->addStretch(1);
        pages_->addWidget(tp);

        // ストップウォッチ
        auto *sp = new QWidget; auto *sv = new QVBoxLayout(sp);
        swL_ = new QLabel(U("00:00:00.0")); swL_->setAlignment(Qt::AlignCenter);
        { QFont f = swL_->font(); f.setPointSize(30); f.setBold(true); swL_->setFont(f); swL_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); }
        auto *sb = new QHBoxLayout;
        bSStart_ = new QPushButton(U("スタート")); bLap_ = new QPushButton(U("ラップ")); bSReset_ = new QPushButton(U("リセット"));
        sb->addStretch(1); sb->addWidget(bSStart_); sb->addWidget(bLap_); sb->addWidget(bSReset_); sb->addStretch(1);
        lap_ = new QListWidget;
        sv->addWidget(swL_); sv->addLayout(sb); sv->addWidget(lap_, 1);
        pages_->addWidget(sp);

        // ---- 1: アラームの編集 ----
        auto *ep = new QWidget; auto *ev = new QVBoxLayout(ep); ev->setContentsMargins(2, 2, 2, 2);
        auto *er = new QHBoxLayout;
        eh_ = new QSpinBox; eh_->setRange(0, 23); em_ = new QSpinBox; em_->setRange(0, 59);
        { QFont f = eh_->font(); f.setPointSize(24); eh_->setFont(f); em_->setFont(f); }
        er->addStretch(1); er->addWidget(eh_); er->addWidget(new QLabel(U("時"))); er->addWidget(em_); er->addWidget(new QLabel(U("分"))); er->addStretch(1);
        ev->addLayout(er);
        auto *dr = new QHBoxLayout;
        const char *dn[7] = { "日", "月", "火", "水", "木", "金", "土" };
        for (int i = 0; i < 7; i++) { auto *c = new QCheckBox(U(dn[i])); dr->addWidget(c); day_.push_back(c); }
        ev->addLayout(dr);
        label_ = new QLineEdit; label_->setPlaceholderText(U("名前(任意)")); ev->addWidget(label_);
        ime_ = new TzIme(this); ime_->attach(label_);
        ev->addWidget(ime_->bar());
        kbd_ = new TzKeyboard(this, ime_); ev->addWidget(kbd_);
        auto *eb = new QHBoxLayout;
        eb->addWidget(ime_->toggleButton()); eb->addWidget(kbd_->showButton()); eb->addStretch(1);
        bSave_ = new QPushButton(U("保存")); bCancel_ = new QPushButton(U("やめる"));
        eb->addWidget(bSave_); eb->addWidget(bCancel_);
        ev->addLayout(eb);
        top_->addWidget(ep);

        // ---- 2: 鳴動 ----
        auto *rp = new QWidget; auto *rv = new QVBoxLayout(rp); rv->setContentsMargins(2, 2, 2, 2);
        ringL_ = new QLabel; ringL_->setAlignment(Qt::AlignCenter);
        { QFont f = ringL_->font(); f.setPointSize(30); f.setBold(true); ringL_->setFont(f); ringL_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); }
        ringSub_ = new QLabel; ringSub_->setAlignment(Qt::AlignCenter);
        auto *rb = new QHBoxLayout;
        bStop_ = new QPushButton(U("止める")); bSnooze_ = new QPushButton(U("5分後にもう一度"));
        for (auto *b : { bStop_, bSnooze_ }) { b->setMinimumHeight(60); b->setFocusPolicy(Qt::NoFocus); }
        rb->addStretch(1); rb->addWidget(bStop_); rb->addWidget(bSnooze_); rb->addStretch(1);
        rv->addStretch(1); rv->addWidget(ringL_); rv->addWidget(ringSub_); rv->addLayout(rb); rv->addStretch(1);
        top_->addWidget(rp);

        connect(bNew_, &QPushButton::clicked, this, [this] { startEdit(-1); });
        connect(bEdit_, &QPushButton::clicked, this, [this] { startEdit(cur()); });
        connect(bOnOff_, &QPushButton::clicked, this, [this] { toggleEnabled(); });
        connect(bDel_, &QPushButton::clicked, this, [this] { del(); });
        connect(bSave_, &QPushButton::clicked, this, [this] { finishEdit(true); });
        connect(bCancel_, &QPushButton::clicked, this, [this] { finishEdit(false); });
        connect(bTStart_, &QPushButton::clicked, this, [this] { timerToggle(); });
        connect(bTReset_, &QPushButton::clicked, this, [this] { timerReset(); });
        connect(bSStart_, &QPushButton::clicked, this, [this] { swToggle(); });
        connect(bLap_, &QPushButton::clicked, this, [this] { swLap(); });
        connect(bSReset_, &QPushButton::clicked, this, [this] { swReset(); });
        connect(bStop_, &QPushButton::clicked, this, [this] { stopRing(false); });
        connect(bSnooze_, &QPushButton::clicked, this, [this] { stopRing(true); });
        delTimer_.setSingleShot(true);
        connect(&delTimer_, &QTimer::timeout, this, [this] { disarmDelete(); });
        tick_.setInterval(200);
        connect(&tick_, &QTimer::timeout, this, [this] { onTick(); });
        tick_.start();
        all_ = store_.loadAll();
        timerReset();
        refreshList();
        showTab(0);
        onTick();
    }
    // 起動役から: 「日付 時:分 曜日」の分に鳴るアラームを鳴らす(鳴らしたら true)。終わるとき(止める)は自分で quit する
    bool ringFor(const QString &spec) {
        int y, mo, d, h, m, w;
        if (std::sscanf(spec.toUtf8().constData(), "%d-%d-%d %d:%d %d", &y, &mo, &d, &h, &m, &w) != 6) return false;
        ringLaunched_ = true;
        for (size_t i = 0; i < all_.size(); i++)
            if (clk::shouldRing(all_[i], h, m, w)) { ringAlarm(i); return true; }
        return false;
    }
    // ホームの見た目の確認用(パソコンでの画面保存): 0〜3 = 各頁、4 = アラームの編集、5 = 鳴動
    void showForShot(int k) {
        if (k <= 3) showTab(k);
        else if (k == 4) startEdit(0);
        else if (!all_.empty()) ringAlarm(0);
    }
    bool importFile(const QString &path) {
        bool rd = false; std::string raw = readFile(path, &rd);
        clk::Alarm a; bool ok = rd && clk::parse(raw, a);
        if (ok) { a.id = store_.nextId(all_); ok = store_.put(a); }
#ifdef TAMAZUSA_FB
        std::printf("QT clock import ok=%d\n", ok ? 1 : 0); std::fflush(stdout);
#endif
        all_ = store_.loadAll(); refreshList();
        lastKey_ = -1;                      // 取り込んだアラームも、いまの分で調べ直す
        return ok;
    }
private:
    QDateTime now() const { return QDateTime::currentDateTimeUtc().addSecs(offsetSec_ + tzs::offsetMinutes() * 60); }   // 日本時間(欄の値だけを使う)
    int cur() const { int r = list_->currentRow(); return r < 0 || r >= (int)all_.size() ? -1 : r; }

    void showTab(int i) {
        pages_->setCurrentIndex(i);
        for (int k = 0; k < 4; k++) tab_[k]->setChecked(k == i);
        disarmDelete();
        schedulePrint();
    }
    void schedulePrint() {
#ifdef TAMAZUSA_FB
        QTimer::singleShot(300, this, [this] { printPositions(); });
#endif
    }
    // ---- 毎回(0.2 秒) ----
    void onTick() {
        QDateTime n = now();
        timeL_->setText(n.toString("HH:mm:ss"));
        static const char *wd[7] = { "日", "月", "火", "水", "木", "金", "土" };
        dateL_->setText(n.toString(U("yyyy年M月d日")) + U("(") + U(wd[n.date().dayOfWeek() % 7]) + U(")"));
        // アラーム: 分が変わったときに調べる(1 分に 1 回だけ鳴らす)
        long key = (long)(n.date().toJulianDay()) * 1440 + n.time().hour() * 60 + n.time().minute();
        if (key != lastKey_) {
            lastKey_ = key;
            int wday = n.date().dayOfWeek() % 7;
            if (!ringing_) {
                for (size_t i = 0; i < all_.size(); i++)
                    if (clk::shouldRing(all_[i], n.time().hour(), n.time().minute(), wday)) { ringAlarm(i); break; }
                if (!ringing_ && snoozeKey_ >= 0 && key >= snoozeKey_) { snoozeKey_ = -1; startRing(snoozeLabel_, true); }
            }
        }
        // タイマー
        if (tRunning_) {
            long left = (tEndMs_ - QDateTime::currentMSecsSinceEpoch() + 999) / 1000;
            if (left <= 0) { tRunning_ = false; tLeftMs_ = 0; bTStart_->setText(U("開始")); remL_->setText(U("00:00:00")); if (!ringing_) startRing(U("タイマー"), false, true); }
            else remL_->setText(Q(clk::hms(left)));
        }
        // ストップウォッチ
        if (sRunning_) swL_->setText(swText(QDateTime::currentMSecsSinceEpoch() - sStartMs_ + sBaseMs_));
    }
    // ---- アラーム ----
    static QString alarmText(const clk::Alarm &a) {
        char b[16]; std::snprintf(b, sizeof b, "%02d:%02d", a.hour, a.min);
        return QString(b) + "  " + Q(clk::daysText(a.days)) + (a.enabled ? "  [入]  " : "  [切]  ") + Q(a.label);
    }
    void refreshList(long keepId = -1) {
        list_->clear(); int row = -1;
        for (size_t i = 0; i < all_.size(); i++) { list_->addItem(alarmText(all_[i])); if (all_[i].id == keepId) row = (int)i; }
        if (list_->count()) list_->setCurrentRow(row >= 0 ? row : 0);
        disarmDelete();
#ifdef TAMAZUSA_FB
        std::printf("QT clock alarms n=%d\n", (int)all_.size());
        for (int r = 0; r < list_->count(); r++) std::printf("QT clock alarm %d %s\n", r, list_->item(r)->text().toUtf8().constData());
        std::fflush(stdout);
#endif
    }
    void startEdit(int i) {
        editing_ = i;
        clk::Alarm a; if (i >= 0) a = all_[i]; else { QDateTime n = now(); a.hour = n.time().hour(); a.min = n.time().minute(); }
        eh_->setValue(a.hour); em_->setValue(a.min);
        for (int d = 0; d < 7; d++) day_[d]->setChecked(a.days >> d & 1);
        label_->setText(Q(a.label));
        top_->setCurrentIndex(1);
        label_->setFocus();
        schedulePrint();
    }
    void finishEdit(bool save) {
        long keep = -1;
        if (save) {
            clk::Alarm a; if (editing_ >= 0) a = all_[editing_]; else { a.id = store_.nextId(all_); a.enabled = true; }
            a.hour = eh_->value(); a.min = em_->value(); a.days = 0;
            for (int d = 0; d < 7; d++) if (day_[d]->isChecked()) a.days |= 1 << d;
            a.label = S(label_->text().trimmed());
            bool ok = store_.put(a); keep = a.id;
            all_ = store_.loadAll();
#ifdef TAMAZUSA_FB
            std::printf("QT clock saved n=%d ok=%d\n", (int)all_.size(), ok ? 1 : 0); std::fflush(stdout);
#endif
        }
        top_->setCurrentIndex(0);
        refreshList(keep);
        schedulePrint();
    }
    void toggleEnabled() {
        int i = cur(); if (i < 0) return;
        clk::Alarm a = all_[i]; a.enabled = !a.enabled; store_.put(a);
        all_ = store_.loadAll(); refreshList(a.id);
    }
    void del() {
        int i = cur(); if (i < 0) return;
        if (!armed_) { armed_ = true; bDel_->setText(U("本当に削除")); delTimer_.start(3000); return; }
        store_.remove(all_[i].id); all_ = store_.loadAll();
#ifdef TAMAZUSA_FB
        std::printf("QT clock deleted n=%d\n", (int)all_.size()); std::fflush(stdout);
#endif
        refreshList();
    }
    void disarmDelete() { armed_ = false; delTimer_.stop(); bDel_->setText(U("削除")); }
    // ---- 鳴動 ----
    void ringAlarm(size_t i) {
        clk::Alarm a = all_[i];
        if (a.days == 0) { a.enabled = false; store_.put(a); all_ = store_.loadAll(); refreshList(a.id); }   // 1 回だけのは、鳴ったら切る
        startRing(a.label.empty() ? U("アラーム") : Q(a.label), true);
    }
    void startRing(const QString &what, bool snoozable, bool isTimer = false) {
        ringing_ = true; ringBeep_ = 0; ringIsTimer_ = isTimer; ringWhat_ = what; ringPrevTop_ = top_->currentIndex() == 2 ? 0 : top_->currentIndex();
        QDateTime n = now();
        ringL_->setText(what); ringSub_->setText(n.toString("HH:mm"));
        bSnooze_->setEnabled(snoozable);          // タイマーのときは押せなくする(消さない: 「止める」の位置を変えない)
        top_->setCurrentIndex(2);
        beepStart();
#ifdef TAMAZUSA_FB
        std::printf("QT clock ring %s %s\n", isTimer ? "timer" : "alarm", what.toUtf8().constData()); std::fflush(stdout);
#endif
        schedulePrint();
    }
    void stopRing(bool snooze) {
        if (!ringing_) return;
        ringing_ = false;
        beepStop();
        if (snooze) {
            QDateTime n = now();
            snoozeKey_ = (long)(n.date().toJulianDay()) * 1440 + n.time().hour() * 60 + n.time().minute() + 5; snoozeLabel_ = ringWhat_;
        }
        top_->setCurrentIndex(ringPrevTop_);
        if (ringLaunched_ && !snooze) QTimer::singleShot(200, [] { QCoreApplication::quit(); });   // 起動役が鳴らすために始めたときは、止めたらホームへ戻る
#ifdef TAMAZUSA_FB
        std::printf("QT clock stopped snooze=%d\n", snooze ? 1 : 0); std::fflush(stdout);
#endif
        schedulePrint();
    }
    // ---- タイマー ----
    void timerToggle() {
        if (!tRunning_) {
            long ms = tLeftMs_ > 0 ? tLeftMs_ : ((long)hS_->value() * 3600 + mS_->value() * 60 + sS_->value()) * 1000L;
            if (ms <= 0) return;
            tEndMs_ = QDateTime::currentMSecsSinceEpoch() + ms; tRunning_ = true; bTStart_->setText(U("一時停止"));
        } else {
            tLeftMs_ = std::max<qint64>(0, tEndMs_ - QDateTime::currentMSecsSinceEpoch()); tRunning_ = false; bTStart_->setText(U("続ける"));
        }
        schedulePrint();
    }
    void timerReset() {
        tRunning_ = false; tLeftMs_ = 0; bTStart_->setText(U("開始"));
        remL_->setText(Q(clk::hms((long)hS_->value() * 3600 + mS_->value() * 60 + sS_->value())));
    }
    // ---- ストップウォッチ ----
    static QString swText(qint64 ms) {
        char b[32]; std::snprintf(b, sizeof b, "%02d:%02d:%02d.%d", (int)(ms / 3600000), (int)(ms / 60000 % 60), (int)(ms / 1000 % 60), (int)(ms / 100 % 10));
        return b;
    }
    void swToggle() {
        qint64 t = QDateTime::currentMSecsSinceEpoch();
        if (!sRunning_) { sStartMs_ = t; sRunning_ = true; bSStart_->setText(U("ストップ")); }
        else { sBaseMs_ += t - sStartMs_; sRunning_ = false; bSStart_->setText(U("スタート")); swL_->setText(swText(sBaseMs_));
#ifdef TAMAZUSA_FB
            std::printf("QT clock sw ms=%lld\n", (long long)sBaseMs_); std::fflush(stdout);
#endif
        }
        schedulePrint();
    }
    void swLap() {
        if (!sRunning_ && sBaseMs_ == 0) return;
        qint64 t = sRunning_ ? QDateTime::currentMSecsSinceEpoch() - sStartMs_ + sBaseMs_ : sBaseMs_;
        lap_->insertItem(0, QString("%1  %2").arg(lap_->count() + 1).arg(swText(t)));
    }
    void swReset() { sRunning_ = false; sBaseMs_ = 0; swL_->setText(U("00:00:00.0")); lap_->clear(); bSStart_->setText(U("スタート")); schedulePrint(); }
#ifdef TAMAZUSA_FB
public:
    void printPositions() {
        std::vector<QPushButton *> bs = { bNew_, bEdit_, bOnOff_, bDel_, bTStart_, bTReset_, bSStart_, bLap_, bSReset_, bSave_, bCancel_, bStop_, bSnooze_ };
        for (auto *b : tab_) bs.push_back(b);
        for (QPushButton *b : bs) {
            if (!b->isVisible()) continue;
            QPoint c = b->mapTo(window(), b->rect().center());
            std::printf("QT btn %s %d %d\n", b->text().toUtf8().constData(), c.x(), c.y());
        }
        kbd_->printPositions();
        std::printf("QT clock now %s alarms=%d\n", now().toString("yyyy-MM-dd HH:mm:ss").toUtf8().constData(), (int)all_.size());
        std::printf("QT clock ready\n"); std::fflush(stdout);
    }
private:
#endif
    Store store_; std::vector<clk::Alarm> all_; int editing_ = -1; bool armed_ = false; QTimer delTimer_, tick_;
    qint64 offsetSec_ = 0; long lastKey_ = -1, snoozeKey_ = -1; QString snoozeLabel_;
    bool ringLaunched_ = false;
    bool ringing_ = false, ringIsTimer_ = false; int ringBeep_ = 0, ringPrevTop_ = 0; QString ringWhat_;
    bool tRunning_ = false; qint64 tEndMs_ = 0, tLeftMs_ = 0;
    bool sRunning_ = false; qint64 sStartMs_ = 0, sBaseMs_ = 0;
    QStackedWidget *top_, *pages_; std::vector<QPushButton *> tab_;
    QLabel *timeL_, *dateL_, *remL_, *swL_, *ringL_, *ringSub_;
    QListWidget *list_, *lap_;
    QPushButton *bNew_, *bEdit_, *bOnOff_, *bDel_, *bTStart_, *bTReset_, *bSStart_, *bLap_, *bSReset_, *bSave_, *bCancel_, *bStop_, *bSnooze_;
    QSpinBox *hS_, *mS_, *sS_, *eh_, *em_; std::vector<QCheckBox *> day_; QLineEdit *label_; TzIme *ime_; TzKeyboard *kbd_;
};

static QString dataDir() {
    const char *e = std::getenv("CLOCK_DIR");
    if (e && *e) return QString::fromUtf8(e);
    QFile probe("/data/.clock_probe");
    if (probe.open(QIODevice::WriteOnly)) { probe.close(); probe.remove(); return "/data"; }
    return "/tmp";
}

int main(int argc, char **argv) {
    QApplication a(argc, argv);
    tzApplyTouch(a);
#ifdef TAMAZUSA_FB
    int id = QFontDatabase::addApplicationFont("/ipag.ttf");
    QStringList fl = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (!fl.isEmpty()) a.setFont(QFont(fl.at(0), 11));
#endif
    ClockWidget w(dataDir());
    if (const char *imp = std::getenv("CLOCK_IMPORT")) w.importFile(QString::fromUtf8(imp));
    const char *rg = std::getenv("CLOCK_RING");
    for (int i = 1; i + 1 < argc; i++) if (std::string(argv[i]) == "--ring") rg = argv[i + 1];   // 起動役は引数で渡す
    if (rg) { if (!w.ringFor(QString::fromUtf8(rg))) QTimer::singleShot(500, &a, &QApplication::quit); }   // 鳴らすものが無ければ、すぐ終える
#ifdef TAMAZUSA_FB
    w.showFullScreen();
    QTimer::singleShot(600, [&w] { w.printPositions(); });
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
    tzInstallHomeGesture(a);
#else
    w.resize(tzHostSize()); w.show();
    if (const char *pg = std::getenv("CLOCK_SHOT_PAGE")) w.showForShot(std::atoi(pg));
    if (const char *shot = std::getenv("CLOCK_SHOT"))
        QTimer::singleShot(400, [&w, shot, &a] { w.grab().save(QString::fromUtf8(shot)); a.quit(); });
#endif
    return a.exec();
}

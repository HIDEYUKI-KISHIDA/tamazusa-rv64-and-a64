// カレンダー(Tamazusa)。月の表示 + その日の予定の一覧 + 予定の編集。予定は iCalendar の VEVENT で、1 予定 = 1 ファイル(cal-<番号>.ics)。
// 手本: OPIE の datebook(月・日の表示と編集画面を分ける形、祝日を別に持つ形)。コードの写しはしない(GPL v2 の OPIE を参考にしただけ)。
// 画面の配置、祝日の表、削除の 2 段階の確認は自設計。
#include <QApplication>
#include <QWidget>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QBoxLayout>
#include <QScreen>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QListWidget>
#include <QPushButton>
#include <QLabel>
#include <QSpinBox>
#include <QCheckBox>
#include <QFile>
#include <QDir>
#include <QDate>
#include <QDateTime>
#include <QFontDatabase>
#include <QTimer>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include "caldate.h"
#include "../common/tz_home.h"
#include "../common/tz_settings.h"
#include "../common/tz_touch.h"
#include "../common/tz_kbd.h"

static QString Q(const std::string &s) { return QString::fromUtf8(s.c_str(), (int)s.size()); }
static std::string S(const QString &s) { return s.toUtf8().toStdString(); }

static std::string readFile(const QString &path, bool *ok = nullptr) {
    QFile f(path);
    bool o = f.open(QIODevice::ReadOnly);
    if (ok) *ok = o;
    return o ? f.readAll().toStdString() : std::string();
}
static bool writeFile(const QString &path, const std::string &data) {
    QFile f(path);   // rename を使わず直接書く(ext2/tmpfs とも確実)
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    bool ok = f.write(data.data(), (qint64)data.size()) == (qint64)data.size();
    f.close();
    return ok;
}
static std::string dateStr(long day) {
    int y, m, d; cal::civilFromDays(day, y, m, d);
    char b[16]; std::snprintf(b, sizeof b, "%04d-%02d-%02d", y, m, d);
    return b;
}
static long todayDays() {
    if (const char *e = std::getenv("CAL_TODAY")) {          // 試験用: "2026-12-11"
        int y, m, d;
        if (std::sscanf(e, "%d-%d-%d", &y, &m, &d) == 3 && m >= 1 && m <= 12 && d >= 1 && d <= cal::daysInMonth(y, m)) return cal::daysFromCivil(y, m, d);
    }
    QDate t = tzs::today();
    return cal::daysFromCivil(t.year(), t.month(), t.day());
}
static std::string nowStamp() { return S(QDateTime::currentDateTimeUtc().toString("yyyyMMdd'T'HHmmss'Z'")); }

class Store {
public:
    explicit Store(const QString &dir) : dir_(dir) {}
    QString pathOf(long id) const { return dir_ + "/cal-" + QString::number(id) + ".ics"; }
    std::vector<cal::Event> loadAll() {
        std::vector<cal::Event> v;
        QDir d(dir_);
        for (const QString &n : d.entryList(QStringList() << "cal-*.ics", QDir::Files)) {
            QString num = n.mid(4, n.size() - 8);
            bool ok = false; long id = num.toLong(&ok);
            if (!ok) continue;
            bool rd = false; std::string raw = readFile(dir_ + "/" + n, &rd);
            cal::Event e;
            if (!rd || !cal::parse(raw, e)) continue;
            e.id = id;
            v.push_back(e);
        }
        std::sort(v.begin(), v.end(), cal::eventLess);
        return v;
    }
    long nextId(const std::vector<cal::Event> &v) const { long m = 0; for (const auto &e : v) m = std::max(m, e.id); return m + 1; }
    bool put(const cal::Event &e) { return writeFile(pathOf(e.id), cal::serialize(e, nowStamp())); }
    bool remove(long id) { return QFile::remove(pathOf(id)); }
private:
    QString dir_;
};

static QString jpWeek(int w) { static const char *n[7] = { "日", "月", "火", "水", "木", "金", "土" }; return QString::fromUtf8(n[w]); }

class CalWidget : public QWidget {
public:
    explicit CalWidget(const QString &dir) : store_(dir) {
        today_ = todayDays(); sel_ = today_;
        int y, m, d; cal::civilFromDays(sel_, y, m, d); vy_ = y; vm_ = m;
        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(4, 4, 4, 4);
        stack_ = new QStackedWidget; outer->addWidget(stack_);

        // ---- 月の頁 ----
        auto *mp = new QWidget;
        // 縦長の画面(スマホ)では、月を上、その日の一覧を下に並べる
        QScreen *scr = QGuiApplication::primaryScreen();
        bool portrait = scr && scr->geometry().height() > scr->geometry().width();
        auto *mh = new QBoxLayout(portrait ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, mp);
        mh->setContentsMargins(0, 0, 0, 0);
        auto *left = new QVBoxLayout;
        auto *nav = new QHBoxLayout;
        bPrev_ = new QPushButton(QString::fromUtf8("前月"));
        bNext_ = new QPushButton(QString::fromUtf8("次月"));
        bToday_ = new QPushButton(QString::fromUtf8("今日"));
        monthLabel_ = new QLabel; monthLabel_->setAlignment(Qt::AlignCenter);
        nav->addWidget(bPrev_); nav->addWidget(monthLabel_, 1); nav->addWidget(bNext_); nav->addWidget(bToday_);
        left->addLayout(nav);
        auto *grid = new QGridLayout; grid->setSpacing(1);
        for (int c = 0; c < 7; c++) {
            auto *l = new QLabel(jpWeek(c)); l->setAlignment(Qt::AlignCenter);
            l->setStyleSheet(c == 0 ? "color:#d02020;" : c == 6 ? "color:#2050d0;" : "color:#202020;");
            grid->addWidget(l, 0, c);
        }
        for (int i = 0; i < 42; i++) {
            cells_[i] = new QPushButton; cells_[i]->setObjectName("tzCell"); cells_[i]->setMinimumSize(44, 38);
            grid->addWidget(cells_[i], 1 + i / 7, i % 7);
            connect(cells_[i], &QPushButton::clicked, this, [this, i] { select(cellDay_[i]); });
        }
        grid->setRowStretch(0, 0);
        for (int r = 1; r <= 6; r++) grid->setRowStretch(r, 1);
        left->addLayout(grid, 1);
        mh->addLayout(left, 3);
        auto *right = new QVBoxLayout;
        dayLabel_ = new QLabel; dayLabel_->setWordWrap(true); right->addWidget(dayLabel_);
        list_ = new QListWidget; right->addWidget(list_, 1);
        auto *rb = new QHBoxLayout;
        bNew_ = new QPushButton(QString::fromUtf8("追加"));
        bEdit_ = new QPushButton(QString::fromUtf8("編集"));
        bDel_ = new QPushButton(QString::fromUtf8("削除"));
        rb->addWidget(bNew_); rb->addWidget(bEdit_); rb->addWidget(bDel_);
        right->addLayout(rb);
        mh->addLayout(right, 2);
        stack_->addWidget(mp);

        // ---- 編集の頁 ----
        auto *ep = new QWidget; auto *ev = new QVBoxLayout(ep);
        title_ = new QLineEdit; title_->setPlaceholderText(QString::fromUtf8("題名"));
        ev->addWidget(title_);
        auto *dr = new QHBoxLayout;
        yS_ = new QSpinBox; yS_->setRange(1970, 2100); mS_ = new QSpinBox; mS_->setRange(1, 12); dS_ = new QSpinBox; dS_->setRange(1, 31);
        allday_ = new QCheckBox(QString::fromUtf8("終日"));
        dr->addWidget(yS_); dr->addWidget(new QLabel(QString::fromUtf8("年"))); dr->addWidget(mS_); dr->addWidget(new QLabel(QString::fromUtf8("月")));
        dr->addWidget(dS_); dr->addWidget(new QLabel(QString::fromUtf8("日"))); dr->addStretch(1);
        QScreen *sc2 = QGuiApplication::primaryScreen();
        bool narrow = sc2 && sc2->geometry().height() > sc2->geometry().width();   // 縦長の画面では、行を分けて幅に収める
        if (!narrow) dr->addWidget(allday_);
        ev->addLayout(dr);
        if (narrow) ev->addWidget(allday_);
        auto *tr = new QHBoxLayout;
        shS_ = new QSpinBox; shS_->setRange(0, 23); smS_ = new QSpinBox; smS_->setRange(0, 59); smS_->setSingleStep(5);
        ehS_ = new QSpinBox; ehS_->setRange(0, 23); emS_ = new QSpinBox; emS_->setRange(0, 59); emS_->setSingleStep(5);
        for (QSpinBox *s : { shS_, smS_, ehS_, emS_ }) s->setWrapping(true);
        tr->addWidget(new QLabel(QString::fromUtf8("開始"))); tr->addWidget(shS_); tr->addWidget(new QLabel(":")); tr->addWidget(smS_);
        tr->addSpacing(12);
        QHBoxLayout *tr2 = narrow ? new QHBoxLayout : tr;
        if (narrow) { tr->addStretch(1); ev->addLayout(tr); }
        tr2->addWidget(new QLabel(QString::fromUtf8("終了"))); tr2->addWidget(ehS_); tr2->addWidget(new QLabel(":")); tr2->addWidget(emS_);
        tr2->addStretch(1);
        ev->addLayout(tr2);
        loc_ = new QLineEdit; loc_->setPlaceholderText(QString::fromUtf8("場所")); ev->addWidget(loc_);
        note_ = new QPlainTextEdit; note_->setPlaceholderText(QString::fromUtf8("メモ")); note_->setMaximumHeight(90); ev->addWidget(note_);
        ime_ = new TzIme(this); ime_->attach(title_); ime_->attach(loc_); ime_->attach(note_);
        ev->addWidget(ime_->bar());
        kbd_ = new TzKeyboard(this, ime_); ev->addWidget(kbd_);
        auto *eb = new QHBoxLayout;
        msg_ = new QLabel; msg_->setStyleSheet("color:#c02020;");
        bSave_ = new QPushButton(QString::fromUtf8("保存"));
        bCancel_ = new QPushButton(QString::fromUtf8("やめる"));
        eb->addWidget(ime_->toggleButton()); eb->addWidget(kbd_->showButton()); eb->addWidget(msg_, 1); eb->addWidget(bSave_); eb->addWidget(bCancel_);
        ev->addLayout(eb);
        stack_->addWidget(ep);

        connect(bPrev_, &QPushButton::clicked, this, [this] { moveMonth(-1); });
        connect(bNext_, &QPushButton::clicked, this, [this] { moveMonth(1); });
        connect(bToday_, &QPushButton::clicked, this, [this] { select(today_); });
        connect(bNew_, &QPushButton::clicked, this, [this] { startEdit(-1); });
        connect(bEdit_, &QPushButton::clicked, this, [this] { startEdit(currentEvent()); });
        connect(bDel_, &QPushButton::clicked, this, [this] { del(); });
        connect(list_, &QListWidget::itemDoubleClicked, this, [this] { startEdit(currentEvent()); });
        connect(bSave_, &QPushButton::clicked, this, [this] { finishEdit(true); });
        connect(bCancel_, &QPushButton::clicked, this, [this] { finishEdit(false); });
        connect(allday_, &QCheckBox::toggled, this, [this](bool on) { for (QSpinBox *s : { shS_, smS_, ehS_, emS_ }) s->setEnabled(!on); });
        connect(yS_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { fixDayMax(); });
        connect(mS_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { fixDayMax(); });
        delTimer_.setSingleShot(true);
        connect(&delTimer_, &QTimer::timeout, this, [this] { disarmDelete(); });
        all_ = store_.loadAll();
        refresh();
    }
    // 取り込み(試験・移行用): .ics ファイルの最初の予定を新しい予定にする
    bool importFile(const QString &path) {
        bool rd = false; std::string raw = readFile(path, &rd);
        cal::Event e; bool ok = rd && cal::parse(raw, e);
        if (ok) { e.id = store_.nextId(all_); ok = store_.put(e); }
#ifdef TAMAZUSA_FB
        std::printf("QT cal import ok=%d\n", ok ? 1 : 0); std::fflush(stdout);
#endif
        all_ = store_.loadAll(); refresh();
        return ok;
    }
private:
    // ---- 月・日の表示 ----
    void moveMonth(int d) {
        vm_ += d;
        if (vm_ < 1) { vm_ = 12; vy_--; } else if (vm_ > 12) { vm_ = 1; vy_++; }
        refresh();
    }
    void select(long day) {
        sel_ = day;
        int y, m, d; cal::civilFromDays(day, y, m, d);
        vy_ = y; vm_ = m;
        refresh();
    }
    bool hasEvent(long day) const { for (const auto &e : all_) if (cal::covers(e, day)) return true; return false; }
    void refresh() {
        monthLabel_->setText(QString::fromUtf8("%1年%2月").arg(vy_).arg(vm_));
        long first = cal::daysFromCivil(vy_, vm_, 1);
        long c0 = first - cal::weekdayOf(first);
        for (int i = 0; i < 42; i++) {
            long day = c0 + i; cellDay_[i] = day;
            int y, m, d; cal::civilFromDays(day, y, m, d);
            bool inMonth = (y == vy_ && m == vm_);
            int wd = i % 7;
            bool hol = !cal::holidayName(day).empty();
            QString col = !inMonth ? "#b0b0b0" : (wd == 0 || hol) ? "#d02020" : wd == 6 ? "#2050d0" : "#202020";
            QString bg = day == sel_ ? "#bcd8ff" : "#ffffff";
            QString border = day == today_ ? "2px solid #e04040" : "1px solid #d0d0d0";
            cells_[i]->setText(QString::number(d) + (hasEvent(day) ? QString::fromUtf8("•") : QString()));
            cells_[i]->setStyleSheet(QString("QPushButton{color:%1;background:%2;border:%3;}").arg(col, bg, border));
        }
        fillDay();
#ifdef TAMAZUSA_FB
        std::printf("QT cal month %d %d\n", vy_, vm_);
        if (shown_) printDays();
        std::fflush(stdout);
#endif
    }
    void fillDay() {
        int y, m, d; cal::civilFromDays(sel_, y, m, d);
        std::string hn = cal::holidayName(sel_);
        dayLabel_->setText(QString::fromUtf8("%1年%2月%3日(%4)").arg(y).arg(m).arg(d).arg(jpWeek(cal::weekdayOf(sel_))) + (hn.empty() ? QString() : "\n" + Q(hn)));
        list_->clear(); dayEv_.clear();
        for (size_t i = 0; i < all_.size(); i++) {
            const cal::Event &e = all_[i];
            if (!cal::covers(e, sel_)) continue;
            dayEv_.push_back((int)i);
            QString t = e.summary.empty() ? QString::fromUtf8("(題名なし)") : Q(e.summary);
            QString pre = e.allday ? QString::fromUtf8("終日 ") : QString("%1:%2 ").arg(e.smin / 60, 2, 10, QChar('0')).arg(e.smin % 60, 2, 10, QChar('0'));
            list_->addItem(pre + t);
        }
        if (list_->count() > 0) list_->setCurrentRow(0);
        disarmDelete();
#ifdef TAMAZUSA_FB
        std::printf("QT cal day %s n=%d hol=%s\n", dateStr(sel_).c_str(), list_->count(), hn.c_str());
        for (int r = 0; r < list_->count(); r++) std::printf("QT cal list %d %s\n", r, list_->item(r)->text().toUtf8().constData());
#endif
    }
    int currentEvent() const {
        int r = list_->currentRow();
        return (r < 0 || r >= (int)dayEv_.size()) ? -1 : dayEv_[r];
    }
    // ---- 編集 ----
    void fixDayMax() { dS_->setMaximum(cal::daysInMonth(yS_->value(), mS_->value())); }
    void startEdit(int i) {
        editing_ = i; msg_->clear();
        cal::Event e;
        if (i >= 0) e = all_[i];
        else { e.sday = e.eday = sel_; e.smin = 540; e.emin = 600; }
        int y, m, d; cal::civilFromDays(e.sday, y, m, d);
        yS_->setValue(y); mS_->setValue(m); fixDayMax(); dS_->setValue(d);
        title_->setText(Q(e.summary)); loc_->setText(Q(e.location)); note_->setPlainText(Q(e.description));
        shS_->setValue(e.smin / 60); smS_->setValue(e.smin % 60); ehS_->setValue(e.emin / 60); emS_->setValue(e.emin % 60);
        allday_->setChecked(e.allday);
        stack_->setCurrentIndex(1);
        title_->setFocus();
#ifdef TAMAZUSA_FB
        QTimer::singleShot(300, this, [this] { printPositions(); });
#endif
    }
    void finishEdit(bool save) {
        if (save) {
            cal::Event e;
            if (editing_ >= 0) e = all_[editing_]; else e.id = store_.nextId(all_);
            long span = e.eday - e.sday;                        // 複数日の予定は、日数の幅をそのまま保つ
            long day = cal::daysFromCivil(yS_->value(), mS_->value(), dS_->value());
            bool ad = allday_->isChecked();
            int sm = shS_->value() * 60 + smS_->value(), em = ehS_->value() * 60 + emS_->value();
            if (!ad && span == 0 && em < sm) { msg_->setText(QString::fromUtf8("終了が開始より前です")); return; }
            e.summary = S(title_->text().trimmed()); e.location = S(loc_->text().trimmed()); e.description = S(note_->toPlainText());
            e.allday = ad; e.sday = day; e.eday = day + span; e.smin = ad ? 0 : sm; e.emin = ad ? 0 : em;
            bool ok = store_.put(e);
            all_ = store_.loadAll();
            sel_ = day; { int y, m, d; cal::civilFromDays(day, y, m, d); vy_ = y; vm_ = m; }
#ifdef TAMAZUSA_FB
            std::printf("QT cal saved n=%d ok=%d\n", (int)all_.size(), ok ? 1 : 0); std::fflush(stdout);
#endif
        }
        stack_->setCurrentIndex(0);
        refresh();
    }
    // 削除は 2 回押す(1 回目でボタンが「本当に削除」に変わり、3 秒以内にもう一度押すと消える)
    void del() {
        int i = currentEvent();
        if (i < 0) return;
        if (!armed_) { armed_ = true; bDel_->setText(QString::fromUtf8("本当に削除")); delTimer_.start(3000); return; }
        store_.remove(all_[i].id);
        all_ = store_.loadAll();
#ifdef TAMAZUSA_FB
        std::printf("QT cal deleted n=%d\n", (int)all_.size()); std::fflush(stdout);
#endif
        refresh();
    }
    void disarmDelete() { armed_ = false; delTimer_.stop(); bDel_->setText(QString::fromUtf8("削除")); }
#ifdef TAMAZUSA_FB
public:
    void printDays() {      // 今の月の日付ごとのボタンの中心。QT btn YYYY-MM-DD x y
        if (stack_->currentIndex() != 0) return;
        for (int i = 0; i < 42; i++) {
            int y, m, d; cal::civilFromDays(cellDay_[i], y, m, d);
            if (y != vy_ || m != vm_) continue;
            QPoint c = cells_[i]->mapTo(window(), cells_[i]->rect().center());
            std::printf("QT btn %s %d %d\n", dateStr(cellDay_[i]).c_str(), c.x(), c.y());
        }
    }
    void printPositions() {
        shown_ = true;
        for (QPushButton *b : { bPrev_, bNext_, bToday_, bNew_, bEdit_, bDel_, bSave_, bCancel_ }) {
            if (!b->isVisible()) continue;
            QPoint c = b->mapTo(window(), b->rect().center());
            std::printf("QT btn %s %d %d\n", b->text().toUtf8().constData(), c.x(), c.y());
        }
        printDays();
        kbd_->printPositions();
        std::printf("QT cal ready\n"); std::fflush(stdout);
    }
private:
    bool shown_ = false;
#endif
public:
    // 外から終わる合図(SIGTERM)が来たとき: 編集中なら、書きかけを保存して終える(題名が空なら何もしない)
    void saveOnQuit() { if (stack_->currentIndex() == 1 && (!title_->text().trimmed().isEmpty())) finishEdit(true); }
private:
    Store store_; std::vector<cal::Event> all_; std::vector<int> dayEv_;
    long today_, sel_; int vy_, vm_; int editing_ = -1; bool armed_ = false;
    long cellDay_[42];
    QTimer delTimer_;
    QStackedWidget *stack_; QLabel *monthLabel_, *dayLabel_, *msg_; QListWidget *list_;
    QPushButton *cells_[42], *bPrev_, *bNext_, *bToday_, *bNew_, *bEdit_, *bDel_, *bSave_, *bCancel_;
    QLineEdit *title_, *loc_; QPlainTextEdit *note_; QCheckBox *allday_; TzIme *ime_; TzKeyboard *kbd_;
    QSpinBox *yS_, *mS_, *dS_, *shS_, *smS_, *ehS_, *emS_;
};

// 保存先: 環境変数 CAL_DIR、無ければ /data(書き込めるディスク)、それも無ければ /tmp。サブディレクトリは作らない
static QString dataDir() {
    const char *e = std::getenv("CAL_DIR");
    if (e && *e) return QString::fromUtf8(e);
    QFile probe("/data/.cal_probe");
    if (probe.open(QIODevice::WriteOnly)) { probe.close(); probe.remove(); return "/data"; }
    return "/tmp";
}

int main(int argc, char **argv) {
    QApplication a(argc, argv);
    tzApplyTouch(a);
#ifdef TAMAZUSA_FB
    int id = QFontDatabase::addApplicationFont("/ipag.ttf");
    QStringList fl = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (!fl.isEmpty()) a.setFont(QFont(fl.at(0), 10));
#endif
    CalWidget w(dataDir());
    QObject::connect(&a, &QApplication::aboutToQuit, [&w] { w.saveOnQuit(); });
    if (const char *imp = std::getenv("CAL_IMPORT")) w.importFile(QString::fromUtf8(imp));   // 試験・移行用
#ifdef TAMAZUSA_FB
    w.showFullScreen();
    QTimer::singleShot(600, [&w] { w.printPositions(); });
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
    tzInstallHomeGesture(a);
#else
    w.resize(tzHostSize()); w.show();
    if (const char *shot = std::getenv("CAL_SHOT"))   // ホストでの見た目の確認用: 画面を PNG に保存して終わる
        QTimer::singleShot(400, [&w, shot, &a] { w.grab().save(QString::fromUtf8(shot)); a.quit(); });
#endif
    return a.exec();
}

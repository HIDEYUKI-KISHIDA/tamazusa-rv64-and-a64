// ToDo(Tamazusa)。やることの一覧(未完が先)+ 追加・編集・完了の切り替え・削除。データは iCalendar の VTODO で、1 件 = 1 ファイル(todo-<番号>.ics)。
// 手本: OPIE の todolist(題名・優先度・期限・完了・メモ、一覧と編集画面を分ける形)。コードの写しはしない(GPL v2 の OPIE を参考にしただけ)。
// 画面の配置、並べ方、削除の 2 段階の確認は自設計。
#include <QApplication>
#include <QWidget>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QListWidget>
#include <QPushButton>
#include <QLabel>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QDir>
#include <QDate>
#include <QDateTime>
#include <QFontDatabase>
#include <QTimer>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include "tododata.h"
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
    if (const char *e = std::getenv("TODO_TODAY")) {          // 試験用: "2026-12-11"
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
    QString pathOf(long id) const { return dir_ + "/todo-" + QString::number(id) + ".ics"; }
    std::vector<todo::Item> loadAll() {
        std::vector<todo::Item> v;
        QDir d(dir_);
        for (const QString &n : d.entryList(QStringList() << "todo-*.ics", QDir::Files)) {
            QString num = n.mid(5, n.size() - 9);
            bool ok = false; long id = num.toLong(&ok);
            if (!ok) continue;
            bool rd = false; std::string raw = readFile(dir_ + "/" + n, &rd);
            todo::Item t;
            if (!rd || !todo::parse(raw, t)) continue;
            t.id = id;
            v.push_back(t);
        }
        std::sort(v.begin(), v.end(), todo::itemLess);
        return v;
    }
    long nextId(const std::vector<todo::Item> &v) const { long m = 0; for (const auto &e : v) m = std::max(m, e.id); return m + 1; }
    bool put(const todo::Item &t) { return writeFile(pathOf(t.id), todo::serialize(t, nowStamp())); }
    bool remove(long id) { return QFile::remove(pathOf(id)); }
private:
    QString dir_;
};

class TodoWidget : public QWidget {
public:
    explicit TodoWidget(const QString &dir) : store_(dir) {
        today_ = todayDays();
        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(4, 4, 4, 4);
        stack_ = new QStackedWidget; outer->addWidget(stack_);
        // ---- 一覧の頁 ----
        auto *lp = new QWidget; auto *lv = new QVBoxLayout(lp); lv->setContentsMargins(2, 2, 2, 2);
        auto *top = new QHBoxLayout;
        bNew_ = new QPushButton(QString::fromUtf8("追加"));
        bEdit_ = new QPushButton(QString::fromUtf8("編集"));
        bDone_ = new QPushButton(QString::fromUtf8("完了"));
        bDel_ = new QPushButton(QString::fromUtf8("削除"));
        bHide_ = new QPushButton(QString::fromUtf8("完了を隠す")); bHide_->setCheckable(true);
        top->addWidget(bNew_); top->addWidget(bEdit_); top->addWidget(bDone_); top->addWidget(bDel_); top->addStretch(1); top->addWidget(bHide_);
        lv->addLayout(top);
        list_ = new QListWidget; lv->addWidget(list_, 1);
        status_ = new QLabel; lv->addWidget(status_);
        stack_->addWidget(lp);
        // ---- 編集の頁 ----
        auto *ep = new QWidget; auto *ev = new QVBoxLayout(ep); ev->setContentsMargins(2, 2, 2, 2);
        title_ = new QLineEdit; title_->setPlaceholderText(QString::fromUtf8("やること")); ev->addWidget(title_);
        auto *pr = new QHBoxLayout;
        prio_ = new QComboBox; prio_->addItem(QString::fromUtf8("高")); prio_->addItem(QString::fromUtf8("普通")); prio_->addItem(QString::fromUtf8("低"));
        prio_->setCurrentIndex(1);
        pr->addWidget(new QLabel(QString::fromUtf8("優先度"))); pr->addWidget(prio_); pr->addStretch(1);
        hasDue_ = new QCheckBox(QString::fromUtf8("期限あり")); pr->addWidget(hasDue_);
        ev->addLayout(pr);
        auto *dr = new QHBoxLayout;
        yS_ = new QSpinBox; yS_->setRange(1970, 2100); mS_ = new QSpinBox; mS_->setRange(1, 12); dS_ = new QSpinBox; dS_->setRange(1, 31);
        dr->addWidget(new QLabel(QString::fromUtf8("期限"))); dr->addWidget(yS_); dr->addWidget(new QLabel(QString::fromUtf8("年")));
        dr->addWidget(mS_); dr->addWidget(new QLabel(QString::fromUtf8("月"))); dr->addWidget(dS_); dr->addWidget(new QLabel(QString::fromUtf8("日")));
        dr->addStretch(1);
        ev->addLayout(dr);
        note_ = new QPlainTextEdit; note_->setPlaceholderText(QString::fromUtf8("メモ")); note_->setMaximumHeight(110); ev->addWidget(note_);
        ime_ = new TzIme(this); ime_->attach(title_); ime_->attach(note_);
        ev->addWidget(ime_->bar());
        kbd_ = new TzKeyboard(this, ime_); ev->addWidget(kbd_);
        auto *eb = new QHBoxLayout;
        eb->addWidget(ime_->toggleButton()); eb->addWidget(kbd_->showButton());
        eb->addStretch(1);
        bSave_ = new QPushButton(QString::fromUtf8("保存"));
        bCancel_ = new QPushButton(QString::fromUtf8("やめる"));
        eb->addWidget(bSave_); eb->addWidget(bCancel_);
        ev->addLayout(eb);
        stack_->addWidget(ep);

        connect(bNew_, &QPushButton::clicked, this, [this] { startEdit(-1); });
        connect(bEdit_, &QPushButton::clicked, this, [this] { startEdit(currentItem()); });
        connect(bDone_, &QPushButton::clicked, this, [this] { toggleDone(); });
        connect(bDel_, &QPushButton::clicked, this, [this] { del(); });
        connect(bHide_, &QPushButton::toggled, this, [this] { refresh(); });
        connect(list_, &QListWidget::itemDoubleClicked, this, [this] { toggleDone(); });
        connect(bSave_, &QPushButton::clicked, this, [this] { finishEdit(true); });
        connect(bCancel_, &QPushButton::clicked, this, [this] { finishEdit(false); });
        connect(hasDue_, &QCheckBox::toggled, this, [this](bool on) { for (QSpinBox *s : { yS_, mS_, dS_ }) s->setEnabled(on); });
        connect(yS_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { fixDayMax(); });
        connect(mS_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { fixDayMax(); });
        delTimer_.setSingleShot(true);
        connect(&delTimer_, &QTimer::timeout, this, [this] { disarmDelete(); });
        all_ = store_.loadAll();
        refresh();
    }
    // 取り込み(試験・移行用): .ics ファイルの最初の VTODO を新しい項目にする
    bool importFile(const QString &path) {
        bool rd = false; std::string raw = readFile(path, &rd);
        todo::Item t; bool ok = rd && todo::parse(raw, t);
        if (ok) { t.id = store_.nextId(all_); ok = store_.put(t); }
#ifdef TAMAZUSA_FB
        std::printf("QT todo import ok=%d\n", ok ? 1 : 0); std::fflush(stdout);
#endif
        all_ = store_.loadAll(); refresh();
        return ok;
    }
private:
    int currentItem() const {
        int r = list_->currentRow();
        return (r < 0 || r >= (int)shown_.size()) ? -1 : shown_[r];
    }
    static QString prioText(int p) { return QString::fromUtf8(p == 0 || p == 5 ? "普" : p < 5 ? "高" : "低"); }
    void refresh(long keepId = -1) {
        list_->clear(); shown_.clear();
        int open = 0, row = -1;
        for (size_t i = 0; i < all_.size(); i++) {
            const todo::Item &t = all_[i];
            if (!t.done) open++;
            if (bHide_->isChecked() && t.done) continue;
            if (t.id == keepId) row = (int)shown_.size();
            shown_.push_back((int)i);
            QString s = QString(t.done ? "[x] " : "[ ] ") + prioText(t.priority) + " ";
            if (t.hasDue) s += Q(dateStr(t.dueDay)) + " ";
            s += t.summary.empty() ? QString::fromUtf8("(題名なし)") : Q(t.summary);
            list_->addItem(s);
        }
        if (list_->count() > 0) list_->setCurrentRow(row >= 0 ? row : 0);
        status_->setText(QString::fromUtf8("未完 %1 / 全部 %2").arg(open).arg((int)all_.size()));
        disarmDelete();
#ifdef TAMAZUSA_FB
        std::printf("QT todo shown=%d open=%d total=%d\n", list_->count(), open, (int)all_.size());
        for (int r = 0; r < list_->count(); r++) std::printf("QT todo list %d %s\n", r, list_->item(r)->text().toUtf8().constData());
        std::fflush(stdout);
#endif
    }
    void fixDayMax() { dS_->setMaximum(cal::daysInMonth(yS_->value(), mS_->value())); }
    void startEdit(int i) {
        editing_ = i;
        todo::Item t;
        if (i >= 0) t = all_[i];
        long d = t.hasDue ? t.dueDay : today_;
        int y, m, dd; cal::civilFromDays(d, y, m, dd);
        yS_->setValue(y); mS_->setValue(m); fixDayMax(); dS_->setValue(dd);
        hasDue_->setChecked(t.hasDue);
        for (QSpinBox *s : { yS_, mS_, dS_ }) s->setEnabled(t.hasDue);
        prio_->setCurrentIndex(t.priority == 0 || t.priority == 5 ? 1 : t.priority < 5 ? 0 : 2);
        title_->setText(Q(t.summary)); note_->setPlainText(Q(t.description));
        stack_->setCurrentIndex(1);
        title_->setFocus();
#ifdef TAMAZUSA_FB
        QTimer::singleShot(300, this, [this] { printPositions(); });
#endif
    }
    void finishEdit(bool save) {
        long keep = -1;
        if (save) {
            todo::Item t;
            if (editing_ >= 0) t = all_[editing_]; else t.id = store_.nextId(all_);
            t.summary = S(title_->text().trimmed()); t.description = S(note_->toPlainText());
            t.hasDue = hasDue_->isChecked();
            if (t.hasDue) { t.dueDay = cal::daysFromCivil(yS_->value(), mS_->value(), dS_->value()); if (editing_ < 0) t.dueMin = -1; }
            int pi = prio_->currentIndex(), cur = t.priority ? t.priority : 5;
            int curIdx = cur < 5 ? 0 : cur == 5 ? 1 : 2;
            if (curIdx != pi || editing_ < 0) t.priority = pi == 0 ? 1 : pi == 2 ? 9 : 0;   // 区分を変えなければ、元の値(3 など)を保つ。「普通」は指定なし
            bool ok = store_.put(t);
            keep = t.id;
            all_ = store_.loadAll();
#ifdef TAMAZUSA_FB
            std::printf("QT todo saved n=%d ok=%d\n", (int)all_.size(), ok ? 1 : 0); std::fflush(stdout);
#endif
        }
        stack_->setCurrentIndex(0);
        refresh(keep);
    }
    void toggleDone() {
        int i = currentItem();
        if (i < 0) return;
        todo::Item t = all_[i];
        t.done = !t.done;
        bool ok = store_.put(t);
        all_ = store_.loadAll();
#ifdef TAMAZUSA_FB
        std::printf("QT todo done id=%ld state=%d ok=%d\n", t.id, t.done ? 1 : 0, ok ? 1 : 0); std::fflush(stdout);
#endif
        refresh();
    }
    // 削除は 2 回押す(1 回目でボタンが「本当に削除」に変わり、3 秒以内にもう一度押すと消える)
    void del() {
        int i = currentItem();
        if (i < 0) return;
        if (!armed_) { armed_ = true; bDel_->setText(QString::fromUtf8("本当に削除")); delTimer_.start(3000); return; }
        store_.remove(all_[i].id);
        all_ = store_.loadAll();
#ifdef TAMAZUSA_FB
        std::printf("QT todo deleted n=%d\n", (int)all_.size()); std::fflush(stdout);
#endif
        refresh();
    }
    void disarmDelete() { armed_ = false; delTimer_.stop(); bDel_->setText(QString::fromUtf8("削除")); }
#ifdef TAMAZUSA_FB
public:
    void printPositions() {
        for (QPushButton *b : { bNew_, bEdit_, bDone_, bDel_, bHide_, bSave_, bCancel_ }) {
            if (!b->isVisible()) continue;
            QPoint c = b->mapTo(window(), b->rect().center());
            std::printf("QT btn %s %d %d\n", b->text().toUtf8().constData(), c.x(), c.y());
        }
        kbd_->printPositions();
        std::printf("QT todo ready\n"); std::fflush(stdout);
    }
private:
#endif
public:
    // 外から終わる合図(SIGTERM)が来たとき: 編集中なら、書きかけを保存して終える(題名が空なら何もしない)
    void saveOnQuit() { if (stack_->currentIndex() == 1 && (!title_->text().trimmed().isEmpty())) finishEdit(true); }
private:
    Store store_; std::vector<todo::Item> all_; std::vector<int> shown_; long today_; int editing_ = -1; bool armed_ = false;
    QTimer delTimer_;
    QStackedWidget *stack_; QListWidget *list_; QLabel *status_;
    QPushButton *bNew_, *bEdit_, *bDone_, *bDel_, *bHide_, *bSave_, *bCancel_;
    QLineEdit *title_; QPlainTextEdit *note_; TzIme *ime_; TzKeyboard *kbd_; QCheckBox *hasDue_; QComboBox *prio_; QSpinBox *yS_, *mS_, *dS_;
};

// 保存先: 環境変数 TODO_DIR、無ければ /data(書き込めるディスク)、それも無ければ /tmp。サブディレクトリは作らない
static QString dataDir() {
    const char *e = std::getenv("TODO_DIR");
    if (e && *e) return QString::fromUtf8(e);
    QFile probe("/data/.todo_probe");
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
    TodoWidget w(dataDir());
    QObject::connect(&a, &QApplication::aboutToQuit, [&w] { w.saveOnQuit(); });
    if (const char *imp = std::getenv("TODO_IMPORT")) w.importFile(QString::fromUtf8(imp));   // 試験・移行用
#ifdef TAMAZUSA_FB
    w.showFullScreen();
    QTimer::singleShot(600, [&w] { w.printPositions(); });
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
    tzInstallHomeGesture(a);
#else
    w.resize(tzHostSize()); w.show();
    if (const char *shot = std::getenv("TODO_SHOT"))   // ホストでの見た目の確認用: 画面を PNG に保存して終わる
        QTimer::singleShot(400, [&w, shot, &a] { w.grab().save(QString::fromUtf8(shot)); a.quit(); });
#endif
    return a.exec();
}

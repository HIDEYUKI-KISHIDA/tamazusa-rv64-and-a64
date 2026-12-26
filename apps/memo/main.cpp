// メモ(Tamazusa)。1 メモ = 1 ファイル(UTF-8 の平文)。ファイル名は memo-<番号>.txt。
// 手本: OPIE の notes(一覧 + 編集の分け方、1 メモ 1 .txt ファイル、題名は先頭行)と textedit(文字コードの扱い)。
// コードの写しはしない(GPL v2 の OPIE を参考にしただけ)。画面と削除の 2 段階の確認は自設計。
// ザウルス純正のメモ帳のコードではない。JIS・EUC・Shift_JIS を読めるのは、純正の機能の記述に合わせた自前の設計。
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
#include <QFile>
#include <QDir>
#include <QFontDatabase>
#include <QTimer>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include "textenc.h"
#include "../common/tz_home.h"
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
    QFile f(path);   // QSaveFile は rename を使うので使わず、直接書く(ext2/tmpfs とも確実)
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    bool ok = f.write(data.data(), (qint64)data.size()) == (qint64)data.size();
    f.close();
    return ok;
}

struct Note { long id; std::string text; };   // text は UTF-8・改行は \n

// 題名 = 先頭の空でない行(最大 40 文字)
static QString titleOf(const std::string &text) {
    QString t = Q(text);
    for (const QString &line : t.split('\n')) {
        QString s = line.trimmed();
        if (!s.isEmpty()) return s.left(40);
    }
    return QString::fromUtf8("<空>");
}

class Store {
public:
    explicit Store(const QString &dir) : dir_(dir) {}
    const QString &dir() const { return dir_; }
    QString pathOf(long id) const { return dir_ + "/memo-" + QString::number(id) + ".txt"; }
    // 全部を読む。新しい番号が先(編集すると新しい番号で書き直すので、最近触ったものが先頭になる)
    std::vector<Note> loadAll() {
        std::vector<Note> v;
        QDir d(dir_);
        for (const QString &n : d.entryList(QStringList() << "memo-*.txt", QDir::Files)) {
            QString num = n.mid(5, n.size() - 9);
            bool ok = false; long id = num.toLong(&ok);
            if (!ok) continue;
            bool rd = false; std::string raw = readFile(dir_ + "/" + n, &rd);
            if (!rd) continue;
            v.push_back({ id, tenc::toUtf8(raw) });   // 古い文字コードのファイルも読める。書き直すまでは元のまま
        }
        std::sort(v.begin(), v.end(), [](const Note &a, const Note &b) { return a.id > b.id; });
        return v;
    }
    long nextId(const std::vector<Note> &v) const { return v.empty() ? 1 : v.front().id + 1; }
    bool put(long id, const std::string &text) { return writeFile(pathOf(id), text); }
    bool remove(long id) { return QFile::remove(pathOf(id)); }
private:
    QString dir_;
};

class MemoWidget : public QWidget {
public:
    explicit MemoWidget(const QString &dir) : store_(dir) {
        auto *outer = new QVBoxLayout(this);
        stack_ = new QStackedWidget; outer->addWidget(stack_);
        // 一覧の頁
        auto *lp = new QWidget; auto *lv = new QVBoxLayout(lp);
        auto *top = new QHBoxLayout;
        search_ = new QLineEdit; search_->setPlaceholderText(QString::fromUtf8("検索"));
        bNew_ = new QPushButton(QString::fromUtf8("追加"));
        bEdit_ = new QPushButton(QString::fromUtf8("編集"));
        bDel_ = new QPushButton(QString::fromUtf8("削除"));
        top->addWidget(search_, 1); top->addWidget(bNew_); top->addWidget(bEdit_); top->addWidget(bDel_);
        lv->addLayout(top);
        list_ = new QListWidget; lv->addWidget(list_, 1);
        status_ = new QLabel; lv->addWidget(status_);
        stack_->addWidget(lp);
        // 編集の頁
        auto *ep = new QWidget; auto *ev = new QVBoxLayout(ep);
        editor_ = new QPlainTextEdit; ev->addWidget(editor_, 1);
        ime_ = new TzIme(this); ime_->attach(editor_); ime_->attach(search_);
        ev->addWidget(ime_->bar());
        kbd_ = new TzKeyboard(this, ime_); ev->addWidget(kbd_);
        auto *eb = new QHBoxLayout;
        count_ = new QLabel;
        bSave_ = new QPushButton(QString::fromUtf8("保存"));
        bCancel_ = new QPushButton(QString::fromUtf8("やめる"));
        eb->addWidget(ime_->toggleButton()); eb->addWidget(kbd_->showButton()); eb->addWidget(count_, 1); eb->addWidget(bSave_); eb->addWidget(bCancel_);
        ev->addLayout(eb);
        stack_->addWidget(ep);

        connect(search_, &QLineEdit::textChanged, this, [this] { refresh(); });
        connect(bNew_, &QPushButton::clicked, this, [this] { startEdit(-1); });
        connect(bEdit_, &QPushButton::clicked, this, [this] { startEdit(currentIndex()); });
        connect(bDel_, &QPushButton::clicked, this, [this] { del(); });
        connect(list_, &QListWidget::itemDoubleClicked, this, [this] { startEdit(currentIndex()); });
        connect(bSave_, &QPushButton::clicked, this, [this] { finishEdit(true); });
        connect(bCancel_, &QPushButton::clicked, this, [this] { finishEdit(false); });
        connect(editor_, &QPlainTextEdit::textChanged, this, [this] { count_->setText(QString::fromUtf8("%1 文字").arg(editor_->toPlainText().size())); });
        delTimer_.setSingleShot(true);
        connect(&delTimer_, &QTimer::timeout, this, [this] { disarmDelete(); });
        all_ = store_.loadAll();
        refresh();
    }
    // 取り込み(試験・移行用): 文字コードを判定して UTF-8 の新しいメモにする
    bool importFile(const QString &path) {
        bool ok = false; std::string raw = readFile(path, &ok);
        if (!ok) return false;
        const char *nm = nullptr;
        std::string t = tenc::toUtf8(raw, &nm);
        long id = store_.nextId(all_);
        bool w = store_.put(id, t);
#ifdef TAMAZUSA_FB
        std::printf("QT memo import %s ok=%d\n", nm, w ? 1 : 0); std::fflush(stdout);
#endif
        all_ = store_.loadAll(); refresh();
        return w;
    }
private:
    int currentIndex() const {                // 画面の行 → all_ の添字
        int r = list_->currentRow();
        if (r < 0 || r >= (int)shown_.size()) return -1;
        return shown_[r];
    }
    void refresh() {
        QString q = search_->text().trimmed();
        list_->clear(); shown_.clear();
        for (size_t i = 0; i < all_.size(); i++) {
            if (!q.isEmpty() && !Q(all_[i].text).contains(q, Qt::CaseInsensitive)) continue;
            shown_.push_back((int)i);
            list_->addItem(titleOf(all_[i].text));
        }
        if (list_->count() > 0) list_->setCurrentRow(0);
        status_->setText(QString::fromUtf8("%1 件").arg(list_->count()));
        disarmDelete();
#ifdef TAMAZUSA_FB
        std::printf("QT memo shown=%d total=%d\n", list_->count(), (int)all_.size());
        for (int r = 0; r < list_->count(); r++) std::printf("QT memo list %d %s\n", r, list_->item(r)->text().toUtf8().constData());
        std::fflush(stdout);
#endif
    }
    void startEdit(int i) {
        editing_ = i;
        editor_->setPlainText(i >= 0 ? Q(all_[i].text) : QString());
        stack_->setCurrentIndex(1);
        editor_->setFocus();
#ifdef TAMAZUSA_FB
        QTimer::singleShot(300, this, [this] { printPositions(); });
#endif
    }
    void finishEdit(bool save) {
        if (save) {
            std::string t = S(editor_->toPlainText());
            bool blank = Q(t).trimmed().isEmpty();
            if (editing_ >= 0) {
                long oldId = all_[editing_].id;
                if (blank) { store_.remove(oldId); }                       // 空にして保存 = 削除
                else {            // 新しい番号で書き直して、古い方を消す(最近触った順にするため)
                    long id = store_.nextId(all_);
                    if (store_.put(id, t)) store_.remove(oldId);
                }
            } else if (!blank) {
                store_.put(store_.nextId(all_), t);
            }
            all_ = store_.loadAll();
#ifdef TAMAZUSA_FB
            std::printf("QT memo saved n=%d ok=1\n", (int)all_.size()); std::fflush(stdout);
#endif
        }
        stack_->setCurrentIndex(0);
        search_->clear();
        refresh();
    }
    // 削除は 2 回押す(1 回目でボタンが「本当に削除」に変わり、3 秒以内にもう一度押すと消える)
    void del() {
        int i = currentIndex();
        if (i < 0) return;
        if (!armed_) {
            armed_ = true; bDel_->setText(QString::fromUtf8("本当に削除"));
            delTimer_.start(3000);
            return;
        }
        store_.remove(all_[i].id);
        all_ = store_.loadAll();
#ifdef TAMAZUSA_FB
        std::printf("QT memo deleted n=%d\n", (int)all_.size()); std::fflush(stdout);
#endif
        refresh();
    }
    void disarmDelete() { armed_ = false; delTimer_.stop(); bDel_->setText(QString::fromUtf8("削除")); }
#ifdef TAMAZUSA_FB
public:
    void printPositions() {
        for (QPushButton *b : { bNew_, bEdit_, bDel_, bSave_, bCancel_ }) {
            if (!b->isVisible()) continue;
            QPoint c = b->mapTo(window(), b->rect().center());
            std::printf("QT btn %s %d %d\n", b->text().toUtf8().constData(), c.x(), c.y());
        }
        if (search_->isVisible()) {
            QPoint c = search_->mapTo(window(), search_->rect().center());
            std::printf("QT btn SEARCH %d %d\n", c.x(), c.y());
        }
        kbd_->printPositions();
        std::printf("QT memo ready\n"); std::fflush(stdout);
    }
private:
#endif
public:
    // 外から終わる合図(SIGTERM)が来たとき: 編集中なら、書きかけを保存して終える(題名・本文が空なら何もしない)
    void saveOnQuit() { if (stack_->currentIndex() == 1 && (!editor_->toPlainText().isEmpty())) finishEdit(true); }
private:
    Store store_; std::vector<Note> all_; std::vector<int> shown_; int editing_ = -1; bool armed_ = false;
    QTimer delTimer_;
    QStackedWidget *stack_; QLineEdit *search_; QListWidget *list_; QLabel *status_, *count_;
    QPushButton *bNew_, *bEdit_, *bDel_, *bSave_, *bCancel_; QPlainTextEdit *editor_; TzIme *ime_; TzKeyboard *kbd_;
};

// 保存先: 環境変数 MEMO_DIR、無ければ /data(書き込めるディスク)、それも無ければ /tmp。サブディレクトリは作らない
static QString dataDir() {
    const char *e = std::getenv("MEMO_DIR");
    if (e && *e) return QString::fromUtf8(e);
    QFile probe("/data/.memo_probe");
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
    MemoWidget w(dataDir());
    QObject::connect(&a, &QApplication::aboutToQuit, [&w] { w.saveOnQuit(); });
    if (const char *imp = std::getenv("QT_MEMO_IMPORT")) w.importFile(QString::fromUtf8(imp));   // 試験・移行用
#ifdef TAMAZUSA_FB
    w.showFullScreen();
    QTimer::singleShot(600, [&w] { w.printPositions(); });
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
    tzInstallHomeGesture(a);
#else
    w.resize(tzHostSize()); w.show();
    if (const char *shot = std::getenv("MEMO_SHOT"))   // ホストでの見た目の確認用: 画面を PNG に保存して終わる
        QTimer::singleShot(400, [&w, shot, &a] { w.grab().save(QString::fromUtf8(shot)); a.quit(); });
#endif
    return a.exec();
}

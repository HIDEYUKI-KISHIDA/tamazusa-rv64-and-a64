// 連絡先(Tamazusa)。データは vCard 3.0(UTF-8)の 1 ファイル。iPhone / Android の .vcf を取り込み・書き出しできる。
// 画面の作りは自設計(OPIE addressbook の「一覧 + 編集」の分け方に倣う)。
#include <QApplication>
#include <QWidget>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QListWidget>
#include <QPushButton>
#include <QComboBox>
#include <QScrollArea>
#include <QMessageBox>
#include <QInputDialog>
#include <QLabel>
#include <QFile>
#include <QSaveFile>
#include <QFontDatabase>
#include <QTimer>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include "vcard.h"
#include "../common/tz_home.h"
#include "../common/tz_touch.h"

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

// TEL の種類(画面の選択肢 ⇔ vCard の TYPE)
struct Kind { const char *label; const char *type; };
static const Kind kTelKinds[] = { {"携帯", "CELL"}, {"自宅", "HOME"}, {"勤務先", "WORK"}, {"FAX", "FAX"}, {"その他", "VOICE"} };
static const int kTelKindN = 5;

static int telKindIndex(const vc::Typed &t) {
    for (auto &x : t.types) {
        if (x == "CELL" || x == "IPHONE" || x == "MOBILE") return 0;
    }
    for (auto &x : t.types) {
        if (x == "FAX") return 3;
        if (x == "HOME") return 1;
        if (x == "WORK") return 2;
    }
    // iPhone/Android: 種別が pref だけでも、ラベルが Mobile・iPhone・携帯 なら携帯とみなす
    {
        std::string l = t.label;
        for (auto &ch : l) ch = (char)toupper((unsigned char)ch);
        if (l.find("MOBILE") != std::string::npos || l.find("IPHONE") != std::string::npos ||
            l.find("CELL") != std::string::npos || l.find("\xE6\x90\xBA\xE5\xB8\xAF") != std::string::npos ||
            l.find("\xE3\x83\xA2\xE3\x83\x90\xE3\x82\xA4\xE3\x83\xAB") != std::string::npos) return 0;
    }
    return 4;
}

class EditPage : public QWidget {
    Q_OBJECT
public:
    EditPage() {
        auto *outer = new QVBoxLayout(this);
        auto *scroll = new QScrollArea; scroll->setWidgetResizable(true);
        auto *inner = new QWidget; auto *form = new QFormLayout(inner);
        auto mk = [&](QLineEdit *&e, const QString &lab) { e = new QLineEdit; form->addRow(lab, e); };
        mk(family_, "姓"); mk(given_, "名"); mk(pfamily_, "姓ふりがな"); mk(pgiven_, "名ふりがな");
        mk(org_, "会社"); mk(title_, "役職");
        for (int i = 0; i < 3; i++) {
            auto *row = new QHBoxLayout; telKind_[i] = new QComboBox;
            for (auto &k : kTelKinds) telKind_[i]->addItem(Q(k.label));
            tel_[i] = new QLineEdit; row->addWidget(telKind_[i]); row->addWidget(tel_[i], 1);
            form->addRow(QString("電話%1").arg(i + 1), row);
        }
        mk(mail1_, "メール1"); mk(mail2_, "メール2");
        mk(zip_, "郵便番号"); mk(adr_, "住所"); mk(bday_, "誕生日(1990-12-31)"); mk(url_, "URL");
        note_ = new QPlainTextEdit; note_->setFixedHeight(60); form->addRow("メモ", note_);
        scroll->setWidget(inner);
        outer->addWidget(scroll, 1);
        auto *bar = new QHBoxLayout;
        save_ = new QPushButton("保存"); cancel_ = new QPushButton("戻る");
        bar->addWidget(save_); bar->addWidget(cancel_);
        outer->addLayout(bar);
        connect(save_, &QPushButton::clicked, this, &EditPage::saved);
        connect(cancel_, &QPushButton::clicked, this, &EditPage::canceled);
    }
    void load(const vc::Contact &c) {
        cur_ = c;
        family_->setText(Q(c.family)); given_->setText(Q(c.given));
        pfamily_->setText(Q(c.pfamily)); pgiven_->setText(Q(c.pgiven));
        org_->setText(Q(c.org)); title_->setText(Q(c.title));
        for (int i = 0; i < 3; i++) {
            if ((size_t)i < c.tels.size()) { tel_[i]->setText(Q(c.tels[i].value)); telKind_[i]->setCurrentIndex(telKindIndex(c.tels[i])); }
            else { tel_[i]->clear(); telKind_[i]->setCurrentIndex(i < 2 ? i : 2); }
        }
        mail1_->setText(c.emails.size() > 0 ? Q(c.emails[0].value) : QString());
        mail2_->setText(c.emails.size() > 1 ? Q(c.emails[1].value) : QString());
        zip_->setText(c.adrs.empty() ? QString() : Q(c.adrs[0].zip));
        adr_->setText(c.adrs.empty() ? QString() : Q(joinAdr(c.adrs[0])));
        bday_->setText(Q(c.bday));
        url_->setText(c.urls.empty() ? QString() : Q(c.urls[0].value));
        note_->setPlainText(Q(c.note));
        family_->setFocus();
    }
    vc::Contact result() const {
        vc::Contact c = cur_;
        c.family = S(family_->text().trimmed()); c.given = S(given_->text().trimmed());
        c.pfamily = S(pfamily_->text().trimmed()); c.pgiven = S(pgiven_->text().trimmed());
        c.org = S(org_->text().trimmed()); c.title = S(title_->text().trimmed());
        c.fn.clear();                                   // 氏名が変わったら FN も作り直す
        { std::string d = c.family; if (!c.given.empty()) d += (d.empty() ? "" : " ") + c.given; c.fn = d; }
        // 電話: 先頭 3 件をフォームで置き換え、4 件目以降は残す
        std::vector<vc::Typed> tels;
        for (int i = 0; i < 3; i++) {
            std::string v = S(tel_[i]->text().trimmed());
            if (v.empty()) continue;
            vc::Typed t; t.value = v;
            if ((size_t)i < cur_.tels.size() && telKindIndex(cur_.tels[i]) == telKind_[i]->currentIndex()) t = cur_.tels[i], t.value = v;
            else t.types.push_back(kTelKinds[telKind_[i]->currentIndex()].type);
            tels.push_back(t);
        }
        for (size_t i = 3; i < cur_.tels.size(); i++) tels.push_back(cur_.tels[i]);
        c.tels = tels;
        std::vector<vc::Typed> mails;
        std::string m[2] = { S(mail1_->text().trimmed()), S(mail2_->text().trimmed()) };
        for (int i = 0; i < 2; i++) {
            if (m[i].empty()) continue;
            vc::Typed t = (size_t)i < cur_.emails.size() ? cur_.emails[i] : vc::Typed();
            t.value = m[i]; if (t.types.empty()) t.types.push_back("INTERNET");
            mails.push_back(t);
        }
        for (size_t i = 2; i < cur_.emails.size(); i++) mails.push_back(cur_.emails[i]);
        c.emails = mails;
        std::string adr = S(adr_->text().trimmed()), zip = S(zip_->text().trimmed());
        if (adr.empty() && zip.empty()) { if (!c.adrs.empty()) c.adrs.erase(c.adrs.begin()); }
        else {
            vc::Address a = c.adrs.empty() ? vc::Address() : c.adrs[0];
            if (c.adrs.empty()) a.types.push_back("HOME");
            // 1 行の住所は「その他」へ入れ、元の細かい項目(市・県など)は、画面で触らなければそのまま
            if (adr != joinAdr(a)) { a.street = adr; a.city.clear(); a.region.clear(); a.country.clear(); a.pobox.clear(); a.ext.clear(); }
            a.zip = zip;
            if (c.adrs.empty()) c.adrs.push_back(a); else c.adrs[0] = a;
        }
        c.bday = S(bday_->text().trimmed());
        std::string url = S(url_->text().trimmed());
        if (url.empty()) { if (!c.urls.empty()) c.urls.erase(c.urls.begin()); }
        else { if (c.urls.empty()) c.urls.push_back(vc::Typed()); c.urls[0].value = url; }
        c.note = S(note_->toPlainText());
        return c;
    }
    QPushButton *save_, *cancel_;
signals:
    void saved();
    void canceled();
private:
    static std::string joinAdr(const vc::Address &a) {
        std::string s;
        for (const std::string *p : { &a.region, &a.city, &a.street, &a.ext, &a.pobox, &a.country }) {
            if (p->empty()) continue;
            s += *p;
        }
        return s;
    }
    vc::Contact cur_;
    QLineEdit *family_, *given_, *pfamily_, *pgiven_, *org_, *title_, *tel_[3], *mail1_, *mail2_, *zip_, *adr_, *bday_, *url_;
    QComboBox *telKind_[3];
    QPlainTextEdit *note_;
};

class ContactsWidget : public QWidget {
    Q_OBJECT
public:
    ContactsWidget(const QString &path) : path_(path) {
        auto *lay = new QVBoxLayout(this); lay->setContentsMargins(4, 4, 4, 4);
        stack_ = new QStackedWidget; lay->addWidget(stack_);
        auto *main = new QWidget; auto *ml = new QVBoxLayout(main);
        search_ = new QLineEdit; search_->setPlaceholderText("検索（名前・ふりがな・会社・電話）");
        list_ = new QListWidget;
        auto *bar = new QHBoxLayout;
        auto mkb = [&](const QString &t) { auto *b = new QPushButton(t); b->setFocusPolicy(Qt::NoFocus); bar->addWidget(b); return b; };
        bNew_ = mkb("新規"); bEdit_ = mkb("編集"); bDel_ = mkb("削除"); bImp_ = mkb("取り込み"); bExp_ = mkb("書き出し");
        ml->addWidget(search_); ml->addWidget(list_, 1); ml->addLayout(bar);
        status_ = new QLabel; ml->addWidget(status_);
        edit_ = new EditPage;
        stack_->addWidget(main); stack_->addWidget(edit_);
        connect(search_, &QLineEdit::textChanged, this, [this] { refresh(); });
        connect(bNew_, &QPushButton::clicked, this, [this] { startEdit(-1); });
        connect(bEdit_, &QPushButton::clicked, this, [this] { startEdit(currentIndex()); });
        connect(list_, &QListWidget::itemActivated, this, [this] { startEdit(currentIndex()); });
        connect(bDel_, &QPushButton::clicked, this, [this] { del(); });
        connect(bImp_, &QPushButton::clicked, this, [this] { importDialog(); });
        connect(bExp_, &QPushButton::clicked, this, [this] { exportDialog(); });
        connect(edit_, &EditPage::saved, this, [this] { finishEdit(true); });
        connect(edit_, &EditPage::canceled, this, [this] { finishEdit(false); });
        bool ok = false;
        std::string t = readFile(path_, &ok);
        if (ok) all_ = vc::parse(t);
        refresh();
    }
    int importText(const std::string &text, int *skipped = nullptr) {
        auto v = vc::parse(text); int n = 0, sk = 0;
        for (auto &c : v) {
            bool dup = false;
            for (auto &o : all_) if (same(o, c)) { dup = true; break; }
            if (dup) { sk++; continue; }
            if (c.uid.empty()) c.uid = newUid();
            all_.push_back(c); n++;
        }
        if (skipped) *skipped = sk;
        persist(); refresh();
        return n;
    }
    QList<QPushButton *> buttons() const { return { bNew_, bEdit_, bDel_, bImp_, bExp_, edit_->save_, edit_->cancel_ }; }
    QLineEdit *search() const { return search_; }
    QListWidget *list() const { return list_; }
private:
    static bool same(const vc::Contact &a, const vc::Contact &b) {
        if (!a.uid.empty() && a.uid == b.uid) return true;
        if (a.family != b.family || a.given != b.given) return false;
        std::string ta = a.tels.empty() ? "" : a.tels[0].value, tb = b.tels.empty() ? "" : b.tels[0].value;
        return ta == tb;
    }
    std::string newUid() { return "tamazusa-" + std::to_string(++uidSeq_) + "-" + std::to_string((long)std::time(nullptr)); }
    int currentIndex() const {
        auto *it = list_->currentItem();
        return it ? it->data(Qt::UserRole).toInt() : -1;
    }
    void refresh() {
        std::vector<int> idx;
        QString q = search_->text().trimmed().toLower();
        for (size_t i = 0; i < all_.size(); i++) {
            const auto &c = all_[i];
            if (!q.isEmpty()) {
                QString hay = Q(c.display() + " " + c.pfamily + c.pgiven + " " + c.org);
                for (auto &t : c.tels) hay += " " + Q(t.value);
                if (!hay.toLower().contains(q)) continue;
            }
            idx.push_back((int)i);
        }
        std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) { return all_[a].sortKey() < all_[b].sortKey(); });
        list_->clear();
        for (int i : idx) {
            const auto &c = all_[i];
            QString line = Q(c.display());
            if (!c.tels.empty()) line += "    " + Q(c.tels[0].value);
            auto *it = new QListWidgetItem(line); it->setData(Qt::UserRole, i);
            list_->addItem(it);
        }
        if (list_->count() > 0) list_->setCurrentRow(0);
        status_->setText(QString("%1 件").arg(list_->count()));
#ifdef TAMAZUSA_FB
        std::printf("QT shown=%d total=%d\n", list_->count(), (int)all_.size());
        for (int r = 0; r < list_->count(); r++) std::printf("QT list %d %s\n", r, list_->item(r)->text().toUtf8().constData());
        std::fflush(stdout);
#endif
    }
    void startEdit(int i) {
        editing_ = i;
        edit_->load(i >= 0 ? all_[i] : vc::Contact());
        stack_->setCurrentIndex(1);
#ifdef TAMAZUSA_FB
        QTimer::singleShot(300, this, [this] { printPositions(); });
#endif
    }
    void finishEdit(bool save) {
        if (save) {
            vc::Contact c = edit_->result();
            if (c.empty()) { QMessageBox::information(this, "連絡先", "何も入力されていません"); return; }
            if (editing_ >= 0) all_[editing_] = c;
            else { if (c.uid.empty()) c.uid = newUid(); all_.push_back(c); }
            persist();
        }
        stack_->setCurrentIndex(0);
        refresh();
    }
    void del() {
        int i = currentIndex();
        if (i < 0) return;
        if (QMessageBox::question(this, "削除", Q(all_[i].display()) + " を消しますか?") != QMessageBox::Yes) return;
        all_.erase(all_.begin() + i);
        persist(); refresh();
    }
    void persist() {
        bool ok = writeFile(path_, vc::write(all_));
        if (!ok) status_->setText("保存に失敗しました: " + path_);
#ifdef TAMAZUSA_FB
        std::printf("QT saved=%d ok=%d\n", (int)vc::parse(readFile(path_)).size(), ok ? 1 : 0); std::fflush(stdout);
#endif
    }
    void importDialog() {
        bool ok = false;
        QString p = QInputDialog::getText(this, "取り込み", "取り込む .vcf のパス(iPhone / Android から書き出したもの)", QLineEdit::Normal, "/data/import.vcf", &ok);
        if (!ok || p.isEmpty()) return;
        bool rd = false; std::string t = readFile(p, &rd);
        if (!rd) { QMessageBox::warning(this, "取り込み", "ファイルを開けません: " + p); return; }
        int sk = 0; int n = importText(t, &sk);
        QMessageBox::information(this, "取り込み", QString("%1 件を取り込みました(重複 %2 件は飛ばしました)").arg(n).arg(sk));
    }
    void exportDialog() {
        bool ok = false;
        QString p = QInputDialog::getText(this, "書き出し", "書き出す先(.vcf)。iPhone・Android へはこのファイルを渡します", QLineEdit::Normal, "/data/export.vcf", &ok);
        if (!ok || p.isEmpty()) return;
        bool w = writeFile(p, vc::write(all_));
        QMessageBox::information(this, "書き出し", w ? QString("%1 件を書き出しました").arg(all_.size()) : "書き出せませんでした");
    }
#ifdef TAMAZUSA_FB
public:
    void printPositions() {
        for (QPushButton *b : buttons()) {
            if (!b->isVisible()) continue;
            QPoint c = b->mapTo(window(), b->rect().center());
            std::printf("QT btn %s %d %d\n", b->text().toUtf8().constData(), c.x(), c.y());
        }
        if (search_->isVisible()) {
            QPoint c = search_->mapTo(window(), search_->rect().center());
            std::printf("QT btn SEARCH %d %d\n", c.x(), c.y());
        }
        std::printf("QT contacts ready\n"); std::fflush(stdout);
    }
private:
#endif
    QString path_; std::vector<vc::Contact> all_; long uidSeq_ = 0; int editing_ = -1;
    QStackedWidget *stack_; QLineEdit *search_; QListWidget *list_; QLabel *status_;
    QPushButton *bNew_, *bEdit_, *bDel_, *bImp_, *bExp_; EditPage *edit_;
};

static QString dataPath() {
    const char *e = std::getenv("CONTACTS_FILE");
    if (e && *e) return QString::fromUtf8(e);
    QFile probe("/data/.contacts_probe");           // /data(書き込めるディスク)があればそこへ。無ければ /tmp
    if (probe.open(QIODevice::WriteOnly)) { probe.close(); probe.remove(); return "/data/contacts.vcf"; }
    return "/tmp/contacts.vcf";
}

int main(int argc, char **argv) {
    QApplication a(argc, argv);
    tzApplyTouch(a);
#ifdef TAMAZUSA_FB
    int id = QFontDatabase::addApplicationFont("/ipag.ttf");
    QStringList fl = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (!fl.isEmpty()) a.setFont(QFont(fl.at(0), 11));
#endif
    ContactsWidget w(dataPath());
    if (const char *imp = std::getenv("QT_CONTACTS_IMPORT")) {   // 試験・移行用: 起動時に取り込む
        bool ok = false; std::string t = readFile(QString::fromUtf8(imp), &ok);
        if (ok) w.importText(t);
    }
#ifdef TAMAZUSA_FB
    w.showFullScreen();
    QTimer::singleShot(600, [&w] { w.printPositions(); });
    if (int ms = tzAppTimeoutMs()) QTimer::singleShot(ms, &a, &QApplication::quit);
    tzInstallHomeGesture(a);
#else
    w.resize(tzHostSize()); w.show();
#endif
    return a.exec();
}
#include "main.moc"

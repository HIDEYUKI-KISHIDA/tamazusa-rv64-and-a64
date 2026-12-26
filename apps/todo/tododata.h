// ToDo(Tamazusa)の予定データ: iCalendar の VTODO の読み書き。Qt を使わない(パソコン上で単体試験できる)。
// 日付・折り返し・エスケープは、カレンダーの caldate.h を使う。
// 手本: OPIE の todolist(題名・優先度・期限・完了・メモ)。コードの写しはしない(GPL v2 の OPIE を参考にしただけ)。
// 読み書きの範囲(扱う項目、知らない行を消さずに書き戻すこと)は自設計。
#pragma once
#include "caldate.h"
#include <algorithm>

namespace todo {

struct Item {
    long id = 0;
    std::string uid, summary, description;   // UTF-8
    bool hasDue = false;
    long dueDay = 0;                          // 期限の日(1970-01-01 からの日数)
    int dueMin = -1;                          // 期限の時刻(0 時からの分)。日付だけなら -1
    int priority = 0;                         // 1(高)〜9(低)。0 = 指定なし(「普通」として扱う)
    bool done = false;
    std::vector<std::string> extra;           // 知らない行(DTSTART・CATEGORIES・VALARM など)。書き直しても消さない
};

// 最初の VTODO を読む。VTODO が無ければ false
inline bool parse(const std::string &text, Item &out) {
    using namespace cal;
    Item t; bool inT = false, found = false; int depth = 0; int pct = -1; bool status = false;
    for (const std::string &line : unfold(text)) {
        if (line.empty()) continue;
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string head = line.substr(0, colon), val = line.substr(colon + 1);
        std::string name = upperOf(head.substr(0, head.find(';')));
        if (!inT) { if (name == "BEGIN" && upperOf(val) == "VTODO") { inT = true; found = true; } continue; }
        if (depth > 0) { t.extra.push_back(line); if (name == "BEGIN") depth++; else if (name == "END") depth--; continue; }
        if (name == "BEGIN") { depth = 1; t.extra.push_back(line); continue; }
        if (name == "END") break;
        if (name == "SUMMARY") t.summary = unescapeText(val);
        else if (name == "DESCRIPTION") t.description = unescapeText(val);
        else if (name == "UID") t.uid = val;
        else if (name == "DUE") { bool isDate; long d; int m; if (parseDT(val, isDate, d, m)) { t.hasDue = true; t.dueDay = d; t.dueMin = isDate ? -1 : m; } }
        else if (name == "PRIORITY") { int p = std::atoi(val.c_str()); t.priority = (p >= 1 && p <= 9) ? p : 0; }
        else if (name == "STATUS") { std::string v = upperOf(val); if (v == "COMPLETED") t.done = true; status = true; }
        else if (name == "PERCENT-COMPLETE") pct = std::atoi(val.c_str());
        else if (name == "COMPLETED") { if (!status) t.done = true; }
        else if (name == "DTSTAMP") {}
        else t.extra.push_back(line);
    }
    if (!found) return false;
    if (pct >= 100) t.done = true;
    out = t;
    return true;
}

inline std::string serialize(const Item &t, const std::string &stamp) {
    using namespace cal;
    std::string o;
    auto put = [&](const std::string &l) { o += foldLine(l); };
    put("BEGIN:VCALENDAR"); put("VERSION:2.0"); put("PRODID:-//Tamazusa//ToDo//JA"); put("BEGIN:VTODO");
    put("UID:" + (t.uid.empty() ? stamp + "-" + std::to_string(t.id) + "@tamazusa.local" : t.uid));
    put("DTSTAMP:" + stamp);
    if (!t.summary.empty()) put("SUMMARY:" + escapeText(t.summary));
    if (t.hasDue) put(t.dueMin < 0 ? "DUE;VALUE=DATE:" + fmtDT(t.dueDay, 0, true) : "DUE:" + fmtDT(t.dueDay, t.dueMin, false));
    if (t.priority >= 1 && t.priority <= 9) put("PRIORITY:" + std::to_string(t.priority));
    if (t.done) { put("STATUS:COMPLETED"); put("PERCENT-COMPLETE:100"); put("COMPLETED:" + stamp); }
    else put("STATUS:NEEDS-ACTION");
    if (!t.description.empty()) put("DESCRIPTION:" + escapeText(t.description));
    for (const std::string &x : t.extra) put(x);
    put("END:VTODO"); put("END:VCALENDAR");
    return o;
}

// 並べ方: 未完が先。期限のあるものが先(期限の早い順)、次に優先度(高い順。指定なしは普通)、最後に番号
inline bool itemLess(const Item &a, const Item &b) {
    if (a.done != b.done) return !a.done;
    if (a.hasDue != b.hasDue) return a.hasDue;
    if (a.hasDue && a.dueDay != b.dueDay) return a.dueDay < b.dueDay;
    int pa = a.priority ? a.priority : 5, pb = b.priority ? b.priority : 5;
    if (pa != pb) return pa < pb;
    return a.id < b.id;
}

} // namespace todo

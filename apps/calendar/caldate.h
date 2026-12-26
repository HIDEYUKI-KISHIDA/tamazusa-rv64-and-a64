// カレンダー(Tamazusa)の日付・祝日・iCalendar(VEVENT)の読み書き。Qt を使わない(パソコン上で単体試験できる)。
// 手本: OPIE の datebook(日・週・月の表示、祝日をプラグインで足す分け方)。コードの写しはしない(GPL v2 の OPIE を参考にしただけ)。
// 日付の数え方(1970-01-01 からの日数)は、公開されている civil-from-days の考え方。
// 祝日の規則、春分・秋分の近似式、iCalendar の読み書きの範囲は自設計(祝日法の2007年以降の規則に合わせた。試験は 2016〜2030 年で確認)。
#pragma once
#include <string>
#include <vector>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cal {

inline bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
inline int daysInMonth(int y, int m) {
    static const int t[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return (m == 2 && isLeap(y)) ? 29 : t[m - 1];
}
// 1970-01-01 からの日数
inline long daysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
inline void civilFromDays(long z, int &y, int &m, int &d) {
    z += 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long yy = yoe + era * 400;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    d = (int)(doy - (153 * mp + 2) / 5 + 1);
    m = (int)(mp < 10 ? mp + 3 : mp - 9);
    y = (int)(yy + (m <= 2));
}
inline int weekdayOf(long days) { return (int)(((days + 4) % 7 + 7) % 7); }   // 0=日曜(1970-01-01 は木曜)
inline int yearOf(long days) { int y, m, d; civilFromDays(days, y, m, d); return y; }

// ---- 祝日(日本) ----
inline int springEquinox(int y) { return (int)(20.8431 + 0.242194 * (y - 1980)) - (y - 1980) / 4; }   // 1980〜2099 年
inline int autumnEquinox(int y) { return (int)(23.2488 + 0.242194 * (y - 1980)) - (y - 1980) / 4; }

// その年の祝日(日数 → 名前)。国民の祝日・国民の休日・振替休日を含む
inline std::map<long, std::string> holidaysOf(int y) {
    std::map<long, std::string> h;
    if (y < 1988 || y > 2099) return h;
    auto add = [&](int m, int d, const char *n) { h[daysFromCivil(y, m, d)] = n; };
    auto nthMon = [&](int m, int n) { long f = daysFromCivil(y, m, 1); return f + (1 - weekdayOf(f) + 7) % 7 + 7 * (n - 1); };
    add(1, 1, "元日");
    h[nthMon(1, 2)] = "成人の日";
    add(2, 11, "建国記念の日");
    if (y >= 2020) add(2, 23, "天皇誕生日");
    else if (y >= 1989 && y <= 2018) add(12, 23, "天皇誕生日");
    add(3, springEquinox(y), "春分の日");
    if (y >= 2007) add(4, 29, "昭和の日"); else add(4, 29, "みどりの日");
    add(5, 3, "憲法記念日");
    if (y >= 2007) add(5, 4, "みどりの日");
    add(5, 5, "こどもの日");
    if (y == 2019) { add(5, 1, "休日(天皇の即位の日)"); add(10, 22, "即位礼正殿の儀"); }
    if (y == 2020) add(7, 23, "海の日"); else if (y == 2021) add(7, 22, "海の日"); else h[nthMon(7, 3)] = "海の日";
    if (y >= 2016) { if (y == 2020) add(8, 10, "山の日"); else if (y == 2021) add(8, 8, "山の日"); else add(8, 11, "山の日"); }
    h[nthMon(9, 3)] = "敬老の日";
    add(9, autumnEquinox(y), "秋分の日");
    if (y == 2020) add(7, 24, "スポーツの日"); else if (y == 2021) add(7, 23, "スポーツの日");
    else h[nthMon(10, 2)] = (y >= 2020) ? "スポーツの日" : "体育の日";
    add(11, 3, "文化の日");
    add(11, 23, "勤労感謝の日");
    // 国民の休日: 前日も翌日も祝日の日(日曜と祝日を除く)
    std::map<long, std::string> base = h;
    for (long d = daysFromCivil(y, 1, 2); d < daysFromCivil(y, 12, 31); d++)
        if (!base.count(d) && base.count(d - 1) && base.count(d + 1) && weekdayOf(d) != 0) h[d] = "国民の休日";
    // 振替休日: 祝日が日曜なら、その後の最初の祝日でない日
    for (auto &kv : base) {
        if (weekdayOf(kv.first) != 0) continue;
        long t = kv.first + 1;
        while (h.count(t)) t++;
        h[t] = "振替休日";
    }
    return h;
}
inline std::string holidayName(long days) {
    static int cy = -1; static std::map<long, std::string> cm;
    int y = yearOf(days);
    if (y != cy) { cm = holidaysOf(y); cy = y; }
    auto it = cm.find(days);
    return it == cm.end() ? std::string() : it->second;
}

// ---- 予定(iCalendar の VEVENT) ----
struct Event {
    long id = 0;
    std::string uid, summary, location, description;   // UTF-8
    bool allday = false;
    long sday = 0, eday = 0;                            // 開始日・終了日(どちらも含む)。終日でも終了日を含む(DTEND は翌日)
    int smin = 0, emin = 0;                             // 時刻(0 時からの分)。終日では使わない
    std::vector<std::string> extra;                     // 知らない行(RRULE・VALARM など)。書き直しても消さない
};

inline std::vector<std::string> unfold(const std::string &t) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i <= t.size()) {
        size_t j = t.find('\n', i);
        if (j == std::string::npos) j = t.size();
        std::string line = t.substr(i, j - i);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && (line[0] == ' ' || line[0] == '\t') && !out.empty()) out.back() += line.substr(1);
        else out.push_back(line);
        i = j + 1;
    }
    return out;
}
inline std::string unescapeText(const std::string &s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char c = s[++i];
            o += (c == 'n' || c == 'N') ? '\n' : c;
        } else o += s[i];
    }
    return o;
}
inline std::string escapeText(const std::string &s) {
    std::string o;
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == ';') o += "\\;";
        else if (c == ',') o += "\\,";
        else if (c == '\n') o += "\\n";
        else if (c == '\r') continue;
        else o += c;
    }
    return o;
}
inline std::string upperOf(std::string s) { for (auto &c : s) if (c >= 'a' && c <= 'z') c -= 32; return s; }

// 20261211 / 20261211T100000 / 20261211T010000Z。Z(世界時)は日本時間(+9 時間)に直す。TZID 付きは、その地の時刻をそのまま日本時間として読む
inline bool parseDT(const std::string &v, bool &isDate, long &day, int &min) {
    if (v.size() < 8) return false;
    for (int i = 0; i < 8; i++) if (v[i] < '0' || v[i] > '9') return false;
    int y = std::atoi(v.substr(0, 4).c_str()), m = std::atoi(v.substr(4, 2).c_str()), d = std::atoi(v.substr(6, 2).c_str());
    if (m < 1 || m > 12 || d < 1 || d > daysInMonth(y, m)) return false;
    day = daysFromCivil(y, m, d); min = 0; isDate = v.size() == 8;
    if (!isDate) {
        if (v.size() < 13 || v[8] != 'T') return false;
        int hh = std::atoi(v.substr(9, 2).c_str()), mm = std::atoi(v.substr(11, 2).c_str());
        if (hh > 23 || mm > 59) return false;
        min = hh * 60 + mm;
        if (v.back() == 'Z') { min += 540; day += min / 1440; min %= 1440; }
    }
    return true;
}
inline bool parseDuration(const std::string &v, long &minutes) {   // P1D / PT1H30M / P1W
    size_t i = 0; long sign = 1, total = 0; bool time = false;
    if (i < v.size() && (v[i] == '-' || v[i] == '+')) { if (v[i] == '-') sign = -1; i++; }
    if (i >= v.size() || v[i] != 'P') return false;
    for (i++; i < v.size();) {
        if (v[i] == 'T') { time = true; i++; continue; }
        long n = 0; bool any = false;
        while (i < v.size() && v[i] >= '0' && v[i] <= '9') { n = n * 10 + (v[i] - '0'); i++; any = true; }
        if (!any || i >= v.size()) return false;
        char u = v[i++];
        if (u == 'W') total += n * 10080; else if (u == 'D') total += n * 1440;
        else if (u == 'H' && time) total += n * 60; else if (u == 'M' && time) total += n; else if (u == 'S' && time) {}
        else return false;
    }
    minutes = sign * total;
    return true;
}

// 最初の VEVENT を読む。DTSTART が無い・読めないときは false
inline bool parse(const std::string &text, Event &ev) {
    Event e; bool inEv = false, haveS = false, haveE = false, sDate = false, eDate = false, haveDur = false;
    int depth = 0; long sd = 0, ed = 0, dur = 0; int sm = 0, em = 0;
    for (const std::string &line : unfold(text)) {
        if (line.empty()) continue;
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string head = line.substr(0, colon), val = line.substr(colon + 1);
        size_t semi = head.find(';');
        std::string name = upperOf(head.substr(0, semi)), params = semi == std::string::npos ? "" : upperOf(head.substr(semi));
        if (!inEv) { if (name == "BEGIN" && upperOf(val) == "VEVENT") inEv = true; continue; }
        if (depth > 0) { e.extra.push_back(line); if (name == "BEGIN") depth++; else if (name == "END") depth--; continue; }
        if (name == "BEGIN") { depth = 1; e.extra.push_back(line); continue; }
        if (name == "END") break;
        if (name == "SUMMARY") e.summary = unescapeText(val);
        else if (name == "LOCATION") e.location = unescapeText(val);
        else if (name == "DESCRIPTION") e.description = unescapeText(val);
        else if (name == "UID") e.uid = val;
        else if (name == "DTSTART") { haveS = parseDT(val, sDate, sd, sm); }
        else if (name == "DTEND") { haveE = parseDT(val, eDate, ed, em); }
        else if (name == "DURATION") { haveDur = parseDuration(val, dur); }
        else if (name == "DTSTAMP") {}
        else e.extra.push_back(line);
        (void)params;
    }
    if (!haveS) return false;
    e.allday = sDate; e.sday = sd; e.smin = sm;
    if (sDate) {
        e.eday = haveE ? ed - 1 : (haveDur ? sd + (dur > 0 ? (dur - 1) / 1440 : 0) : sd);
        if (e.eday < e.sday) e.eday = e.sday;
        e.smin = e.emin = 0;
    } else {
        long endAbs = sd * 1440 + sm;
        if (haveE) endAbs = ed * 1440 + em; else if (haveDur) endAbs += dur;
        if (endAbs < sd * 1440 + sm) endAbs = sd * 1440 + sm;
        e.eday = endAbs / 1440; e.emin = (int)(endAbs % 1440);
    }
    ev = e;
    return true;
}

inline std::string foldLine(const std::string &l) {   // 75 バイトで折る(UTF-8 の文字の途中では切らない)
    std::string o; size_t i = 0, limit = 75;
    while (l.size() - i > limit) {
        size_t n = limit;
        while (n > 0 && ((unsigned char)l[i + n] & 0xC0) == 0x80) n--;
        o += l.substr(i, n) + "\r\n "; i += n; limit = 74;
    }
    return o + l.substr(i) + "\r\n";
}
inline std::string fmtDT(long day, int min, bool date) {
    int y, m, d; civilFromDays(day, y, m, d);
    char b[40];
    if (date) std::snprintf(b, sizeof b, "%04d%02d%02d", y, m, d);
    else std::snprintf(b, sizeof b, "%04d%02d%02dT%02d%02d00", y, m, d, min / 60, min % 60);
    return b;
}
// 書き出す。stamp は "20261211T010000Z" の形(DTSTAMP)。時刻は場所の指定なし(その人の現地の時刻)で書く
inline std::string serialize(const Event &ev, const std::string &stamp) {
    std::string o;
    auto put = [&](const std::string &l) { o += foldLine(l); };
    put("BEGIN:VCALENDAR"); put("VERSION:2.0"); put("PRODID:-//Tamazusa//Calendar//JA"); put("BEGIN:VEVENT");
    put("UID:" + (ev.uid.empty() ? stamp + "-" + std::to_string(ev.id) + "@tamazusa.local" : ev.uid));
    put("DTSTAMP:" + stamp);
    if (ev.allday) {
        put("DTSTART;VALUE=DATE:" + fmtDT(ev.sday, 0, true));
        put("DTEND;VALUE=DATE:" + fmtDT(ev.eday + 1, 0, true));
    } else {
        put("DTSTART:" + fmtDT(ev.sday, ev.smin, false));
        put("DTEND:" + fmtDT(ev.eday, ev.emin, false));
    }
    if (!ev.summary.empty()) put("SUMMARY:" + escapeText(ev.summary));
    if (!ev.location.empty()) put("LOCATION:" + escapeText(ev.location));
    if (!ev.description.empty()) put("DESCRIPTION:" + escapeText(ev.description));
    for (const std::string &x : ev.extra) put(x);
    put("END:VEVENT"); put("END:VCALENDAR");
    return o;
}
inline bool covers(const Event &e, long day) { return e.sday <= day && day <= e.eday; }
inline bool eventLess(const Event &a, const Event &b) {   // 日の中: 終日が先、次に時刻、最後に番号
    if (a.sday != b.sday) return a.sday < b.sday;
    if (a.allday != b.allday) return a.allday;
    if (a.smin != b.smin) return a.smin < b.smin;
    return a.id < b.id;
}

} // namespace cal

// clockdata.h — アラームのデータ(iCalendar の VEVENT + VALARM の形、1 件 = 1 ファイル)。Qt なし(試験用に分けてある)。
// 形: 開始時刻(DTSTART。日付は意味を持たない)、曜日は RRULE:FREQ=WEEKLY;BYDAY=...、無ければ 1 回だけ。
//     鳴る印に VALARM(TRIGGER:PT0S = 時刻ちょうど)。有効・無効は X-TZ-ENABLED。自設計(iCalendar の部品を借りた)。
#pragma once
#include <string>
#include <cstdio>
#include <cstring>

namespace clk {

struct Alarm {
    long id = 0;
    int hour = 7, min = 0;
    int days = 0;            // bit0=日 bit1=月 … bit6=土。0 は 1 回だけ
    bool enabled = true;
    std::string label;
};

static const char *kDay2[7] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };

inline std::string esc(const std::string &s) {
    std::string r;
    for (char c : s) {
        if (c == '\\' || c == ',' || c == ';') { r += '\\'; r += c; }
        else if (c == '\n') r += "\\n";
        else if (c != '\r') r += c;
    }
    return r;
}
inline std::string unesc(const std::string &s) {
    std::string r;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size()) { i++; r += (s[i] == 'n' || s[i] == 'N') ? '\n' : s[i]; }
        else r += s[i];
    }
    return r;
}

inline std::string serialize(const Alarm &a, const std::string &stamp) {
    char b[64];
    std::string o = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Tamazusa//Clock//EN\r\nBEGIN:VEVENT\r\nUID:alarm-" + std::to_string(a.id) + "@tamazusa\r\n";
    o += "DTSTAMP:" + stamp + "\r\n";
    std::snprintf(b, sizeof b, "DTSTART:20000101T%02d%02d00\r\n", a.hour, a.min); o += b;
    if (a.days) {
        o += "RRULE:FREQ=WEEKLY;BYDAY=";
        bool first = true;
        for (int i = 0; i < 7; i++) if (a.days >> i & 1) { if (!first) o += ","; o += kDay2[i]; first = false; }
        o += "\r\n";
    }
    o += "SUMMARY:" + esc(a.label) + "\r\n";
    o += std::string("X-TZ-ENABLED:") + (a.enabled ? "TRUE" : "FALSE") + "\r\n";
    o += "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:PT0S\r\nDESCRIPTION:" + esc(a.label) + "\r\nEND:VALARM\r\n";
    o += "END:VEVENT\r\nEND:VCALENDAR\r\n";
    return o;
}

inline bool parse(const std::string &raw, Alarm &a) {
    bool haveTime = false, inAlarm = false;
    a = Alarm();
    size_t i = 0;
    while (i < raw.size()) {
        size_t e = raw.find('\n', i);
        if (e == std::string::npos) e = raw.size();
        std::string ln = raw.substr(i, e - i);
        i = e + 1;
        while (!ln.empty() && (ln.back() == '\r')) ln.pop_back();
        if (ln == "BEGIN:VALARM") { inAlarm = true; continue; }
        if (ln == "END:VALARM") { inAlarm = false; continue; }
        if (inAlarm) continue;
        if (ln.compare(0, 8, "DTSTART:") == 0 || ln.compare(0, 8, "DTSTART;") == 0) {
            size_t c = ln.find(':');
            std::string v = ln.substr(c + 1);
            size_t t = v.find('T');
            int h, m;
            if (t != std::string::npos && std::sscanf(v.c_str() + t + 1, "%2d%2d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60) {
                a.hour = h; a.min = m; haveTime = true;
                if (v.size() > 0 && v.back() == 'Z') { a.hour = (a.hour + 9) % 24; }   // UTC は日本時間へ(固定 +9 時間)
            }
        } else if (ln.compare(0, 6, "RRULE:") == 0) {
            size_t b = ln.find("BYDAY=");
            if (b != std::string::npos) {
                std::string v = ln.substr(b + 6);
                size_t sc = v.find(';'); if (sc != std::string::npos) v = v.substr(0, sc);
                for (int d = 0; d < 7; d++) if (v.find(kDay2[d]) != std::string::npos) a.days |= 1 << d;
            }
        } else if (ln.compare(0, 8, "SUMMARY:") == 0) {
            a.label = unesc(ln.substr(8));
        } else if (ln.compare(0, 13, "X-TZ-ENABLED:") == 0) {
            a.enabled = ln.substr(13) != "FALSE";
        }
    }
    return haveTime;
}

// その時刻・曜日(日=0)に鳴るか
inline bool shouldRing(const Alarm &a, int hour, int min, int wday) {
    return a.enabled && a.hour == hour && a.min == min && (a.days == 0 || (a.days >> wday & 1));
}

// 曜日の説明(UTF-8)
inline std::string daysText(int days) {
    if (days == 0) return "1回";
    if (days == 0x7F) return "毎日";
    if (days == 0x3E) return "平日";
    if (days == 0x41) return "土日";
    static const char *n[7] = { "日", "月", "火", "水", "木", "金", "土" };
    std::string r;
    for (int i = 0; i < 7; i++) if (days >> i & 1) r += n[i];
    return r;
}

inline std::string hms(long sec) {
    if (sec < 0) sec = 0;
    char b[32]; std::snprintf(b, sizeof b, "%02ld:%02ld:%02ld", sec / 3600, sec / 60 % 60, sec % 60);
    return b;
}

} // namespace clk

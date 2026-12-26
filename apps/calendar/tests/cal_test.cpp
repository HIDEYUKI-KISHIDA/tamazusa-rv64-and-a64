#include "../caldate.h"
#include <set>
static int bad = 0;
static void ck(bool ok, const char *w) { if (!ok) { bad++; std::printf("[CAL] NG   %s\n", w); } }
static std::string ymd(long d) { int y, m, dd; cal::civilFromDays(d, y, m, dd); char b[16]; std::snprintf(b, sizeof b, "%04d-%02d-%02d", y, m, dd); return b; }
static std::string hol(int y, int m, int d) { return cal::holidayName(cal::daysFromCivil(y, m, d)); }
int main() {
    using namespace cal;
    ck(daysFromCivil(1970, 1, 1) == 0 && weekdayOf(0) == 4, "epoch is Thursday");
    ck(weekdayOf(daysFromCivil(2026, 12, 11)) == 5, "2026-12-11 is Friday");
    ck(weekdayOf(daysFromCivil(2000, 2, 29)) == 2 && daysInMonth(2000, 2) == 29 && daysInMonth(1900, 2) == 28, "leap days");
    { int y, m, d; civilFromDays(daysFromCivil(2099, 12, 31), y, m, d); ck(y == 2099 && m == 12 && d == 31, "round trip"); }
    ck(weekdayOf(daysFromCivil(1969, 12, 31)) == 3, "before epoch is Wednesday");
    // 2026 年の祝日は 18 日
    {
        auto h = holidaysOf(2026);
        const char *want[] = { "2026-01-01", "2026-01-12", "2026-02-11", "2026-02-23", "2026-03-20", "2026-04-29", "2026-05-03", "2026-05-04", "2026-05-05",
                               "2026-05-06", "2026-07-20", "2026-08-11", "2026-09-21", "2026-09-22", "2026-09-23", "2026-10-12", "2026-11-03", "2026-11-23" };
        std::set<std::string> got; for (auto &kv : h) got.insert(ymd(kv.first));
        std::set<std::string> w(want, want + 18);
        ck(got == w, "2026 holidays are the 18 expected days");
        ck(hol(2026, 5, 6) == "振替休日" && hol(2026, 9, 22) == "国民の休日" && hol(2026, 11, 23) == "勤労感謝の日", "2026 names");
    }
    ck(hol(2020, 7, 23) == "海の日" && hol(2020, 7, 24) == "スポーツの日" && hol(2020, 8, 10) == "山の日" && hol(2020, 7, 20).empty() && hol(2020, 10, 12).empty(), "2020 special days");
    ck(hol(2021, 7, 22) == "海の日" && hol(2021, 7, 23) == "スポーツの日" && hol(2021, 8, 8) == "山の日" && hol(2021, 8, 9) == "振替休日", "2021 special days");
    ck(hol(2024, 2, 12) == "振替休日" && hol(2024, 5, 6) == "振替休日" && hol(2024, 8, 12) == "振替休日" && hol(2024, 9, 23) == "振替休日" && hol(2024, 11, 4) == "振替休日", "2024 substitute holidays");
    ck(hol(2024, 3, 20) == "春分の日" && hol(2024, 9, 22) == "秋分の日" && hol(2025, 3, 20) == "春分の日" && hol(2025, 9, 23) == "秋分の日" && hol(2023, 3, 21) == "春分の日", "equinoxes");
    ck(hol(2025, 2, 24) == "振替休日" && hol(2025, 5, 6) == "振替休日" && hol(2025, 11, 24) == "振替休日" && hol(2025, 9, 15) == "敬老の日", "2025");
    ck(hol(2019, 4, 30) == "国民の休日" && hol(2019, 5, 1).size() > 0 && hol(2019, 5, 2) == "国民の休日" && hol(2019, 10, 22) == "即位礼正殿の儀" && hol(2019, 12, 23).empty(), "2019 era change");
    ck(hol(2018, 12, 23) == "天皇誕生日" && hol(2018, 12, 24) == "振替休日" && hol(2026, 12, 25).empty(), "emperor birthday / ordinary day");
    // ICS 読み: 折り返し、エスケープ、世界時、入れ子(VALARM)、RRULE
    {
        std::string ics =
            "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VTIMEZONE\r\nTZID:Asia/Tokyo\r\nEND:VTIMEZONE\r\n"
            "BEGIN:VEVENT\r\nUID:abc@x\r\nDTSTAMP:20260101T000000Z\r\nDTSTART:20261211T150000Z\r\nDTEND:20261211T160000Z\r\n"
            "SUMMARY:\xE4\xBC\x9A\xE8\xAD\xB0\\, \xE7\xAC\xAC\xEF\xBC\x91\xE5\x9B\x9E\r\nLOCATION:Na\r\n ra\r\nDESCRIPTION:a\\nb\\;c\r\n"
            "RRULE:FREQ=WEEKLY\r\nBEGIN:VALARM\r\nACTION:DISPLAY\r\nDESCRIPTION:alarm\r\nEND:VALARM\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
        Event e;
        ck(parse(ics, e), "parse ok");
        ck(e.uid == "abc@x" && e.summary == "\xE4\xBC\x9A\xE8\xAD\xB0, \xE7\xAC\xAC\xEF\xBC\x91\xE5\x9B\x9E", "summary unescaped");
        ck(e.location == "Nara" && e.description == "a\nb;c", "folded location, escaped description");
        // 15:00Z = 日本時間 翌日 0:00
        ck(!e.allday && ymd(e.sday) == "2026-12-12" && e.smin == 0 && ymd(e.eday) == "2026-12-12" && e.emin == 60, "UTC converted to Japan time (crosses midnight)");
        ck(e.extra.size() == 5 && e.extra[0] == "RRULE:FREQ=WEEKLY" && e.extra[1] == "BEGIN:VALARM" && e.extra[4] == "END:VALARM", "unknown lines kept (RRULE, VALARM)");
        std::string out = serialize(e, "20261211T000000Z");
        Event e2;
        ck(parse(out, e2) && e2.summary == e.summary && e2.location == e.location && e2.description == e.description && e2.sday == e.sday && e2.smin == e.smin
           && e2.eday == e.eday && e2.emin == e.emin && e2.extra == e.extra && e2.uid == e.uid, "serialize then parse gives the same event");
        ck(out.find("DESCRIPTION:alarm") != std::string::npos && out.find("\r\n") != std::string::npos, "alarm kept, CRLF used");
    }
    {   // 終日・複数日・期間
        Event e;
        ck(parse("BEGIN:VEVENT\nDTSTART;VALUE=DATE:20261230\nDTEND;VALUE=DATE:20270104\nSUMMARY:x\nEND:VEVENT\n", e) && e.allday && ymd(e.sday) == "2026-12-30" && ymd(e.eday) == "2027-01-03", "all-day, DTEND is exclusive");
        ck(covers(e, daysFromCivil(2027, 1, 3)) && !covers(e, daysFromCivil(2027, 1, 4)), "covers");
        std::string o = serialize(e, "20261211T000000Z"); Event e2;
        ck(parse(o, e2) && e2.allday && e2.sday == e.sday && e2.eday == e.eday && o.find("DTEND;VALUE=DATE:20270104") != std::string::npos, "all-day round trip");
        Event d;
        ck(parse("BEGIN:VEVENT\nDTSTART:20261211T090000\nDURATION:PT1H30M\nEND:VEVENT\n", d) && d.smin == 540 && d.emin == 630 && d.eday == d.sday, "duration");
        Event n;
        ck(!parse("BEGIN:VEVENT\nSUMMARY:no start\nEND:VEVENT\n", n), "no DTSTART is refused");
        ck(!parse("BEGIN:VEVENT\nDTSTART:20261301\nEND:VEVENT\n", n), "bad month is refused");
    }
    {   // 長い日本語は文字の途中で折らない
        Event e; e.sday = e.eday = daysFromCivil(2026, 12, 11); e.smin = 540; e.emin = 600;
        for (int i = 0; i < 40; i++) e.summary += "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E";
        std::string o = serialize(e, "20261211T000000Z"); Event e2;
        bool lenOk = true; for (const std::string &l : unfold(o)) (void)l;
        size_t i = 0; while (i < o.size()) { size_t j = o.find("\r\n", i); if (j - i > 75) lenOk = false; i = j + 2; }
        ck(lenOk && parse(o, e2) && e2.summary == e.summary, "long UTF-8 line is folded within 75 bytes and restored");
    }
    {   // 並べ方
        Event a, b, c; a.id = 1; b.id = 2; c.id = 3; a.sday = b.sday = c.sday = 5;
        a.smin = 600; b.smin = 540; c.allday = true;
        std::vector<Event> v = { a, b, c }; std::sort(v.begin(), v.end(), eventLess);
        ck(v[0].id == 3 && v[1].id == 2 && v[2].id == 1, "all-day first, then by time");
    }
    std::printf(bad ? "[CAL] FAIL\n" : "[CAL] ALL PASS\n");
    return bad ? 1 : 0;
}

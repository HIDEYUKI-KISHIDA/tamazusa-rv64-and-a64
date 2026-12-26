#include "../tododata.h"
static int bad = 0;
static void ck(bool ok, const char *w) { if (!ok) { bad++; std::printf("[TODO] NG   %s\n", w); } }
int main() {
    using namespace todo;
    Item t;
    std::string ics =
        "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VTODO\r\nUID:t1@x\r\nDTSTAMP:20260101T000000Z\r\nSUMMARY:\xE8\xB2\xB7\xE3\x81\x84\xE7\x89\xA9\\, \xE7\x89\x9B\xE4\xB9\xB3\r\n"
        "DUE;VALUE=DATE:20261220\r\nPRIORITY:1\r\nSTATUS:NEEDS-ACTION\r\nDESCRIPTION:a\\nb\r\nCATEGORIES:home\r\nBEGIN:VALARM\r\nACTION:DISPLAY\r\nDESCRIPTION:x\r\nEND:VALARM\r\nEND:VTODO\r\nEND:VCALENDAR\r\n";
    ck(parse(ics, t), "parse ok");
    ck(t.uid == "t1@x" && t.summary == "\xE8\xB2\xB7\xE3\x81\x84\xE7\x89\xA9, \xE7\x89\x9B\xE4\xB9\xB3" && t.description == "a\nb", "text fields");
    ck(t.hasDue && cal::daysFromCivil(2026, 12, 20) == t.dueDay && t.dueMin == -1 && t.priority == 1 && !t.done, "due date, priority, not done");
    ck(t.extra.size() == 5 && t.extra[0] == "CATEGORIES:home" && t.extra[1] == "BEGIN:VALARM", "unknown lines kept");
    std::string o = serialize(t, "20261211T000000Z"); Item t2;
    ck(parse(o, t2) && t2.summary == t.summary && t2.dueDay == t.dueDay && t2.dueMin == t.dueMin && t2.priority == 1 && !t2.done && t2.extra == t.extra && t2.uid == t.uid, "round trip");
    t.done = true; o = serialize(t, "20261211T000000Z");
    ck(parse(o, t2) && t2.done && o.find("PERCENT-COMPLETE:100") != std::string::npos && o.find("STATUS:COMPLETED") != std::string::npos, "done round trip");
    Item d, e;
    ck(parse("BEGIN:VTODO\nSUMMARY:x\nPERCENT-COMPLETE:100\nEND:VTODO\n", d) && d.done && !d.hasDue && d.priority == 0, "percent 100 means done");
    ck(parse("BEGIN:VTODO\nSUMMARY:x\nDUE:20261220T150000Z\nEND:VTODO\n", e) && e.hasDue && e.dueMin == 0 && e.dueDay == cal::daysFromCivil(2026, 12, 21), "UTC due converted to Japan time");
    ck(!parse("BEGIN:VEVENT\nSUMMARY:x\nEND:VEVENT\n", e), "VEVENT is not a todo");
    Item a, b, c, f; a.id = 1; b.id = 2; c.id = 3; f.id = 4;
    a.hasDue = true; a.dueDay = 100; b.hasDue = true; b.dueDay = 50; c.priority = 1; f.done = true; f.hasDue = true; f.dueDay = 1;
    std::vector<Item> v = { a, b, c, f }; std::sort(v.begin(), v.end(), itemLess);
    ck(v[0].id == 2 && v[1].id == 1 && v[2].id == 3 && v[3].id == 4, "sort: due first (early first), then priority, done last");
    std::printf(bad ? "[TODO] FAIL\n" : "[TODO] ALL PASS\n");
    return bad ? 1 : 0;
}

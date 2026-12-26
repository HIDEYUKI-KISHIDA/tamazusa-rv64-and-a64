#include "../clockdata.h"
#include <cstdio>
static int bad = 0;
#define CHECK(c) do { if (!(c)) { std::printf("NG  %s (line %d)\n", #c, __LINE__); bad++; } } while (0)
int main() {
    clk::Alarm a; a.id = 3; a.hour = 6; a.min = 45; a.days = 0x3E; a.label = "朝の, 会議;\n二行目";
    std::string s = clk::serialize(a, "20261211T000000Z");
    clk::Alarm b; CHECK(clk::parse(s, b));
    CHECK(b.hour == 6 && b.min == 45 && b.days == 0x3E && b.enabled && b.label == a.label);
    CHECK(s.find("BEGIN:VALARM") != std::string::npos && s.find("RRULE:FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR") != std::string::npos);
    a.enabled = false; a.days = 0;
    CHECK(clk::parse(clk::serialize(a, "x"), b) && !b.enabled && b.days == 0);
    CHECK(clk::serialize(a, "x").find("RRULE") == std::string::npos);
    clk::Alarm c; c.hour = 7; c.min = 0; c.days = 0x3E;
    CHECK(clk::shouldRing(c, 7, 0, 1) && !clk::shouldRing(c, 7, 0, 0) && !clk::shouldRing(c, 7, 1, 1));
    c.days = 0; CHECK(clk::shouldRing(c, 7, 0, 3)); c.enabled = false; CHECK(!clk::shouldRing(c, 7, 0, 3));
    CHECK(clk::parse("BEGIN:VEVENT\r\nDTSTART:20261211T220000Z\r\nEND:VEVENT\r\n", b) && b.hour == 7 && b.min == 0);   // 22:00Z = 翌 7:00 JST
    CHECK(!clk::parse("garbage", b));
    CHECK(clk::daysText(0x7F) == "毎日" && clk::daysText(0x41) == "土日" && clk::daysText(0x0A) == "月水" && clk::daysText(0) == "1回");
    CHECK(clk::hms(3661) == "01:01:01");
    std::printf(bad ? "[CLOCK] FAILED\n" : "[CLOCK] ALL PASS\n");
    return bad != 0;
}

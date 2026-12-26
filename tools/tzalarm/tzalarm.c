/* tzalarm.c — いま鳴らすアラームがあるか調べる小さな確認役(自設計)。起動役(tzlauncher)が、分が変わるたびに動かす。
 *   alarm-<番号>.ics(時計アプリの保存形。apps/clock/clockdata.h と同じ読み方)を読み、設定のタイムゾーン(無ければ日本時間 UTC+9)の「いまの分」に
 *   鳴るものがあれば、「日付 時:分 曜日」を /tmp/tz_alarm_ring に書き、10 で終わる。無ければ 0 で終わる。
 *   環境変数(試験用): TZ_ALARM_DIR(探す場所。無ければ /data と /tmp)、TZ_ALARM_FILE(追加で読む 1 ファイル)、
 *                      TZ_ALARM_FIXED_NOW(「2026-12-11T07:00:00」。日本時間の値として固定)、TZ_ALARM_OUT(書き出す先) */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct alarm { int hour, min, days, enabled; char label[96]; };

static int parse(const char *path, struct alarm *a)
{
    static const char *dn[7] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };
    FILE *f = fopen(path, "r");
    char ln[512];
    int have = 0, in_alarm = 0;
    if (!f) return 0;
    memset(a, 0, sizeof *a);
    a->enabled = 1;
    while (fgets(ln, sizeof ln, f)) {
        ln[strcspn(ln, "\r\n")] = 0;
        if (!strcmp(ln, "BEGIN:VALARM")) { in_alarm = 1; continue; }
        if (!strcmp(ln, "END:VALARM")) { in_alarm = 0; continue; }
        if (in_alarm) continue;
        if (!strncmp(ln, "DTSTART", 7)) {
            char *c = strchr(ln, ':'), *t = c ? strchr(c, 'T') : NULL;
            int h, m;
            if (t && sscanf(t + 1, "%2d%2d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60) {
                a->hour = h; a->min = m; have = 1;
                if (ln[strlen(ln) - 1] == 'Z') a->hour = (a->hour + 9) % 24;       /* 世界時は日本時間へ */
            }
        } else if (!strncmp(ln, "RRULE:", 6)) {
            char *b = strstr(ln, "BYDAY=");
            if (b) {
                char v[64]; int d;
                snprintf(v, sizeof v, "%s", b + 6);
                v[strcspn(v, ";")] = 0;
                for (d = 0; d < 7; d++) if (strstr(v, dn[d])) a->days |= 1 << d;
            }
        } else if (!strncmp(ln, "SUMMARY:", 8)) {
            snprintf(a->label, sizeof a->label, "%s", ln + 8);
        } else if (!strncmp(ln, "X-TZ-ENABLED:", 13)) {
            a->enabled = strcmp(ln + 13, "FALSE") != 0;
        }
    }
    fclose(f);
    return have;
}

/* 設定(apps/common/tz_settings.h と同じ key=value の行・同じ表)のタイムゾーンの時差(分)。無ければ日本(+9 時間) */
static int tz_offset_min(void)
{
    static const struct { const char *id; int min; } z[] = {
        { "Asia/Tokyo", 540 }, { "Asia/Seoul", 540 }, { "Asia/Shanghai", 480 }, { "Asia/Taipei", 480 },
        { "Asia/Manila", 480 }, { "Asia/Ho_Chi_Minh", 420 }, { "Asia/Jakarta", 420 }, { "Asia/Yangon", 390 },
        { "Asia/Kathmandu", 345 }, { "Asia/Colombo", 330 }, { "America/Sao_Paulo", -180 }, { "UTC", 0 } };
    const char *env = getenv("TZ_SETTINGS_FILE");
    const char *cand[3];
    int nc = 0, i, k;
    char ln[128];
    if (env && *env) cand[nc++] = env; else { cand[nc++] = "/data/settings"; cand[nc++] = "/tmp/settings"; }
    for (i = 0; i < nc; i++) {
        FILE *f = fopen(cand[i], "r");
        if (!f) continue;
        while (fgets(ln, sizeof ln, f)) {
            if (!strncmp(ln, "timeZone=", 9)) {
                char *e = ln + 9;
                e[strcspn(e, "\r\n")] = 0;
                fclose(f);
                for (k = 0; k < (int)(sizeof z / sizeof z[0]); k++) if (!strcmp(e, z[k].id)) return z[k].min;
                return 540;
            }
        }
        fclose(f);
        return 540;
    }
    return 540;
}

int main(void)
{
    const char *fixed = getenv("TZ_ALARM_FIXED_NOW"), *dir = getenv("TZ_ALARM_DIR"), *extra = getenv("TZ_ALARM_FILE");
    const char *out = getenv("TZ_ALARM_OUT");
    struct tm tm;
    int y, mo, d, h, mi, s, wday;
    const char *dirs[2];
    int nd = 0, i;
    if (!out) out = "/tmp/tz_alarm_ring";
    if (fixed && sscanf(fixed, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) == 6) {
        memset(&tm, 0, sizeof tm);
        tm.tm_year = y - 1900; tm.tm_mon = mo - 1; tm.tm_mday = d; tm.tm_hour = h; tm.tm_min = mi;
        time_t t = timegm(&tm);                      /* 曜日を求めるためだけに使う */
        gmtime_r(&t, &tm);
    } else {
        time_t t = time(NULL) + tz_offset_min() * 60;
        gmtime_r(&t, &tm);
    }
    wday = tm.tm_wday;
    if (dir && *dir) dirs[nd++] = dir; else { dirs[nd++] = "/data"; dirs[nd++] = "/tmp"; }
    for (i = -1; i < nd; i++) {
        DIR *dp = NULL;
        struct dirent *e;
        char path[300];
        struct alarm a;
        if (i < 0) {
            if (extra && *extra && parse(extra, &a) && a.enabled && a.hour == tm.tm_hour && a.min == tm.tm_min && (a.days == 0 || (a.days >> wday & 1))) goto hit;
            continue;
        }
        dp = opendir(dirs[i]);
        if (!dp) continue;
        while ((e = readdir(dp)) != NULL) {
            size_t n = strlen(e->d_name);
            if (strncmp(e->d_name, "alarm-", 6) || n < 10 || strcmp(e->d_name + n - 4, ".ics")) continue;
            snprintf(path, sizeof path, "%s/%s", dirs[i], e->d_name);
            if (parse(path, &a) && a.enabled && a.hour == tm.tm_hour && a.min == tm.tm_min && (a.days == 0 || (a.days >> wday & 1))) {
                closedir(dp);
                goto hit;
            }
        }
        closedir(dp);
        continue;
    hit:
        {
            FILE *f = fopen(out, "w");
            if (f) {
                fprintf(f, "%04d-%02d-%02d %02d:%02d %d\n", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, wday);
                fclose(f);
            }
            printf("[tzalarm] ring %02d:%02d\n", tm.tm_hour, tm.tm_min);
            fflush(stdout);
            return 10;
        }
    }
    return 0;
}

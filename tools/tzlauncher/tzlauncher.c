/* tzlauncher.c — ホーム画面とアプリを順に動かす起動役（自設計。init の「落ちたらまた出す」と同じ考え）
 *   home.elf を動かす → ホームが /tmp/tz_launch に書いたアプリを動かす → 終わったら home.elf をもう一度。
 *   ホームが何も書かずに終わったら、起動役も終わる（試験で止めるため）。ホームが続けて 3 回、すぐ終わったら諦める。
 *
 *   --resident（電話の画面）: ホームは終わらせず、裏に残す。ホームが /tmp/tz_launch に書くのを 0.2 秒ごとに見て、
 *   アプリを動かす（その間 /tmp/tz_running を置く。ホームは、これがある間は押しても無視する）。アプリが終われば、
 *   ホームの窓がそのまま前に出る。アラームは、ホームだけのときも調べる。ホームが終われば、起動役も終わる。
 *
 *   アラーム: アプリが動いている間、分が変わるたびに tzalarm.elf を動かして、鳴らすアラームがあるか調べる。
 *   あれば、いまのアプリへ SIGTERM を送って終わらせ(書きかけは各アプリが保存する)、clock.elf を「鳴動の頁から」動かす
 *   (引数 --ring に「日付 時:分 曜日」を渡す)。止めると、ホームへ戻る。同じ分には 1 度だけ。
 *   時計アプリを開いている間は何もしない(時計アプリが自分で鳴らす)。
 *   環境変数(試験用): TZ_ALARM_CHECK_MS(分の変わり目を待たず、この間隔で調べる)。tzalarm の TZ_ALARM_* はそのまま引き継ぐ。 */
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>
#include <sys/wait.h>

#define RUN_ALARM 1000          /* run_watch が、アラームのために終わらせたときの戻り値 */

static char last_fired[48];
static char ring_arg[48];

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static int run(const char *path, const char *ring)
{
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        /* 環境変数の数に上限があるので、鳴らす内容は引数で渡す */
        char *argv[] = { (char *)path, (char *)"--ring", (char *)ring, NULL };
        if (!ring) argv[1] = NULL;
        execv(path, argv);
        fprintf(stderr, "[tzlauncher] cannot start %s: %s\n", path, strerror(errno));
        _exit(127);
    }
    int st = 0;
    if (waitpid(pid, &st, 0) < 0) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}

/* tzalarm を動かし、鳴らすアラームが(まだ鳴らしていない分に)あれば 1 を返し、ring_arg に入れる */
static int alarm_due(void)
{
    const char *out = getenv("TZ_ALARM_OUT");
    FILE *f;
    char ln[48];
    if (!out) out = "/tmp/tz_alarm_ring";
    unlink(out);
    if (run("tzalarm.elf", NULL) != 10) return 0;
    f = fopen(out, "r");
    if (!f) return 0;
    ln[0] = 0;
    if (fgets(ln, sizeof ln, f)) ln[strcspn(ln, "\r\n")] = 0;
    fclose(f);
    unlink(out);
    if (!ln[0] || !strcmp(ln, last_fired)) return 0;
    snprintf(last_fired, sizeof last_fired, "%s", ln);
    snprintf(ring_arg, sizeof ring_arg, "%s", ln);
    return 1;
}

/* アプリを動かし、終わるまで待つ。待つ間にアラームの時刻になったら、アプリを終わらせて RUN_ALARM を返す */
static int run_watch(const char *path)
{
    const char *cm = getenv("TZ_ALARM_CHECK_MS");
    long every = cm ? atol(cm) : 0, last_ms = now_ms();
    long last_min = (long)(time(NULL) / 60);
    int is_clock = strcmp(path, "clock.elf") == 0, first = 1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        char *argv[] = { (char *)path, NULL };
        execv(path, argv);
        fprintf(stderr, "[tzlauncher] cannot start %s: %s\n", path, strerror(errno));
        _exit(127);
    }
    for (;;) {
        int st = 0, due = 0;
        pid_t w = waitpid(pid, &st, WNOHANG);
        if (w == pid) return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
        if (w < 0) return -1;
        if (every > 0) {
            if (now_ms() - last_ms >= every) { last_ms = now_ms(); due = 1; }
        } else {
            long m = (long)(time(NULL) / 60);
            if (m != last_min || first) { last_min = m; due = 1; }
        }
        first = 0;
        if (due && alarm_due() && !is_clock) {
            int i;
            printf("[tzlauncher] alarm %s: ending %s\n", ring_arg, path);
            fflush(stdout);
            kill(pid, SIGTERM);
            for (i = 0; i < 50; i++) {                 /* 5 秒まで待つ。それでも終わらなければ SIGKILL */
                if (waitpid(pid, &st, WNOHANG) == pid) return RUN_ALARM;
                usleep(100000);
            }
            kill(pid, SIGKILL);
            waitpid(pid, &st, 0);
            return RUN_ALARM;
        }
        usleep(200000);
    }
}

static int resident_main(const char *lf)
{
    const char *rf = getenv("TZ_RUNNING_FILE");
    pid_t home;
    long last_min = (long)(time(NULL) / 60), last_ms = now_ms();
    const char *cm = getenv("TZ_ALARM_CHECK_MS");
    long every = cm ? atol(cm) : 0;
    int first = 1;
    if (!rf) rf = "/tmp/tz_running";
    setenv("TZ_RESIDENT", "1", 1);
    unlink(lf);
    unlink(rf);
    home = fork();
    if (home < 0) return 1;
    if (home == 0) {
        char *argv[] = { (char *)"home.elf", NULL };
        execv("home.elf", argv);
        fprintf(stderr, "[tzlauncher] cannot start home.elf: %s\n", strerror(errno));
        _exit(127);
    }
    printf("[tzlauncher] home stays resident\n"); fflush(stdout);
    for (;;) {
        char name[128] = "";
        FILE *f;
        int st = 0, r, due = 0;
        pid_t w = waitpid(home, &st, WNOHANG);
        if (w == home) { printf("[tzlauncher] home ended (%d): stop\n", WIFEXITED(st) ? WEXITSTATUS(st) : 128); break; }
        f = fopen(lf, "r");
        if (f) {
            if (fgets(name, sizeof name, f)) name[strcspn(name, "\r\n")] = 0;
            fclose(f);
            unlink(lf);
        }
        if (name[0]) {
            FILE *rfp = fopen(rf, "w");
            if (rfp) { fprintf(rfp, "%s\n", name); fclose(rfp); }
            printf("[tzlauncher] start %s\n", name); fflush(stdout);
            r = run_watch(name);
            if (r == RUN_ALARM) {
                printf("[tzlauncher] start clock.elf (alarm)\n"); fflush(stdout);
                r = run("clock.elf", ring_arg);
                printf("[tzlauncher] clock.elf ended (%d)\n", r); fflush(stdout);
            } else {
                printf("[tzlauncher] %s ended (%d)\n", name, r); fflush(stdout);
            }
            unlink(rf);
            continue;
        }
        if (every > 0) {
            if (now_ms() - last_ms >= every) { last_ms = now_ms(); due = 1; }
        } else {
            long m = (long)(time(NULL) / 60);
            if (m != last_min || first) { last_min = m; due = 1; }
        }
        first = 0;
        if (due && alarm_due()) {                       /* ホームだけのとき: 時計を鳴動の頁から出す */
            FILE *rfp = fopen(rf, "w");
            if (rfp) { fprintf(rfp, "clock.elf\n"); fclose(rfp); }
            printf("[tzlauncher] start clock.elf (alarm)\n"); fflush(stdout);
            r = run("clock.elf", ring_arg);
            printf("[tzlauncher] clock.elf ended (%d)\n", r); fflush(stdout);
            unlink(rf);
        }
        usleep(200000);
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *lf = getenv("TZ_LAUNCH_FILE");
    int quick_fail = 0;
    const char *home = getenv("TZ_HOME");       /* ホームのプログラム（共通シェルなどに差し替えられる。なければ home.elf） */
    if (!lf) lf = "/tmp/tz_launch";
    if (!home || !*home) home = "home.elf";
    if (argc > 1 && strcmp(argv[1], "--resident") == 0) return resident_main(lf);
    for (;;) {
        char name[128] = "";
        FILE *f;
        int r;
        unlink(lf);
        r = run_watch(home);
        if (r == RUN_ALARM) {
            printf("[tzlauncher] start clock.elf (alarm)\n"); fflush(stdout);
            r = run("clock.elf", ring_arg);
            printf("[tzlauncher] clock.elf ended (%d)\n", r); fflush(stdout);
            continue;
        }
        f = fopen(lf, "r");
        if (f) {
            if (fgets(name, sizeof name, f)) name[strcspn(name, "\r\n")] = 0;
            fclose(f);
            unlink(lf);
        }
        if (name[0] == 0) {
            if (r == 0) { printf("[tzlauncher] home ended, no app requested: stop\n"); break; }
            if (++quick_fail >= 3) { printf("[tzlauncher] home keeps failing: stop\n"); break; }
            continue;
        }
        quick_fail = 0;
        printf("[tzlauncher] start %s\n", name);
        fflush(stdout);
        r = run_watch(name);
        if (r == RUN_ALARM) {
            printf("[tzlauncher] start clock.elf (alarm)\n"); fflush(stdout);
            r = run("clock.elf", ring_arg);
            printf("[tzlauncher] clock.elf ended (%d)\n", r); fflush(stdout);
            continue;
        }
        printf("[tzlauncher] %s ended (%d)\n", name, r);
        fflush(stdout);
    }
    return 0;
}

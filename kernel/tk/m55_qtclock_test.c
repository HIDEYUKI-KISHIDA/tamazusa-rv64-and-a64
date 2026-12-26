/* kernel/tk/m55_qtclock_test.c — M55: 時計(アラーム・タイマー・ストップウォッチ)
 *
 *   ディスクの clock.elf を、時刻を 06:59:57 にずらして動かす(CLOCK_NOW)。画面の押す動きだけを送る。
 *   1. 取り込んだ 07:00 の 1 回だけのアラーム「起床」が、約 3 秒後に鳴る → 「止める」を押す
 *   2. アラームの頁の一覧に、鳴ったあと「切」になった「起床」が見える
 *   3. タイマー(3 秒)を開始 → 終わって鳴る → 「止める」
 *   4. ストップウォッチを開始して約 1.5 秒後に止める → 1 秒以上が記録される
 *   5. 0 で終わり、mmap の数・プロセス表・ページ・ソケットが元に戻る
 *
 * 合格の目印: [M55] PASS
 */
#include <stdint.h>
#include <stddef.h>
#include <tk/tkernel.h>
#include "../fs/tarfs.h"

extern void uart_puts(const char *s);
struct rv_uproc;
extern struct rv_uproc *rv_linux_load_path(const char *path, const char *const argv[],
                                           const char *const envp[], long *err);
extern long rv_linux_run_process(struct rv_uproc *p);
extern int rv_linux_proc_count(void);
extern int rv_page_free_count(void);
extern int rv_usock_count(void);
extern void rv_console_set_test_input(const char *s);
extern void rv_console_capture(int on);
extern const char *rv_console_captured(void);
extern int rv_fb_map_count(void);
extern int rv_tmp_unlink(const char *name);
extern int rv_usb_kbd_on(void);
extern int rv_usb_ptr_on(void);
extern void rv_evdev_kbd(const uint8_t *r, const uint8_t *prev);
extern void rv_evdev_ptr(int x, int y, int buttons, int wheel);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M55] OK   " : "[M55] NG   ");
    uart_puts(what);
    uart_puts("\r\n");
    return ok;
}

static const char *find(const char *hay, const char *needle)
{
    const char *h;
    for (h = hay; *h; h++) {
        const char *a = h, *b = needle;
        while (*a && *b && *a == *b) {
            a++;
            b++;
        }
        if (*b == 0) {
            return h;
        }
    }
    return NULL;
}

static volatile int inj_done, inj_stop;

/* "QT btn <label> <x> <y>" の行から、label のボタンの位置（Qt の画面の座標）を読む */
static int btn_pos(const char *label, int *x, int *y)
{
    char key[48] = "QT btn ";
    const char *p;
    int i = 7, v;
    while (*label && i < 40) {
        key[i++] = *label++;
    }
    key[i++] = ' ';
    key[i] = 0;
    p = find(rv_console_captured(), key);
    if (p == NULL) {
        return -1;
    }
    p += i;
    v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
    }
    *x = v;
    if (*p == ' ') {
        p++;
    }
    v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
    }
    *y = v;
    return 0;
}

static void click(const char *label)
{
    int x, y;
    if (btn_pos(label, &x, &y) != 0) {
        return;
    }
    x = x * 1023 / 639;                 /* 装置の座標（最大 1023×767）。Qt は画面 640×400 へ拡縮する */
    y = y * 767 / 399;
    rv_evdev_ptr(x, y, 0, 0);
    tk_dly_tsk(80);
    rv_evdev_ptr(x, y, 1, 0);
    tk_dly_tsk(80);
    rv_evdev_ptr(x, y, 0, 0);
    tk_dly_tsk(150);
}

static int count_of(const char *hay, const char *needle)
{
    int n = 0;
    const char *p = hay;
    while ((p = find(p, needle)) != NULL) {
        n++;
        p++;
    }
    return n;
}

static void type_key(uint8_t code)
{
    uint8_t none[8] = { 0 }, k[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    k[2] = code;
    rv_evdev_kbd(k, none);
    tk_dly_tsk(60);
    rv_evdev_kbd(none, k);
    tk_dly_tsk(100);
}


static void wait_count(const char *needle, int n, int ticks)
{
    int i;
    for (i = 0; i < ticks && count_of(rv_console_captured(), needle) < n; i++) {
        tk_dly_tsk(10);
    }
}

static void injector(INT stacd, void *exinf)
{
    int i;
    (void)stacd;
    (void)exinf;
    for (i = 0; i < 4000 && !inj_stop; i++) {           /* 最大 40 秒 */
        if (find(rv_console_captured(), "QT clock ready") != NULL) {
            tk_dly_tsk(300);
            wait_count("QT clock ring alarm", 1, 3000);   /* 約 3 秒後に鳴る */
            tk_dly_tsk(600);
            click("\xE6\xAD\xA2\xE3\x82\x81\xE3\x82\x8B");                           /* 止める */
            wait_count("QT clock stopped snooze=0", 1, 600);
            tk_dly_tsk(400);
            click("\xE3\x82\xA2\xE3\x83\xA9\xE3\x83\xBC\xE3\x83\xA0");                         /* アラームの頁 */
            tk_dly_tsk(800);
            click("\xE3\x82\xBF\xE3\x82\xA4\xE3\x83\x9E\xE3\x83\xBC");                         /* タイマーの頁 */
            wait_count("QT btn \xE9\x96\x8B\xE5\xA7\x8B ", 1, 600);
            tk_dly_tsk(300);
            click("\xE9\x96\x8B\xE5\xA7\x8B");                          /* 開始(3 秒) */
            wait_count("QT clock ring timer", 1, 1500);
            tk_dly_tsk(600);
            click("\xE6\xAD\xA2\xE3\x82\x81\xE3\x82\x8B");
            wait_count("QT clock stopped snooze=0", 2, 600);
            tk_dly_tsk(400);
            click("\xE3\x82\xA6\xE3\x82\xA9\xE3\x83\x83\xE3\x83\x81");                         /* ストップウォッチの頁 */
            wait_count("QT btn \xE3\x82\xB9\xE3\x82\xBF\xE3\x83\xBC\xE3\x83\x88 ", 1, 600);
            tk_dly_tsk(300);
            click("\xE3\x82\xB9\xE3\x82\xBF\xE3\x83\xBC\xE3\x83\x88");                         /* スタート */
            tk_dly_tsk(1500);
            click("\xE3\x82\xB9\xE3\x83\x88\xE3\x83\x83\xE3\x83\x97");                          /* ストップ */
            wait_count("QT clock sw ms=", 1, 600);
            tk_dly_tsk(500);
            inj_done = 1;
            break;
        }
        tk_dly_tsk(10);
    }
    tk_ext_tsk();
}

int m55_run_qtclock_test(void)
{
    static const char *const argv[] = { "clock.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "CLOCK_DIR=/tmp", "CLOCK_IMPORT=/seed-clock.ics", "CLOCK_NOW=2026-12-11T06:59:57", "CLOCK_TIMER_SEC=3", "QT_APP_TIMEOUT_MS=60000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1, k;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M55] Qt clock test\r\n");
    if (tarfs_find("clock.elf", &f) != 1) {
        uart_puts("[M55] SKIP (no clock.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M55] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("clock.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M55] load failed\r\n[M55] FAIL\r\n");
        return 0;
    }
    inj_done = inj_stop = 0;
    {
        unsigned char *q = (unsigned char *)&ct;
        unsigned k2;
        for (k2 = 0; k2 < sizeof(ct); k2++) {
            q[k2] = 0;
        }
    }
    ct.tskatr = TA_HLNG | TA_RNG0;
    ct.itskpri = 8;
    ct.stksz = 2048;
    ct.task = (FP)injector;
    rv_console_set_test_input("");
    rv_console_capture(1);
    tid = tk_cre_tsk(&ct);
    if (tid > 0) {
        tk_sta_tsk(tid, 0);
    }
    r = rv_linux_run_process(p);
    inj_stop = 1;
    tk_dly_tsk(30);
    if (tid > 0) {
        tk_del_tsk(tid);
    }
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(inj_done, "only taps on the screen were sent after the program said it was ready");
    pass &= check(find(out, "QT clock import ok=1") != NULL, "the alarm file is imported");
    pass &= check(find(out, "QT clock ring alarm \xE8\xB5\xB7\xE5\xBA\x8A\n") != NULL, "the 07:00 alarm rings when the clock reaches 07:00, with its name");
    pass &= check(find(out, "QT clock alarm 0 07:00  1\xE5\x9B\x9E  [\xE5\x88\x87]  \xE8\xB5\xB7\xE5\xBA\x8A\n") != NULL,
                  "a one-shot alarm is switched off after it rings");
    pass &= check(find(out, "QT clock ring timer") != NULL, "the 3-second timer rings when it ends");
    {
        const char *q = find(out, "QT clock sw ms=");
        long ms = 0;
        if (q) {
            q += 15;
            while (*q >= '0' && *q <= '9') {
                ms = ms * 10 + (*q++ - '0');
            }
        }
        pass &= check(ms >= 1000 && ms < 5000, "the stopwatch recorded between 1 and 5 seconds");
    }
    rv_tmp_unlink("alarm-1.ics");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M55] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M55] PASS\r\n" : "[M55] FAIL\r\n");
    return pass;
}

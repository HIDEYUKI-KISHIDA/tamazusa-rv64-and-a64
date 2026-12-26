/* kernel/tk/m58_qtalarm_test.c — M58: アラームの時刻になると、起動役が動いているアプリを閉じて、時計の鳴動の頁を出す
 *
 *   tzlauncher.elf を動かす(ホームが出る)。起動役は 1 秒ごとに tzalarm.elf で「いま鳴らすアラームがあるか」を調べる
 *   (試験では、いまの時刻を 2026-12-11 07:00 に固定。07:00 の「起床」が取り込んである)。
 *   1. 起動役が「アラーム」と記録して、ホームへ SIGTERM を送り、clock.elf を鳴動の頁から動かす
 *   2. 時計が「起床」を鳴らす(音の装置があれば、音のデータが流れる)→「止める」を押す
 *   3. 時計が終わり、ホームが戻る。同じ分には、もう一度鳴らさない
 *   4. q でホームを終えると、起動役も終わる
 *
 * 合格の目印: [M58] PASS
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
    uart_puts(ok ? "[M58] OK   " : "[M58] NG   ");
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

extern int virtio_snd_present(void);
extern volatile unsigned long rv_snd_bytes;
static unsigned long snd0;

static void injector(INT stacd, void *exinf)
{
    int i;
    (void)stacd;
    (void)exinf;
    for (i = 0; i < 1 && !inj_stop; i++) {
        {
            int c0;
            wait_count("QT clock ring alarm", 1, 8000);  /* 起動役が気づいて(ホームが出る前でも)、時計を出す */
            tk_dly_tsk(1500);                            /* 音が流れる時間 */
            c0 = count_of(rv_console_captured(), "QT home ready");
            click("\xE6\xAD\xA2\xE3\x82\x81\xE3\x82\x8B");                           /* 止める */
            wait_count("QT home ready", c0 + 1, 3000);        /* 時計が終わって、ホームが戻る */
            tk_dly_tsk(2500);                            /* 起動役が同じ分を調べ直しても、もう鳴らさない */
            inj_done = 1;
            type_key(0x14);                              /* q: ホームを終える(起動役も終わる) */
            break;
        }
    }
    tk_ext_tsk();
}

int m58_run_qtalarm_test(void)
{
    static const char *const argv[] = { "tzlauncher.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "CLOCK_DIR=/tmp", "CLOCK_IMPORT=/seed-clock.ics", "TZ_ALARM_DIR=/tmp", "TZ_ALARM_FILE=/seed-clock.ics",
                                        "TZ_ALARM_FIXED_NOW=2026-12-11T07:00:00", "TZ_ALARM_CHECK_MS=1000", "TZ_LAUNCH_FILE=/tmp/tz_launch", "QT_APP_TIMEOUT_MS=100000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1, k;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M58] alarm launch test\r\n");
    if (tarfs_find("tzlauncher.elf", &f) != 1) {
        uart_puts("[M58] SKIP (no tzlauncher.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M58] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("tzlauncher.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M58] load failed\r\n[M58] FAIL\r\n");
        return 0;
    }
    snd0 = rv_snd_bytes;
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

    pass &= check(inj_done, "every step was reached (home, alarm, stop, home again, quit)");
    pass &= check(find(out, "[tzlauncher] alarm 2026-12-11 07:00 5: ending home.elf") != NULL, "at 07:00 the launcher noticed the alarm and ended the running app");
    pass &= check(find(out, "[tzlauncher] start clock.elf (alarm)") != NULL, "it started the clock on the ringing page");
    pass &= check(find(out, "QT clock ring alarm \xE8\xB5\xB7\xE5\xBA\x8A\n") != NULL, "the clock rang the alarm with its name");
    pass &= check(find(out, "[tzlauncher] clock.elf ended (0)") != NULL, "pressing Stop ended the clock normally");
    pass &= check(count_of(out, "QT home ready") >= 1 && count_of(out, "start clock.elf (alarm)") == 1, "the home screen came back, and the same minute did not ring twice");
    pass &= check(find(out, "home ended, no app requested") != NULL, "q on the home screen ended the launcher");
    if (virtio_snd_present()) {
        pass &= check(rv_snd_bytes - snd0 > 20000, "the beep waveform was written to /dev/dsp (virtio-sound)");
    }
    rv_tmp_unlink("alarm-1.ics");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M58] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M58] PASS\r\n" : "[M58] FAIL\r\n");
    return pass;
}

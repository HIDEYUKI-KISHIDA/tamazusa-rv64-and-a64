/* kernel/tk/m73_shelllaunch_test.c — M73: 共通シェルのアイコンを押すと、アプリが起動して、終わるとシェルに戻る
 *
 *   起動役 tzlauncher を、ホームのプログラムを tzshell.elf にして動かす（TZ_HOME）。
 *   1. シェルが画面を出す（"QT shell frame"）。画面の押す動きだけを送る
 *   2. 「時計」のアイコンを押す → 起動役が clock.elf を動かす（"[tzlauncher] start clock.elf"、"QT clock ready"）
 *   3. 時計が終わると、シェルがもう一度出る（"QT shell frame" が 2 回）
 *   4. 2 回目のシェルが終わると、起動役が止まる。0 で終わり、mmap・プロセス表・ページ・ソケットが元に戻る
 *   tzshell.elf・clock.elf・tzlauncher.elf がディスクにないときは SKIP。
 *
 * 合格の目印: [M73] PASS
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
extern int rv_usb_kbd_on(void);
extern int rv_usb_ptr_on(void);
extern void rv_evdev_ptr(int x, int y, int buttons, int wheel);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M73] OK   " : "[M73] NG   ");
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

static volatile int inj_done, inj_stop;

/* "QT shell icon 時計 x y" の座標を読む */
static int icon_pos(const char *label, int *x, int *y)
{
    char key[64] = "QT shell icon ";
    const char *p;
    int i = 14, v;
    while (*label && i < 56) {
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

static void injector(INT stacd, void *exinf)
{
    int i, x, y;
    (void)stacd;
    (void)exinf;
    for (i = 0; i < 6000 && !inj_stop; i++) {            /* 最大 60 秒 */
        if (find(rv_console_captured(), "QT shell frame") != NULL
            && icon_pos("\xE6\x99\x82\xE8\xA8\x88", &x, &y) == 0) {          /* 時計 */
            tk_dly_tsk(500);
            x = x * 1023 / 639;                  /* 装置の座標（最大 1023×767）。画面は 640×400 */
            y = y * 767 / 399;
            rv_evdev_ptr(x, y, 0, 0);
            tk_dly_tsk(80);
            rv_evdev_ptr(x, y, 1, 0);
            tk_dly_tsk(80);
            rv_evdev_ptr(x, y, 0, 0);
            inj_done = 1;
            break;
        }
        tk_dly_tsk(10);
    }
    tk_ext_tsk();
}

int m73_run_shelllaunch_test(void)
{
    static const char *const argv[] = { "tzlauncher.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "QT_QUICK_BACKEND=software", "TZ_HOME=tzshell.elf", "TZSHELL_TEST_MS=12000",
                                        "CLOCK_DIR=/tmp", "QT_APP_TIMEOUT_MS=3000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M73] shared shell: tap an icon -> app starts -> back to the shell\r\n");
    if (tarfs_find("tzshell.elf", &f) != 1 || tarfs_find("clock.elf", &f) != 1 || tarfs_find("tzlauncher.elf", &f) != 1) {
        uart_puts("[M73] SKIP (no tzshell.elf, clock.elf or tzlauncher.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M73] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("tzlauncher.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M73] load failed\r\n[M73] FAIL\r\n");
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

    pass &= check(inj_done, "only a tap on the clock icon was sent after the shell showed its icons");
    pass &= check(find(out, "TZ launch clock.elf") != NULL, "the shell asked the launcher for clock.elf");
    pass &= check(find(out, "[tzlauncher] start clock.elf") != NULL && find(out, "QT clock ready") != NULL, "the launcher started the clock");
    pass &= check(count_of(out, "QT shell frame") >= 2, "the shell came back after the clock ended");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M73] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M73] PASS\r\n" : "[M73] FAIL\r\n");
    return pass;
}

/* kernel/tk/m57_qtdraft_test.c — M57: 書きかけのメモは、終わる合図(SIGTERM)のときに保存される
 *
 *   ディスクの memo.elf を動かし、「追加」を押して「ab」と打つ(保存はしない)。
 *   そこへ SIGTERM を送ると、アプリは書きかけを保存して終わる。保存されたメモの題名は「ab」。
 *
 * 合格の目印: [M57] PASS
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
    uart_puts(ok ? "[M57] OK   " : "[M57] NG   ");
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

extern void rv_linux_signal_pgrp(int pgid, int sig);
extern int rv_uproc_pid(struct rv_uproc *p);
static int target_pid;
static SYSTIM t_sig;

static void injector(INT stacd, void *exinf)
{
    int i;
    (void)stacd;
    (void)exinf;
    for (i = 0; i < 4000 && !inj_stop; i++) {           /* 最大 40 秒 */
        if (find(rv_console_captured(), "QT memo ready") != NULL) {
            tk_dly_tsk(300);
            click("\xE8\xBF\xBD\xE5\x8A\xA0");                                 /* 追加 */
            wait_count("QT memo ready", 2, 300);
            tk_dly_tsk(300);
            type_key(0x04);                              /* a */
            type_key(0x05);                              /* b */
            tk_dly_tsk(400);
            tk_get_otm(&t_sig);
            rv_linux_signal_pgrp(target_pid, 15);        /* SIGTERM */
            inj_done = 1;
            break;
        }
        tk_dly_tsk(10);
    }
    tk_ext_tsk();
}

int m57_run_qtdraft_test(void)
{
    static const char *const argv[] = { "memo.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "MEMO_DIR=/tmp", "QT_APP_TIMEOUT_MS=60000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1, k;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M57] Qt draft-on-SIGTERM test\r\n");
    if (tarfs_find("memo.elf", &f) != 1) {
        uart_puts("[M57] SKIP (no memo.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M57] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("memo.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M57] load failed\r\n[M57] FAIL\r\n");
        return 0;
    }
    target_pid = rv_uproc_pid(p);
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

    {
        SYSTIM t_end;
        tk_get_otm(&t_end);
        pass &= check(inj_done, "SIGTERM was sent after the program said it was ready");
        pass &= check(r == 0, "the app ended with exit code 0");
        pass &= check(inj_done && (t_end.lo - t_sig.lo) < 15000, "it ended within 15 seconds of the signal");
    }
    pass &= check(find(out, "QT memo saved n=1 ok=1") != NULL && find(out, "QT memo list 0 ab\n") != NULL,
                  "the unsaved memo (ab) was saved when SIGTERM arrived");
    rv_tmp_unlink("memo-1.txt");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M57] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M57] PASS\r\n" : "[M57] FAIL\r\n");
    return pass;
}

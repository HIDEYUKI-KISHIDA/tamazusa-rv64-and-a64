/* kernel/tk/m47_qtcalc_test.c — M47: Qt の電卓（OPIE 電卓の移植 = tamazusa-calculator）が Tamazusa 上で計算できる
 *
 *   ディスクの calculator.elf を動かす。プログラムが "QT calc ready" の前に、各ボタンの中央の位置を "QT btn <字> <x> <y>" で書くので、
 *   その位置へ evdev からボタンの押下・解放を入れる。
 *   1. 「1 2 + 3 =」と押して、表示が 15 になる（"QT lcd=15"）
 *   2. キーボードの「7」を押して、表示が 7 になる（キーボードからの入力）
 *   3. 0 で終わり、mmap の数・プロセス表・ページ・ソケットが元に戻る
 *
 * 合格の目印: [M47] PASS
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
extern void rv_evdev_kbd(const uint8_t *r, const uint8_t *prev);
extern void rv_evdev_ptr(int x, int y, int buttons, int wheel);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M47] OK   " : "[M47] NG   ");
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
    char key[16] = "QT btn ";
    const char *p;
    int i = 7, v;
    while (*label && i < 12) {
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

static void injector(INT stacd, void *exinf)
{
    static const uint8_t none[8] = { 0 }, key7[8] = { 0, 0, 0x24, 0, 0, 0, 0, 0 };
    int i;
    (void)stacd;
    (void)exinf;
    for (i = 0; i < 6000 && !inj_stop; i++) {           /* 最大 60 秒 */
        if (find(rv_console_captured(), "QT calc ready") != NULL) {
            tk_dly_tsk(100);
            click("1");
            click("2");
            click("+");
            click("3");
            click("=");
            tk_dly_tsk(200);
            rv_evdev_kbd(key7, none);
            tk_dly_tsk(50);
            rv_evdev_kbd(none, key7);
            inj_done = 1;
            break;
        }
        tk_dly_tsk(10);
    }
    tk_ext_tsk();
}

int m47_run_qtcalc_test(void)
{
    static const char *const argv[] = { "calculator.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs", "QT_APP_TIMEOUT_MS=15000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M47] Qt calculator test\r\n");
    if (tarfs_find("calculator.elf", &f) != 1) {
        uart_puts("[M47] SKIP (no calculator.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M47] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("calculator.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M47] load failed\r\n[M47] FAIL\r\n");
        return 0;
    }
    inj_done = inj_stop = 0;
    {
        unsigned char *q = (unsigned char *)&ct;
        unsigned k;
        for (k = 0; k < sizeof(ct); k++) {
            q[k] = 0;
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
    /* 電卓は終わらない（15 秒で自分で終わる）ので、操作が済んだら試験が止める代わりに、時間切れで終わるのを待つ */
    r = rv_linux_run_process(p);
    inj_stop = 1;
    tk_dly_tsk(30);
    if (tid > 0) {
        tk_del_tsk(tid);
    }
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(inj_done, "buttons and a key were pressed after the program said it was ready");
    pass &= check(find(out, "QT lcd=15\n") != NULL, "1 2 + 3 = shows 15");
    pass &= check(find(out, "QT lcd=7\n") != NULL, "the keyboard key 7 enters a digit");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M47] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M47] PASS\r\n" : "[M47] FAIL\r\n");
    return pass;
}

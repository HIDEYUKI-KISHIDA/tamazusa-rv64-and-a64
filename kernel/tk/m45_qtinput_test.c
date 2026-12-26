/* kernel/tk/m45_qtinput_test.c — M45: Qt（linuxfb）が /dev/input/event* から、キーとポインタのできごとを受け取る
 *
 *   ディスクの qtinput.elf（全画面の QWidget。キー押下とマウス押下を表示し、両方来たら終わる）を動かし、
 *   プログラムが "QT input ready" と出したら、この試験が evdev にキー A の押下・解放と、位置 (x, y) での左ボタンの押下・解放を入れる。
 *   1. "QT key=65" （Qt の Key_A）
 *   2. "QT mouse press" と、左ボタン (btn=1)
 *   3. プログラムが 0 で終わり、mmap の数・プロセス表・ページ・ソケットが元に戻る
 *   qtinput.elf がディスクにないとき・USB 入力がないときは SKIP。
 *
 * 合格の目印: [M45] PASS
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
    uart_puts(ok ? "[M45] OK   " : "[M45] NG   ");
    uart_puts(what);
    uart_puts("\r\n");
    return ok;
}

static int contains(const char *hay, const char *needle)
{
    const char *h;
    for (h = hay; *h; h++) {
        const char *a = h, *b = needle;
        while (*a && *b && *a == *b) {
            a++;
            b++;
        }
        if (*b == 0) {
            return 1;
        }
    }
    return 0;
}

static volatile int inj_done, inj_stop;

static void injector(INT stacd, void *exinf)
{
    static const uint8_t none[8] = { 0 }, a_down[8] = { 0, 0, 4, 0, 0, 0, 0, 0 };
    int i;
    (void)stacd;
    (void)exinf;
    for (i = 0; i < 6000 && !inj_stop; i++) {           /* 最大 60 秒 */
        if (contains(rv_console_captured(), "QT input ready")) {
            tk_dly_tsk(300);
            rv_evdev_kbd(a_down, none);
            tk_dly_tsk(50);
            rv_evdev_kbd(none, a_down);
            tk_dly_tsk(50);
            rv_evdev_ptr(400, 300, 0, 0);
            tk_dly_tsk(50);
            rv_evdev_ptr(400, 300, 1, 0);
            tk_dly_tsk(50);
            rv_evdev_ptr(400, 300, 0, 0);
            inj_done = 1;
            break;
        }
        tk_dly_tsk(10);
    }
    tk_ext_tsk();
}

int m45_run_qtinput_test(void)
{
    static const char *const argv[] = { "qtinput.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/", "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0", "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M45] Qt input (evdev) test\r\n");
    if (tarfs_find("qtinput.elf", &f) != 1) {
        uart_puts("[M45] SKIP (no qtinput.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M45] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("qtinput.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M45] load failed\r\n[M45] FAIL\r\n");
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
    r = rv_linux_run_process(p);
    inj_stop = 1;
    tk_dly_tsk(30);
    if (tid > 0) {
        tk_del_tsk(tid);
    }
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(inj_done, "events were injected after the program said it was ready");
    pass &= check(contains(out, "QT key=65 "), "key A reached Qt as Key_A");
    pass &= check(contains(out, "QT mouse press") && contains(out, "btn=1"), "the left button press reached Qt");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M45] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M45] PASS\r\n" : "[M45] FAIL\r\n");
    return pass;
}

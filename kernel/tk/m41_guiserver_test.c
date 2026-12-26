/* kernel/tk/m41_guiserver_test.c — M41: B-Free の gui_server(Wayland の合成役)
 *
 *   ディスクの guitest.elf(gui_server と確認用クライアントを1つにまとめ、fork で分けたもの)を動かし、
 *   1. 確認クライアントの全項目が PASS(「0 check(s) failed」)
 *   2. 画面(/dev/fb0)に合成役の絵(左半分が青、右半分が赤)が出ている(/dev/fb0 がないときはこの項目を飛ばす)
 *   3. クライアントが wl_shm で渡した絵(緑|黄)が、合成されて画面に出る
 *   4. 終わったあと、プロセスの表が空になり、ページ・ソケットがすべて返っている
 *   guitest.elf がディスクにないときは SKIP。
 *
 * 合格の目印: [M41] PASS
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
extern int rv_usb_kbd_on(void);
extern int rv_usb_ptr_on(void);
extern void rv_evdev_kbd(const uint8_t *r, const uint8_t *prev);
extern void rv_evdev_ptr(int x, int y, int buttons, int wheel);
extern void rv_console_set_test_input(const char *s);
extern void rv_console_capture(int on);
extern const char *rv_console_captured(void);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M41] OK   " : "[M41] NG   ");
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

/* 「GUITEST input ready」が出たら、キー A を押して離し、タブレットを (50,60)→(300,400) に動かして左ボタンを押す */
static void injector(INT stacd, void *exinf)
{
    static const uint8_t none[8] = { 0 }, a_down[8] = { 0, 0, 4, 0, 0, 0, 0, 0 };
    int i;
    (void)stacd;
    (void)exinf;
    for (i = 0; i < 1500 && !inj_stop; i++) {
        if (contains(rv_console_captured(), "GUITEST input ready")) {
            tk_dly_tsk(50);
            /* 位置は最新の1つにまとめられるので、動きごとに読まれるのを待つ。
             * 最初の (50,60) は前の試験(M38)の位置 (100,200) と違う値にする(同じ位置は出ない) */
            rv_evdev_ptr(50, 60, 0, 0);
            tk_dly_tsk(150);
            rv_evdev_ptr(290, 291, 0, 0);       /* 画面の位置 (150,120): 窓Aと窓Bの重なり(Bが上) */
            tk_dly_tsk(150);
            rv_evdev_ptr(290, 291, 1, 0);       /* 左ボタンを押す */
            tk_dly_tsk(100);
            rv_evdev_ptr(290, 291, 0, 0);
            tk_dly_tsk(150);
            rv_evdev_kbd(a_down, none);         /* キー A */
            tk_dly_tsk(50);
            rv_evdev_kbd(none, a_down);
            tk_dly_tsk(150);
            rv_evdev_ptr(130, 271, 0, 0);       /* 画面の位置 (50,110): 窓Aだけの場所 */
            tk_dly_tsk(150);
            rv_evdev_ptr(130, 271, 1, 0);
            tk_dly_tsk(100);
            rv_evdev_ptr(130, 271, 0, 0);
            tk_dly_tsk(150);
            rv_evdev_kbd(a_down, none);
            tk_dly_tsk(50);
            rv_evdev_kbd(none, a_down);
            inj_done = 1;
            break;
        }
        tk_dly_tsk(10);
    }
    tk_ext_tsk();
}

int m41_run_guiserver_test(void)
{
    static const char *const argv[] = { "guitest.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count();
    int us0 = rv_usock_count();
    long r;
    int pass = 1;
    int with_input = rv_usb_kbd_on() && rv_usb_ptr_on();
    T_CTSK ct;
    ID tid = 0;

    uart_puts("\r\n[M41] gui_server test\r\n");
    if (tarfs_find("guitest.elf", &f) != 1) {
        uart_puts("[M41] SKIP (no guitest.elf)\r\n");
        return 1;
    }
    p = rv_linux_load_path("guitest.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M41] load failed\r\n[M41] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input("");
    rv_console_capture(1);
    inj_done = inj_stop = 0;
    if (with_input) {
        unsigned char *q = (unsigned char *)&ct;
        unsigned k;
        for (k = 0; k < sizeof(ct); k++) {
            q[k] = 0;
        }
        ct.tskatr = TA_HLNG | TA_RNG0;
        ct.itskpri = 8;
        ct.stksz = 2048;
        ct.task = (FP)injector;
        tid = tk_cre_tsk(&ct);
        if (tid > 0) {
            tk_sta_tsk(tid, 0);
        }
    }
    r = rv_linux_run_process(p);
    inj_stop = 1;
    if (tid > 0) {
        tk_dly_tsk(30);
        tk_del_tsk(tid);
    }
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(contains(out, "[PASS] registry advertised wl_compositor")
                  && contains(out, "[PASS] bind(wl_output) roundtrip"),
                  "gui_server answers a Wayland client: registry, wl_output");
    pass &= check(contains(out, "0 check(s) failed") && contains(out, "GUITEST done") && r == 0,
                  "all conformance checks PASS, exit 0");
    pass &= check(contains(out, "GUITEST fb ok") || contains(out, "GUITEST fb skip"),
                  "the compositor's picture is on /dev/fb0 (left half blue, right half red)");
    pass &= check(contains(out, "GUITEST shm ok") || contains(out, "GUITEST shm skip"),
                  "a client's wl_shm picture (green | yellow) is composed onto /dev/fb0");
    if (with_input) {
        pass &= check(contains(out, "GUITEST route ok"),
                      "two windows: pointer enter/leave and clicks go to the window under the pointer; keys go to the focused window");
        pass &= check(inj_done && contains(out, "[input] key: 30 down") && contains(out, "[input] key: 30 up"),
                      "USB keyboard (evdev) key A reaches gui_server");
        pass &= check(contains(out, "[input] mouse: dx=150 dy=0") && contains(out, "[input] mouse: dx=0 dy=120") && contains(out, "btn=272 down"),
                      "USB tablet (evdev) motion and left button reach gui_server");
    } else {
        uart_puts("[M41] SKIP input (no USB keyboard and tablet)\r\n");
    }
    pass &= check(rv_linux_proc_count() == 0 && rv_usock_count() == us0 && rv_page_free_count() == free0,
                  "process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M41] exit status / output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M41] PASS\r\n" : "[M41] FAIL\r\n");
    return pass;
}

/* kernel/tk/m61_phone_test.c — M61: 縦長 360x640 の窓で Qt の時計を tzcomp に載せる（SMODE=1 かつ MMU=1、virtio-gpu があるとき）
 *   tzcomp --selftest: 合成役とクライアント(wlclient)を socketpair でつなぎ、クライアントの絵が /dev/fb1 に出ることを確かめる。
 * 合格の目印: [M61] PASS */
#include <stdint.h>
#include <stddef.h>
#include "../fs/tarfs.h"
#include "../gui/desktop.h"

extern void uart_puts(const char *s);
extern int virtio_gpu_present(void);
struct rv_uproc;
extern struct rv_uproc *rv_linux_load_path(const char *path, const char *const argv[],
                                           const char *const envp[], long *err);
extern long rv_linux_run_process(struct rv_uproc *p);
extern void rv_console_set_test_input(const char *s);
extern void rv_console_capture(int on);
extern const char *rv_console_captured(void);
extern int rv_linux_proc_count(void);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M61] OK   " : "[M61] NG   ");
    uart_puts(what);
    uart_puts("\r\n");
    return ok;
}

static int contains(const char *hay, const char *needle)
{
    const char *h;
    for (h = hay; *h; h++) {
        const char *a = h, *b = needle;
        while (*a && *b && *a == *b) { a++; b++; }
        if (*b == 0) return 1;
    }
    return 0;
}

int m61_run_qtwayland_test(void)
{
    static const char *const argv[] = { "tzcomp", "--phone", "--selftest3", "clock.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "XDG_RUNTIME_DIR=/tmp", "CLOCK_DIR=/tmp", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    long r;
    int pass = 1;

    uart_puts("\r\n[M61] tzcomp (minimal Wayland compositor) self test\r\n");
    if (tarfs_find("tzcomp.elf", &f) != 1 || !virtio_gpu_present() || !desktop_running()) {
        uart_puts("[M61] SKIP (no tzcomp.elf, or no virtio-gpu / desktop)\r\n");
        return 1;
    }
    p = rv_linux_load_path("tzcomp.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M61] load failed\r\n[M61] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();
    uart_puts(out);

    pass &= check(contains(out, "QT clock ready"), "the Qt (Wayland) clock started and drew its first screen");
    pass &= check(contains(out, "[tzcomp] OK   the Qt window is shown"), "the Qt window is in front on tzcomp");
    pass &= check(contains(out, "[tzcomp] OK   app exit status 0"), "the Qt app ended by itself when tzcomp asked the window to close");
    pass &= check(contains(out, "[tzcomp] PASS3"), "tzcomp self test 3");
    desktop_wait_idle();
    pass &= check(r == 0 && rv_linux_proc_count() == 0, "exit 0, no process left");
    uart_puts(pass ? "[M61] PASS\r\n" : "[M61] FAIL\r\n");
    return pass;
}

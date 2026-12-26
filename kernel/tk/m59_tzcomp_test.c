/* kernel/tk/m59_tzcomp_test.c — M59: 最小の Wayland 合成役 tzcomp の自己試験（SMODE=1 かつ MMU=1、virtio-gpu があるとき）
 *   tzcomp --selftest: 合成役とクライアント(wlclient)を socketpair でつなぎ、クライアントの絵が /dev/fb1 に出ることを確かめる。
 * 合格の目印: [M59] PASS */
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
    uart_puts(ok ? "[M59] OK   " : "[M59] NG   ");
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

int m59_run_tzcomp_test(void)
{
    static const char *const argv[] = { "tzcomp", "--selftest", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "XDG_RUNTIME_DIR=/tmp", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    long r;
    int pass = 1;

    uart_puts("\r\n[M59] tzcomp (minimal Wayland compositor) self test\r\n");
    if (tarfs_find("tzcomp.elf", &f) != 1 || !virtio_gpu_present() || !desktop_running()) {
        uart_puts("[M59] SKIP (no tzcomp.elf, or no virtio-gpu / desktop)\r\n");
        return 1;
    }
    p = rv_linux_load_path("tzcomp.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M59] load failed\r\n[M59] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();
    uart_puts(out);

    pass &= check(contains(out, "[wlclient] OK"), "client: 3 frames shown (frame callbacks came back)");
    pass &= check(contains(out, "[tzcomp] OK"), "client's picture is on the screen (checked through the /dev/fb1 mapping)");
    pass &= check(contains(out, "[wlclient] OK   xdg configure 1024x768"), "xdg-shell: toplevel configured full screen (1024x768), client followed it");
    pass &= check(contains(out, "[wlclient] OK   touch down at 100,60"), "touch (finger 1) reached the client, surface-local 100,60");
    pass &= check(contains(out, "[tzcomp] PASS"), "tzcomp self test");
    desktop_wait_idle();
    pass &= check(r == 0 && rv_linux_proc_count() == 0, "exit 0, no process left");
    uart_puts(pass ? "[M59] PASS\r\n" : "[M59] FAIL\r\n");
    return pass;
}

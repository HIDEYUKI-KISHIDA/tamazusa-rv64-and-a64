/* kernel/tk/m62_home_test.c — M62: 縦長の窓で、ホーム → 時計 → ホームへ戻る（SMODE=1 かつ MMU=1、virtio-gpu があるとき）
 *   tzcomp --phone --selftest4: 起動役 tzlauncher の下で、ホーム(Qt)の窓 → 時計のタイルを押す → 時計の窓 → 閉じる → ホームの窓、を確かめる。
 * 合格の目印: [M62] PASS */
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
    uart_puts(ok ? "[M62] OK   " : "[M62] NG   ");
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

int m62_run_home_test(void)
{
    static const char *const argv[] = { "tzcomp", "--phone", "--selftest4", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "XDG_RUNTIME_DIR=/tmp", "CLOCK_DIR=/tmp", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    long r;
    int pass = 1;

    uart_puts("\r\n[M62] tzcomp (minimal Wayland compositor) self test\r\n");
    if (tarfs_find("tzcomp.elf", &f) != 1 || !virtio_gpu_present() || !desktop_running()) {
        uart_puts("[M62] SKIP (no tzcomp.elf, or no virtio-gpu / desktop)\r\n");
        return 1;
    }
    p = rv_linux_load_path("tzcomp.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M62] load failed\r\n[M62] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();
    uart_puts(out);

    pass &= check(contains(out, "QT home ready"), "the Qt (Wayland) home screen started");
    pass &= check(contains(out, "[tzcomp] OK   the home window is shown (360x640)"), "the home window is 360x640 and the clock tile was found");
    pass &= check(contains(out, "[tzcomp] OK   tapping the tile started the clock window (360x640)"), "tapping the clock tile started the clock in a 360x640 window");
    pass &= check(contains(out, "[tzcomp] OK   after the clock closed, the home window is back"), "after the clock closed, the home window came back");
    pass &= check(contains(out, "[tzcomp] PASS4"), "tzcomp self test 4 (the launcher ended too)");
    desktop_wait_idle();
    pass &= check(r == 0 && rv_linux_proc_count() == 0, "exit 0, no process left");
    uart_puts(pass ? "[M62] PASS\r\n" : "[M62] FAIL\r\n");
    return pass;
}

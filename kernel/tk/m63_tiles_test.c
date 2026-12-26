/* kernel/tk/m63_home_test.c — M63: ホームの 5 つのタイルが、どれも縦長の窓で出る（SMODE=1 かつ MMU=1、virtio-gpu があるとき）
 *   tzcomp --phone --selftest5: 起動役 tzlauncher の下で、ホーム(Qt)の窓 → 時計のタイルを押す → 時計の窓 → 閉じる → ホームの窓、を確かめる。
 * 合格の目印: [M63] PASS */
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
    uart_puts(ok ? "[M63] OK   " : "[M63] NG   ");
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

int m63_run_tiles_test(void)
{
    static const char *const argv[] = { "tzcomp", "--phone", "--selftest5", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "XDG_RUNTIME_DIR=/tmp", "CLOCK_DIR=/tmp", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    long r;
    int pass = 1;

    uart_puts("\r\n[M63] tzcomp (minimal Wayland compositor) self test\r\n");
    if (tarfs_find("tzcomp.elf", &f) != 1 || !virtio_gpu_present() || !desktop_running()) {
        uart_puts("[M63] SKIP (no tzcomp.elf, or no virtio-gpu / desktop)\r\n");
        return 1;
    }
    p = rv_linux_load_path("tzcomp.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M63] load failed\r\n[M63] FAIL\r\n");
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
    pass &= check(contains(out, "[tzcomp] OK   tile 0 opened a window of 360x640"), "contacts: a 360x640 window");
    pass &= check(contains(out, "[tzcomp] OK   tile 1 opened a window of 360x640"), "calculator: a 360x640 window");
    pass &= check(contains(out, "[tzcomp] OK   tile 2 opened a window of 360x640"), "calendar: a 360x640 window");
    pass &= check(contains(out, "[tzcomp] OK   tile 3 opened a window of 360x640"), "todo: a 360x640 window");
    pass &= check(contains(out, "[tzcomp] OK   tile 4 opened a window of 360x640"), "memo: a 360x640 window");
    pass &= check(contains(out, "[tzcomp] PASS5"), "tzcomp self test 5 (every window closed, home came back, launcher ended)");
    desktop_wait_idle();
    pass &= check(r == 0 && rv_linux_proc_count() == 0, "exit 0, no process left");
    uart_puts(pass ? "[M63] PASS\r\n" : "[M63] FAIL\r\n");
    return pass;
}

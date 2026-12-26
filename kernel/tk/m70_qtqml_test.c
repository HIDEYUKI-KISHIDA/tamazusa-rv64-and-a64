/* kernel/tk/m70_qtqml_test.c — M70: Qt Quick（QML）がソフトウェア描画で動く
 *
 *   ディスクの qmltest.elf（QML で、時計と色の四角とドックを出す小さな画面）を linuxfb で動かし、
 *   1. QML が読めて、linuxfb の上で最初の 1 枚が描かれる（"QT qml frame"）
 *   2. 約 8 秒後に 0 で終わる
 *   3. 画面の実体（rv_fb_pixel）に、背景の色（0xd8ecd8）と、ドックの色の四角が出ている
 *   4. 終わったあと、mmap の数が 0、プロセスの表が空で、ページ・ソケットが返っている
 *   qmltest.elf がディスクにないときは SKIP。
 *
 * 合格の目印: [M70] PASS
 */
#include <stdint.h>
#include <stddef.h>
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
extern uint32_t rv_fb_pixel(unsigned x, unsigned y);
extern int rv_fb_map_count(void);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M70] OK   " : "[M70] NG   ");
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

int m70_run_qtqml_test(void)
{
    static const char *const argv[] = { "qmltest.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/", "QT_QPA_FB_DISABLE_INPUT=1",
                                        "QT_QUICK_BACKEND=software", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count();
    int us0 = rv_usock_count();
    int pass = 1;
    long r;
    unsigned x, y, bg = 0, nonbg = 0;

    uart_puts("\r\n[M70] Qt Quick (QML) software rendering test\r\n");
    if (tarfs_find("qmltest.elf", &f) != 1) {
        uart_puts("[M70] SKIP (no qmltest.elf)\r\n");
        return 1;
    }
    p = rv_linux_load_path("qmltest.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M70] load failed\r\n[M70] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(contains(out, "QT qml platform=linuxfb"), "QML loaded on the linuxfb platform");
    pass &= check(contains(out, "QT qml frame"), "the first frame was drawn by the software scene graph");
    pass &= check(contains(out, "QT qml done r=0") && r == 0, "event loop ran and the program exited with 0");
    for (y = 0; y < 400; y += 4) {
        for (x = 0; x < 640; x += 4) {
            uint32_t c = rv_fb_pixel(x, y) & 0xffffff;
            bg += c == 0xd8ecd8;
            nonbg += c != 0xd8ecd8 && c != 0;
        }
    }
    pass &= check(bg > 1000 && nonbg > 500, "green background and the white / coloured widgets are in the screen buffer");
    pass &= check(rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M70] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M70] PASS\r\n" : "[M70] FAIL\r\n");
    return pass;
}

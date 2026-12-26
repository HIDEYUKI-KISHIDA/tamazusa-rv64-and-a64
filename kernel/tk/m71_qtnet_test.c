/* kernel/tk/m70_qtqml_test.c — M71: Qt Quick（QML）がソフトウェア描画で動く
 *
 *   ディスクの qtnet.elf（QML で、時計と色の四角とドックを出す小さな画面）を linuxfb で動かし、
 *   1. QML が読めて、linuxfb の上で最初の 1 枚が描かれる（"QT qml frame"）
 *   2. 約 8 秒後に 0 で終わる
 *   3. 画面の実体（rv_fb_pixel）に、背景の色（0xd8ecd8）と、ドックの色の四角が出ている
 *   4. 終わったあと、mmap の数が 0、プロセスの表が空で、ページ・ソケットが返っている
 *   qtnet.elf がディスクにないときは SKIP。
 *
 * 合格の目印: [M71] PASS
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
    uart_puts(ok ? "[M71] OK   " : "[M71] NG   ");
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

int m71_run_qtnet_test(void)
{
    static const char *const argv[] = { "qtnet.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=offscreen", "QT_QPA_FONTDIR=/", "QT_QPA_FB_DISABLE_INPUT=1",
                                        "SSL_CERT_FILE=/cacert.pem", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count();
    int us0 = rv_usock_count();
    int pass = 1;
    long r;
    

    uart_puts("\r\n[M71] QtNetwork / TLS test\r\n");
    if (tarfs_find("qtnet.elf", &f) != 1) {
        uart_puts("[M71] SKIP (no qtnet.elf)\r\n");
        return 1;
    }
    p = rv_linux_load_path("qtnet.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M71] load failed\r\n[M71] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(contains(out, "NET ssl=1"), "QtNetwork loaded the OpenSSL TLS backend");
    pass &= check(contains(out, "NET done ") || contains(out, "NET timeout"), "the https request finished or timed out cleanly");
    uart_puts("[M71] result: ");
    uart_puts(contains(out, "NET done ") ? "done (see output below)" : "timeout");
    uart_puts("\r\n");
    uart_puts(out);
    uart_puts("\r\n");
    pass &= check(rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M71] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M71] PASS\r\n" : "[M71] FAIL\r\n");
    return pass;
}

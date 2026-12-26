/* kernel/tk/m72_qtshell_test.c — M72: 共通シェル（QML のホーム画面）が動く
 *
 *   ディスクの tzshell.elf を linuxfb で動かし、
 *   1. QML が読めて最初の 1 枚が描かれる（"QT shell frame"）
 *   2. 約 6 秒後に 0 で終わる
 *   3. 画面に、背景以外の色（ウィジェット・アイコン・ドック）が出ている
 *   4. 終わったあと、プロセスの表が空で、ページ・ソケットが返っている
 *   画面の絵は、確かめる人が見られるように、PPM（P6）を base64 にして
 *   "TZSHOT-BEGIN" と "TZSHOT-END" の間に出す。
 *   tzshell.elf がディスクにないときは SKIP。
 *
 * 合格の目印: [M72] PASS
 */
#include <stdint.h>
#include <stddef.h>
#include "../fs/tarfs.h"

extern void uart_puts(const char *s);
extern void uart_putc(char c);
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
    uart_puts(ok ? "[M72] OK   " : "[M72] NG   ");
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

static void shot(unsigned w, unsigned h)
{
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned x, y, n = 0;
    uint8_t buf[3];
    unsigned k = 0;
    uart_puts("TZSHOT-BEGIN ");
    {
        char hd[32];
        int i = 0, v;
        unsigned t;
        hd[i++] = 'P'; hd[i++] = '6'; hd[i++] = ' ';
        for (t = w, v = 0; t; t /= 10) v++;
        { int e = i + v; for (t = w; t; t /= 10) hd[--e] = (char)('0' + t % 10); i += v; }
        hd[i++] = ' ';
        for (t = h, v = 0; t; t /= 10) v++;
        { int e = i + v; for (t = h; t; t /= 10) hd[--e] = (char)('0' + t % 10); i += v; }
        hd[i] = 0;
        uart_puts(hd);
        uart_puts("\r\n");
    }
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            uint32_t c = rv_fb_pixel(x, y);
            uint8_t rgb[3];
            int j;
            rgb[0] = (uint8_t)(c >> 16);
            rgb[1] = (uint8_t)(c >> 8);
            rgb[2] = (uint8_t)c;
            for (j = 0; j < 3; j++) {
                buf[k++] = rgb[j];
                if (k == 3) {
                    uart_putc(b64[buf[0] >> 2]);
                    uart_putc(b64[((buf[0] & 3) << 4) | (buf[1] >> 4)]);
                    uart_putc(b64[((buf[1] & 15) << 2) | (buf[2] >> 6)]);
                    uart_putc(b64[buf[2] & 63]);
                    k = 0;
                    if (++n % 60 == 0) {
                        uart_puts("\r\n");
                    }
                }
            }
        }
    }
    uart_puts("\r\nTZSHOT-END\r\n");
}

int m72_run_qtshell_test(void)
{
    static const char *const argv[] = { "tzshell.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/", "QT_QPA_FB_DISABLE_INPUT=1",
                                        "QT_QUICK_BACKEND=software", "TZSHELL_TEST_MS=6000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count();
    int us0 = rv_usock_count();
    int pass = 1;
    long r;
    unsigned x, y, nonbg = 0;
    uint32_t bg;

    uart_puts("\r\n[M72] shared shell (QML home screen) test\r\n");
    if (tarfs_find("tzshell.elf", &f) != 1) {
        uart_puts("[M72] SKIP (no tzshell.elf)\r\n");
        return 1;
    }
    p = rv_linux_load_path("tzshell.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M72] load failed\r\n[M72] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(contains(out, "QT shell platform=linuxfb"), "the shell loaded on the linuxfb platform");
    pass &= check(contains(out, "QT shell frame"), "the first frame was drawn");
    pass &= check(contains(out, "QT shell done r=0") && r == 0, "event loop ran and the program exited with 0");
    bg = rv_fb_pixel(3, 395) & 0xffffff;
    for (y = 0; y < 400; y += 4) {
        for (x = 0; x < 640; x += 4) {
            nonbg += (rv_fb_pixel(x, y) & 0xffffff) != bg;
        }
    }
    pass &= check(nonbg > 800, "widgets, icons and the dock are drawn on the background");
    shot(640, 400);
    pass &= check(rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M72] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M72] PASS\r\n" : "[M72] FAIL\r\n");
    return pass;
}

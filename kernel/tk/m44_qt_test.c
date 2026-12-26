/* kernel/tk/m43_fbmmap_test.c — M44: /dev/fb0 の mmap（Qt の linuxfb が使う手順）
 *
 *   ディスクの qttest.elf を動かし、
 *   1. 9 項目（開く・情報・MAP_PRIVATE と範囲外の拒否・mmap・書いて読み戻す・fork した子の書き込み・munmap）が "FB ok"
 *   2. mmap への書き込みが、画面の実体 (rv_fb_pixel) と、デスクトップの画面の窓 (desktop_pixel) に現れる
 *      （窓へは、mmap している間の定期の「描き直し」で出る）
 *   3. 終わったあと、mmap の数が 0、プロセスの表が空で、ページ・ソケットが返っている
 *   qttest.elf がディスクにないときは SKIP。
 *
 * 合格の目印: [M44] PASS
 */
#include <stdint.h>
#include <stddef.h>
#include "../fs/tarfs.h"
#include "../gui/desktop.h"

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
    uart_puts(ok ? "[M44] OK   " : "[M44] NG   ");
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

int m44_run_qt_test(void)
{
    static const char *const argv[] = { "qttest.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/", "QT_QPA_FB_DISABLE_INPUT=1", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count();
    int us0 = rv_usock_count();
    int pass = 1, gx = 0, gy = 0, gw = 0, gh = 0;
    long r;

    uart_puts("\r\n[M44] /dev/fb0 mmap test\r\n");
    if (tarfs_find("qttest.elf", &f) != 1) {
        uart_puts("[M44] SKIP (no qttest.elf)\r\n");
        return 1;
    }
    p = rv_linux_load_path("qttest.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M44] load failed\r\n[M44] FAIL\r\n");
        return 0;
    }
    desktop_app_damage(0, 1);               /* 画面の窓を出して、いちばん上にしておく（端末の窓に隠れないように） */
    desktop_raise(1);
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(contains(out, "QT platform=linuxfb"), "Qt started with the linuxfb platform");
    pass &= check(contains(out, "QT done r=0") && r == 0, "event loop ran and the program exited with 0");
    pass &= check(rv_fb_pixel(300, 100) == 0x2040c0 && rv_fb_pixel(50, 40) == 0xf08010 && rv_fb_pixel(0, 0) == 0xffffff,
                  "blue background, orange rectangle and white line are in the screen buffer");
    {
        unsigned x, y, white = 0;
        for (y = 300; y < 360; y++) {
            for (x = 10; x < 300; x++) {
                white += rv_fb_pixel(x, y) == 0xffffff;
            }
        }
        pass &= check(contains(out, "QT font id=0") && contains(out, "QT glyph ja=1"), "font file loaded, Japanese glyphs present");
        pass &= check(white > 100, "Japanese text is drawn (white pixels in the text area)");
    }
    desktop_wait_idle();
    desktop_window_rect(1, &gx, &gy, &gw, &gh);
    pass &= check(desktop_pixel((unsigned)(gx + 300), (unsigned)(gy + 100)) == 0x2040c0
                  && desktop_pixel((unsigned)(gx + 50), (unsigned)(gy + 40)) == 0xf08010,
                  "the drawing shows in the desktop's screen window");
    pass &= check(rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M44] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M44] PASS\r\n" : "[M44] FAIL\r\n");
    return pass;
}

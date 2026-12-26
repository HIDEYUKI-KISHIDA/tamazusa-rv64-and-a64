/* kernel/tk/m69_qtx68k_test.c — M69: Qt の Human68k アプリ（apps/x68k。px68k の核）が Tamazusa 上で動く
 *
 *   ディスクの x68k.elf を動かし、X68K_FRAMES=900 フレーム進めて終える。ROM(/data/x68k/keropi)が無ければ、アプリは "QT x68k no-rom" を出して
 *   すぐ戻るので、その場合は SKIP として通す(ROM はあなたの手元のもの。配らない)。ROM があれば、画面(800x600)が描かれ、映像が空でないことを見る。
 *
 * 合格の目印: [M69] PASS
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
extern int rv_tmp_unlink(const char *name);
extern void rv_evdev_kbd(const uint8_t *r, const uint8_t *prev);
extern void rv_evdev_ptr(int x, int y, int buttons, int wheel);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M69] OK   " : "[M69] NG   ");
    uart_puts(what);
    uart_puts("\r\n");
    return ok;
}

static const char *find(const char *hay, const char *needle)
{
    const char *h;
    for (h = hay; *h; h++) {
        const char *a = h, *b = needle;
        while (*a && *b && *a == *b) {
            a++;
            b++;
        }
        if (*b == 0) {
            return h;
        }
    }
    return NULL;
}


int m69_run_qtx68k_test(void)
{
    static const char *const argv[] = { "x68k.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "X68K_FRAMES=900", "QT_APP_TIMEOUT_MS=170000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1;
    long r;

    uart_puts("\r\n[M69] Qt T88-BASIC app test\r\n");
    if (tarfs_find("x68k.elf", &f) != 1) {
        uart_puts("[M69] SKIP (no x68k.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M69] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("x68k.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M69] load failed\r\n[M69] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    if (find(out, "QT x68k no-rom") != NULL) {
        uart_puts("[M69] SKIP (no ROM in /data/x68k; the ROM is the user's own)\r\n");
        return 1;
    }
    pass &= check(find(out, "QT x68k started") != NULL, "the emulator core started (ROM and disk found)");
    pass &= check(find(out, "QT x68k frame ") != NULL && find(out, "sum=0 frames") == NULL, "900 frames ran and the screen is not empty");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M69] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M69] PASS\r\n" : "[M69] FAIL\r\n");
    return pass;
}

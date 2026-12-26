/* kernel/tk/m68_qtt88basic_test.c — M68: Qt の T88-BASIC アプリ（apps/t88basic）が Tamazusa 上で動く
 *
 *   ディスクの t88basic.elf を動かす。アプリは疑似端末(pty)で basic.elf を起こし、起動の少しあと「print 1+2」と「system」を打ち込む。
 *   終わるとき（T88_DUMP=1）画面の文字を "QT t88 screen begin/end" の間に出すので、そこに BASIC の見出しと答え「3」があるか見る。
 *   BASIC は SYSTEM で終わり、アプリも終わる（"QT t88 basic finished"）。プロセス表・ページ・ソケットが元に戻る。
 *
 * 合格の目印: [M68] PASS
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
    uart_puts(ok ? "[M68] OK   " : "[M68] NG   ");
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


int m68_run_qtt88basic_test(void)
{
    static const char *const argv[] = { "t88basic.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "T88_AUTOTYPE=print 1+2\\rsystem\\r", "T88_DUMP=1", "QT_APP_TIMEOUT_MS=30000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1;
    long r;

    uart_puts("\r\n[M68] Qt T88-BASIC app test\r\n");
    if (tarfs_find("t88basic.elf", &f) != 1) {
        uart_puts("[M68] SKIP (no t88basic.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M68] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("t88basic.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M68] load failed\r\n[M68] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(find(out, "T88-BASIC Version") != NULL, "BASIC started inside the app (its banner is on the app's text screen)");
    pass &= check(find(out, "print 1+2") != NULL && find(find(out, "print 1+2") ? find(out, "print 1+2") : out, " 3\n") != NULL,
                  "typing print 1+2 gives 3");
    pass &= check(find(out, "QT t88 basic finished") != NULL, "SYSTEM ends BASIC, and the app ends too");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M68] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M68] PASS\r\n" : "[M68] FAIL\r\n");
    return pass;
}

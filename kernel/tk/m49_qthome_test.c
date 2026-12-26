/* kernel/tk/m49_qthome_test.c — M49: ホーム画面（home）と起動役（tzlauncher）が Tamazusa 上で動く
 *
 *   tzlauncher.elf を動かす。ホームの「連絡先」タイルを押す → 連絡先が出る → 下端から上へなぞるとホームへ戻る
 *   → 「電卓」タイルを押す → 電卓が出る → Home キーでホームへ戻る → q キーでホームが終わり、起動役も終わる。
 *
 * 合格の目印: [M49] PASS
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
extern int rv_tmp_unlink(const char *name);
extern int rv_usb_kbd_on(void);
extern int rv_usb_ptr_on(void);
extern void rv_evdev_kbd(const uint8_t *r, const uint8_t *prev);
extern void rv_evdev_ptr(int x, int y, int buttons, int wheel);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M49] OK   " : "[M49] NG   ");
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

static volatile int inj_done, inj_stop;

/* "QT btn <label> <x> <y>" の行から、label のボタンの位置（Qt の画面の座標）を読む */
static int btn_pos(const char *label, int *x, int *y)
{
    char key[48] = "QT btn ";
    const char *p;
    int i = 7, v;
    while (*label && i < 40) {
        key[i++] = *label++;
    }
    key[i++] = ' ';
    key[i] = 0;
    p = find(rv_console_captured(), key);
    if (p == NULL) {
        return -1;
    }
    p += i;
    v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
    }
    *x = v;
    if (*p == ' ') {
        p++;
    }
    v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
    }
    *y = v;
    return 0;
}

static void click(const char *label)
{
    int x, y;
    if (btn_pos(label, &x, &y) != 0) {
        return;
    }
    x = x * 1023 / 639;                 /* 装置の座標（最大 1023×767）。Qt は画面 640×400 へ拡縮する */
    y = y * 767 / 399;
    rv_evdev_ptr(x, y, 0, 0);
    tk_dly_tsk(80);
    rv_evdev_ptr(x, y, 1, 0);
    tk_dly_tsk(80);
    rv_evdev_ptr(x, y, 0, 0);
    tk_dly_tsk(150);
}

static int count_of(const char *hay, const char *needle)
{
    int n = 0;
    const char *p = hay;
    while ((p = find(p, needle)) != NULL) {
        n++;
        p++;
    }
    return n;
}

static void type_key(uint8_t code)
{
    uint8_t none[8] = { 0 }, k[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    k[2] = code;
    rv_evdev_kbd(k, none);
    tk_dly_tsk(60);
    rv_evdev_kbd(none, k);
    tk_dly_tsk(100);
}

static int wait_count(const char *needle, int n, int ticks)
{
    int i;
    for (i = 0; i < ticks && !inj_stop; i++) {
        if (count_of(rv_console_captured(), needle) >= n) {
            return 1;
        }
        tk_dly_tsk(10);
    }
    return 0;
}

static void ptr_abs(int x, int y, int b)
{
    rv_evdev_ptr(x * 1023 / 639, y * 767 / 399, b, 0);
    tk_dly_tsk(60);
}

static void injector(INT stacd, void *exinf)
{
    (void)stacd;
    (void)exinf;
    if (wait_count("QT home ready", 1, 2500)) {
        tk_dly_tsk(200);
        click("\xE9\x80\xA3\xE7\xB5\xA1\xE5\x85\x88");                    /* 連絡先 */
        if (wait_count("QT contacts ready", 1, 2500)) {
            tk_dly_tsk(500);
            ptr_abs(320, 396, 0);                                              /* 下端から上へなぞる */
            ptr_abs(320, 396, 1);
            ptr_abs(320, 375, 1);
            ptr_abs(320, 350, 1);
            ptr_abs(320, 330, 1);
            ptr_abs(320, 330, 0);
            if (wait_count("QT home ready", 2, 2500)) {
                tk_dly_tsk(200);
                click("\xE9\x9B\xBB\xE5\x8D\x93");                        /* 電卓 */
                if (wait_count("QT calc ready", 1, 2500)) {
                    tk_dly_tsk(500);
                    type_key(0x4A);                                            /* Home キー */
                    if (wait_count("QT home ready", 3, 2500)) {
                        tk_dly_tsk(300);
                        inj_done = 1;                                          /* q で全部が終わるので、先に印をつける */
                        type_key(0x14);                                        /* q: ホームを終える */
                    }
                }
            }
        }
    }
    tk_ext_tsk();
}

int m49_run_qthome_test(void)
{
    static const char *const argv[] = { "tzlauncher.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "CONTACTS_FILE=/tmp/contacts.vcf", "QT_CONTACTS_IMPORT=/seed.vcf", "TZ_LAUNCH_FILE=/tmp/tz_launch", "QT_APP_TIMEOUT_MS=60000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M49] home screen + launcher test\r\n");
    if (tarfs_find("tzlauncher.elf", &f) != 1) {
        uart_puts("[M49] SKIP (no tzlauncher.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M49] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("tzlauncher.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M49] load failed\r\n[M49] FAIL\r\n");
        return 0;
    }
    inj_done = inj_stop = 0;
    {
        unsigned char *q = (unsigned char *)&ct;
        unsigned k;
        for (k = 0; k < sizeof(ct); k++) {
            q[k] = 0;
        }
    }
    ct.tskatr = TA_HLNG | TA_RNG0;
    ct.itskpri = 8;
    ct.stksz = 2048;
    ct.task = (FP)injector;
    rv_console_set_test_input("");
    rv_console_capture(1);
    tid = tk_cre_tsk(&ct);
    if (tid > 0) {
        tk_sta_tsk(tid, 0);
    }
    /* 電卓は終わらない（15 秒で自分で終わる）ので、操作が済んだら試験が止める代わりに、時間切れで終わるのを待つ */
    r = rv_linux_run_process(p);
    inj_stop = 1;
    tk_dly_tsk(30);
    if (tid > 0) {
        tk_del_tsk(tid);
    }
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(inj_done, "every step of the tour was reached (home, contacts, back, calculator, back, quit)");
    pass &= check(find(out, "[tzlauncher] start contacts.elf") != NULL, "tapping the Contacts tile started contacts.elf");
    pass &= check(find(out, "[tzlauncher] contacts.elf ended (0)") != NULL, "swiping up from the bottom edge ended Contacts normally");
    pass &= check(find(out, "[tzlauncher] start calculator.elf") != NULL, "after going home, the Calculator tile started calculator.elf");
    pass &= check(find(out, "[tzlauncher] calculator.elf ended (0)") != NULL, "the Home key ended the Calculator normally");
    pass &= check(count_of(out, "QT home ready") == 3, "the home screen came back each time (3 starts)");
    pass &= check(find(out, "home ended, no app requested") != NULL, "q on the home screen ended the launcher");
    rv_tmp_unlink("contacts.vcf");                      /* 保存先（/tmp はメモリ）を片付けてから、ページを数える */
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M49] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M49] PASS\r\n" : "[M49] FAIL\r\n");
    return pass;
}

/* kernel/tk/m67_qtsettings_test.c — M67: Qt の設定アプリ（apps/settings）が Tamazusa 上で動く
 *
 *   ディスクの settings.elf を動かす。各ボタンの位置は "QT btn <名前> <x> <y>"、ページが整うと "QT page <cats|secs|detail> ready" が出る。
 *   1. 一覧の「一般」→「日付と時刻」→ タイムゾーン UTC → 24 時間表示を切り替える（設定が保存される）
 *   2. 戻る 2 回で一覧に戻り、「ネットワーク」→ 節は未対応で押しても進まない
 *   3. 0 で終わり、mmap の数・プロセス表・ページ・ソケットが元に戻る
 *
 * 合格の目印: [M67] PASS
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
    uart_puts(ok ? "[M67] OK   " : "[M67] NG   ");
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
    char key[16] = "QT btn ";
    const char *p;
    int i = 7, v;
    while (*label && i < 12) {
        key[i++] = *label++;
    }
    key[i++] = ' ';
    key[i] = 0;
    {
        const char *h = rv_console_captured(), *q;
        p = NULL;
        while ((q = find(h, key)) != NULL) {            /* 最後に出た位置を使う(ページが変わると位置も変わる) */
            p = q;
            h = q + 1;
        }
    }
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

static int wait_for(const char *s, int ms)
{
    int i;
    for (i = 0; i < ms / 10 && !inj_stop; i++) {
        if (find(rv_console_captured(), s) != NULL) {
            return 1;
        }
        tk_dly_tsk(10);
    }
    return 0;
}

static void injector(INT stacd, void *exinf)
{
    (void)stacd;
    (void)exinf;
    if (wait_for("QT page cats ready", 60000)) {
        click("C11");                               /* 一般 */
        if (wait_for("QT page secs ready", 30000)) {
            click("S1");                            /* 日付と時刻 */
            if (wait_for("QT page detail ready", 30000)) {
                click("Z11");                       /* UTC */
                click("H1");                        /* 24 時間表示を切り替え */
                tk_dly_tsk(300);
                click("BACK");
                tk_dly_tsk(1500);
                click("BACK");
                tk_dly_tsk(1500);
                click("C1");                        /* ネットワーク: 節は未対応(無効) */
                tk_dly_tsk(1500);
                click("S1");                        /* 押しても進まない */
                tk_dly_tsk(500);
                inj_done = 1;
            }
        }
    }
    tk_ext_tsk();
}

int m67_run_qtsettings_test(void)
{
    static const char *const argv[] = { "settings.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs", "TZ_SETTINGS_FILE=/tmp/settings-m67",
                                        "QT_APP_TIMEOUT_MS=20000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M67] Qt settings test\r\n");
    if (tarfs_find("settings.elf", &f) != 1) {
        uart_puts("[M67] SKIP (no settings.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M67] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("settings.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M67] load failed\r\n[M67] FAIL\r\n");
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
    r = rv_linux_run_process(p);
    inj_stop = 1;
    tk_dly_tsk(30);
    if (tid > 0) {
        tk_del_tsk(tid);
    }
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(inj_done, "buttons were pressed through the pages after the program said it was ready");
    pass &= check(find(out, "QT page secs ready") != NULL && find(out, "QT page detail ready") != NULL, "category list -> sections -> detail pages appear");
    pass &= check(find(out, "QT set timeZone=UTC\n") != NULL, "choosing UTC in the time zone list is saved");
    pass &= check(find(out, "QT set timeHour24=0\n") != NULL, "the 24-hour switch is saved");
    pass &= check(find(find(out, "QT set timeHour24=0\n") ? find(out, "QT set timeHour24=0\n") : out, "QT page cats ready") != NULL,
                  "going back twice returns to the category list");
    rv_tmp_unlink("settings-m67");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M67] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M67] PASS\r\n" : "[M67] FAIL\r\n");
    return pass;
}

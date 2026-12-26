/* kernel/tk/m53_qtime_test.c — M53: 日本語入力(Anthy)が、Qt のメモの上で動く
 *
 *   ディスクの memo.elf(Anthy を組み込んだもの)を、空の保存先(/tmp)で動かす。辞書は /anthy/anthy.dic(約 20MB)。
 *   1. 「追加」→ 半角/全角キー(US 配列では ` のキー)で日本語入力を入にする。辞書が読み込まれる(QT ime init ok=1)
 *   2. 「nihongo」→ 空白(変換)→ Enter(確定)で、「日本語」が入力欄に入る
 *   3. 「保存」→ 1 件、題名は「日本語」
 *   4. 0 で終わり、mmap の数・プロセス表・ページ・ソケットが元に戻る
 *
 * 合格の目印: [M53] PASS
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
    uart_puts(ok ? "[M53] OK   " : "[M53] NG   ");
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


static void wait_count(const char *needle, int n, int ticks)
{
    int i;
    for (i = 0; i < ticks && count_of(rv_console_captured(), needle) < n; i++) {
        tk_dly_tsk(10);
    }
}

static void injector(INT stacd, void *exinf)
{
    int i;
    (void)stacd;
    (void)exinf;
    for (i = 0; i < 6000 && !inj_stop; i++) {           /* 最大 60 秒 */
        if (find(rv_console_captured(), "QT memo ready") != NULL) {
            tk_dly_tsk(200);
            click("\xE8\xBF\xBD\xE5\x8A\xA0");          /* 追加 */
            wait_count("QT memo ready", 2, 300);
            tk_dly_tsk(300);
            type_key(0x35);                              /* ` (半角/全角): 日本語入力を入にする */
            wait_count("QT ime init", 1, 9000);          /* 辞書の読み込み(最大 90 秒) */
            tk_dly_tsk(500);
            type_key(0x11);                              /* n */
            type_key(0x0C);                              /* i */
            type_key(0x0B);                              /* h */
            type_key(0x12);                              /* o */
            type_key(0x11);                              /* n */
            type_key(0x0A);                              /* g */
            type_key(0x12);                              /* o */
            tk_dly_tsk(300);
            type_key(0x2C);                              /* 空白(変換) */
            tk_dly_tsk(2000);
            type_key(0x28);                              /* Enter(確定) */
            wait_count("QT ime commit", 1, 3000);
            tk_dly_tsk(300);
            click("\xE4\xBF\x9D\xE5\xAD\x98");          /* 保存 */
            tk_dly_tsk(800);
            inj_done = 1;
            break;
        }
        tk_dly_tsk(10);
    }
    tk_ext_tsk();
}

int m53_run_qtime_test(void)
{
    static const char *const argv[] = { "memo.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "MEMO_DIR=/tmp", "QT_APP_TIMEOUT_MS=150000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1, k;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M53] Qt Japanese input test\r\n");
    if (tarfs_find("memo.elf", &f) != 1) {
        uart_puts("[M53] SKIP (no memo.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M53] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("memo.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M53] load failed\r\n[M53] FAIL\r\n");
        return 0;
    }
    inj_done = inj_stop = 0;
    {
        unsigned char *q = (unsigned char *)&ct;
        unsigned k2;
        for (k2 = 0; k2 < sizeof(ct); k2++) {
            q[k2] = 0;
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

    pass &= check(inj_done, "buttons and keys were used after the program said it was ready");
    pass &= check(find(out, "QT ime init ok=1") != NULL, "Anthy started (the dictionary was loaded)");
    pass &= check(find(out, "QT ime commit \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\n") != NULL, "nihongo + space + Enter commits the kanji word nihongo");
    pass &= check(find(out, "QT memo saved n=1 ok=1") != NULL && find(out, "QT memo list 0 \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\n") != NULL,
                  "the memo is saved with the Japanese text (title: nihongo)");
    rv_tmp_unlink("memo-1.txt");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M53] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M53] PASS\r\n" : "[M53] FAIL\r\n");
    return pass;
}

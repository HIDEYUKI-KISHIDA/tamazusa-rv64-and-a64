/* kernel/tk/m50_qtmemo_test.c — M50: Qt のメモが Tamazusa 上で動く
 *
 *   ディスクの memo.elf を、Shift_JIS のメモ(seed-sjis.txt)を取り込んで動かす。保存先は /tmp(1 メモ 1 ファイル memo-<番号>.txt)。
 *   1. 取り込み: Shift_JIS と判定され、UTF-8 の 1 件になる(題名「日本語のメモ」)
 *   2. 「追加」を押して「ab」を入れ、「保存」→ 2 件、先頭は ab
 *   3. 「追加」を押して「b」を入れ、「保存」→ 3 件、先頭は b
 *   4. 先頭(b)を「編集」で「c」を足して「保存」→ 3 件のまま(書き直しで増えない)
 *   5. 検索欄に「a」→ 1 件(ab)に絞られる
 *   6. 「削除」を 2 回(2 段階)押す → 2 件になる
 *   7. 0 で終わり、mmap の数・プロセス表・ページ・ソケットが元に戻る
 *
 * 合格の目印: [M50] PASS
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
    uart_puts(ok ? "[M50] OK   " : "[M50] NG   ");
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
            tk_dly_tsk(200);
            type_key(0x04);                              /* a */
            type_key(0x05);                              /* b */
            click("\xE4\xBF\x9D\xE5\xAD\x98");          /* 保存 */
            tk_dly_tsk(500);
            click("\xE8\xBF\xBD\xE5\x8A\xA0");          /* 追加 */
            wait_count("QT memo ready", 3, 300);
            tk_dly_tsk(200);
            type_key(0x05);                              /* b */
            click("\xE4\xBF\x9D\xE5\xAD\x98");          /* 保存 */
            tk_dly_tsk(500);
            click("\xE7\xB7\xA8\xE9\x9B\x86");          /* 編集 */
            wait_count("QT memo ready", 4, 300);
            tk_dly_tsk(200);
            type_key(0x06);                              /* c */
            click("\xE4\xBF\x9D\xE5\xAD\x98");          /* 保存 */
            tk_dly_tsk(500);
            click("SEARCH");
            type_key(0x04);                              /* a */
            tk_dly_tsk(400);
            click("\xE5\x89\x8A\xE9\x99\xA4");          /* 削除(1 回目: 確認に変わる) */
            tk_dly_tsk(300);
            click("\xE5\x89\x8A\xE9\x99\xA4");          /* 削除(2 回目。ボタンは「本当に削除」に変わっているが、位置は同じ) */
            tk_dly_tsk(500);
            inj_done = 1;
            break;
        }
        tk_dly_tsk(10);
    }
    tk_ext_tsk();
}

int m50_run_qtmemo_test(void)
{
    static const char *const argv[] = { "memo.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "MEMO_DIR=/tmp", "QT_MEMO_IMPORT=/seed-sjis.txt", "QT_APP_TIMEOUT_MS=25000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1, k;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M50] Qt memo test\r\n");
    if (tarfs_find("memo.elf", &f) != 1) {
        uart_puts("[M50] SKIP (no memo.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M50] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("memo.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M50] load failed\r\n[M50] FAIL\r\n");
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
    pass &= check(find(out, "QT memo import SHIFT_JIS ok=1") != NULL, "a Shift_JIS memo is recognized and imported as UTF-8");
    pass &= check(find(out, "QT memo list 0 \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x81\xAE\xE3\x83\xA1\xE3\x83\xA2\n") != NULL, "its title is the first line (nihongo no memo)");
    pass &= check(find(out, "QT memo saved n=2 ok=1") != NULL && find(out, "QT memo list 0 ab\n") != NULL, "a new memo typed on the keyboard is saved (2 memos, newest first)");
    pass &= check(find(out, "QT memo saved n=3 ok=1") != NULL && find(out, "QT memo list 0 b\n") != NULL, "a second new memo is saved (3 memos)");
    pass &= check(count_of(out, "QT memo saved n=3 ok=1") >= 2 && (find(out, "QT memo list 0 cb\n") != NULL || find(out, "QT memo list 0 bc\n") != NULL),
                  "editing rewrites the memo: still 3 memos, edited one is first");
    pass &= check(find(out, "QT memo shown=1 total=3") != NULL && find(out, "QT memo list 0 ab\n") != NULL, "search for a narrows the list to 1 (ab)");
    pass &= check(find(out, "QT memo deleted n=2") != NULL, "delete (pressed twice) removes one memo");
    for (k = 1; k <= 8; k++) {                          /* 保存先(/tmp はメモリ)を片付けてから、ページを数える */
        char nm[16] = "memo-0.txt";
        nm[5] = (char)('0' + k);
        rv_tmp_unlink(nm);
    }
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M50] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M50] PASS\r\n" : "[M50] FAIL\r\n");
    return pass;
}

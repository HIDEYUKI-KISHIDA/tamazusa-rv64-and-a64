/* kernel/tk/m48_qtcontacts_test.c — M48: Qt の連絡先が Tamazusa 上で動く（iPhone・Android 互換の vCard）
 *
 *   ディスクの contacts.elf を、seed.vcf（iPhone 形式 3.0・Android 形式 3.0・旧い携帯の 2.1 SJIS+QP・4.0・vobject 製 を 1 つにしたもの）を
 *   取り込んで動かす。
 *   1. 取り込み: 6 件、ふりがな順（佐藤・鈴木・山田）に並ぶ。/tmp/contacts.vcf に保存され、読み直して 6 件
 *   2. 「新規」を押して、姓に「ab」を入れ、「保存」を押す → 7 件、保存も 7 件
 *   3. 検索欄に「a」を入れる → 1 件に絞られる
 *   4. 0 で終わり、mmap の数・プロセス表・ページ・ソケットが元に戻る
 *
 * 合格の目印: [M48] PASS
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
    uart_puts(ok ? "[M48] OK   " : "[M48] NG   ");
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

static void injector(INT stacd, void *exinf)
{
    int i;
    (void)stacd;
    (void)exinf;
    for (i = 0; i < 6000 && !inj_stop; i++) {           /* 最大 60 秒 */
        if (find(rv_console_captured(), "QT contacts ready") != NULL) {
            tk_dly_tsk(200);
            click("\xE6\x96\xB0\xE8\xA6\x8F");          /* 新規 */
            for (i = 0; i < 300 && count_of(rv_console_captured(), "QT contacts ready") < 2; i++) {
                tk_dly_tsk(10);
            }
            tk_dly_tsk(200);
            type_key(0x04);                              /* a */
            type_key(0x05);                              /* b */
            click("\xE4\xBF\x9D\xE5\xAD\x98");          /* 保存 */
            tk_dly_tsk(500);
            click("SEARCH");
            type_key(0x04);                              /* a */
            tk_dly_tsk(300);
            inj_done = 1;
            break;
        }
        tk_dly_tsk(10);
    }
    tk_ext_tsk();
}

int m48_run_qtcontacts_test(void)
{
    static const char *const argv[] = { "contacts.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "CONTACTS_FILE=/tmp/contacts.vcf", "QT_CONTACTS_IMPORT=/seed.vcf", "QT_APP_TIMEOUT_MS=25000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M48] Qt contacts (vCard) test\r\n");
    if (tarfs_find("contacts.elf", &f) != 1) {
        uart_puts("[M48] SKIP (no contacts.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M48] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("contacts.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M48] load failed\r\n[M48] FAIL\r\n");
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

    pass &= check(inj_done, "buttons and keys were used after the program said it was ready");
    pass &= check(find(out, "QT shown=6 total=6") != NULL, "seed.vcf (iPhone, Android, 2.1 SJIS+QP, 4.0, vobject) imports as 6 contacts");
    pass &= check(find(out, "QT list 1 \xE4\xBD\x90\xE8\x97\xA4\xE8\x8A\xB1\xE5\xAD\x90") != NULL, "sorted by furigana: Sato first of the Japanese names");
    pass &= check(find(out, "QT list 2 \xE9\x88\xB4\xE6\x9C\xA8 \xE4\xB8\x80\xE9\x83\x8E") != NULL, "2.1 Shift_JIS + quoted-printable name is decoded (Suzuki)");
    pass &= check(find(out, "QT list 3 \xE5\xB1\xB1\xE7\x94\xB0 \xE5\xA4\xAA\xE9\x83\x8E") != NULL, "iPhone card with furigana sorts after Suzuki (Yamada)");
    pass &= check(find(out, "QT saved=6 ok=1") != NULL, "imported contacts are saved and read back as 6");
    pass &= check(find(out, "QT saved=7 ok=1") != NULL && find(out, "QT shown=7 total=7") != NULL, "a new contact typed on the keyboard is added and saved (7)");
    pass &= check(find(out, "QT list 0 ab\n") != NULL || find(out, "QT shown=1 total=7") != NULL, "search for a narrows the list to 1");
    pass &= check(find(out, "QT shown=1 total=7") != NULL, "search shows exactly one contact");
    rv_tmp_unlink("contacts.vcf");                      /* 保存先（/tmp はメモリ）を片付けてから、ページを数える */
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M48] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M48] PASS\r\n" : "[M48] FAIL\r\n");
    return pass;
}

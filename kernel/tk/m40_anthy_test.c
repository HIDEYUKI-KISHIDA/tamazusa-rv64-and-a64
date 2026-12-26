/* kernel/tk/m40_anthy_test.c — M40: Anthy（かな漢字変換）
 *
 *   ディスクの anthy.elf（anthy-unicode の anthy-agent を musl で静的リンクしたもの）に、
 *   ローマ字を流し込み、漢字に変換できるかを確かめる。辞書は /anthy/anthy.dic（約 20MB）。
 *   1. 「nihongonyuuryoku」+ 空白キー の出力に「日本語入力」が含まれる
 *   2. 終わったあと、プロセスの表が空になり、ページとカーネルのメモリがすべて返っている
 *   anthy.elf がディスクにないときは SKIP。
 *
 * 合格の目印: [M40] PASS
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
extern size_t rv_heap_in_use;
extern void rv_console_set_test_input(const char *s);
extern void rv_console_capture(int on);
extern const char *rv_console_captured(void);

/* キー入力。最後の改行のあと、入力の終わり(Ctrl-D)でエージェントが終わる */
static const char keys[] = "nihongonyuuryoku (space)\n";

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M40] OK   " : "[M40] NG   ");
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

int m40_run_anthy_test(void)
{
    static const char *const argv[] = { "anthy.elf",
        "--conffile", "/anthy/anthy-unicode.conf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count();
    size_t heap0 = rv_heap_in_use;
    long r;
    int pass = 1;

    uart_puts("\r\n[M40] anthy test\r\n");
    if (tarfs_find("anthy.elf", &f) != 1) {
        uart_puts("[M40] SKIP (anthy.elf is not on the disk: run tools/build_anthy_a64.sh)\r\n");
        return 1;
    }
    p = rv_linux_load_path("anthy.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M40] load failed\r\n[M40] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input(keys);
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(contains(out, "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe5\x85\xa5\xe5\x8a\x9b"),
                  "nihongonyuuryoku -> (Nihongo nyuuryoku in kanji)");
    pass &= check(rv_linux_proc_count() == 0 && rv_page_free_count() == free0 && rv_heap_in_use == heap0,
                  "process table empty, pages and kernel memory returned");
    if (!pass) {
        uart_puts("[M40] exit status / output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
        /* 原因を探る: Anthy と同じやり方でファイルを開いて、結果を出す（anthyprobe.elf があれば） */
        if (tarfs_find("anthyprobe.elf", &f) == 1) {
            static const char *const pargv[] = { "anthyprobe.elf", 0 };
            p = rv_linux_load_path("anthyprobe.elf", pargv, envp, &r);
            if (p != NULL) {
                rv_console_capture(1);
                (void)rv_linux_run_process(p);
                rv_console_capture(0);
                uart_puts(rv_console_captured());
            }
        }
    }
    (void)r;
    uart_puts(pass ? "[M40] PASS\r\n" : "[M40] FAIL\r\n");
    return pass;
}

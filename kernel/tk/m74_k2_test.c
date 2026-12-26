/* kernel/tk/m74_k2_test.c — M74: 他の空間のメモリを写す部品（K2）の、カーネル側だけの試験
 *
 *   互換プロセス（ユーザープログラム）がまだないので、カーネルのタスクから、K2 の下の部品を試す。
 *   1. 読み込んだ空間のスタックに、rv_umem_xcopy_out で書き、rv_umem_xcopy_in で読み戻して一致する
 *   2. ページの境目をまたぐ写し（16 バイト）が、そのまま通る
 *   3. 割り当てのないアドレスは -1。スタックの上端をまたぐ写しは、途中までの量を返す
 *   4. 使われていないスロットは -1
 *   5. compat_role は初めは 0。印を付けて解放し、読み込み直すと 0 に戻っている
 *   6. 互換プロセスでない（カーネルのタスク）の rv_compat_syscall(0x102〜0x104) は -1
 *   7. 割り当てたページがすべて返っている（漏れなし）
 *   0x102〜0x104 そのものを実際に呼ぶ試験は、互換プロセスのプログラムができてから（第 2 段）。
 *
 * 合格の目印: [M74] PASS
 */
#include <stdint.h>
#include <stddef.h>
#include <libstr.h>

extern void uart_puts(const char *s);

struct rv_uproc;
extern struct rv_uproc *rv_uproc_load(const void *image, size_t len);
extern void rv_uproc_free(struct rv_uproc *p);
extern int  rv_uproc_slot(const struct rv_uproc *p);
extern uintptr_t rv_uproc_sp(const struct rv_uproc *p);
extern int  rv_uproc_compat_role(const struct rv_uproc *p);
extern void rv_uproc_set_compat_role(struct rv_uproc *p, int v);
extern long rv_umem_xcopy_in(int slot, uintptr_t uva, void *dst, size_t len);
extern long rv_umem_xcopy_out(int slot, uintptr_t uva, const void *src, size_t len);
extern long rv_compat_syscall(uint64_t nr, const uint64_t *f);
extern int  rv_page_free_count(void);

extern const uint8_t rv_blob_hello_elf[];
extern const uint8_t rv_blob_hello_elf_end[];

#define PG 4096UL

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M74] OK   " : "[M74] NG   ");
    uart_puts(what);
    uart_puts("\r\n");
    return ok;
}

int m74_run_k2_test(void)
{
    int pass = 1;
    int free0 = rv_page_free_count();
    size_t len = (size_t)(rv_blob_hello_elf_end - rv_blob_hello_elf);
    struct rv_uproc *p;
    int slot;
    uintptr_t sp, base;
    uint8_t src[32], dst[32];
    uint64_t f[8];
    int i, same;

    uart_puts("\r\n[M74] K2 cross-space copy test (kernel side)\r\n");

    p = rv_uproc_load(rv_blob_hello_elf, len);
    if (p == NULL) {
        uart_puts("[M74] load failed\r\n[M74] FAIL\r\n");
        return 0;
    }
    slot = rv_uproc_slot(p);
    sp = rv_uproc_sp(p);
    base = (sp - 256) & ~(PG - 1);              /* sp の少し下のページの境目 */
    for (i = 0; i < 32; i++) {
        src[i] = (uint8_t)(0xA0 + i);
    }

    /* 1 */
    memset(dst, 0, sizeof(dst));
    same = rv_umem_xcopy_out(slot, sp - 128, src, 32) == 32
        && rv_umem_xcopy_in(slot, sp - 128, dst, 32) == 32
        && memcmp(src, dst, 32) == 0;
    pass &= check(same, "write 32 bytes into the stack, read back the same");

    /* 2 */
    memset(dst, 0, sizeof(dst));
    same = rv_umem_xcopy_out(slot, base - 8, src, 16) == 16
        && rv_umem_xcopy_in(slot, base - 8, dst, 16) == 16
        && memcmp(src, dst, 16) == 0;
    pass &= check(same, "copy across a page boundary (16 bytes)");

    /* 3 */
    pass &= check(rv_umem_xcopy_in(slot, 0x10, dst, 8) == -1, "unmapped address -> -1");
    if ((sp & (PG - 1)) == 0) {
        pass &= check(rv_umem_xcopy_in(slot, sp - 8, dst, 16) == 8,
                      "copy running off the stack top -> bytes copied so far (8)");
    } else {
        uart_puts("[M74] --   stack top is not page-aligned: partial-copy check skipped\r\n");
    }

    /* 5 */
    pass &= check(rv_uproc_compat_role(p) == 0, "compat_role starts at 0");
    rv_uproc_set_compat_role(p, 1);
    pass &= check(rv_uproc_compat_role(p) == 1, "compat_role can be set");

    /* 6 */
    memset(f, 0, sizeof(f));
    pass &= check(rv_compat_syscall(0x102, f) == -1 && rv_compat_syscall(0x103, f) == -1
                  && rv_compat_syscall(0x104, f) == -1,
                  "kernel task (not a compat process) calling 0x102-0x104 -> -1");

    rv_uproc_free(p);
    /* 4 */
    pass &= check(rv_umem_xcopy_in(slot, sp - 128, dst, 8) == -1, "freed slot -> -1");

    /* 5 続き: 読み込み直したスロットで印が 0 に戻っている */
    p = rv_uproc_load(rv_blob_hello_elf, len);
    pass &= check(p != NULL && rv_uproc_compat_role(p) == 0,
                  "after free and reload, compat_role is back to 0");
    if (p != NULL) {
        rv_uproc_free(p);
    }

    /* 7 */
    pass &= check(rv_page_free_count() == free0, "all pages returned (no leak)");

    uart_puts(pass ? "[M74] PASS\r\n" : "[M74] FAIL\r\n");
    return pass;
}

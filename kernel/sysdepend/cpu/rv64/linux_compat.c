/*
 * linux_compat.c — 互換プロセス向けの専用呼び出し（仕様書 5.6）
 *
 *   互換プロセスは、カーネルが rv_compat_start で 1 つだけ起動する（K5。Linux でない native の ELF）。
 *   番号は 0x100 から。互換プロセス（compat_role = 1）だけが呼べる。それ以外は、未定義の呼び出しと
 *   同じ扱い（-1）。この版で入っているのは、他の空間のメモリを写す 3 つ（K2）だけ:
 *     0x102 compat_copy_in  (space, uaddr, dst, len)  ゲストの空間 → 互換プロセス
 *     0x103 compat_copy_out (space, uaddr, src, len)  互換プロセス → ゲストの空間
 *     0x104 compat_copy_str (space, uaddr, dst, cap)  NUL までを写す
 *   戻り値は負の errno か、写したバイト数（copy_str は NUL を除く長さ）。
 */
#include <stdint.h>
#include <stddef.h>
#include <tk/tkernel.h>
#include <libstr.h>
#include <rv_priv.h>

struct rv_uproc;
extern struct rv_uproc *rv_uproc_current(void);
extern int  rv_uproc_compat_role(const struct rv_uproc *p);
extern long rv_umem_xcopy_in(int slot, uintptr_t uva, void *dst, size_t len);
extern long rv_umem_xcopy_out(int slot, uintptr_t uva, const void *src, size_t len);
extern int  rv_user_copy_in_direct(void *dst, uintptr_t uva, size_t len);
extern int  rv_user_copy_out_direct(uintptr_t uva, const void *src, size_t len);

#define CC_EFAULT        14
#define CC_ENAMETOOLONG  36
#define CC_CHUNK         256

/* ゲストの空間 → 互換プロセス（実行中の空間）。写したバイト数、または -EFAULT */
static long copy_in(int space, uintptr_t uaddr, uintptr_t dst, size_t len)
{
    uint8_t tmp[CC_CHUNK];
    size_t done = 0;

    while (done < len) {
        size_t n = len - done;
        long r;

        if (n > CC_CHUNK) {
            n = CC_CHUNK;
        }
        r = rv_umem_xcopy_in(space, uaddr + done, tmp, n);
        if (r <= 0) {
            break;
        }
        if (rv_user_copy_out_direct(dst + done, tmp, (size_t)r) != 0) {
            break;
        }
        done += (size_t)r;
        if ((size_t)r < n) {
            break;
        }
    }
    return (done == 0 && len != 0) ? -CC_EFAULT : (long)done;
}

static long copy_out(int space, uintptr_t uaddr, uintptr_t src, size_t len)
{
    uint8_t tmp[CC_CHUNK];
    size_t done = 0;

    while (done < len) {
        size_t n = len - done;
        long r;

        if (n > CC_CHUNK) {
            n = CC_CHUNK;
        }
        if (rv_user_copy_in_direct(tmp, src + done, n) != 0) {
            break;
        }
        r = rv_umem_xcopy_out(space, uaddr + done, tmp, n);
        if (r <= 0) {
            break;
        }
        done += (size_t)r;
        if ((size_t)r < n) {
            break;
        }
    }
    return (done == 0 && len != 0) ? -CC_EFAULT : (long)done;
}

/* NUL までを写す。cap 以内に NUL がなければ -ENAMETOOLONG（dst は書かない） */
static long copy_str(int space, uintptr_t uaddr, uintptr_t dst, size_t cap)
{
    uint8_t tmp[CC_CHUNK];
    size_t done = 0;

    if (cap == 0) {
        return -CC_ENAMETOOLONG;
    }
    while (done < cap) {
        size_t n = cap - done;
        long r;
        size_t k;

        if (n > CC_CHUNK) {
            n = CC_CHUNK;
        }
        r = rv_umem_xcopy_in(space, uaddr + done, tmp, n);
        if (r <= 0) {
            return -CC_EFAULT;
        }
        for (k = 0; k < (size_t)r; k++) {
            if (tmp[k] == 0) {
                size_t total = done + k;      /* NUL を除く長さ */
                /* 先頭からの全体を、NUL を含めて書く（この塊までは未書き込みなので、書き直す） */
                {
                    size_t off = 0;
                    while (off <= total) {
                        uint8_t buf[CC_CHUNK];
                        size_t m = total + 1 - off;
                        if (m > CC_CHUNK) {
                            m = CC_CHUNK;
                        }
                        if (rv_umem_xcopy_in(space, uaddr + off, buf, m) != (long)m) {
                            return -CC_EFAULT;
                        }
                        if (rv_user_copy_out_direct(dst + off, buf, m) != 0) {
                            return -CC_EFAULT;
                        }
                        off += m;
                    }
                }
                return (long)total;
            }
        }
        if ((size_t)r < n) {
            return -CC_EFAULT;               /* NUL の前に、読めないページに来た */
        }
        done += (size_t)r;
    }
    return -CC_ENAMETOOLONG;
}

long rv_compat_syscall(uint64_t nr, const uint64_t *f)
{
    const struct rv_uproc *me = rv_uproc_current();
    uint64_t a0 = f[TF_A0], a1 = f[TF_A0 + 1], a2 = f[TF_A0 + 2], a3 = f[TF_A0 + 3];

    if (!rv_uproc_compat_role(me)) {
        return -1;                            /* 互換プロセス以外は、未定義の呼び出しと同じ */
    }
    switch (nr) {
    case 0x102: return copy_in((int)a0, (uintptr_t)a1, (uintptr_t)a2, (size_t)a3);
    case 0x103: return copy_out((int)a0, (uintptr_t)a1, (uintptr_t)a2, (size_t)a3);
    case 0x104: return copy_str((int)a0, (uintptr_t)a1, (uintptr_t)a2, (size_t)a3);
    default:    return -1;
    }
}

/* ---- K5: 互換プロセスの起動（カーネルだけが印を付ける。仕様書 5.6） ------------------------------
 *   native の ELF（Linux 用ではない）を読み込み、compat_role = 1 を付け、専用のタスクで動かす。
 *   互換プロセスは同時に 1 つだけ。終わると印を外し、空間を解放する。 */
#define CC_EBUSY   16
#define CC_ENOMEM  12
#define CC_EINVAL  22

extern struct rv_uproc *rv_uproc_load(const void *image, size_t len);
extern void rv_uproc_free(struct rv_uproc *p);
extern void rv_uproc_set_compat_role(struct rv_uproc *p, int v);
extern uint64_t  rv_uproc_satp(const struct rv_uproc *p);
extern uintptr_t rv_uproc_entry(const struct rv_uproc *p);
extern uintptr_t rv_uproc_sp(const struct rv_uproc *p);
extern long rv_run_user_in_space(uint64_t satp, uintptr_t entry, uintptr_t user_sp, long arg);

static struct rv_uproc *g_compat;           /* 動いている互換プロセス（なければ NULL） */
static volatile int g_compat_busy;          /* 1 = 起動中または動作中 */
static volatile long g_compat_exit = -1;    /* 最後に終わった互換プロセスの終了コード */

static void compat_task(INT stacd, void *exinf)
{
    struct rv_uproc *p = g_compat;
    long code;

    (void)stacd;
    (void)exinf;
    code = rv_run_user_in_space(rv_uproc_satp(p), rv_uproc_entry(p), rv_uproc_sp(p), 0);
    g_compat_exit = code;
    rv_uproc_set_compat_role(p, 0);
    rv_uproc_free(p);
    g_compat = NULL;
    g_compat_busy = 0;
    tk_ext_tsk();
}

/* 0 = 起動した。負 = -EBUSY（すでにいる）、-EINVAL（ELF が読めない）、-ENOMEM（タスクを作れない） */
long rv_compat_start(const void *image, size_t len)
{
    T_CTSK ctsk;
    struct rv_uproc *p;
    ID id;

    tk_dis_dsp();
    if (g_compat_busy) {
        tk_ena_dsp();
        return -CC_EBUSY;
    }
    g_compat_busy = 1;
    tk_ena_dsp();

    p = rv_uproc_load(image, len);
    if (p == NULL) {
        g_compat_busy = 0;
        return -CC_EINVAL;
    }
    rv_uproc_set_compat_role(p, 1);
    g_compat = p;
    memset(&ctsk, 0, sizeof(ctsk));
    ctsk.tskatr = TA_HLNG | TA_RNG0;
    ctsk.itskpri = 10;
    ctsk.stksz = 16384;
    ctsk.task = (FP)compat_task;
    id = tk_cre_tsk(&ctsk);
    if (id <= 0 || tk_sta_tsk(id, 0) != E_OK) {
        if (id > 0) {
            tk_del_tsk(id);
        }
        rv_uproc_set_compat_role(p, 0);
        rv_uproc_free(p);
        g_compat = NULL;
        g_compat_busy = 0;
        return -CC_ENOMEM;
    }
    return 0;
}

int  rv_compat_running(void)   { return g_compat_busy; }
long rv_compat_last_exit(void) { return g_compat_exit; }

/*
 * linux_futex.c — Linux 互換層の futex（スレッド間の待ち合わせ）
 *
 *   手本: Linux の futex(2) の動き。musl の pthread が使う操作を受ける。
 *     FUTEX_WAIT / FUTEX_WAKE / FUTEX_REQUEUE / FUTEX_CMP_REQUEUE
 *     FUTEX_WAIT_BITSET / FUTEX_WAKE_BITSET / FUTEX_WAKE_OP
 *   （FUTEX_PRIVATE_FLAG と FUTEX_CLOCK_REALTIME は、番号の上位のビットとして受ける）
 *
 *   自前の設計（Linux のカーネルの作りとは違う簡単な形）:
 *     待っている者の表（FX_MAX 個）を 1 つ持ち、鍵は「空間（satp）＋ユーザーのアドレス」。
 *     プロセスをまたぐ共有メモリの futex は扱わない（この互換層の mmap は共有に対応していない）。
 *     待つ側は、先に表へ登録してから値を読む。起こす側は値を変えてから起こす。
 *     この順なので、読んだあとで起こされても取りこぼさない。
 *     起こすのは tk_wup_tsk。シグナルでも tk_wup_tsk で起きるので、起きたあとは
 *     「futex に起こされたか（woken）」で見分ける。
 *     スロットは待つ側が返す（起こす側は woken を立てるだけ）。
 */
#include <stdint.h>
#include <stddef.h>
#include <tk/tkernel.h>
#include <rv_priv.h>

struct rv_uproc;
extern uint64_t rv_uproc_satp(const struct rv_uproc *p);
extern int  rv_user_copy_in(void *dst, uintptr_t uva, size_t len);
extern int  rv_linux_sig_interrupt(void);
extern uint64_t rv_linux_now_us(void);

#define EINTR       4
#define EAGAIN      11
#define ENOMEM      12
#define EFAULT      14
#define EINVAL      22
#define ENOSYS      38
#define ETIMEDOUT   110

#define FUTEX_WAIT          0
#define FUTEX_WAKE          1
#define FUTEX_REQUEUE       3
#define FUTEX_CMP_REQUEUE   4
#define FUTEX_WAKE_OP       5
#define FUTEX_WAIT_BITSET   9
#define FUTEX_WAKE_BITSET   10
#define FUTEX_CMD_MASK      0x7f

#define FX_MAX      128
#define FX_ANYBITS  0xffffffffu

struct fx_wait {
    int         used;
    int         woken;
    uint64_t    satp;
    uintptr_t   addr;
    ID          tid;
    uint32_t    bitset;
};
static struct fx_wait fxw[FX_MAX];

struct lnx_timespec { int64_t sec, nsec; };

/* 空きを取って登録（待つ側。ディスパッチを止めて表を触る） */
static struct fx_wait *fx_enqueue(uint64_t satp, uintptr_t addr, uint32_t bitset)
{
    int i;
    struct fx_wait *w = NULL;

    tk_dis_dsp();
    for (i = 0; i < FX_MAX; i++) {
        if (!fxw[i].used) {
            w = &fxw[i];
            w->used = 1;
            w->woken = 0;
            w->satp = satp;
            w->addr = addr;
            w->tid = tk_get_tid();
            w->bitset = bitset;
            break;
        }
    }
    tk_ena_dsp();
    return w;
}

/* 登録を外す。すでに起こされていたなら、残った起床要求を 1 つ消し、1 を返す */
static int fx_dequeue(struct fx_wait *w)
{
    int was;

    tk_dis_dsp();
    was = w->woken;
    w->used = 0;
    tk_ena_dsp();
    if (was) {
        tk_slp_tsk(TMO_POL);
    }
    return was;
}

/* 鍵が合う待ち手を最大 n 人起こす。起こした数を返す */
int rv_linux_futex_wake_key(uint64_t satp, uintptr_t addr, int n, uint32_t bits)
{
    int i, cnt = 0;

    tk_dis_dsp();
    for (i = 0; i < FX_MAX && cnt < n; i++) {
        struct fx_wait *w = &fxw[i];
        if (w->used && !w->woken && w->satp == satp && w->addr == addr && (w->bitset & bits) != 0) {
            w->woken = 1;
            tk_wup_tsk(w->tid);
            cnt++;
        }
    }
    tk_ena_dsp();
    return cnt;
}

/* 鍵 from で待つ者のうち最大 n 人を起こし、さらに最大 m 人を to へ付け替える */
static int fx_requeue(uint64_t satp, uintptr_t from, uintptr_t to, int nwake, int nmove)
{
    int i, cnt = 0, moved = 0;

    tk_dis_dsp();
    for (i = 0; i < FX_MAX; i++) {
        struct fx_wait *w = &fxw[i];
        if (!w->used || w->woken || w->satp != satp || w->addr != from) {
            continue;
        }
        if (cnt < nwake) {
            w->woken = 1;
            tk_wup_tsk(w->tid);
            cnt++;
        } else if (moved < nmove) {
            w->addr = to;
            moved++;
        }
    }
    tk_ena_dsp();
    return cnt + moved;
}

extern int rv_user_copy_out(uintptr_t uva, const void *src, size_t len);

static int read_u32(uintptr_t uaddr, uint32_t *v)
{
    return rv_user_copy_in(v, uaddr, sizeof(*v));
}

/* FUTEX_WAKE_OP（Qt の QSemaphore などが使う）: uaddr2 の値に op を施して書き戻し（読み書きの間は割り込まれない）、
 * uaddr の待ち手を val 人起こす。op の前の値が cmp を満たせば uaddr2 の待ち手も val2 人起こす。
 * val3 の並び: op（31..28、bit31 = oparg を 1<<oparg にする）・cmp（27..24）・oparg（23..12、符号つき 12 ビット）・cmparg（11..0、符号つき 12 ビット）。
 * 動きは Linux の futex_atomic_op_inuser に倣う。 */
static long fx_wake_op(uint64_t satp, uintptr_t uaddr, int val, int val2, uintptr_t uaddr2, uint32_t val3)
{
    int op = (int)((val3 >> 28) & 7), cmp = (int)((val3 >> 24) & 15);
    int oparg = (int)((val3 >> 12) & 0xfff), cmparg = (int)(val3 & 0xfff);
    int shift = (int)((val3 >> 31) & 1);
    int32_t old, nw, a, c;
    uint32_t cur;
    long woken, r2 = 0;
    int hit = 0;

    if ((uaddr2 & 3) != 0 || (uaddr & 3) != 0) {
        return -EINVAL;
    }
    if (oparg & 0x800) {
        oparg |= ~0xfff;
    }
    if (cmparg & 0x800) {
        cmparg |= ~0xfff;
    }
    a = (int32_t)oparg;
    c = (int32_t)cmparg;
    if (shift) {
        if (a < 0 || a > 31) {
            return -EINVAL;
        }
        a = (int32_t)(1U << a);
    }
    tk_dis_dsp();                                   /* 読み → 変更 → 書き の間、ほかのスレッドを入れない */
    if (read_u32(uaddr2, &cur) != 0) {
        tk_ena_dsp();
        return -EFAULT;
    }
    old = (int32_t)cur;
    switch (op) {
    case 0: nw = a; break;                          /* FUTEX_OP_SET */
    case 1: nw = (int32_t)((uint32_t)old + (uint32_t)a); break;     /* ADD */
    case 2: nw = old | a; break;                    /* OR */
    case 3: nw = old & ~a; break;                   /* ANDN */
    case 4: nw = old ^ a; break;                    /* XOR */
    default:
        tk_ena_dsp();
        return -ENOSYS;
    }
    cur = (uint32_t)nw;
    if (rv_user_copy_out(uaddr2, &cur, sizeof(cur)) != 0) {
        tk_ena_dsp();
        return -EFAULT;
    }
    tk_ena_dsp();
    switch (cmp) {
    case 0: hit = old == c; break;                  /* FUTEX_OP_CMP_EQ */
    case 1: hit = old != c; break;
    case 2: hit = old < c; break;
    case 3: hit = old <= c; break;
    case 4: hit = old > c; break;
    case 5: hit = old >= c; break;
    default: return -ENOSYS;
    }
    woken = rv_linux_futex_wake_key(satp, uaddr, val < 0 ? 0x7fffffff : val, FX_ANYBITS);
    if (hit) {
        r2 = rv_linux_futex_wake_key(satp, uaddr2, val2 < 0 ? 0x7fffffff : val2, FX_ANYBITS);
    }
    return woken + r2;
}

/* timeout（ミリ秒）。-1 = 無期限。abs_ = 1 なら絶対時刻 */
static long timeout_ms(uintptr_t utime, int abs_, int64_t *out_ms)
{
    struct lnx_timespec ts;
    uint64_t us;

    if (utime == 0) {
        *out_ms = -1;
        return 0;
    }
    if (rv_user_copy_in(&ts, utime, sizeof(ts)) != 0) {
        return -EFAULT;
    }
    if (ts.sec < 0 || ts.nsec < 0 || ts.nsec >= 1000000000LL) {
        return -EINVAL;
    }
    us = (uint64_t)ts.sec * 1000000ULL + (uint64_t)ts.nsec / 1000ULL;
    if (abs_) {
        uint64_t now = rv_linux_now_us();
        us = (us > now) ? us - now : 0;
    }
    *out_ms = (int64_t)((us + 999) / 1000);
    return 0;
}

static long fx_wait(struct rv_uproc *u, uintptr_t uaddr, uint32_t val, uintptr_t utime,
                    int abs_, uint32_t bitset)
{
    struct fx_wait *w;
    uint64_t satp = rv_uproc_satp(u);
    int64_t ms;
    uint64_t t0, deadline_us = 0;
    uint32_t cur;
    long r;

    if ((uaddr & 3) != 0) {
        return -EINVAL;
    }
    if (bitset == 0) {
        return -EINVAL;
    }
    r = timeout_ms(utime, abs_, &ms);
    if (r != 0) {
        return r;
    }
    t0 = rv_linux_now_us();
    if (ms >= 0) {
        deadline_us = t0 + (uint64_t)ms * 1000ULL;
    }

    w = fx_enqueue(satp, uaddr, bitset);
    if (w == NULL) {
        return -ENOMEM;
    }
    if (read_u32(uaddr, &cur) != 0) {
        fx_dequeue(w);
        return -EFAULT;
    }
    if (cur != val) {
        fx_dequeue(w);
        return -EAGAIN;
    }
    for (;;) {
        TMO tmo = TMO_FEVR;
        ER er;

        if (w->woken) {
            break;
        }
        if (rv_linux_sig_interrupt()) {
            return fx_dequeue(w) ? 0 : -EINTR;     /* 起こされていたなら、起こされた方を優先 */
        }
        if (ms >= 0) {
            uint64_t now = rv_linux_now_us();
            if (now >= deadline_us) {
                return fx_dequeue(w) ? 0 : -ETIMEDOUT;
            }
            tmo = (TMO)((deadline_us - now + 999) / 1000);
        }
        er = tk_slp_tsk(tmo);
        (void)er;                           /* 起きた理由は、上の判定（woken・シグナル・時刻）で見る */
    }
    tk_dis_dsp();
    w->used = 0;
    tk_ena_dsp();
    return 0;
}

long rv_linux_futex(struct rv_uproc *u, uintptr_t uaddr, int op, uint32_t val,
                    uintptr_t utime, uintptr_t uaddr2, uint32_t val3)
{
    uint64_t satp = rv_uproc_satp(u);
    int cmd = op & FUTEX_CMD_MASK;

    switch (cmd) {
    case FUTEX_WAIT:
        return fx_wait(u, uaddr, val, utime, 0, FX_ANYBITS);
    case FUTEX_WAIT_BITSET:
        return fx_wait(u, uaddr, val, utime, 1, val3);
    case FUTEX_WAKE:
        return rv_linux_futex_wake_key(satp, uaddr, (int)val < 0 ? 0x7fffffff : (int)val, FX_ANYBITS);
    case FUTEX_WAKE_BITSET:
        if (val3 == 0) {
            return -EINVAL;
        }
        return rv_linux_futex_wake_key(satp, uaddr, (int)val < 0 ? 0x7fffffff : (int)val, val3);
    case FUTEX_REQUEUE:
        /* utime の位置に「付け替える数」（val2）が入る */
        return fx_requeue(satp, uaddr, uaddr2, (int)val, (int)(uint32_t)utime);
    case FUTEX_CMP_REQUEUE: {
        uint32_t cur;
        if (read_u32(uaddr, &cur) != 0) {
            return -EFAULT;
        }
        if (cur != val3) {
            return -EAGAIN;
        }
        return fx_requeue(satp, uaddr, uaddr2, (int)val, (int)(uint32_t)utime);
    }
    case FUTEX_WAKE_OP:
        /* utime の位置に val2（uaddr2 側を起こす数）が入る */
        return fx_wake_op(satp, uaddr, (int)val, (int)(uint32_t)utime, uaddr2, val3);
    default:
        return -ENOSYS;
    }
}

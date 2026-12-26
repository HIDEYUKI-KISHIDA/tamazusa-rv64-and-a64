/* thrtest.c — M42: スレッド（CLONE_THREAD・futex・終了処理）の確認。musl の pthread で動かす。
 *   各項目は "THR ok n: ..." / "THR NG n: ..." を出す。最後に exit(7)（別のスレッドが exit_group を呼ぶ）。 */
#define _GNU_SOURCE
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <sched.h>

static int fails;
static void check(int n, int ok, const char *what)
{
    printf("THR %s %d: %s\n", ok ? "ok" : "NG", n, what);
    if (!ok) fails++;
}

static long gettid_(void) { return syscall(SYS_gettid); }
static void msleep(int ms)
{
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&ts, 0);
}

/* 14. FUTEX_WAKE_OP（Qt の QSemaphore が使う）: b に op を施し、a の待ち手を起こし、前の b が cmp を満たせば b の待ち手も起こす */
#include <linux/futex.h>
static volatile unsigned fx_a, fx_b;
static volatile int fx_ra, fx_rb;
static void *t_fxa(void *x) { (void)x; fx_ra = (int)syscall(SYS_futex, &fx_a, FUTEX_WAIT_PRIVATE, 0, 0, 0, 0); return 0; }
static void *t_fxb(void *x) { (void)x; fx_rb = (int)syscall(SYS_futex, &fx_b, FUTEX_WAIT_PRIVATE, 0, 0, 0, 0); return 0; }
#define FX_OPVAL(op, oparg, cmp, cmparg) ((((op) & 0xf) << 28) | (((cmp) & 0xf) << 24) | (((oparg) & 0xfff) << 12) | ((cmparg) & 0xfff))

/* 1. 生成と join、戻り値、tid */
static void *t_ret(void *a) { return (void *)((long)a * 2 + (gettid_() != (long)getpid())); }

/* 2. mutex */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static long counter;
static void *t_count(void *a)
{
    int i;
    (void)a;
    for (i = 0; i < 2000; i++) {
        pthread_mutex_lock(&mu);
        counter++;
        pthread_mutex_unlock(&mu);
    }
    return 0;
}

/* 3. 条件変数 */
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int slot_full, produced, consumed;
static void *t_prod(void *a)
{
    int i;
    (void)a;
    for (i = 0; i < 50; i++) {
        pthread_mutex_lock(&mu);
        while (slot_full) pthread_cond_wait(&cv, &mu);
        slot_full = 1;
        produced++;
        pthread_cond_broadcast(&cv);
        pthread_mutex_unlock(&mu);
    }
    return 0;
}
static void *t_cons(void *a)
{
    int i;
    (void)a;
    for (i = 0; i < 50; i++) {
        pthread_mutex_lock(&mu);
        while (!slot_full) pthread_cond_wait(&cv, &mu);
        slot_full = 0;
        consumed++;
        pthread_cond_broadcast(&cv);
        pthread_mutex_unlock(&mu);
    }
    return 0;
}

/* 4. TLS */
static __thread int tls_v = 5;
static void *t_tls(void *a)
{
    tls_v += (int)(long)a;
    msleep(5);
    return (void *)(long)tls_v;
}

/* 5. 切り離したスレッド */
static volatile int detached_done;
static void *t_det(void *a) { (void)a; msleep(20); detached_done = 1; return 0; }

/* 6. セマフォ */
static sem_t sem;
static void *t_sem(void *a) { (void)a; msleep(10); sem_post(&sem); return 0; }

/* 7. シグナル（pthread_kill） */
static volatile long sig_tid;
static volatile int sig_got;
static void on_usr1(int s) { (void)s; sig_tid = gettid_(); sig_got = 1; }
static pthread_mutex_t m2 = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t c2 = PTHREAD_COND_INITIALIZER;
static volatile int c2_go;
static volatile long worker_tid;
static void *t_sigwait(void *a)
{
    (void)a;
    worker_tid = gettid_();
    pthread_mutex_lock(&m2);
    while (!c2_go) pthread_cond_wait(&c2, &m2);   /* futex で眠る → シグナルで起きる */
    pthread_mutex_unlock(&m2);
    return 0;
}

/* 8. メモリ（スレッドごとに malloc・mmap） */
static void *t_mem(void *a)
{
    int i, bad = 0;
    (void)a;
    for (i = 0; i < 300; i++) {
        char *p = malloc(64 + i);
        char *q = (i % 50 == 0) ? malloc(200000) : 0;
        if (!p) { bad++; continue; }
        memset(p, i, 64 + i);
        if (q) { memset(q, i, 200000); free(q); }
        if (p[10] != (char)i) bad++;
        free(p);
    }
    return (void *)(long)bad;
}

/* 10〜13. 眠る呼び出し（clock_nanosleep）と CPU 数（sched_getaffinity） */
static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}
static volatile long nap_tid;
static volatile int nap_ret, nap_errno;
static volatile long nap_left_ms;
static void *t_nap(void *a)
{
    struct timespec req = { 2, 0 }, rem = { 0, 0 };
    (void)a;
    nap_tid = gettid_();
    nap_ret = nanosleep(&req, &rem);
    nap_errno = errno;
    nap_left_ms = rem.tv_sec * 1000L + rem.tv_nsec / 1000000L;
    return 0;
}

/* 最後: 別のスレッドが exit(7)、もう 1 本は永久に眠る。先頭は pthread_exit */
static pthread_mutex_t m3 = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t c3 = PTHREAD_COND_INITIALIZER;
static void *t_sleeper(void *a)
{
    (void)a;
    pthread_mutex_lock(&m3);
    for (;;) pthread_cond_wait(&c3, &m3);
    return 0;
}
static void *t_exiter(void *a)
{
    (void)a;
    msleep(60);
    printf("THRTEST done fails=%d\n", fails);
    fflush(stdout);
    exit(fails ? 9 : 7);
    return 0;
}

int main(void)
{
    pthread_t t[8];
    void *rv;
    int i, n = 0;
    struct timespec ts;

    /* 1 */
    for (i = 0; i < 3; i++) pthread_create(&t[i], 0, t_ret, (void *)(long)(10 + i));
    for (i = 0; i < 3; i++) {
        pthread_join(t[i], &rv);
        n += ((long)rv == (10 + i) * 2 + 1);
    }
    check(1, n == 3, "create/join returns values, gettid differs from getpid");

    /* 2 */
    for (i = 0; i < 4; i++) pthread_create(&t[i], 0, t_count, 0);
    for (i = 0; i < 4; i++) pthread_join(t[i], 0);
    check(2, counter == 8000, "4 threads x 2000 increments under a mutex = 8000");

    /* 3 */
    pthread_create(&t[0], 0, t_prod, 0);
    pthread_create(&t[1], 0, t_cons, 0);
    pthread_join(t[0], 0);
    pthread_join(t[1], 0);
    check(3, produced == 50 && consumed == 50, "condition variable producer/consumer 50 items");

    /* 4 */
    pthread_create(&t[0], 0, t_tls, (void *)1);
    pthread_create(&t[1], 0, t_tls, (void *)2);
    pthread_join(t[0], &rv);
    n = (long)rv == 6;
    pthread_join(t[1], &rv);
    n += (long)rv == 7;
    check(4, n == 2 && tls_v == 5, "thread-local variables are separate per thread");

    /* 5 */
    {
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        pthread_create(&t[0], &at, t_det, 0);
        for (i = 0; i < 100 && !detached_done; i++) msleep(10);
        check(5, detached_done, "detached thread ran and finished");
    }

    /* 6 */
    sem_init(&sem, 0, 0);
    pthread_create(&t[0], 0, t_sem, 0);
    sem_wait(&sem);
    pthread_join(t[0], 0);
    check(6, 1, "semaphore wait woken by another thread");

    /* 6b: 時間切れ */
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_nsec += 50 * 1000000L;
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    pthread_mutex_lock(&m2);
    i = pthread_cond_timedwait(&c2, &m2, &ts);
    pthread_mutex_unlock(&m2);
    check(7, i == ETIMEDOUT, "pthread_cond_timedwait times out");

    /* 7 */
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = on_usr1;
        sigaction(SIGUSR1, &sa, 0);
        pthread_create(&t[0], 0, t_sigwait, 0);
        for (i = 0; i < 100 && !worker_tid; i++) msleep(5);
        msleep(20);
        pthread_kill(t[0], SIGUSR1);
        for (i = 0; i < 100 && !sig_got; i++) msleep(5);
        check(8, sig_got && sig_tid == worker_tid && sig_tid != gettid_(), "pthread_kill: the handler ran in the target thread");
        pthread_mutex_lock(&m2);
        c2_go = 1;
        pthread_cond_broadcast(&c2);
        pthread_mutex_unlock(&m2);
        pthread_join(t[0], 0);
    }

    /* 8 */
    for (i = 0; i < 4; i++) pthread_create(&t[i], 0, t_mem, 0);
    n = 0;
    for (i = 0; i < 4; i++) {
        pthread_join(t[i], &rv);
        n += (long)rv;
    }
    check(9, n == 0, "4 threads malloc/free/mmap at the same time without damage");

    /* 10: 相対の眠り */
    {
        long a0 = now_ms(), d;
        msleep(100);
        d = now_ms() - a0;
        check(10, d >= 90 && d < 600, "nanosleep(100ms) really sleeps about 100ms");
    }
    /* 11: 絶対時刻の眠り */
    {
        struct timespec at;
        long a0 = now_ms(), d;
        clock_gettime(CLOCK_MONOTONIC, &at);
        at.tv_nsec += 80 * 1000000L;
        if (at.tv_nsec >= 1000000000L) { at.tv_sec++; at.tv_nsec -= 1000000000L; }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &at, 0);
        d = now_ms() - a0;
        check(11, d >= 70 && d < 600, "clock_nanosleep(TIMER_ABSTIME) sleeps until the time");
    }
    /* 12: CPU 数 */
    {
        cpu_set_t cs;
        CPU_ZERO(&cs);
        i = sched_getaffinity(0, sizeof(cs), &cs);
        check(12, i == 0 && CPU_COUNT(&cs) >= 1 && sysconf(_SC_NPROCESSORS_ONLN) >= 1, "sched_getaffinity / sysconf(_SC_NPROCESSORS_ONLN) work");
    }
    /* 13: 眠っているスレッドへシグナル → EINTR と残り時間 */
    sig_got = 0;
    pthread_create(&t[0], 0, t_nap, 0);
    for (i = 0; i < 100 && !nap_tid; i++) msleep(5);
    msleep(50);
    pthread_kill(t[0], SIGUSR1);
    pthread_join(t[0], 0);
    check(13, nap_ret == -1 && nap_errno == EINTR && nap_left_ms > 500 && nap_left_ms <= 2000 && sig_got,
          "a signal wakes a sleeping thread: EINTR with the remaining time");

    /* 14: FUTEX_WAKE_OP */
    {
        long r;
        fx_a = fx_b = 0;
        fx_ra = fx_rb = -99;
        pthread_create(&t[0], 0, t_fxa, 0);
        pthread_create(&t[1], 0, t_fxb, 0);
        msleep(100);
        /* b = 5（SET）。前の b が 0 に等しいので b の待ち手も起こす: 合わせて 2 */
        fx_a = 1;
        r = syscall(SYS_futex, &fx_a, FUTEX_WAKE_OP_PRIVATE, 1, 1, &fx_b, FX_OPVAL(0, 5, 0, 0));
        pthread_join(t[0], 0);
        pthread_join(t[1], 0);
        check(14, r == 2 && fx_ra == 0 && fx_rb == 0 && fx_b == 5, "FUTEX_WAKE_OP sets the second word and wakes the waiters of both words");
    }
    {
        long r1, r2;
        fx_a = 0; fx_b = 7;
        fx_ra = -99;
        pthread_create(&t[0], 0, t_fxa, 0);
        msleep(100);
        /* b += 3（ADD）。前の b は 7 で「0 に等しい」は偽 → b の待ち手は起こさない。a の待ち手 1 人だけ */
        fx_a = 1;
        r1 = syscall(SYS_futex, &fx_a, FUTEX_WAKE_OP_PRIVATE, 1, 1, &fx_b, FX_OPVAL(1, 3, 0, 0));
        pthread_join(t[0], 0);
        r2 = fx_b;
        check(15, r1 == 1 && r2 == 10 && fx_ra == 0, "FUTEX_WAKE_OP applies ADD to the second word and skips its waiters when the comparison is false");
    }

    /* 最後 */
    pthread_create(&t[0], 0, t_sleeper, 0);
    pthread_create(&t[1], 0, t_exiter, 0);
    printf("THRTEST main leaves with pthread_exit\n");
    fflush(stdout);
    pthread_exit(0);
    return 0;
}

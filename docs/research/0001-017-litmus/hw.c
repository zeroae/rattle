// Runs the shapes of the litmus tests in this folder on real Arm cores and a real Linux.
// Build: gcc -O2 -march=armv8.2-a+lse -pthread hw.c -o hw    Run: ./hw <cpu0> <cpu1> <iterations>
//
// Thread 0 first stores to lines that miss its caches. A later STLR waits for them, so x stays
// invisible for a while after T0 has gone on. T1 starts after a delay that varies.
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <time.h>

typedef uint64_t u64;
#define LINE 128
#define NOISE_LINES (1u << 20)
#define MISSES 12

static struct { _Alignas(LINE) volatile u64 v; } x, y, turn0, turn1;
static volatile char *noise;
static u64 rounds;
static int cpus[2], test;
static struct result { u64 a, b; } *r0, *r1;

static inline long call(long n, long a, long b) {
    register long x8 asm("x8") = n, x0 asm("x0") = a, x1 asm("x1") = b, x2 asm("x2") = 0,
                  x3 asm("x3") = 0, x4 asm("x4") = 0;
    asm volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4) : "memory");
    return x0;
}
static inline u64 counter(void) {  // as `__arch_counter_get_cntvct`, then DMB ISHLD and ISB
    u64 c, t;
    asm volatile("isb\n mrs %0, cntvct_el0\n eor %1, %0, %0\n add %1, sp, %1\n ldr xzr, [%1]\n"
                 "dmb ishld\n isb" : "=&r"(c), "=&r"(t) : : "memory");
    return c;
}
static inline void stlr(volatile u64 *p, u64 v) { asm volatile("stlr %1, %0" : "=Q"(*p) : "r"(v) : "memory"); }
static inline void str(volatile u64 *p, u64 v) { asm volatile("str %1, %0" : "=Q"(*p) : "r"(v) : "memory"); }
static inline void swpal(volatile u64 *p, u64 v) { u64 o; asm volatile("swpal %2, %1, %0" : "+Q"(*p), "=&r"(o) : "r"(v) : "memory"); }
static inline u64 ldar(volatile u64 *p) { u64 v; asm volatile("ldar %0, %1" : "=r"(v) : "Q"(*p) : "memory"); return v; }
static inline u64 by_svc(void) { struct timespec t; call(SYS_clock_gettime, CLOCK_MONOTONIC, (long)&t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
static inline u64 by_vdso(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }

enum { CONTROL, GETPID, GETPID_DSB, GETPID_SWPAL, CLOCK_SVC, CLOCK_SVC_STR, CLOCK_VDSO, CLOCK_VDSO_SWPAL,
       DUMP, DUMP_DMB, DUMP_SWPAL, MPSVC, TESTS };
static const char *names[] = {
    "control: STLR x; time           || time; LDAR x",
    "STLR x; getpid; time            || time; getpid; LDAR x",
    "STLR x; DSB ISH; getpid; time   || time; getpid; LDAR x",
    "SWPAL x; getpid; time           || time; getpid; LDAR x",
    "STLR x; clock_gettime(SVC)      || clock_gettime(SVC); LDAR x",
    "STR x; clock_gettime(SVC)       || clock_gettime(SVC); LDAR x",
    "STLR x; clock_gettime(vDSO)     || clock_gettime(vDSO); LDAR x",
    "SWPAL x; clock_gettime(vDSO)    || clock_gettime(vDSO); LDAR x",
    "STLR x; get dumpable            || set dumpable; LDAR x",
    "STLR x; DMB ISH; get dumpable   || set dumpable; LDAR x",
    "SWPAL x; get dumpable           || set dumpable; LDAR x",
    "STR x; getpid; STR y            || LDR y; addr; LDR x",
};

static void pin(int cpu) {
    cpu_set_t s; CPU_ZERO(&s); CPU_SET(cpu, &s);
    if (pthread_setaffinity_np(pthread_self(), sizeof s, &s)) { perror("affinity"); exit(1); }
}
static void *thread0(void *_) {
    pin(cpus[0]); u64 seed = 88172645463325252ull;
    for (u64 i = 1; i <= rounds; i++) {
        volatile char *m[MISSES];
        for (int k = 0; k < MISSES; k++) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; m[k] = noise + (seed % NOISE_LINES) * LINE; }
        turn0.v = i; asm volatile("dmb ish" ::: "memory"); while (turn1.v < i) ;
        u64 a = 0;
        for (int k = 0; k < MISSES; k++) *m[k] = (char)i;
        switch (test) {
        case CONTROL: stlr(&x.v, i); a = counter(); break;
        case GETPID: stlr(&x.v, i); call(SYS_getpid, 0, 0); a = counter(); break;
        case GETPID_DSB: stlr(&x.v, i); asm volatile("dsb ish" ::: "memory"); call(SYS_getpid, 0, 0); a = counter(); break;
        case GETPID_SWPAL: swpal(&x.v, i); call(SYS_getpid, 0, 0); a = counter(); break;
        case CLOCK_SVC: stlr(&x.v, i); a = by_svc(); break;
        case CLOCK_SVC_STR: str(&x.v, i); a = by_svc(); break;
        case CLOCK_VDSO: stlr(&x.v, i); a = by_vdso(); break;
        case CLOCK_VDSO_SWPAL: swpal(&x.v, i); a = by_vdso(); break;
        case DUMP: stlr(&x.v, i); a = call(SYS_prctl, PR_GET_DUMPABLE, 0); break;
        case DUMP_DMB: stlr(&x.v, i); asm volatile("dmb ish" ::: "memory"); a = call(SYS_prctl, PR_GET_DUMPABLE, 0); break;
        case DUMP_SWPAL: swpal(&x.v, i); a = call(SYS_prctl, PR_GET_DUMPABLE, 0); break;
        case MPSVC: str(&x.v, i); call(SYS_getpid, 0, 0); str(&y.v, i); break;
        }
        r0[i].a = a;
    }
    return 0;
}
static void *thread1(void *_) {
    pin(cpus[1]); u64 seed = 2463534242ull;
    for (u64 i = 1; i <= rounds; i++) {
        turn1.v = i; asm volatile("dmb ish" ::: "memory"); while (turn0.v < i) ;
        seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17;
        for (volatile u64 d = seed % 400; d; d--) ;
        u64 t = 0, seen = 0;
        switch (test) {
        case CONTROL: t = counter(); seen = ldar(&x.v); break;
        case GETPID: case GETPID_DSB: case GETPID_SWPAL: t = counter(); call(SYS_getpid, 0, 0); seen = ldar(&x.v); break;
        case CLOCK_SVC: case CLOCK_SVC_STR: t = by_svc(); seen = ldar(&x.v); break;
        case CLOCK_VDSO: case CLOCK_VDSO_SWPAL: t = by_vdso(); seen = ldar(&x.v); break;
        case DUMP: case DUMP_DMB: case DUMP_SWPAL: t = i & 1; call(SYS_prctl, PR_SET_DUMPABLE, t); seen = ldar(&x.v); break;
        case MPSVC: { u64 v, z; asm volatile("ldr %0, %2\n eor %1, %0, %0\n ldr %1, [%3, %1]" : "=&r"(v), "=&r"(z) : "Q"(y.v), "r"(&x.v) : "memory"); t = v; seen = z; break; }
        }
        r1[i].a = t; r1[i].b = seen;
    }
    return 0;
}
int main(int argc, char **argv) {
    if (argc != 4) return 2;
    cpus[0] = atoi(argv[1]); cpus[1] = atoi(argv[2]); rounds = strtoull(argv[3], 0, 0);
    noise = aligned_alloc(4096, (size_t)NOISE_LINES * LINE); memset((void *)noise, 1, (size_t)NOISE_LINES * LINE);
    r0 = calloc(rounds + 1, sizeof *r0); r1 = calloc(rounds + 1, sizeof *r1);
    printf("cpus %d and %d, %lu rounds each\n", cpus[0], cpus[1], rounds);
    for (test = 0; test < TESTS; test++) {
        x.v = y.v = turn0.v = turn1.v = 0;
        call(SYS_prctl, PR_SET_DUMPABLE, 0);  // round i sets it to i & 1, so it is !(i & 1) before
        pthread_t p[2]; pthread_create(&p[0], 0, thread0, 0); pthread_create(&p[1], 0, thread1, 0);
        pthread_join(p[0], 0); pthread_join(p[1], 0);
        u64 hits = 0, late = 0, gap = 0;
        for (u64 i = 1; i <= rounds; i++) {
            int after = test == MPSVC ? r1[i].a == i : test >= DUMP ? r0[i].a != r1[i].a : r1[i].a > r0[i].a;
            late += after;
            if (after && r1[i].b < i) { hits++; if (test < DUMP && r1[i].a - r0[i].a > gap) gap = r1[i].a - r0[i].a; }
        }
        printf("%-64s  x missed %8lu of %9lu rounds in that order", names[test], hits, late);
        if (gap) printf(", latest %lu ns", gap);
        printf("\n");
    }
    return 0;
}

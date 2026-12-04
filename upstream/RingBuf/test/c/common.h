#pragma once

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <time.h>
#include <unistd.h>

#include "RingBuf_debug.h"

// ringbuf type
#define SPSC 0
#define MPSC 1
#define MPMC 0
#define BLOCK 0

// for test
#define YIELD 0          // 1 for push & pop to yield when got NULL
#define RELAX 1          // 1 for cpu_relax()
#define PRO_SLEEP 10000  // producer sleep ns
#define CON_SLEEP 10000000      // consumer sleep ns
#define PRO_THD_NUM 3    // producer threads
#define CON_THD_NUM 3    // consumer threads
#define BINDCORE 1

// debug use
#define TIME_TEST 1  // 0 for testing memory integrity, 1 timestemp before push, 2 timestemp after CAS
#define PRINT 0      // print every msg after push and pop
#define MSG 0        // print msg in Obj::buf
#define ASSERT 1     // comsumer assert check msg
#define PRIME 0x9E3779B97F4A7C15ULL
// #define PRIME 1
#define RDTSCP 1

#define ONE_THD_SLEEP_NS 0 //1000000000
#define BINDCORE_STEP 2
#define PRO_START_CORE 3
#define CON_START_CORE 9

#define N       10000  // test loop
#define OBJ_NUM 1024

#define magichead 0xDEADBEEF
#define magictail 0xBEEFDEAD

// #define SHM_PATH NULL
#define SHM_PATH "/dev/shm/ringBuf"
// #define SHM_PATH "/mnt/huge/test"
#define SHM_TIME_ARR "/dev/shm/timeArr"

typedef struct args_
{
    atomic_int *coreN;
    atomic_size_t *pushed_got;
    void *rbuf;
    char *buf;
    Time_diff_t *arr;
} args_thd;

__attribute__((always_inline)) inline 
static int bindCore(int core)
{
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core, &cpuset);
    return pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
}

__attribute__((always_inline)) inline 
static bool check_core_collide()
{
    int pro_start = PRO_START_CORE;
    int pro_end = PRO_START_CORE + BINDCORE_STEP * (PRO_THD_NUM - 1);
    int con_start = CON_START_CORE;
    int con_end = CON_START_CORE + BINDCORE_STEP * (CON_THD_NUM - 1);
    return pro_start <= con_end && con_start <= pro_end;
}

#include <stdint.h>
#if defined(_MSC_VER)
#include <intrin.h>
static __inline__ uint64_t rdtscp() { unsigned int aux; return __rdtscp(&aux); }
#elif defined(__x86_64__) || defined(__i386__)
static __inline__ uint64_t rdtscp() {
    unsigned int lo, hi;
    __asm__ __volatile__ ("rdtscp" : "=a"(lo), "=d"(hi) :: "rcx");
    return ((uint64_t)hi << 32) | lo;
}
#else
#error "rdtscp not supported on this platform"
#endif

static __thread double cycles_per_ns = 0.0;

static void calibrate_rdtscp() {
    struct timespec t0, t1;
    uint64_t c0, c1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    c0 = rdtscp();
    // sleep 10ms for calibration
    struct timespec ts = {0, 10 * 1000 * 1000};
    nanosleep(&ts, NULL);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    c1 = rdtscp();
    long long ns = (t1.tv_sec - t0.tv_sec) * 1000000000LL + (t1.tv_nsec - t0.tv_nsec);
    cycles_per_ns = (double)(c1 - c0) / (double)ns;
}

__attribute__((always_inline)) inline 
static void spin_sleep_ns(long tm)
{
    if (tm <= 0) return;
    if (cycles_per_ns == 0.0) calibrate_rdtscp();
    uint64_t start = rdtscp();
    uint64_t target = (uint64_t)(tm * cycles_per_ns);
    while (rdtscp() - start < target) {
        cpu_relax();
    }
}

__attribute__((always_inline)) inline 
static long long time_diff( const struct timespec *s, const struct timespec *e)
{
    long long start_ns = s->tv_sec * 1000000000LL + s->tv_nsec;
    long long end_ns = e->tv_sec * 1000000000LL + e->tv_nsec;

    return end_ns - start_ns;
}

static const char digits[] =
    "0001020304050607080910111213141516171819"
    "2021222324252627282930313233343536373839"
    "4041424344454647484950515253545556575859"
    "6061626364656667686970717273747576777879"
    "8081828384858687888990919293949596979899";

// 全域或靜態變數，用來快取上一秒的資訊
static __thread time_t last_sec = 0;
static __thread char cache_hms[9]; // 儲存 "HH:MM:SS"

void get_ultra_fast_time(char *buf) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);

    // 1. 檢查秒數是否改變，若改變才更新時分秒
    if (ts.tv_sec != last_sec) {
        struct tm t;
        localtime_r(&ts.tv_sec, &t);
        last_sec = ts.tv_sec;

        // 更新快取字串 "HH:MM:SS"
        const char *p;
        p = &digits[t.tm_hour * 2]; cache_hms[0] = p[0]; cache_hms[1] = p[1];
        cache_hms[2] = ':';
        p = &digits[t.tm_min * 2];  cache_hms[3] = p[0]; cache_hms[4] = p[1];
        cache_hms[5] = ':';
        p = &digits[t.tm_sec * 2];  cache_hms[6] = p[0]; cache_hms[7] = p[1];
        cache_hms[8] = '\0';
    }

    // 2. 拷貝時分秒 (通常編譯器會優化成單一 64-bit 寫入)
    for (int i = 0; i < 8; i++) buf[i] = cache_hms[i];
    buf[8] = '.';

    // 3. 處理微秒 (ssssss) - 查表法
    uint32_t usec = ts.tv_nsec / 1000;
    const char *p;
    p = &digits[(usec / 10000) * 2];       buf[9] = p[0];  buf[10] = p[1];
    p = &digits[((usec / 100) % 100) * 2]; buf[11] = p[0]; buf[12] = p[1];
    p = &digits[(usec % 100) * 2];         buf[13] = p[0]; buf[14] = p[1];

    buf[15] = '\0';
}

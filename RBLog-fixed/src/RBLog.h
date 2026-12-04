#ifndef _RBLOG_H
#define _RBLOG_H

#include <alloca.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include <NuUtil.h>

#include <RingBuf_public.h>

#include <RBLogUtil.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Error codes returned by RBLogOpen (all negative). */
#define RBLOG_E_NOMEM        (-20)
#define RBLOG_E_ATTACH       (-10) /* shm file missing, too small, or not a RingBuf */
#define RBLOG_E_PARAM        (-12) /* NULL argument or logMaxLen too small */
#define RBLOG_E_SLOT_TOO_SMALL (-11) /* ring slot smaller than RBLogBufLen(logMaxLen) */

typedef struct _RBLog_t {
    MpscRingBuf_t *rbInst;
    int logMaxLen;
    int bufLen;
    int setLvl;
    char name[32];
    int fullWaitUs;               /* how long a producer may wait on RINGBUF_FULL before dropping */
    int shmFd;                    /* this process's fd for the mapping (see RBLogClose)            */
    size_t mapLen;
    atomic_ulong dropped;         /* messages dropped (ring full / formatting error)               */
    atomic_ulong truncated;       /* messages truncated to logMaxLen                               */
    atomic_ulong reported;        /* drops already announced in the log                            */
} RBLog_t;

int RBLogOpen(RBLog_t **pLog, const size_t logMaxLen, const char *shmPath, const char *logName);
void RBLogClose(RBLog_t *log);

void RBLogEnableDebug(RBLog_t *log);
/* 0 = drop immediately when the ring is full (v1.0 behaviour). Default 200 us. */
void RBLogSetFullWaitUs(RBLog_t *log, int us);
unsigned long RBLogDropped(const RBLog_t *log);
unsigned long RBLogTruncated(const RBLog_t *log);

/* internal: push one record. CONTENTION / FALSE_FULL are transient and always retried;
 * FULL is retried for up to fullWaitUs, then the record is dropped and counted. */
__attribute__((always_inline)) inline
static int _rbLogPush(RBLog_t *log, RBLogBuf_t *logBuf, size_t sz) {
    struct timespec t0 = {0, 0};
    unsigned spins = 0;
    for (;;) {
        ssize_t rc = Push_MpscRingBuf(log->rbInst, (void *)logBuf, sz);
        if (rc >= 0) {
            return 0;
        }
        if (rc == RINGBUF_CONTENTION || rc == RINGBUF_FALSE_FULL) {
            cpu_relax();
            continue;
        }
        if (rc == RINGBUF_FULL && log->fullWaitUs > 0) {
            if (spins++ == 0) {
                clock_gettime(CLOCK_MONOTONIC, &t0);
            } else if ((spins & 63) == 0) {
                struct timespec t1;
                clock_gettime(CLOCK_MONOTONIC, &t1);
                long us = (t1.tv_sec - t0.tv_sec) * 1000000L + (t1.tv_nsec - t0.tv_nsec) / 1000;
                if (us >= log->fullWaitUs) {
                    goto DROP;
                }
            }
            cpu_relax();
            continue;
        }
DROP:
        atomic_fetch_add_explicit(&log->dropped, 1, memory_order_relaxed);
        return (int)rc;
    }
}

/* internal: after a successful push, announce drops that have not been reported yet. */
__attribute__((always_inline)) inline
static void _rbLogReportDrops(RBLog_t *log) {
    unsigned long d = atomic_load_explicit(&log->dropped, memory_order_relaxed);
    unsigned long r = atomic_load_explicit(&log->reported, memory_order_relaxed);
    if (__builtin_expect(d == r, 1)) {
        return;
    }
    if (!atomic_compare_exchange_strong(&log->reported, &r, d)) {
        return; /* another thread is reporting */
    }
    RBLogBuf_t *b = (RBLogBuf_t *)alloca(log->bufLen);
    gettimeofday(&(b->Tv), NULL);
    b->Level = LOG_ERR;
    memcpy(b->LogName, log->name, sizeof(b->LogName));
    int n = snprintf(b->LogCtx, log->logMaxLen, "RBLog: %lu message(s) dropped (ring full)\n", d - r);
    b->MsgLen = n;
    if (_rbLogPush(log, b, sizeof(RBLogBuf_t) + n) < 0) {
        /* could not report either; let a later call try again */
        atomic_fetch_sub(&log->reported, d - r);
    }
}

#define _implLogInst(lvl,LVL) \
__attribute__((always_inline)) inline \
static int RB##lvl##V(RBLog_t *log, const char *format, va_list arguList) { \
    if (!NuBITCHK((log)->setLvl, (LOG_##LVL))) { \
        return 0; \
    } \
    RBLogBuf_t *logBuf = (RBLogBuf_t *)alloca(sizeof(char) * log->bufLen); \
    gettimeofday(&(logBuf->Tv), NULL); \
    logBuf->Level = (LOG_##LVL); \
    memcpy(logBuf->LogName, log->name, sizeof(((RBLogBuf_t *)0)->LogName)); \
    int msgLen = vsnprintf(logBuf->LogCtx, log->logMaxLen, format, arguList); \
    if (msgLen < 0) { \
        atomic_fetch_add_explicit(&log->dropped, 1, memory_order_relaxed); \
        return msgLen; \
    } \
    if (msgLen >= log->logMaxLen) { \
        /* v1.0 pushed the untruncated length: the record was rejected, or (with a  \
         * larger ring slot) memcpy read past this stack buffer. Clamp instead.     */ \
        msgLen = log->logMaxLen - 1; \
        size_t fl = strlen(format); \
        if (fl && format[fl - 1] == '\n') { \
            logBuf->LogCtx[msgLen - 1] = '\n'; \
        } \
        atomic_fetch_add_explicit(&log->truncated, 1, memory_order_relaxed); \
    } \
    logBuf->MsgLen = msgLen; \
    int rc = _rbLogPush(log, logBuf, sizeof(RBLogBuf_t) + msgLen); \
    if (rc < 0) { \
        return rc; \
    } \
    _rbLogReportDrops(log); \
    return msgLen; \
}\
static __attribute__((unused)) \
int RB##lvl(RBLog_t *log, const char *format, ...) { \
    va_list arguList; \
    va_start(arguList, format); \
    int rc = RB##lvl##V(log, format, arguList); \
    va_end(arguList); \
    return rc; \
}

_implLogInst(Debug, DEBUG)
_implLogInst(Log, LOG)
_implLogInst(Err, ERR)


#ifdef __cplusplus
}
#endif

#endif /* _RBLOG_H */

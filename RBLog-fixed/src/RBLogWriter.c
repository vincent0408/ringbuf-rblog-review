#include <pthread.h>
#include <stdatomic.h>

#include <NuStr.h>
#include <NuThread.h>
#include <NuFileStream.h>
#include <NuTime.h>
#include <NuUtil.h>

#include "RBLogUtil.h"
#include "RBLogWriter.h"
#include "RBLogAttach.h"

#ifdef MEASURE
#define MSG_POS 33
#define PREFIX_LEN 38
#else
#define MSG_POS 17
#define PREFIX_LEN 22
#endif

/* Records drained before the files are flushed, so a busy ring cannot delay a flush forever. */
#define RBW_MAX_BATCH 4096

typedef struct _RBLogWItem_t {
    char name[32];
    NuFileStream_t *logFile;
} RBLogWItem_t;

struct _RBLogWriter_t {
    atomic_bool alive;
    bool flushOneByOne;
    int slpUs;
    char *logBasePath;
    NuThread_t thdHdl;
    bool thdRunning;
    /* RingBuf binds the consumer role to the first OS thread that pops
     * (thread-local cached tail). Consuming from another thread later corrupts
     * the ring, so we remember the owner and refuse other threads. */
    bool ownerSet;
    pthread_t owner;
    MpscRingBuf_t *rbInst;
    int shmFd;
    size_t mapLen;
    size_t maxMsgLen;
    base_vector_t itemVec;
    time_t tzCacheSec;            /* local-time cache, refreshed once per second */
    char tzCacheHms[8];
    char prefix[40];    /* "HH:mm:ss.SSSSSS HH:mm:ss.SSSSSS [MSG] ", 38 char */
                        /* "HH:mm:ss.SSSSSS [MSG] ", 22 char */
};

/* private function. */
static void rbItemFree(RBLogWItem_t *item) {
    if (!item) {
        return;
    }
    if (item->logFile) {
        NuFStreamFlush(item->logFile);
        NuFStreamClose(item->logFile);
    }
    free(item);
}

/* Producers choose the name; never let it pick a path. Keep [A-Za-z0-9._-],
 * map everything else to '_', and never start with '.'. */
static void rbSanitizeName(const char *name32, char *out /* >= 33 */) {
    int n = 32;
    while (n > 0 && (name32[n - 1] == ' ' || name32[n - 1] == '\0')) {
        n--;
    }
    for (int i = 0; i < n; i++) {
        char c = name32[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        out[i] = ok ? c : '_';
    }
    if (n == 0) {
        out[n++] = '_';
    }
    if (out[0] == '.') {
        out[0] = '_';
    }
    out[n] = '\0';
}

static RBLogWItem_t *rbItemNew(const char *logPath, const char *name) {
    RBLogWItem_t *item = (RBLogWItem_t *)calloc(1, sizeof(RBLogWItem_t));
    if (!item) {
        return NULL;
    }

    char filePath[512];
    char fileName[33];
    memcpy(item->name, name, sizeof(item->name));
    rbSanitizeName(item->name, fileName);
    snprintf(filePath, sizeof(filePath), "%s/%s.rlog", logPath, fileName);

    if (NuFStreamOpen(&(item->logFile), filePath, "a+") < 0) {
        item->logFile = NULL;
        rbItemFree(item);
        return NULL;
    }
    return item;
}

static void rbItemFlush(RBLogWItem_t *item) {
    NuFStreamFlush(item->logFile);
}

__attribute__((always_inline)) inline
static RBLogWItem_t *findItem(RBLogWriter_t *lw, const char *name) {
    base_vector_it vecIt;
    RBLogWItem_t *item = NULL;

    base_vector_it_set(vecIt, &(lw->itemVec));
    while (vecIt != base_vector_it_end(&(lw->itemVec))) {
        item = (RBLogWItem_t *)(*vecIt);
        if (!memcmp(item->name, name, sizeof(item->name))) {
            return item;
        }
        ++ vecIt;
    }

    item = rbItemNew(lw->logBasePath, name);
    if (item) {
        base_vector_push(&(lw->itemVec), item);
    }
    return item;
}

__attribute__((always_inline)) inline
static void rbWriterFlush(RBLogWriter_t *lw) {
    base_vector_foreach(&(lw->itemVec), (NuEventFn) &rbItemFlush);
}

/* HH:MM:SS.ffffff in the process's local time zone (NuTimeToStr hard-codes UTC+8). */
static void rbTimeToStr(RBLogWriter_t *lw, const struct timeval *tv, char *out) {
    if (tv->tv_sec != lw->tzCacheSec) {
        struct tm tm;
        localtime_r(&tv->tv_sec, &tm);
        char tmp[16];
        snprintf(tmp, sizeof(tmp), "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
        memcpy(lw->tzCacheHms, tmp, 8);
        lw->tzCacheSec = tv->tv_sec;
    }
    memcpy(out, lw->tzCacheHms, 8);
    out[8] = '.';
    long us = tv->tv_usec;
    for (int i = 14; i >= 9; i--) {
        out[i] = (char)('0' + us % 10);
        us /= 10;
    }
}

static int rbWriterWkCb(RBLogBuf_t *logBuf, RBLogWriter_t *lw) {
    RBLogWItem_t *item = findItem(lw, logBuf->LogName);
    char *msgType = lw->prefix + MSG_POS;
    if (!item) {
        return 0; /* consumed but unwritable: still "success" so draining continues */
    }

    /* Never trust MsgLen from shared memory: clamp it to the slot. */
    int len = logBuf->MsgLen;
    if (len < 0) {
        len = 0;
    } else if ((size_t)len > lw->maxMsgLen) {
        len = (int)lw->maxMsgLen;
    }
    /* A NUL inside the message (v1.0 producers at exactly logMaxLen) ends it. */
    len = (int)strnlen(logBuf->LogCtx, (size_t)len);

#ifdef MEASURE
    char *writeTime = lw->prefix + 16;
    struct timeval tv;
    gettimeofday(&(tv), NULL);
    rbTimeToStr(lw, &tv, writeTime);
    writeTime[15] = ' ';
#endif

    if (NuBITCHK(logBuf->Level, LOG_LOG)) {
        memcpy(msgType, "MSG", 3);
    } else if (NuBITCHK(logBuf->Level, LOG_ERR)) {
        memcpy(msgType, "ERR", 3);
    } else if (NuBITCHK(logBuf->Level, LOG_DEBUG)) {
        memcpy(msgType, "DBG", 3);
    }

    rbTimeToStr(lw, &(logBuf->Tv), lw->prefix);
    lw->prefix[15] = ' ';

    NuFStreamWriteN(item->logFile, lw->prefix, PREFIX_LEN);
    NuFStreamWriteN(item->logFile, logBuf->LogCtx, len);
    if (len == 0 || logBuf->LogCtx[len - 1] != '\n') {
        NuFStreamWriteN(item->logFile, "\n", 1); /* never merge two records into one line */
    }

    if (lw->flushOneByOne) {
        rbItemFlush(item);
    }
    return 0;
}

/* Returns the number of records drained. */
static int rbWriterWork(RBLogWriter_t *lw) {
    int readCnt = 0;
    while (readCnt < RBW_MAX_BATCH) {
        int rc = Pop_w_cb_MpscRingBuf(lw->rbInst, (Pop_cb)&rbWriterWkCb, (void *)lw);
        if (rc < 0) {
            break;
        }
        readCnt++;
    }
    if (readCnt > 0 && !lw->flushOneByOne) {
        rbWriterFlush(lw);
    }
    return readCnt;
}

static bool rbClaimConsumer(RBLogWriter_t *lw) {
    pthread_t self = pthread_self();
    if (!lw->ownerSet) {
        lw->owner = self;
        lw->ownerSet = true;
        return true;
    }
    return pthread_equal(lw->owner, self);
}

static void rbWriterWorkThd(RBLogWriter_t *lw) {
    rbClaimConsumer(lw);
    while (atomic_load_explicit(&lw->alive, memory_order_acquire)) {
        if (rbWriterWork(lw) == 0) {
            usleep(lw->slpUs); /* sleep only when the ring was empty */
        }
    }
    /* final drain: everything pushed before Stop() is written */
    while (rbWriterWork(lw) > 0) {
    }
    NuThdReturn();
}

/* public function. */
int RBWriterOpen(RBLogWriter_t **pLw, const char *shmPath, const char *logPath) {
    if (!pLw || !shmPath || !logPath) {
        return -12;
    }
    RBLogWriter_t *lw = (RBLogWriter_t *)calloc(1, sizeof(RBLogWriter_t));
    if (!lw) {
        return -20;
    }
    size_t len = strlen(logPath);
    atomic_init(&lw->alive, false);
    lw->flushOneByOne = false;
    lw->shmFd = -1;
    lw->tzCacheSec = (time_t)-1;
#ifdef MEASURE
    memcpy(lw->prefix, "HH:mm:ss.SSSSSS HH:mm:ss.SSSSSS [MSG] ", 39);
#else
    memcpy(lw->prefix, "HH:mm:ss.SSSSSS [MSG] ", 23);
#endif
    lw->logBasePath = (char *)malloc(len + 1);
    if (!(lw->logBasePath)) {
        free(lw);
        return -20;
    }
    memcpy(lw->logBasePath, logPath, len + 1);

    size_t objSize = 0;
    lw->rbInst = rbSafeAttach(shmPath, &lw->shmFd, &lw->mapLen, &objSize);
    if (!lw->rbInst || objSize < sizeof(RBLogBuf_t)) {
        if (lw->rbInst) {
            rbSafeDetach(lw->rbInst, lw->shmFd, lw->mapLen);
        }
        free(lw->logBasePath);
        free(lw);
        return -10;
    }
    lw->maxMsgLen = objSize - offsetof(RBLogBuf_t, LogCtx);
    base_vector_init(&(lw->itemVec), 16);

    *pLw = lw;
    return 0;
}

void RBWriterClose(RBLogWriter_t *lw) {
    if (!lw) {
        return;
    }
    RBWriterStop(lw);
    rbSafeDetach(lw->rbInst, lw->shmFd, lw->mapLen);
    free(lw->logBasePath);
    base_vector_foreach(&(lw->itemVec), (NuEventFn) &rbItemFree);
    base_vector_destroy(&(lw->itemVec));
    free(lw);
}

void RBWriterFlushOneByOne(RBLogWriter_t *lw) {
    lw->flushOneByOne = true;
}

/* Handle recv from q by caller. Returns records written, or -1 if called from a
 * thread other than the one that consumes this ring (see rbClaimConsumer). */
int RBWriterTryWrite(RBLogWriter_t *lw) {
    if (lw->thdRunning || !rbClaimConsumer(lw)) {
        return -1;
    }
    return rbWriterWork(lw);
}

/* Create another thread to recv from q. Fails (-1) if the caller's thread already
 * consumed with RBWriterTryWrite: one writer is either polled or threaded. */
int RBWriterStart(RBLogWriter_t *lw, const int usSleep) {
    if (lw->thdRunning || lw->ownerSet) {
        return -1;
    }
    lw->slpUs = usSleep > 0 ? usSleep : 100;
    atomic_store_explicit(&lw->alive, true, memory_order_release);
    if (NuThdCreate((NuThdFn)&rbWriterWorkThd, lw, &(lw->thdHdl)) < 0) {
        atomic_store(&lw->alive, false);
        return -1;
    }
    lw->thdRunning = true;
    return 0;
}

/* Not async-signal-safe (joins the thread): call it from normal code, not from a
 * signal handler. In a handler, only set a flag. */
void RBWriterStop(RBLogWriter_t *lw) {
    if (!lw || !lw->thdRunning) {
        return;
    }
    atomic_store_explicit(&lw->alive, false, memory_order_release);
    NuThdJoin(lw->thdHdl);
    lw->thdRunning = false;
}

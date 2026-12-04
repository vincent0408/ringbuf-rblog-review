#include <NuStr.h>
#include <NuThread.h>
#include <NuFileStream.h>
#include <NuTime.h>
#include <NuUtil.h>

#include "RBLogUtil.h"
#include "RBLogWriter.h"

#ifdef MEASURE
#define MSG_POS 33
#define PREFIX_LEN 38
#else
#define MSG_POS 17
#define PREFIX_LEN 22
#endif

typedef struct _RBLogWItem_t {
    char name[32];
    NuFileStream_t *logFile;
    int unflushCnt;
} RBLogWItem_t;

struct _RBLogWriter_t {
    bool alive;
    bool flushOneByOne;
    int slpUs;
    char *logBasePath;
    NuThread_t thdHdl;
    MpscRingBuf_t *rbInst;
    base_vector_t itemVec;
    char prefix[40];    /* "HH:mm:ss.SSSSSS HH:mm:ss.SSSSSS [MSG] ", 38 char */
                        /* "HH:mm:ss.SSSSSS [MSG] ", 22 char */
};

/* private function. */
__attribute__((always_inline)) inline
static void rbItemFree(RBLogWItem_t *item) {
    if (!item) {
        return;
    }
    if (item->logFile) {
        NuFStreamFlush(item->logFile);
        NuFStreamClose(item->logFile);
    }
}

__attribute__((always_inline)) inline
static RBLogWItem_t *rbItemNew(const char *logPath, const char *name) {
    RBLogWItem_t *item = (RBLogWItem_t *)malloc(sizeof(RBLogWItem_t));
    if (!item) {
        return NULL;
    }

    char filePath[512];
    char fileName[36];
    item->unflushCnt = 0;
    memcpy(item->name, name, sizeof(item->name));
    memcpy(fileName, item->name, sizeof(item->name));
    char *ptr = fileName + sizeof(item->name);
    while (--ptr > fileName) {
        if (*ptr != ' ') {
            break;
        }
    }
    *(++ptr) = '\0';
    snprintf(filePath, sizeof(filePath), "%s/%s.rlog", logPath, fileName);

    int rc = NuFStreamOpen(&(item->logFile), filePath, "a+");
    if (rc < 0) {
        rbItemFree(item);
        return NULL;
    }

    return item;
}

static void rbItemFlush(RBLogWItem_t *item) {
    NuFStreamFlush(item->logFile);
    item->unflushCnt = 0;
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

    /* not found. */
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

__attribute__((always_inline)) inline
static int rbWriterWkCb(RBLogBuf_t *logBuf, RBLogWriter_t *lw) {
    RBLogWItem_t *item = findItem(lw, logBuf->LogName);
    char *msgType = lw->prefix + MSG_POS;
    if (!item) {
        return -10;
    }

#ifdef MEASURE
    char *writeTime = lw->prefix + 16;
    struct timeval tv;
    gettimeofday(&(tv), NULL);
    NuTimeToStr(&(tv), writeTime);
    writeTime[15] = ' ';
#endif

    if (NuBITCHK(logBuf->Level, LOG_LOG)) {
        memcpy(msgType, "MSG", 3);
    } else if (NuBITCHK(logBuf->Level, LOG_ERR)) {
        memcpy(msgType, "ERR", 3);
    } else if (NuBITCHK(logBuf->Level, LOG_DEBUG)) {
        memcpy(msgType, "DBG", 3);
    }

    NuTimeToStr(&(logBuf->Tv), lw->prefix);
    lw->prefix[15] = ' ';

    NuFStreamWriteN(item->logFile, lw->prefix, PREFIX_LEN);
    NuFStreamWriteN(item->logFile, logBuf->LogCtx, logBuf->MsgLen);

    if (lw->flushOneByOne || ++item->unflushCnt >= 10) {
        rbItemFlush(item);
    }
    return logBuf->MsgLen;
}

__attribute__((always_inline)) inline
static void rbWriterWork(RBLogWriter_t *lw) {
    int rc = 0;
    int readCnt = 0;
    do {
        rc = Pop_w_cb_MpscRingBuf(lw->rbInst, (Pop_cb)&rbWriterWkCb, (void *)lw);
        if (rc > 0) {
            readCnt++;
        }
    } while (rc >= 0);

    if (readCnt > 0 && !lw->flushOneByOne) {
        rbWriterFlush(lw);
    }
}

__attribute__((always_inline)) inline
static void rbWriterWorkThd(RBLogWriter_t *lw) {
    for (;;) {
        rbWriterWork(lw);
        if (!lw->alive) {
            break;
        }
        usleep(lw->slpUs);
    }
    NuThdReturn();
}

/* public function. */
int RBWriterOpen(RBLogWriter_t **pLw, const char *shmPath, const char *logPath) {
    RBLogWriter_t *lw = (RBLogWriter_t *)malloc(sizeof(RBLogWriter_t));
    int len = strlen(logPath);
    if (!lw) {
        return -20;
    }
    lw->alive = false;
    lw->flushOneByOne = false;
    base_vector_init(&(lw->itemVec), 16);
#ifdef MEASURE
    memcpy(lw->prefix, "HH:mm:ss.SSSSSS HH:mm:ss.SSSSSS [MSG] ", 39);
#else
    memcpy(lw->prefix, "HH:mm:ss.SSSSSS [MSG] ", 23);
#endif
    lw->logBasePath = (char *)malloc(sizeof(char) * (len + 1));
    if (!(lw->logBasePath)) {
        return -20;
    }
    lw->thdHdl = 0;
    memcpy(lw->logBasePath, logPath, len + 1);
    lw->rbInst = Attach_MpscRingBuf(shmPath);
    if (!lw->rbInst) {
        return -10;
    }

    *pLw = lw;
    return 0;
}

void RBWriterClose(RBLogWriter_t *lw) {
    if (!lw) {
        return;
    }
    if (lw->rbInst) {
        Del_MpscRingBuf(lw->rbInst);
    }
    if (lw->logBasePath) {
        free(lw->logBasePath);
    }
    base_vector_foreach(&(lw->itemVec), (NuEventFn) &rbItemFree);
    base_vector_destroy(&(lw->itemVec));
    free(lw);
}

void RBWriterFlushOneByOne(RBLogWriter_t *lw) {
    lw->flushOneByOne = true;
}

/* Handle recv from q by caller. */
void RBWriterTryWrite(RBLogWriter_t *lw) {
    rbWriterWork(lw);
}

/* Create another thread to recv from q. */
void RBWriterStart(RBLogWriter_t *lw, const int usSleep) {
    lw->alive = true;
    lw->slpUs = usSleep;
    /* create thread here. */
    NuThdCreate((NuThdFn)&rbWriterWorkThd, lw, &(lw->thdHdl));
}

void RBWriterStop(RBLogWriter_t *lw) {
    lw->alive = false;
    if (lw->thdHdl) {
        NuThdKill(lw->thdHdl, 0);
        NuThdJoin(lw->thdHdl);
    }
}



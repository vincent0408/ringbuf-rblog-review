

#ifndef _NUASYNCLOG_H
#define _NUASYNCLOG_H

#include "NuCommon.h"
#include "NuTime.h"
#include "NuFile.h"
#include "NuStr.h"
#include "NuThread.h"
#include "NuCircularQ.h"
#include "NuSpin.h"
#include "NuAlloc.h"

#ifdef __cplusplus
extern "C" {
#endif

enum enNuAsyncLogType {
    enNuAsyncLogType_NONE  = 0,
    enNuAsyncLogType_MSG   = 1 << 0,
    enNuAsyncLogType_ERR   = 1 << 1,
    enNuAsyncLogType_DEBUG = 1 << 2
};

typedef struct _NuAsyncLogBuf_t {
    struct timeval tv;
    int    logLv;          /* MSG/ERR/DEBUG  */
    size_t Length;         /* Message Length */
    char   Message[1];
} NuAsyncLogBuf_t;

typedef struct _NuAsyncLog_t {
    bool       isWork;
    FILE       *fhdl;
    NuStr_t    *file;
    NuCQ_t     *que;

	NuSpin_t   allocLock;
	NuAlloc_t  *alloc;

    NuThread_t workThd;
    size_t     msgPrefixSz;
    size_t     msgBufSz;
    size_t     msgCapacity;
    int        logLvEnable; /* default MSG/ERR */
} NuAsyncLog_t;

/* default msgBufSz = 2048, msgBufCnt = 64 */
int NuAsyncLogOpen(NuAsyncLog_t **pLog, const char *path, const char *fileName);
int NuAsyncLogOpen2(NuAsyncLog_t **pLog, const char *path, const char *fileName, size_t msgBufSz, size_t msgBufCnt);
void NuAsyncLogClose(NuAsyncLog_t *pLog);

void NuAsyncLogV(NuAsyncLog_t *pLog, const char *fmt, va_list arguList);
void NuAsyncErrV(NuAsyncLog_t *pLog, const char *fmt, va_list arguList);
void NuAsyncDBGV(NuAsyncLog_t *pLog, const char *fmt, va_list arguList);

NU_ATTR_INLINE 
static inline char *NuAsyncLogBufferGet(NuAsyncLog_t *pLog) {
	NuSpinLockGuard(&(pLog->allocLock));
    return (char *)NuAllocGet(pLog->alloc, pLog->msgBufSz);
}

NU_ATTR_INLINE 
static inline void NuAsyncLogBufferPut(NuAsyncLog_t *pLog, void *buf) {
	NuSpinLockGuard(&(pLog->allocLock));
	NuAllocPut(pLog->alloc, (NuAllocPtr_t *)buf);
}

#if 0
void NuAsyncLog(NuAsyncLog_t *pLog, const char *fmt, ...) {
    if (NuBITCHK(pLog->logLvEnable, enNuAsyncLogType_MSG)) {
        va_list arguList;
        va_start(arguList, fmt);
        NuAsyncLogV(pLog, fmt, arguList);
        va_end(arguList);
    }
}

void NuAsyncErr(NuAsyncLog_t *pLog, const char *fmt, ...) {
    if (NuBITCHK(pLog->logLvEnable, enNuAsyncLogType_ERR)) {
        va_list arguList;
        va_start(arguList, fmt);
        NuAsyncErrV(pLog, fmt, arguList);
        va_end(arguList);
    }
}

void NuAsyncDBG(NuAsyncLog_t *pLog, const char *fmt, ...) {
    if (NuBITCHK(pLog->logLvEnable, enNuAsyncLogType_DEBUG)) {
        va_list arguList;
        va_start(arguList, fmt);
        NuAsyncDBGV(pLog, fmt, arguList);
        va_end(arguList);
    }
}
#else
#define NuAsyncBaseLog(PLOG, PFMT, LOGLV, ...) do {                                            \
    if (NuBITCHK((PLOG)->logLvEnable, (LOGLV))) {                                              \
        NuAsyncLogBuf_t *_msg_ = (NuAsyncLogBuf_t *)NuAsyncLogBufferGet((PLOG));               \
        gettimeofday(&(_msg_->tv), NULL);                                                      \
        _msg_->logLv = (LOGLV);                                                               \
        _msg_->Length = snprintf(_msg_->Message, (PLOG)->msgCapacity, (PFMT), ##__VA_ARGS__); \
        if (_msg_->Length >= (PLOG)->msgCapacity) {                                         \
            _msg_->Length = (PLOG)->msgCapacity - 1;                                        \
            _msg_->Message[(PLOG)->msgCapacity] = '\0';                                     \
        } 													                                \
        NuCQEnqueue((PLOG)->que, (const char *)_msg_,                                       \
	    		    (sizeof(NuAsyncLogBuf_t) + _msg_->Length));                             \
	    NuAsyncLogBufferPut((PLOG), (void *)_msg_);                                     \
    }                                                                                   \
} while(0)

#define NuAsyncLog(PLOG, PFMT, ...) NuAsyncBaseLog((PLOG), (PFMT), enNuAsyncLogType_MSG, ##__VA_ARGS__)   
#define NuAsyncErr(PLOG, PFMT, ...) NuAsyncBaseLog((PLOG), (PFMT), enNuAsyncLogType_ERR, ##__VA_ARGS__)   
#define NuAsyncDBG(PLOG, PFMT, ...) NuAsyncBaseLog((PLOG), (PFMT), enNuAsyncLogType_DEBUG, ##__VA_ARGS__)   

#endif


NU_ATTR_INLINE 
static inline void NuAsynLogSetLogLv(NuAsyncLog_t *pLog, int lv) {
    if (pLog != NULL) {
        pLog->logLvEnable = lv;
    }
}

#ifdef __cplusplus
}
#endif

#endif /* _NUASYNCLOG_H */


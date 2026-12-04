#ifndef _RBLOG_H
#define _RBLOG_H

#include <stdio.h>

#include <NuUtil.h>

#include <RingBuf_public.h>

#include <RBLogUtil.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _RBLog_t {
    MpscRingBuf_t *rbInst;
    int logMaxLen;
    int bufLen;
    int setLvl;
    char name[32];
} RBLog_t;


int RBLogOpen(RBLog_t **pLog, const size_t logMaxLen, const char *shmPath, const char *logName);
void RBLogClose(RBLog_t *log);

void RBLogEnableDebug(RBLog_t *log);

//int RBDebugV(RBLog_t *log, const char *format, va_list arguList);
//int RBLogV(RBLog_t *log, const char *format, va_list arguList);
//int RBErrV(RBLog_t *log, const char *format, va_list arguList);
//int RBDebug(RBLog_t *log, const char *format, ...);
//int RBLog(RBLog_t *log, const char *format, ...);
//int RBErr(RBLog_t *log, const char *format, ...);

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
    int msgLen = vsnprintf(logBuf->LogCtx, log->logMaxLen, \
             format, arguList); \
    logBuf->MsgLen = msgLen; \
    /* size of null terminal is include in RBLogBuf_t. */ \
    int lmt = 3; \
    int rc = RINGBUF_SUCCESS; \
    do { \
        rc = Push_MpscRingBuf(log->rbInst, (void *)logBuf, \
                sizeof(RBLogBuf_t) + logBuf->MsgLen); \
    } while (rc < 0 && rc != RINGBUF_FULL && --lmt > 0); \
\
    if (rc < 0) { \
        return rc; \
    } \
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

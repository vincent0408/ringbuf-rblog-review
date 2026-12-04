#include <NuUtil.h>

#include "RBLog.h"
#include "RBLogAttach.h"

int RBLogOpen(RBLog_t **pLog, const size_t logMaxLen, const char *shmPath, const char *logName) {
    if (!pLog || !shmPath || !logName || logMaxLen < 2 || logMaxLen > (1u << 20)) {
        return RBLOG_E_PARAM;
    }
    RBLog_t *log = (RBLog_t *)calloc(1, sizeof(RBLog_t));
    if (!log) {
        return RBLOG_E_NOMEM;
    }

    memset(log->name, ' ', sizeof(log->name));
    size_t nameLen = strlen(logName);
    memcpy(log->name, logName, NuMin(nameLen, sizeof(log->name)));
    log->logMaxLen = (int)logMaxLen;
    log->bufLen = NU_RALIGN(sizeof(RBLogBuf_t) - sizeof(char) + log->logMaxLen, 64);
    log->fullWaitUs = 200;
    log->shmFd = -1;
    atomic_init(&log->dropped, 0);
    atomic_init(&log->truncated, 0);
    atomic_init(&log->reported, 0);

    size_t objSize = 0;
    log->rbInst = rbSafeAttach(shmPath, &log->shmFd, &log->mapLen, &objSize);
    if (!log->rbInst) {
        free(log);
        return RBLOG_E_ATTACH;
    }
    /* The largest record is sizeof(RBLogBuf_t) + logMaxLen - 1 <= bufLen. */
    if (objSize < (size_t)log->bufLen) {
        rbSafeDetach(log->rbInst, log->shmFd, log->mapLen);
        free(log);
        return RBLOG_E_SLOT_TOO_SMALL;
    }

    log->setLvl = LOG_LOG | LOG_ERR;
    *pLog = log;
    return 0;
}

void RBLogClose(RBLog_t *log) {
    if (!log) {
        return;
    }
    /* Not Del_MpscRingBuf(): it closes the fd stored in the shared header,
     * which may be another process's. */
    rbSafeDetach(log->rbInst, log->shmFd, log->mapLen);
    free(log);
}

void RBLogEnableDebug(RBLog_t *log) {
    if (log) {
        log->setLvl |= LOG_DEBUG;
    }
}

void RBLogSetFullWaitUs(RBLog_t *log, int us) {
    if (log) {
        log->fullWaitUs = us < 0 ? 0 : us;
    }
}

unsigned long RBLogDropped(const RBLog_t *log) {
    return log ? atomic_load((atomic_ulong *)&log->dropped) : 0;
}

unsigned long RBLogTruncated(const RBLog_t *log) {
    return log ? atomic_load((atomic_ulong *)&log->truncated) : 0;
}

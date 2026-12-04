#include <NuUtil.h>

#include "RBLog.h"

int RBLogOpen(RBLog_t **pLog, const size_t logMaxLen, const char *shmPath, const char *logName) {
    RBLog_t *log = (RBLog_t *)malloc(sizeof(RBLog_t));

    if (!log) {
        return -20;
    }

    for (int idx = 0; idx < sizeof(log->name); idx++) {
        *(log->name + idx) = ' ';
    }
    int nameLen = strlen(logName);
    memcpy(log->name, logName, NuMin(nameLen, sizeof(log->name)));
    log->logMaxLen = logMaxLen;
    log->bufLen = NU_RALIGN(sizeof(RBLogBuf_t) - sizeof(char) + log->logMaxLen, 64);

    log->rbInst = Attach_MpscRingBuf(shmPath);
    if (!log->rbInst) {
        return -10;
    }

    log->setLvl = LOG_LOG | LOG_ERR;
    *pLog = log;
    return 0;
}

void RBLogClose(RBLog_t *log) {
    if (!log) {
        return;
    }
    if (log->rbInst) {
        Del_MpscRingBuf(log->rbInst);
    }
    free(log);
}

void RBLogEnableDebug(RBLog_t *log) {
    if (log) {
        log->setLvl |= LOG_DEBUG;
    }
}



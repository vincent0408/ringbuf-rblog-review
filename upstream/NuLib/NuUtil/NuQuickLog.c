#include "NuQuickLog.h"

/* macro/struct */
/* -------------------------------------------------------------------- */
static const char *_NuQuickLogPrefex_[3] = { "MSG", "ERR", "DBG" };

/* static function     */
/* ====================================================================== */

static inline void __write_log(NuQuickLog_t *pLog, const char *msg)
{
    char prefix[15+1] = {0};

    NuGetTime(prefix);
    fprintf(pLog->fhdl, "%s [MSG] %s\n", prefix, msg);
    fflush(pLog->fhdl);
}

static void *_asyncLogWorkFn(void *argu) 
{
	int iRC = 0;
    NuQuickLog_t *log = (NuQuickLog_t *)argu;

	//char buffer[log->msgBufSz];
    //char *msgBuf = (char *)buffer;
    //size_t msgLen = 0;
    char prefix[22+1] = {0};

    NuQuickLogBuf_t *msg = NULL;
    char        *msgType = NULL;

    strcpy(prefix, "hh:mm:ss.SSSSSS [MSG] ");
    msgType = prefix + 17;

	// bind core
	if (log->CpuCoreID > 0) {
		NuThdBindCore(log->CpuCoreID);
		usleep(1);
	}

    while (log->isWork) {
        iRC = base_lockless_queue_pop(log->que, (void **)&msg);
        if (iRC < 0) { // no data need to do.
			if (log->flushInterval > 0) {
				usleep(log->flushInterval);
			} else {
				usleep(10 * 1000);
			}
			continue;
        } 

		memcpy(msgType, _NuQuickLogPrefex_[msg->logLv], 3);
        NuTimeToStr(&(msg->tv), prefix);
        prefix[15] = ' ';

        fwrite(prefix, sizeof(char), 22, log->fhdl);
        fwrite(msg->Message, sizeof(char), msg->Length, log->fhdl);
        fflush(log->fhdl);
		NuQuickLogBufferPut(log, (void *)msg);
    }

    NuThdReturn();
    return NULL;
}

void NuQuickLogOptInit(NuQuickLogOpt_t *opt) 
{
	opt->MessageBufferSize = 2048;
	opt->MessageBufferCount = 64;
	opt->FlushInterval = 10 * 1000;
	opt->CpuCoreID = -1;
}

/* message prefix
 * char [22]
 * "hh:mm:ss.SSSSSS [MSG] "
 * */
int NuQuickLogOpenWithOption(NuQuickLog_t **pLog, const char *path, const char *fileName, NuQuickLogOpt_t *opt)
{
    int iRC = 0;

    NuQuickLog_t *log = NULL; 
    
    log = (NuQuickLog_t *)malloc(sizeof(NuQuickLog_t));
    if (log == NULL) {
        return NU_MALLOC_FAIL;
    } 
    memset(log, 0x00, sizeof(NuQuickLog_t));

    /* open log file handler */
    NuCreateRecursiveDir(path);
    NuStrNewPreAlloc(&log->file, 128);
    NuStrPrintf(log->file, 0, "%s/%s.log", path, fileName);
    log->fhdl = fopen(NuStrGet(log->file), "a+");
    if (log->fhdl == NULL) {
        NUGOTO(iRC, NU_OPENFILEFAIL, EXIT);
    }

    /* set log buffer, 22 = prefix info size */
    log->msgPrefixSz = 22;
    log->msgCapacity = opt->MessageBufferSize; 
    log->msgBufSz    = sizeof(NuQuickLogBuf_t) + log->msgPrefixSz + opt->MessageBufferSize;
	log->alloc       = NuAllocOpen(opt->MessageBufferCount, log->msgBufSz);
	if (log->alloc == NULL) {
        NUGOTO(iRC, NU_FAIL, EXIT);
	}

	NuSpinInit(&(log->allocLock));

    /* create backend thread */
	log->que = base_lockless_queue_new();
	log->flushInterval = opt->FlushInterval;
	log->CpuCoreID = opt->CpuCoreID;

    log->isWork = true;
    iRC = NuThdCreate(&_asyncLogWorkFn, (void *)log, &(log->workThd));
    if (iRC != NU_OK) {
        NUGOTO(iRC, NU_FAIL, EXIT);
    }

    (*pLog) = log;
    iRC = NU_OK;

EXIT:
    if(iRC < 0) {
        NuQuickLogClose(log);
    }

    return iRC;
}

/* Log function        */
/* ====================================================================== */

int NuQuickLogOpen(NuQuickLog_t **pLog, const char *path, const char *fileName)
{
	NuQuickLogOpt_t opt;
	NuQuickLogOptInit(&opt);
    return NuQuickLogOpenWithOption(pLog, path, fileName, &opt);
}

void NuQuickLogClose(NuQuickLog_t *pLog) 
{
    if (pLog == NULL) {
        return;
    }

    pLog->isWork = false;

    NuThdJoin(pLog->workThd);

    if (pLog->fhdl != NULL) {
        fclose(pLog->fhdl);
    }

	if (pLog->alloc != NULL) {
		NuAllocClose(pLog->alloc);
	}

	NuSpinDestroy(&(pLog->allocLock));

	base_lockless_queue_destroy(pLog->que);

    NuStrFree(pLog->file);

    free(pLog);
}


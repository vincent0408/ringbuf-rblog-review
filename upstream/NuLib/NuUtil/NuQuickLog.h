

#ifndef _NUQUICKLOG_H
#define _NUQUICKLOG_H

#include "NuCommon.h"
#include "NuTime.h"
#include "NuFile.h"
#include "NuStr.h"
#include "NuThread.h"
#include "NuSpin.h"
#include "NuAlloc.h"
#include "NuScmpContainer.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _STDATOMIC_H


typedef struct _NuQuickLogBuf_t {
	base_lockless_node_t node;
    struct timeval tv;
    int    logLv;          /* 0 MSG/ 1 ERR/ 2 DEBUG  */
    size_t Length;         /* Message Length */
    char   Message[1];
} NuQuickLogBuf_t;

typedef struct _NuQuickLogOpt_t {
	size_t   MessageBufferSize;    // default = 2048
	size_t   MessageBufferCount;   // default = 64
	uint32_t FlushInterval;        // us, default = 10ms
	int      CpuCoreID;            // bind cpu id, default = -1, not bind 
} NuQuickLogOpt_t;

typedef struct _NuQuickLog_t {
    bool       isWork;
    FILE       *fhdl;
    NuStr_t    *file;

	NuSpin_t   allocLock;
	NuAlloc_t  *alloc;

    NuThread_t workThd;
    size_t     msgPrefixSz;
    size_t     msgBufSz;
    size_t     msgCapacity;

	base_lockless_queue_t *que;
	uint32_t   flushInterval;
	int        CpuCoreID;
} NuQuickLog_t;


/* init quick log option */
void NuQuickLogOptInit(NuQuickLogOpt_t *opt);

int NuQuickLogOpenWithOption(NuQuickLog_t **pLog, const char *path, const char *fileName, NuQuickLogOpt_t *opt);
int NuQuickLogOpen(NuQuickLog_t **pLog, const char *path, const char *fileName);
void NuQuickLogClose(NuQuickLog_t *pLog);


NU_ATTR_INLINE 
static inline char *NuQuickLogBufferGet(NuQuickLog_t *pLog) {
	NuSpinLockGuard(&(pLog->allocLock));
    return (char *)NuAllocGet(pLog->alloc, pLog->msgBufSz);
}

NU_ATTR_INLINE 
static inline void NuQuickLogBufferPut(NuQuickLog_t *pLog, void *buf) {
	NuSpinLockGuard(&(pLog->allocLock));
	NuAllocPut(pLog->alloc, (NuAllocPtr_t *)buf);
}

#define NuQuickBaseLog(PLOG, PFMT, LOGLV, ...) do {                                            \
	NuQuickLogBuf_t *_msg_ = (NuQuickLogBuf_t *)NuQuickLogBufferGet((PLOG));               \
	gettimeofday(&(_msg_->tv), NULL);                                                      \
	_msg_->logLv = (LOGLV);                                                                \
	_msg_->Length = snprintf(_msg_->Message, (PLOG)->msgCapacity, (PFMT), ##__VA_ARGS__);  \
	if (_msg_->Length >= (PLOG)->msgCapacity) {                                            \
		_msg_->Length = (PLOG)->msgCapacity - 1;                                           \
		_msg_->Message[(PLOG)->msgCapacity] = '\0';                                        \
	} 													                                   \
	if (base_lockless_queue_push((PLOG)->que, (void *)_msg_) < 0) {                        \
		NuQuickLogBufferPut((PLOG), (void *)_msg_);                                        \
	}                                                                                      \
} while(0)

#define NuQuickLog(PLOG, PFMT, ...) NuQuickBaseLog((PLOG), (PFMT), 0, ##__VA_ARGS__)   
#define NuQuickErr(PLOG, PFMT, ...) NuQuickBaseLog((PLOG), (PFMT), 1, ##__VA_ARGS__)   
#define NuQuickDBG(PLOG, PFMT, ...) NuQuickBaseLog((PLOG), (PFMT), 2, ##__VA_ARGS__)   

#endif //_STDATOMIC_H

#ifdef __cplusplus
}
#endif

#endif /* _NUQUICKLOG_H */


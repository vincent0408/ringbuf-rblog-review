
#ifndef _NUCIRCULARQ_H
#define _NUCIRCULARQ_H

#include "NuCommon.h"
#include "NuUtil.h"
#include "NuMutex.h"
#include "NuCondVar.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _NuCQHdr_t 
{
    size_t capacity;
    int    begin;
    int    end;
} NuCQHdr_t;

typedef struct _NuCQData_t
{
    size_t Len;
    char   Data[1];
} NuCQData_t;

typedef struct _NuCQIdx_t
{
    int    No;
    struct _NuCQData_t *node;
    struct _NuCQIdx_t  *nextIdx;
} NuCQIdx_t;

typedef struct _NuCQ_t 
{
    NuCQHdr_t    hdr;

    NuMutex_t    wLock;
    NuMutex_t    rLock;
    NuCondVar_t  fullBlocking;
    NuCondVar_t  emptyBlocking;
    bool         isOpen;

    NuCQIdx_t    *Idx;
    char         *items;
    char         memory[1];
    
} NuCQ_t;

int NuCQNew(NuCQ_t **cq, size_t itemSz, size_t itemCnt);
void NuCQFree(NuCQ_t *cq);
void NuCQClose(NuCQ_t *cq);

NU_ATTR_INLINE 
static inline bool NuCQIsFull(NuCQ_t *cq) {
    return (cq->Idx[cq->hdr.end].nextIdx == &(cq->Idx[cq->hdr.begin])) ? true : false;
}

NU_ATTR_INLINE 
static inline bool NuCQIsEmpty(NuCQ_t *cq) {
    return (cq->Idx[cq->hdr.begin].nextIdx == &(cq->Idx[cq->hdr.end])) ? true : false;
}

NU_ATTR_INLINE 
static inline int NuCQEnqueue(NuCQ_t *cq, const char *item, size_t len) 
{
    NuCQData_t *pItem = NULL;

	do {
		NuMutexLockGuard(&(cq->wLock));

		if (cq->isOpen) {
			while(NuCQIsFull(cq)) {
				NuCondVarBlock(&(cq->fullBlocking));
			}
		} else {
			return NU_ENQFAIL;
		}

		pItem = cq->Idx[cq->hdr.end].node;
		pItem->Len = len;
		memcpy(pItem->Data, item, len);

		cq->hdr.end = cq->Idx[cq->hdr.end].nextIdx->No;
		NuCondVarWake(&(cq->emptyBlocking));
	} while(0);

    return NU_OK;
}

NU_ATTR_INLINE 
static inline int NuCQDequeue(NuCQ_t *cq, char *out, size_t *len) 
{
    NuCQData_t *pItem = NULL;

	do {
		NuMutexLockGuard(&(cq->rLock));

		if (cq->isOpen) {
			while(NuCQIsEmpty(cq)) {
				if (cq->isOpen == false) {
					return NU_DEQINTERRUPT;
				}
				NuCondVarBlock(&(cq->emptyBlocking));
			}
		} else {
			if (NuCQIsEmpty(cq)) {
				return NU_DEQINTERRUPT;
			}
		}

		pItem = cq->Idx[cq->hdr.begin].nextIdx->node;
		*len = pItem->Len;
		memcpy(out, pItem->Data, pItem->Len);

		cq->hdr.begin = cq->Idx[cq->hdr.begin].nextIdx->No;
		NuCondVarWake(&(cq->fullBlocking));

	} while(0);

    return NU_OK;
}

#ifdef __cplusplus
}
#endif

#endif /* _NUCIRCULARQ_H */


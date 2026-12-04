#ifndef _RBLOGWRITER_H
#define _RBLOGWRITER_H

#include <RingBuf_public.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _RBLogWriter_t RBLogWriter_t;

int RBWriterOpen(RBLogWriter_t **pLw, const char *shmPath, const char *logPath);
void RBWriterClose(RBLogWriter_t *lw);

void RBWriterFlushOneByOne(RBLogWriter_t *lw);
/* Handle recv from q by caller. */
void RBWriterTryWrite(RBLogWriter_t *lw);

/* Create another thread to recv from q. */
void RBWriterStart(RBLogWriter_t *lw, const int usSleep);
void RBWriterStop(RBLogWriter_t *lw);


#ifdef __cplusplus
}
#endif

#endif /* _RBLOGWRITER_H */

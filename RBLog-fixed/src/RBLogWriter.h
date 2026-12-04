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
/* Returns records written, or -1 when called from a thread other than the ring's
 * consumer thread (RingBuf binds the consumer role to one OS thread). */
int RBWriterTryWrite(RBLogWriter_t *lw);

/* Create another thread to recv from q. */
/* Returns 0, or -1 if already running or if RBWriterTryWrite was used before. */
int RBWriterStart(RBLogWriter_t *lw, const int usSleep);
/* Drains the ring, then joins the thread. NOT async-signal-safe. */
void RBWriterStop(RBLogWriter_t *lw);


#ifdef __cplusplus
}
#endif

#endif /* _RBLOGWRITER_H */

#ifndef _RBLOGUTIL_H
#define _RBLOGUTIL_H

#include <RingBuf_public.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum _LogLevel_e {
    LOG_NONE    = 0,
    LOG_DEBUG   = 1 << 0,
    LOG_LOG     = 1 << 1,
    LOG_ERR     = 1 << 2,
} LogLevel_e;

typedef struct _RBLogBuf_t {
    struct timeval Tv;
    LogLevel_e Level;
    int MsgLen;
    char LogName[32];
    char LogCtx[1];
} RBLogBuf_t;

#ifdef __cplusplus
}
#endif

#endif /* _RBLOGUTIL_H */

#ifndef _NUMCSTCLNT_H
#define _NUMCSTCLNT_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _NuMcstClnt_t NuMcstClnt_t;

typedef void (*NuMCLog)(NuMcstClnt_t *mc, void *hookArgu, const char *fmt, va_list arguList);
typedef void (*NuMCStatusCb)(NuMcstClnt_t *mc, void *hookArgu);


int NuMCNew(NuMcstClnt_t **pMC);
void NuMCFree(NuMcstClnt_t *mc);

int NuMCGetFD(NuMcstClnt_t *mc);

void NuMCSetArgu(NuMcstClnt_t *mc, void *argu);
void NuMCSetOnConnect(NuMcstClnt_t *mc, NuMCStatusCb connectFn);
void NuMCSetOnDisconnect(NuMcstClnt_t *mc, NuMCStatusCb disconnectFn);

/* NOTE: Must do this after connected. */
void NuMCRegDataArrive(NuMcstClnt_t *mc, NuMCStatusCb dataArriveFn);

void NuMCSetOnErr(NuMcstClnt_t *mc, NuMCLog errFn);

int NuMCConnect(NuMcstClnt_t *mc, const char *bindIP, const int bindPort, const char *groupIP);
void NuMCDisconnect(NuMcstClnt_t *mc);

#ifdef __cplusplus
}
#endif

#endif /* _NUMCSTCLNT_H */

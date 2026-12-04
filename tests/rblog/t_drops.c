// N producer threads share one RBLog_t; count every return code. Writer = external RBLogWriter.
#include <RBLog.h>
#include <pthread.h>
#include <stdatomic.h>
static RBLog_t *lg; static int PER; static atomic_long ok, full, cont, falsefull, toolarge, other;
static void *w(void *a){ long id=(long)a; for(int i=0;i<PER;i++){ int rc=RBLog(lg,"T%ld %d\n",id,i);
  if(rc>=0) ok++; else if(rc==RINGBUF_FULL) full++; else if(rc==RINGBUF_CONTENTION) cont++; else if(rc==RINGBUF_FALSE_FULL) falsefull++; else if(rc==RINGBUF_PUSH_SIZE_TOO_LARGE) toolarge++; else other++; } return 0; }
int main(int c,char**v){ int nt=atoi(v[3]); PER=atoi(v[4]);
  if(RBLogOpen(&lg,1024,v[1],v[2])<0){puts("open fail");return 1;}
  pthread_t t[64]; for(long i=0;i<nt;i++) pthread_create(&t[i],0,w,(void*)i); for(int i=0;i<nt;i++) pthread_join(t[i],0);
  printf("threads=%d sent=%d ok=%ld FULL=%ld CONTENTION=%ld FALSE_FULL=%ld TOO_LARGE=%ld other=%ld\n",nt,nt*PER,(long)ok,(long)full,(long)cont,(long)falsefull,(long)toolarge,(long)other);
  RBLogClose(lg); return 0; }

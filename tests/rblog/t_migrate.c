#include <RBLog.h>
#include <RBLogWriter.h>
#include <pthread.h>
static RBLog_t *lg; static volatile int done=0; static int N;
static void *prod(void*a){ for(int i=0;i<N;i++){ while(RBLog(lg,"seq %d\n",i)<0) usleep(1); if(i%64==0) usleep(50);} done=1; return 0; }
int main(int c,char**v){ N=atoi(v[3]); RBLogWriter_t *w; if(RBWriterOpen(&w,v[1],v[2])<0) return 1; RBLogOpen(&lg,1024,v[1],"MIG");
  pthread_t t; pthread_create(&t,0,prod,0);
  for(int k=0;k<300;k++){ RBWriterTryWrite(w); usleep(100);}      /* phase 1: main thread consumes   */
  RBWriterStart(w,100); usleep(300000); RBWriterStop(w);           /* phase 2: worker thread consumes */
  while(!done){ RBWriterTryWrite(w); usleep(100);} for(int k=0;k<50;k++){RBWriterTryWrite(w); usleep(1000);}  /* phase 3: main again (final flush) */
  pthread_join(t,0); RBWriterClose(w); RBLogClose(lg); return 0; }

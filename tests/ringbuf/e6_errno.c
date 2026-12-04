#include <stdio.h>
#include "RingBuf_public.h"
int main(void){ SpscRingBuf_t *r; int rc=Get_SpscRingBuf_e(&r,8,64,"/nonexistent_dir/x",MAP_SHM|MAP_NEW,0);
 printf("rc=%d r=%p  (rc<0? %s)  strerror: %s\n",rc,(void*)r, rc<0?"yes":"NO -> 'rc<0' check treats failure as success", RingBuf_strerror(rc)); 
 MpscRingBuf_t *m; rc=Get_MpscRingBuf_e(&m,8,64,"/dev/shm/e6",MAP_SHM|MAP_NEW,0); Del_MpscRingBuf(m);
 MpmcRingBuf_t *x; rc=Get_MpmcRingBuf_e(&x,8,64,"/dev/shm/e6",MAP_SHM|MAP_EXISTS,0);
 printf("attach MPSC file as MPMC via MAP_EXISTS: rc=%d (%s)\n",rc,RingBuf_strerror(rc));
 return 0;}

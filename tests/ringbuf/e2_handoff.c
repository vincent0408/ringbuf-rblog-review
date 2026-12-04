// SPSC producer role handed between threads (one producer at a time) -> head_ goes backwards
#include <stdio.h>
#include <pthread.h>
#include "RingBuf_public.h"
static SpscRingBuf_t *r; static char m[64];
static void *push3(void*x){ for(int i=0;i<3;i++) Push_SpscRingBuf(r,m,64); return 0; }
int main(void){
  r = Get_SpscRingBuf(16,64,NULL,MAP_MALLOC,0);
  pthread_t t;
  push3(0);                                   printf("main pushed 3   -> Size=%zu\n",Size_SpscRingBuf(r));
  pthread_create(&t,0,push3,0); pthread_join(t,0); printf("thread pushed 3 -> Size=%zu\n",Size_SpscRingBuf(r));
  push3(0);                                   printf("main pushed 3   -> Size=%zu (expected 9)\n",Size_SpscRingBuf(r));
  return 0;
}

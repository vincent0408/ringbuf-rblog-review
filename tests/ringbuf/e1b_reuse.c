#include <stdio.h>
#include <pthread.h>
#include "RingBuf_public.h"
static SpscRingBuf_t *b;
static void* cons(void*x){ char o[64]; int n=0; while(Pop_SpscRingBuf(b,o,64)>=0) n++; printf("fresh consumer thread popped %d msgs (expected 1) -> %d garbage msgs\n",n,n-1); return 0;}
int main(void){
  SpscRingBuf_t *a = Get_SpscRingBuf(8,64,NULL,MAP_MALLOC,0); char m[64]={0};
  for(int i=0;i<6;i++) Push_SpscRingBuf(a,m,64);
  Del_SpscRingBuf(a);
  b = Get_SpscRingBuf(8,64,NULL,MAP_MALLOC,0);
  printf("same address reused: %d\n",a==b);
  Push_SpscRingBuf(b,m,64);
  pthread_t t; pthread_create(&t,0,cons,0); pthread_join(t,0); return 0;}
